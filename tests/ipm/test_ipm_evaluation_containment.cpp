// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The containment of evaluation errors in the interior-point engine (core/errors.h): past the
// start point an EvaluationError or a non-finite value never leaves the solve and is counted, one
// count per rejection. Where a restoration or feasibility phase ends or returns at a point whose
// true objective cannot be evaluated, the status changes only if the objective belongs to the
// question the solve still has to answer; f is then NaN, and the model is not asked again there.

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <ostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/core/errors.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>
#include <hven/trace/trace.h>

#include "support/ipm_v020_search.h"

namespace {

using hven::ConstVecRef;
using hven::Index;
using hven::IpmPhase;
using hven::SolveStatus;
using hven::StopReason;
using hven::VecRef;
using Vec = Eigen::VectorXd;
using Mat = Eigen::MatrixXd;

constexpr double kInf = std::numeric_limits<double>::infinity();

enum class Callback { kF, kGradient, kRows, kJacobian, kHessian };
constexpr int kCallbacks = 5;
enum class Failure { kThrow, kNaN, kRuntimeError };

// A small dense problem whose callbacks fail where `fails` says so. The rule is given the
// callback, the point, the callback's own call number (from 1) and, for the objective, how many
// of its calls so far were at an x it had been asked for before.
struct FailingNlp : hven::Nlp {
    using Rule = std::function<bool(Callback, ConstVecRef, int call, int repeat)>;

    Vec x0, xl, xu, rows;
    Vec rows_upper; // empty: every row is an equality
    std::function<double(ConstVecRef)> f;
    std::function<Vec(ConstVecRef)> gradient, g;
    std::function<Mat(ConstVecRef)> jacobian;
    std::function<Mat(double, ConstVecRef)> hessian; // of the objective factor and lambda
    // Instead, where it depends on x.
    std::function<Mat(ConstVecRef, double, ConstVecRef)> hessian_at;

    Rule fails;
    Failure how = Failure::kThrow;

    mutable std::array<int, kCallbacks> calls{};
    mutable std::vector<Vec> objective_points;
    mutable std::vector<Vec> jacobian_points;
    mutable int repeats = 0;
    mutable int failures = 0;
    mutable Vec failed_x;
    // Any callback at an x other than x0: the solve has left its evaluations of the start point.
    mutable bool asked_elsewhere = false;
    // Objective and gradient calls at the point of the last failure, after it.
    mutable int asked_again = 0;
    // Objective calls there before any call at another x.
    mutable int asked_at_once = 0;
    mutable bool moved_on = false;
    // The last call before the failure asked for the objective: the failure is a trial's.
    mutable bool failed_in_trial = false;
    mutable Callback last_call = Callback::kHessian;

    bool fail(Callback c, ConstVecRef x) const {
        const int call = ++calls[static_cast<std::size_t>(c)];
        asked_elsewhere = asked_elsewhere || x != x0;
        if (failures > 0 && (c == Callback::kF || c == Callback::kGradient) && failed_x == x)
            ++asked_again;
        moved_on = moved_on || (failures > 0 && failed_x != x);
        if (failures > 0 && c == Callback::kF && !moved_on)
            ++asked_at_once;
        const Callback before = std::exchange(last_call, c);
        bool repeated = false;
        if (c == Callback::kF) {
            for (const Vec &p : objective_points)
                repeated = repeated || p == x;
            objective_points.push_back(x);
            repeats += repeated ? 1 : 0;
        }
        if (!fails || !fails(c, x, call, repeated ? repeats : 0))
            return false;
        ++failures;
        failed_x = x;
        failed_in_trial = before == Callback::kF;
        if (how == Failure::kThrow)
            throw hven::EvaluationError("the model cannot be evaluated here");
        if (how == Failure::kRuntimeError)
            throw std::runtime_error("the model broke");
        return true;
    }

    Index n() const { return x0.size(); }
    Index m() const { return rows.size(); }
    hven::NlpDimensions dimensions() const override {
        return {n(), m(), n() * m(), n() * (n() + 1) / 2};
    }
    void bounds(VecRef a, VecRef b, VecRef c, VecRef d) const override {
        a = xl;
        b = xu;
        c = rows;
        d = rows_upper.size() > 0 ? rows_upper : rows;
    }
    double eval_f(ConstVecRef x) const override {
        return fail(Callback::kF, x) ? std::numeric_limits<double>::quiet_NaN() : f(x);
    }
    void eval_grad_f(ConstVecRef x, VecRef out) const override {
        const bool bad = fail(Callback::kGradient, x);
        out = gradient(x);
        poison(out, bad);
    }
    void eval_g(ConstVecRef x, VecRef out) const override {
        const bool bad = fail(Callback::kRows, x);
        out = g(x);
        poison(out, bad);
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        for (Index i = 0, k = 0; i < m(); ++i)
            for (Index j = 0; j < n(); ++j, ++k) {
                r[k] = i;
                c[k] = j;
            }
    }
    void eval_jacobian(ConstVecRef x, VecRef out) const override {
        jacobian_points.push_back(x);
        const bool bad = fail(Callback::kJacobian, x);
        const Mat full = jacobian(x);
        for (Index i = 0, k = 0; i < m(); ++i)
            for (Index j = 0; j < n(); ++j, ++k)
                out[k] = full(i, j);
        poison(out, bad);
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        for (Index i = 0, k = 0; i < n(); ++i)
            for (Index j = 0; j <= i; ++j, ++k) {
                r[k] = i;
                c[k] = j;
            }
    }
    void eval_hessian(ConstVecRef x, double obj_factor, ConstVecRef lambda,
                      VecRef out) const override {
        const bool bad = fail(Callback::kHessian, x);
        const Mat full =
            hessian_at ? hessian_at(x, obj_factor, lambda) : hessian(obj_factor, lambda);
        for (Index i = 0, k = 0; i < n(); ++i)
            for (Index j = 0; j <= i; ++j, ++k)
                out[k] = full(i, j);
        poison(out, bad);
    }
    std::string name() const override { return "FailingNlp"; }

    double violation(ConstVecRef x) const {
        const double box = std::max((xl - x).maxCoeff(), (x - xu).maxCoeff());
        return std::max({0.0, box, (g(x) - rows).cwiseAbs().maxCoeff()});
    }

  private:
    static void poison(VecRef out, bool bad) {
        if (bad)
            out[0] = std::numeric_limits<double>::quiet_NaN();
    }
};

using ProblemPtr = std::shared_ptr<FailingNlp>;

ProblemPtr make_problem(Vec x0, Vec rows) {
    auto p = std::make_shared<FailingNlp>();
    p->xl = Vec::Constant(x0.size(), -kInf);
    p->xu = Vec::Constant(x0.size(), kInf);
    p->x0 = std::move(x0);
    p->rows = std::move(rows);
    return p;
}

// Infeasible: x1^2 + x2^2 = 1 and x1 + x2 = 2.
ProblemPtr circle_line() {
    auto p = make_problem(Vec{{2.0, 2.0}}, Vec{{1.0, 2.0}});
    p->f = [](ConstVecRef x) { return x[0] + x[1]; };
    p->gradient = [](ConstVecRef) { return Vec{{1.0, 1.0}}; };
    p->g = [](ConstVecRef x) { return Vec{{x.squaredNorm(), x[0] + x[1]}}; };
    p->jacobian = [](ConstVecRef x) { return Mat{{2 * x[0], 2 * x[1]}, {1.0, 1.0}}; };
    p->hessian = [](double, ConstVecRef l) { return Mat{{2 * l[0], 0.0}, {0.0, 2 * l[0]}}; };
    return p;
}

// Feasible, started at (1, 0.5): x2 + 1000 x1^2 = 0, along which the feasibility phase lands at
// x2 < 0.05.
ProblemPtr valley() {
    auto p = make_problem(Vec{{1.0, 0.5}}, Vec{{0.0}});
    p->f = [](ConstVecRef x) {
        return -10 * x[1] + 5 * x[1] * x[1] - 0.01 * x[0] + 0.0005 * x[0] * x[0];
    };
    p->gradient = [](ConstVecRef x) { return Vec{{0.001 * x[0] - 0.01, 10 * x[1] - 10}}; };
    p->g = [](ConstVecRef x) { return Vec{{x[1] + 1000 * x[0] * x[0]}}; };
    p->jacobian = [](ConstVecRef x) { return Mat{{2000 * x[0], 1.0}}; };
    p->hessian = [](double s, ConstVecRef l) {
        return Mat{{s * 0.001 + 2000 * l[0], 0.0}, {0.0, 10 * s}};
    };
    return p;
}

// min (x2 - 3)^2  s.t.  1 - x1^2 = 0 from (0, 0), where the row's gradient vanishes.
ProblemPtr vanishing_row_gradient() {
    auto p = make_problem(Vec::Zero(2), Vec{{0.0}});
    p->f = [](ConstVecRef x) { return (x[1] - 3) * (x[1] - 3); };
    p->gradient = [](ConstVecRef x) { return Vec{{0.0, 2 * (x[1] - 3)}}; };
    p->g = [](ConstVecRef x) { return Vec{{1 - x[0] * x[0]}}; };
    p->jacobian = [](ConstVecRef x) { return Mat{{-2 * x[0], 0.0}}; };
    p->hessian = [](double s, ConstVecRef l) { return Mat{{-2 * l[0], 0.0}, {0.0, 2 * s}}; };
    return p;
}

// Waechter & Biegler: min x1  s.t.  x1^2 - x2 = 1,  x1 - x3 = 0.5,  x2, x3 >= 0, from
// @p scale (-2, 3, 1): the solve goes through restoration.
ProblemPtr waechter(double scale) {
    auto p = make_problem(scale * Vec{{-2.0, 3.0, 1.0}}, Vec{{1.0, 0.5}});
    p->xl.tail(2).setZero();
    p->f = [](ConstVecRef x) { return x[0]; };
    p->gradient = [](ConstVecRef) { return Vec{{1.0, 0.0, 0.0}}; };
    p->g = [](ConstVecRef x) { return Vec{{x[0] * x[0] - x[1], x[0] - x[2]}}; };
    p->jacobian = [](ConstVecRef x) { return Mat{{2 * x[0], -1.0, 0.0}, {1.0, 0.0, -1.0}}; };
    p->hessian = [](double, ConstVecRef l) {
        Mat h = Mat::Zero(3, 3);
        h(0, 0) = 2 * l[0];
        return h;
    };
    return p;
}

// min (1 + x1) x2^2 / 2  s.t.  x1 = 0 from (1, 1), the objective undefined for 0.2 < x2 < 1 (a PURE
// rule). The first Newton direction runs through the undefined strip, so the solve enters
// restoration; the proximal phase projects straight onto the linear row and is converged there.
ProblemPtr undefined_strip() {
    auto p = make_problem(Vec{{1.0, 1.0}}, Vec{{0.0}});
    p->f = [](ConstVecRef x) { return 0.5 * (1 + x[0]) * x[1] * x[1]; };
    p->gradient = [](ConstVecRef x) { return Vec{{0.5 * x[1] * x[1], (1 + x[0]) * x[1]}}; };
    p->g = [](ConstVecRef x) { return Vec{{x[0]}}; };
    p->jacobian = [](ConstVecRef) { return Mat{{1.0, 0.0}}; };
    p->hessian_at = [](ConstVecRef x, double s, ConstVecRef) {
        return Mat{{0.0, s * x[1]}, {s * x[1], s * (1 + x[0])}};
    };
    p->fails = [](Callback c, ConstVecRef x, int, int) {
        return c == Callback::kF && x[1] > 0.2 && x[1] < 1.0;
    };
    return p;
}

// THREE PROBLEMS THAT GO THROUGH A RESTORATION BY CONSTRUCTION: each margin below is a factor, so
// that neither the compiler nor the linear algebra decides whether it is entered or how it is left.

// Optimality phases: min -100 x2  s.t.  x1^2 = 1,  x2 <= 1,  from (3, 0), where the row is 1e7
// wherever x1 > 2.9 and x2 > 0.
// ENTERED ONCE: the objective drives x2 about a thousand times as far as its bound allows, so the
// fraction to the boundary leaves x1 a hundredth of the way to 2.9, and every trial raises x2: the
// filter refuses them all. The restoration moves x1 without raising x2, and it returns only below
// 0.9 of the violation 8, at |x1| < 2.87, out of the region for good. The solution is (1, 1).
ProblemPtr blocked_descent() {
    auto p = make_problem(Vec{{3.0, 0.0}}, Vec{{1.0}});
    p->xu[1] = 1.0;
    p->f = [](ConstVecRef x) { return -100 * x[1]; };
    p->gradient = [](ConstVecRef) { return Vec{{0.0, -100.0}}; };
    p->g = [](ConstVecRef x) { return Vec{{x[0] > 2.9 && x[1] > 0 ? 1e7 : x[0] * x[0]}}; };
    p->jacobian = [](ConstVecRef x) { return Mat{{2 * x[0], 0.0}}; };
    p->hessian = [](double, ConstVecRef l) { return Mat{{2 * l[0], 0.0}, {0.0, 0.0}}; };
    return p;
}

// Feasibility phases: sign(x1) |x1|^0.49 + 0.001 (x2 - c) = 0 from (1, c).
// ENTERED: the least step to the linearized row is in x1, and overshoots: x1 becomes -1.04 x1. The
// phase takes every step, so the violation grows by 2 % an iteration without end, which is the
// worsening that phase answers with a restoration.
// RETURNED FROM, or not at once: the restoration measures a step relative to the point it starts
// from. With c = 10^4, a thousand times x1 there, its step is in x2, in which the row is linear;
// with c = 1 it is in x1 and overshoots like the phase's own.
ProblemPtr overshooting_row(double c = 1e4) {
    auto p = make_problem(Vec{{1.0, c}}, Vec{{0.0}});
    p->f = [c](ConstVecRef x) {
        return 0.5 * (x[0] - 1) * (x[0] - 1) + 0.5 * (x[1] - c) * (x[1] - c);
    };
    p->gradient = [c](ConstVecRef x) { return Vec{{x[0] - 1, x[1] - c}}; };
    p->g = [c](ConstVecRef x) {
        return Vec{{std::copysign(std::pow(std::abs(x[0]), 0.49), x[0]) + 1e-3 * (x[1] - c)}};
    };
    p->jacobian = [](ConstVecRef x) { return Mat{{0.49 * std::pow(std::abs(x[0]), -0.51), 1e-3}}; };
    p->hessian_at = [](ConstVecRef x, double s, ConstVecRef l) {
        const double curvature = 0.49 * -0.51 * std::pow(std::abs(x[0]), -1.51);
        return Mat{{s + l[0] * std::copysign(curvature, x[0]), 0.0}, {0.0, s}};
    };
    return p;
}

// The classic merit, two backtracks by halves: with x = (0, 100) + (a, b) from a = b = 0,
// min 1 + (a^2 + b^2) / 2  s.t.  a + b = 1, where the row is 1e7 for 0 < a / 2 < b < 3 a / 2 and
// for b > 0.35.
// ENTERED: the step is a = b = 1/2, and its whole direction lies in the first region.
// RETURNED FROM AT AN UNTESTED POINT: the restoration measures a step relative to the point it
// starts from, so its step is a = 1e-4, b = 1. The fractions 1 and 1/2 are tested and lie in the
// second region; 1/4, one below the last tested, is committed untested, and there the violation is
// 3/4 of the first, below the 0.9 of the return test.
ProblemPtr blocked_direction() {
    auto p = make_problem(Vec{{0.0, 100.0}}, Vec{{101.0}});
    p->f = [](ConstVecRef x) { return 1 + 0.5 * x[0] * x[0] + 0.5 * (x[1] - 100) * (x[1] - 100); };
    p->gradient = [](ConstVecRef x) { return Vec{{x[0], x[1] - 100}}; };
    p->g = [](ConstVecRef x) {
        const double a = x[0], b = x[1] - 100;
        return Vec{{(b > 0.5 * a && b < 1.5 * a) || b > 0.35 ? 1e7 : x[0] + x[1]}};
    };
    p->jacobian = [](ConstVecRef) { return Mat{{1.0, 1.0}}; };
    p->hessian = [](double s, ConstVecRef) { return Mat{{s, 0.0}, {0.0, s}}; };
    return p;
}

// How each restoration was left, in order ("resumed", "locally_infeasible", "failed", ...).
struct RestorationExits : hven::TraceSink {
    const FailingNlp *problem = nullptr;
    std::vector<std::string> exits;
    std::vector<int> repeats_at_exit; // the problem's repeated objective calls so far
    std::vector<Vec> new_points;      // returns whose objective call was the first at that x
    std::vector<Vec> before_entry;    // where the Jacobian was read before the first restoration
    int rows = 0;                     // iteration rows, and those of the restorations left
    int rows_at_entry = 0;
    std::vector<int> restoration_rows;
    void on_iter(const hven::IterTraceEvent &) override { ++rows; }
    void on_message(const hven::MessageTraceEvent &e) override {
        if (e.kind == hven::MessageKind::kRestorationEntered && before_entry.empty())
            before_entry = problem->jacobian_points;
        if (e.kind == hven::MessageKind::kRestorationEntered)
            rows_at_entry = rows;
        if (e.kind != hven::MessageKind::kRestorationExited)
            return;
        const std::vector<Vec> &asked = problem->objective_points;
        if (e.s.value_or("") == "resumed" && !asked.empty() &&
            std::count(asked.begin(), asked.end(), asked.back()) == 1)
            new_points.push_back(asked.back());
        exits.emplace_back(e.s.value_or(""));
        restoration_rows.push_back(rows - rows_at_entry);
        repeats_at_exit.push_back(problem->repeats);
    }
};

hven::IpmOptions quiet_options() {
    hven::IpmOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    return o;
}

hven::IpmOptions proximal_options() {
    hven::IpmOptions o = quiet_options();
    o.advanced.restoration_mode = hven::IpmRestorationMode::kProximalSwitch;
    return o;
}

struct SolveRun {
    hven::IpmResult result;
    std::vector<std::string> exits;
    std::vector<int> repeats_at_exit;
    std::vector<Vec> new_points;
    std::vector<Vec> before_entry;
    std::vector<int> restoration_rows;
};

SolveRun solve(const ProblemPtr &p, const hven::IpmOptions &options) {
    RestorationExits sink;
    sink.problem = p.get();
    hven::IpmSolver solver(options);
    solver.attach_trace(&sink);
    hven::Problem problem(p);
    SolveRun r;
    r.result = solver.solve(problem, p->x0);
    r.exits = sink.exits;
    r.repeats_at_exit = sink.repeats_at_exit;
    r.new_points = sink.new_points;
    r.before_entry = sink.before_entry;
    r.restoration_rows = sink.restoration_rows;
    return r;
}

// AN IMPURE MODEL, on purpose: its objective fails at a REPEATED call, at an x where it returned
// a value before. The restoration exits evaluate the objective only at points the solve measured
// already, so no pure model fails there; a model with a cache, a tolerance of its own or a remote
// solver behind it can.
FailingNlp::Rule at_repeated_objective_call(int which) {
    return [which](Callback c, ConstVecRef, int, int repeat) {
        return c == Callback::kF && repeat == which;
    };
}

// @p make's problem whose objective is also missing, IMPURE again, at every return of the first
// restoration. The calls are read off the solve itself: whether the phase, once refused, takes
// another step, and so returns from another x, is decided by the last bits of the projection. A
// phase refused every time ends by its own convergence; @p refusals bounds the search.
ProblemPtr without_returns(ProblemPtr (*make)(), const hven::IpmOptions &options, Failure how,
                           std::size_t refusals) {
    const FailingNlp::Rule own = make()->fails;
    std::vector<int> returns;
    for (;;) {
        const ProblemPtr p = make();
        p->how = how;
        p->fails = [own, returns](Callback c, ConstVecRef x, int call, int repeat) {
            return (own && own(c, x, call, repeat)) ||
                   (c == Callback::kF && repeat > 0 &&
                    std::find(returns.begin(), returns.end(), repeat) != returns.end());
        };
        const FailingNlp fresh = *p;
        const SolveRun r = solve(p, options);
        if (r.exits.empty() || r.exits.front() != "resumed" || returns.size() > refusals)
            return std::make_shared<FailingNlp>(fresh);
        returns.push_back(r.repeats_at_exit.front());
    }
}

// The proximal phase tightens its tolerances once, so two refusals end it.
ProblemPtr undefined_strip_without_returns(Failure how) {
    return without_returns(undefined_strip, proximal_options(), how, 2);
}

bool converged(SolveStatus s) {
    return s == SolveStatus::kOptimal || s == SolveStatus::kAcceptable;
}

// A reported value is a measurement at the returned point, or NaN; and an objective measured there
// is reported unless the point is the one whose evaluation failed last.
void expect_an_honest_report(const FailingNlp &p, const hven::IpmResult &r) {
    const Vec rows = p.g(r.x);
    if (r.g.size() == rows.size() && r.g.allFinite()) {
        EXPECT_LE((r.g - rows).cwiseAbs().maxCoeff(), 1e-9 * (1 + rows.cwiseAbs().maxCoeff()));
    }
    if (std::isfinite(r.feasibility)) {
        const double violation = p.violation(r.x);
        EXPECT_NEAR(r.feasibility, violation, 1e-9 * (1 + violation));
    }
    if (std::isfinite(r.f)) {
        EXPECT_EQ(r.f, p.f(r.x));
        return;
    }
    bool measured = false;
    for (const Vec &x : p.objective_points)
        measured = measured || x == r.x;
    EXPECT_TRUE(!measured || p.failed_x == r.x) << "measured and not reported";
}

} // namespace

// A PURE model: the objective is undefined where the feasibility phase ends, which that phase
// never learns before its end. The phase's point is returned with its multipliers and an
// unmeasured objective, the optimality phase does not start from it, and the failure is one count.
//
// Alone, the feasibility phase answered its question without the objective: kOptimal, f NaN.
// Followed by kOptimize the objective is needed, and the solve fails.
TEST(IpmEvaluationContainment, AFeasibilityPhaseEndingWhereTheObjectiveIsUndefined) {
    for (const auto &phases : {std::vector<IpmPhase>{IpmPhase::kSolve},
                               std::vector<IpmPhase>{IpmPhase::kSolve, IpmPhase::kOptimize}})
        for (const Failure how : {Failure::kThrow, Failure::kNaN}) {
            SCOPED_TRACE(testing::Message() << phases.size() << " phases, "
                                            << (how == Failure::kNaN ? "NaN" : "throw"));
            const ProblemPtr p = valley();
            p->how = how;
            p->fails = [](Callback c, ConstVecRef x, int, int) {
                return c == Callback::kF && x[1] < 0.05;
            };
            hven::IpmOptions o = quiet_options();
            o.phases = phases;
            SolveRun r;
            ASSERT_NO_THROW(r = solve(p, o));
            const bool alone = phases.size() == 1;
            EXPECT_EQ(r.result.status, alone ? SolveStatus::kOptimal : SolveStatus::kNumericalError)
                << r.result.message;
            EXPECT_EQ(r.result.stop_reason,
                      alone ? StopReason::kNone : StopReason::kNonFiniteIterate);
            EXPECT_TRUE(std::isnan(r.result.f));
            EXPECT_EQ(r.result.evaluation_errors.count, 1);
            ASSERT_EQ(r.result.x.size(), 2);
            EXPECT_LT(r.result.x[1], 0.05);
            EXPECT_LE(r.result.feasibility, 1e-6);
            EXPECT_EQ(r.result.g.size(), 1);
            EXPECT_TRUE(std::isnan(r.result.stationarity));
            ASSERT_EQ(r.result.lambda.size(), 1);
            EXPECT_NE(r.result.lambda[0], 0.0);
            EXPECT_EQ(p->failures, 1);
            EXPECT_EQ(p->asked_again, 0);
        }
}

// IMPURE models (at_repeated_objective_call), one per place where a restoration measures the true
// objective at the point it stands on. The call that fails is the one the last exit of the same
// solve makes with a sound model, read off that solve.
struct RestorationExitCase {
    const char *name;
    std::function<ProblemPtr()> problem;
    bool proximal;
    int max_iterations; // 0: the default
    SolveStatus status;
    std::vector<std::string> exits;
    bool objective_measured; // at the returned point
};

void PrintTo(const RestorationExitCase &c, std::ostream *os) { *os << c.name; }

class IpmRestorationExitContainment : public testing::TestWithParam<RestorationExitCase> {};

TEST_P(IpmRestorationExitContainment, IsContainedAndCountedOnce) {
    const RestorationExitCase &c = GetParam();
    hven::IpmOptions o = c.proximal ? proximal_options() : quiet_options();
    if (c.max_iterations > 0)
        o.common.max_iterations = c.max_iterations;
    const SolveRun clean = solve(c.problem(), o);
    ASSERT_EQ(clean.exits, c.exits)
        << "PREMISE: the solve does not go through the restoration this case is about";
    ASSERT_EQ(clean.result.status, c.status) << "PREMISE: " << clean.result.message;
    ASSERT_GT(clean.repeats_at_exit.back(), 0)
        << "PREMISE: the exit does not measure the objective at a point known to the solve";
    for (const Failure how : {Failure::kThrow, Failure::kNaN}) {
        SCOPED_TRACE(how == Failure::kNaN ? "NaN" : "throw");
        const ProblemPtr p = c.problem();
        p->how = how;
        p->fails = at_repeated_objective_call(clean.repeats_at_exit.back());
        SolveRun r;
        ASSERT_NO_THROW(r = solve(p, o));
        ASSERT_EQ(p->failures, 1);
        EXPECT_EQ(r.result.status, c.status) << r.result.message;
        EXPECT_EQ(r.exits, c.exits);
        EXPECT_EQ(r.result.evaluation_errors.count, 1);
        EXPECT_EQ(p->asked_again, 0);
        EXPECT_EQ(std::isfinite(r.result.f), c.objective_measured);
        if (c.status == SolveStatus::kInfeasible) {
            EXPECT_EQ(r.result.stop_reason, StopReason::kRestorationLocallyInfeasible);
            EXPECT_GT(p->violation(r.result.x), 0.1);
        }
        expect_an_honest_report(*p, r.result);
        // The last iterate comes with its multipliers.
        EXPECT_EQ(r.result.lambda.size(), p->m());
        EXPECT_TRUE(r.result.lambda.allFinite());
        if (!c.objective_measured && c.max_iterations == 0) {
            EXPECT_GT(r.result.lambda.cwiseAbs().maxCoeff(), 0.0);
        }
    }
}

INSTANTIATE_TEST_SUITE_P(
    Exits, IpmRestorationExitContainment,
    testing::Values(
        // The nested phase's return test: the return is refused, the phase goes on and returns
        // one iteration later.
        RestorationExitCase{"NestedReturnTest",
                            blocked_descent,
                            false,
                            0,
                            SolveStatus::kOptimal,
                            {"resumed"},
                            true},
        // The local-infeasibility exit: the verdict rests on the measured constraints.
        RestorationExitCase{"LocalInfeasibility",
                            [] { return waechter(1.0); },
                            false,
                            0,
                            SolveStatus::kInfeasible,
                            {"resumed", "locally_infeasible"},
                            false},
        // The teardown of a phase the iteration limit interrupts: the limit keeps its status.
        RestorationExitCase{"TeardownAtTheIterationLimit",
                            [] { return waechter(1.0); },
                            false,
                            6,
                            SolveStatus::kIterationLimit,
                            {"failed"},
                            false},
        // The teardown of a stalled proximal phase: the stall keeps its status.
        RestorationExitCase{"TeardownOfAStall",
                            [] { return waechter(1.0); },
                            true,
                            0,
                            SolveStatus::kStalled,
                            {"failed"},
                            false},
        // The proximal phase's return test, the counterpart of the nested one.
        RestorationExitCase{"ProximalReturnTest",
                            blocked_descent,
                            true,
                            0,
                            SolveStatus::kOptimal,
                            {"resumed"},
                            true}),
    [](const auto &info) { return std::string(info.param.name); });

// A PURE model at the two return tests: a feasibility phase asks for the objective at no trial, so
// the point at which its restoration would return is one where the objective was never asked for.
// The model fails at that x and at no other.
TEST(IpmEvaluationContainment, ARestorationReturnTestWhereTheObjectiveWasNeverAskedFor) {
    for (const bool proximal : {false, true})
        for (const Failure how : {Failure::kThrow, Failure::kNaN}) {
            SCOPED_TRACE(testing::Message() << (proximal ? "proximal" : "nested") << ", "
                                            << (how == Failure::kNaN ? "NaN" : "throw"));
            hven::IpmOptions o = proximal ? proximal_options() : quiet_options();
            o.phases = {IpmPhase::kSolve, IpmPhase::kOptimize};
            o.common.max_iterations = 120;
            const ProblemPtr clean = overshooting_row();
            const SolveRun reference = solve(clean, o);
            ASSERT_FALSE(reference.exits.empty()) << "PREMISE: no restoration is entered";
            ASSERT_EQ(reference.exits.front(), "resumed")
                << "PREMISE: the restoration does not return";
            // The first objective call away from the start is the return test's.
            Vec returned;
            for (const Vec &x : clean->objective_points)
                if (returned.size() == 0 && x != clean->x0)
                    returned = x;
            ASSERT_EQ(returned.size(), 2);
            const ProblemPtr p = overshooting_row();
            p->how = how;
            p->fails = [returned](Callback c, ConstVecRef x, int, int) {
                return c == Callback::kF && x == returned;
            };
            SolveRun r;
            ASSERT_NO_THROW(r = solve(p, o));
            EXPECT_EQ(p->failures, 1);
            EXPECT_EQ(p->asked_again, 0);
            EXPECT_EQ(r.result.evaluation_errors.count, 1);
            EXPECT_GT(r.result.iterations, 0);
            expect_an_honest_report(*p, r.result);
        }
}

// A PURE model whose objective exists at the start point alone: a feasibility phase asks for it
// at its end alone, so the phase takes exactly the iterates it takes with an objective, its
// restorations and their returns included. The failed call is one count, and no optimality phase
// starts.
TEST(IpmEvaluationContainment, AnObjectiveDefinedOnlyAtTheStart) {
    for (const bool proximal : {false, true})
        for (const bool two_phases : {false, true})
            for (const int max_iterations : {3, 40, 200})
                for (const Failure how : {Failure::kThrow, Failure::kNaN}) {
                    SCOPED_TRACE(testing::Message() << (proximal ? "proximal" : "nested") << ", "
                                                    << (two_phases ? "two phases" : "one phase")
                                                    << ", " << max_iterations << " iterations, "
                                                    << (how == Failure::kNaN ? "NaN" : "throw"));
                    hven::IpmOptions o = proximal ? proximal_options() : quiet_options();
                    o.phases = {IpmPhase::kSolve};
                    if (two_phases)
                        o.phases.push_back(IpmPhase::kOptimize);
                    o.common.max_iterations = max_iterations;
                    const ProblemPtr p = circle_line();
                    p->how = how;
                    const Vec start = p->x0;
                    p->fails = [start](Callback c, ConstVecRef x, int, int) {
                        return c == Callback::kF && x != start;
                    };
                    SolveRun r;
                    ASSERT_NO_THROW(r = solve(p, o));
                    // Infeasible: no verdict of convergence, whatever the exit.
                    EXPECT_FALSE(converged(r.result.status)) << r.result.message;
                    EXPECT_TRUE(std::isnan(r.result.f));
                    EXPECT_GT(p->failures, 0);
                    EXPECT_EQ(r.result.evaluation_errors.count, p->failures);
                    EXPECT_EQ(p->asked_again, 0);
                    EXPECT_EQ(p->failures, 1);
                    hven::IpmOptions one_phase = o;
                    one_phase.phases = {IpmPhase::kSolve};
                    const SolveRun clean = solve(circle_line(), one_phase);
                    EXPECT_EQ(r.result.status, clean.result.status);
                    EXPECT_EQ(r.result.x, clean.result.x);
                    EXPECT_EQ(r.result.iterations, clean.result.iterations);
                    EXPECT_EQ(r.exits, clean.exits);
                }
}

// THE FAILED POINT IS NOT ASKED AGAIN, a PURE model: neither the Jacobian nor the objective exists
// where the feasibility phase lands. The phase ends there kNonFiniteIterate on the Jacobian; the
// objective, which it would report, is left unmeasured rather than asked for.
TEST(IpmEvaluationContainment, TheObjectiveIsNotAskedForWhereTheDerivativesFailed) {
    for (const Failure how : {Failure::kThrow, Failure::kNaN}) {
        SCOPED_TRACE(how == Failure::kNaN ? "NaN" : "throw");
        const ProblemPtr p = circle_line();
        p->how = how;
        const Vec start = p->x0;
        p->fails = [start](Callback c, ConstVecRef x, int, int) {
            return (c == Callback::kF || c == Callback::kJacobian) && x != start;
        };
        hven::IpmOptions o = quiet_options();
        o.phases = {IpmPhase::kSolve};
        SolveRun r;
        ASSERT_NO_THROW(r = solve(p, o));
        EXPECT_EQ(r.result.status, SolveStatus::kNumericalError) << r.result.message;
        EXPECT_EQ(r.result.stop_reason, StopReason::kNonFiniteIterate);
        EXPECT_TRUE(std::isnan(r.result.f));
        EXPECT_EQ(p->asked_again, 0);
        EXPECT_EQ(r.result.evaluation_errors.count, p->failures);
    }
}

// The same INSIDE a restoration of a feasibility phase, a PURE model: neither the Jacobian nor the
// objective exists anywhere but where the solve had been when it entered. The phase ends on the
// Jacobian, and leaving the restoration does not ask for the objective there.
TEST(IpmEvaluationContainment, NorWhenThatHappensInARestoration) {
    hven::IpmOptions o = quiet_options();
    o.phases = {IpmPhase::kSolve};
    for (const bool proximal : {false, true}) {
        o.advanced.restoration_mode = proximal ? hven::IpmRestorationMode::kProximalSwitch
                                               : hven::IpmRestorationMode::kL1Nested;
        const std::vector<Vec> known = solve(overshooting_row(), o).before_entry;
        ASSERT_FALSE(known.empty()) << "PREMISE: no restoration is entered";
        for (const Failure how : {Failure::kThrow, Failure::kNaN}) {
            SCOPED_TRACE(testing::Message() << (proximal ? "proximal" : "nested") << ", "
                                            << (how == Failure::kNaN ? "NaN" : "throw"));
            const ProblemPtr p = overshooting_row();
            p->how = how;
            p->fails = [known](Callback c, ConstVecRef x, int, int) {
                return (c == Callback::kF || c == Callback::kJacobian) &&
                       std::none_of(known.begin(), known.end(),
                                    [&](const Vec &k) { return k == x; });
            };
            SolveRun r;
            ASSERT_NO_THROW(r = solve(p, o));
            EXPECT_EQ(r.result.status, SolveStatus::kNumericalError) << r.result.message;
            EXPECT_EQ(r.result.stop_reason, StopReason::kNonFiniteIterate);
            EXPECT_EQ(r.exits, std::vector<std::string>{"non_finite"});
            EXPECT_TRUE(std::isnan(r.result.f));
            EXPECT_EQ(p->asked_again, 0);
            EXPECT_EQ(r.result.evaluation_errors.count, p->failures);
        }
    }
}

// THE STEP COMMITTED UNTESTED, a PURE model: under the classic merit an exhausted line search
// commits its last step (`ipm.line_search_alpha_min` is not available there), so in an optimality
// phase too a restoration can return at an x where the objective was never asked for. It exists
// everywhere but there.
TEST(IpmEvaluationContainment, AReturnAtAnUntestedPoint) {
    for (const bool proximal : {false, true}) {
        hven::IpmOptions o = proximal ? proximal_options() : quiet_options();
        o.advanced.acceptance_mode = hven::IpmAcceptanceMode::kClassicMerit;
        o.advanced.max_line_search_backtracks = 2;
        o.advanced.backtrack_divisor = 2.0;
        const SolveRun clean = solve(blocked_direction(), o);
        ASSERT_FALSE(clean.exits.empty()) << "PREMISE: no restoration is entered";
        ASSERT_EQ(clean.exits.front(), "resumed") << "PREMISE: the restoration does not return";
        const std::vector<Vec> &untested = clean.new_points;
        ASSERT_FALSE(untested.empty())
            << "PREMISE: no restoration returns at an x the objective was never asked for at";
        for (const Failure how : {Failure::kThrow, Failure::kNaN}) {
            SCOPED_TRACE(testing::Message() << (proximal ? "proximal" : "nested") << ", "
                                            << (how == Failure::kNaN ? "NaN" : "throw"));
            const ProblemPtr p = blocked_direction();
            p->how = how;
            const Vec hole = untested.front();
            p->fails = [hole](Callback c, ConstVecRef x, int, int) {
                return c == Callback::kF && x == hole;
            };
            SolveRun r;
            ASSERT_NO_THROW(r = solve(p, o));
            EXPECT_GE(p->failures, 1);
            EXPECT_EQ(r.result.evaluation_errors.count, p->failures);
            expect_an_honest_report(*p, r.result);
        }
    }
}

// A feasibility phase that returns from the proximal restoration again and again, until its entries
// or its iterations are spent (1 + x1^10 + 1e-4 x1 = 0 has no solution), a PURE model whose
// objective exists at the start alone: every return stands, as with an objective.
TEST(IpmEvaluationContainment, EveryProximalReturnStands) {
    const auto spike = [] {
        auto p = make_problem(Vec::Zero(2), Vec{{0.0}});
        p->f = [](ConstVecRef x) { return x[1]; };
        p->gradient = [](ConstVecRef) { return Vec{{0.0, 1.0}}; };
        p->g = [](ConstVecRef x) { return Vec{{1.0 + 1e-4 * x[0] + std::pow(x[0], 10)}}; };
        p->jacobian = [](ConstVecRef x) { return Mat{{1e-4 + 10 * std::pow(x[0], 9), 0.0}}; };
        p->hessian_at = [](ConstVecRef x, double, ConstVecRef l) {
            return Mat{{90 * l[0] * std::pow(x[0], 8), 0.0}, {0.0, 0.0}};
        };
        return p;
    };
    hven::IpmOptions o = hven::test_support::ipm_v020_search();
    o.phases = {IpmPhase::kSolve};
    o.common.max_iterations = 600;
    o.advanced.max_restoration_entries = 5;
    // The settings of test_ipm_stop_reason.cpp's stall solver.
    o.advanced.acceptance_mode = hven::IpmAcceptanceMode::kClassicMerit;
    o.advanced.barrier_governor_mode = hven::IpmBarrierGovernorMode::kClassicAdaptive;
    o.common.optimality_tol = 1e-8;
    o.common.feasibility_tol = 0.02;
    o.termination.complementarity_tol = 1e-8;
    o.termination.acceptable_stationarity_tol = 1e-6;
    o.termination.acceptable_equality_tol = 0.2;
    o.termination.acceptable_inequality_tol = 0.2;
    o.termination.acceptable_complementarity_tol = 1e-6;
    o.termination.divergence_stationarity_tol = 1e300;
    o.termination.divergence_equality_tol = 1e300;
    o.termination.divergence_inequality_tol = 1e300;
    o.termination.divergence_complementarity_tol = 1e300;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.advanced.restoration_mode = hven::IpmRestorationMode::kProximalSwitch;
    const SolveRun clean = solve(spike(), o);
    ASSERT_GE(std::count(clean.exits.begin(), clean.exits.end(), "resumed"), 2)
        << "PREMISE: the restoration does not return again and again";
    ASSERT_FALSE(converged(clean.result.status)) << "PREMISE: " << clean.result.message;
    for (const Failure how : {Failure::kThrow, Failure::kNaN}) {
        SCOPED_TRACE(how == Failure::kNaN ? "NaN" : "throw");
        const ProblemPtr p = spike();
        p->how = how;
        p->fails = [](Callback c, ConstVecRef x, int, int) {
            return c == Callback::kF && !x.isZero();
        };
        SolveRun r;
        ASSERT_NO_THROW(r = solve(p, o));
        EXPECT_EQ(r.result.status, clean.result.status) << r.result.message;
        EXPECT_EQ(r.result.x, clean.result.x);
        EXPECT_EQ(r.exits, clean.exits);
        EXPECT_EQ(p->failures, 1);
        EXPECT_EQ(r.result.evaluation_errors.count, p->failures);
        EXPECT_TRUE(std::isnan(r.result.f));
    }
}

// The proximal phase converged at a near-feasible point, and its return is refused: the phase
// tightens its tolerances once, converges there again and, the objective still missing, the solve
// ends on the failure -- never optimal, never infeasible. The point was a trial, so its objective
// has a value: only an IMPURE model fails there (undefined_strip's own rule is pure).
TEST(IpmEvaluationContainment, AProximalPhaseConvergedWhereTheObjectiveFails) {
    const ProblemPtr clean = undefined_strip();
    const SolveRun reference = solve(clean, proximal_options());
    ASSERT_EQ(reference.result.status, SolveStatus::kOptimal);
    ASSERT_EQ(reference.exits, std::vector<std::string>{"resumed"})
        << "PREMISE: the solve does not go through one restoration that returns";
    for (const Failure how : {Failure::kThrow, Failure::kNaN}) {
        SCOPED_TRACE(how == Failure::kNaN ? "NaN" : "throw");
        const ProblemPtr p = undefined_strip_without_returns(how);
        SolveRun r;
        ASSERT_NO_THROW(r = solve(p, proximal_options()));
        EXPECT_EQ(r.result.status, SolveStatus::kNumericalError) << r.result.message;
        EXPECT_EQ(r.result.stop_reason, StopReason::kNonFiniteIterate);
        EXPECT_EQ(r.exits, std::vector<std::string>{"non_finite"});
        EXPECT_TRUE(std::isnan(r.result.f));
        EXPECT_NEAR(r.result.x[0], 0.0, 1e-9);
        EXPECT_EQ(p->failed_x, r.result.x);
        // The tightened phase's step is zero, and its trial is the point itself.
        EXPECT_LE(p->asked_again, 1);
        // Each failed trial of the strip, and the exit.
        EXPECT_EQ(r.result.evaluation_errors.count, p->failures);
    }
}

// WHAT THAT EXIT RETURNS, in both restorations: only the objective is missing, so nothing is
// cleared. lambda, z and the warm start are the restoration problem's, for which no row, residual
// or extension is reported, and return_best replaces nothing.
TEST(IpmEvaluationContainment, ARestorationThatCannotReturnKeepsItsMultipliers) {
    for (const bool proximal : {false, true})
        for (const bool return_best : {false, true})
            for (const Failure how : {Failure::kThrow, Failure::kNaN}) {
                SCOPED_TRACE(testing::Message() << (proximal ? "proximal" : "nested")
                                                << (return_best ? ", return_best, " : ", ")
                                                << (how == Failure::kNaN ? "NaN" : "throw"));
                hven::IpmOptions o = proximal ? proximal_options() : quiet_options();
                if (return_best)
                    o.common.return_best = hven::ReturnBest::kOnAnyNonOptimal;
                const ProblemPtr p = without_returns(blocked_descent, o, how, 100);
                hven::IpmSolver solver(o);
                hven::Problem problem(p);
                const hven::IpmResult r = solver.solve(problem, p->x0);
                ASSERT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
                ASSERT_EQ(r.stop_reason, StopReason::kNonFiniteIterate) << r.message;
                EXPECT_EQ(r.evaluation_errors.count, p->failures);
                EXPECT_NEAR(std::abs(r.x[0]), 1.0, 1e-6);
                EXPECT_EQ(p->failed_x, r.x);
                EXPECT_FALSE(r.returned_best_iterate);
                ASSERT_EQ(r.lambda.size(), 1);
                EXPECT_NE(r.lambda[0], 0.0);
                ASSERT_EQ(r.z.size(), 2);
                EXPECT_LT(r.z[1], 0.0);
                EXPECT_EQ(r.warm_start.x(), r.x);
                EXPECT_EQ(r.warm_start.lambda(problem), r.lambda);
                EXPECT_EQ(r.warm_start.z(), r.z);
                EXPECT_TRUE(r.warm_start.extensions().empty());
                EXPECT_TRUE(std::isnan(r.f));
                EXPECT_EQ(r.g.size(), 0);
                EXPECT_TRUE(std::isnan(r.stationarity));
                EXPECT_TRUE(std::isnan(r.feasibility));
                EXPECT_TRUE(std::isnan(r.complementarity));
            }
}

// IMPURE (at_repeated_objective_call is not enough here: a feasibility phase asks for the
// objective once, at its end; the model fails at that call). The iteration limit keeps its status,
// and return_best does not replace the point: the last iterate comes back, as with return_best
// off.
TEST(IpmEvaluationContainment, ReturnBestDoesNotReplaceAPointWhoseObjectiveFailed) {
    hven::IpmOptions o = quiet_options();
    o.phases = {IpmPhase::kSolve};
    o.common.max_iterations = 5;
    const ProblemPtr clean = overshooting_row();
    const SolveRun last = solve(clean, o);
    ASSERT_EQ(last.result.status, SolveStatus::kIterationLimit);
    o.common.return_best = hven::ReturnBest::kOnAnyNonOptimal;
    const SolveRun best = solve(overshooting_row(), o);
    // Its violation grows at every iteration, so the best point is the first.
    ASSERT_TRUE(best.result.returned_best_iterate) << "PREMISE: return_best replaces nothing";
    ASSERT_NE(best.result.x, last.result.x) << "PREMISE: the best point is the last";
    const ProblemPtr p = overshooting_row();
    const int final_call = clean->calls[static_cast<std::size_t>(Callback::kF)];
    p->fails = [final_call](Callback c, ConstVecRef, int call, int) {
        return c == Callback::kF && call == final_call;
    };
    SolveRun r;
    ASSERT_NO_THROW(r = solve(p, o));
    ASSERT_EQ(p->failures, 1);
    EXPECT_EQ(r.result.status, SolveStatus::kIterationLimit);
    EXPECT_TRUE(std::isnan(r.result.f));
    EXPECT_FALSE(r.result.returned_best_iterate);
    EXPECT_EQ(r.result.evaluation_errors.count, 1);
    EXPECT_EQ(r.result.x, last.result.x);
    EXPECT_EQ(r.result.lambda, last.result.lambda);
}

// A Jacobian that throws inside a nested restoration ends the solve there. Its last row measured
// nothing: the restoration's rows were the previous point's.
TEST(IpmEvaluationContainment, AFailureInsideARestorationLeavesNoRowResidual) {
    const SolveRun clean = solve(waechter(1.0), quiet_options());
    ASSERT_FALSE(clean.exits.empty());
    const int before = static_cast<int>(clean.before_entry.size());
    const ProblemPtr p = waechter(1.0);
    p->fails = [before](Callback c, ConstVecRef, int call, int) {
        return c == Callback::kJacobian && call > before;
    };
    const hven::IpmResult r = solve(p, quiet_options()).result;
    ASSERT_EQ(r.stop_reason, StopReason::kNonFiniteIterate) << r.message;
    ASSERT_FALSE(r.history.empty());
    const hven::IterationRecord &last = r.history.back();
    ASSERT_TRUE(last.recovering);
    EXPECT_TRUE(std::isnan(last.feasibility)) << last.feasibility;
    EXPECT_TRUE(std::isnan(last.stationarity)) << last.stationarity;
    EXPECT_TRUE(std::isnan(last.diagnostics.ipm->feasibility_eq));
    EXPECT_FALSE(r.returned_best_iterate);
    EXPECT_TRUE(std::isnan(r.convergence.equality)) << r.convergence.equality;
    EXPECT_TRUE(std::isnan(r.convergence.feasibility)) << r.convergence.feasibility;
}

// The same for the residual of the inequality rows, here x1 >= 0.5 in the place of x1 - x3 = 0.5.
TEST(IpmEvaluationContainment, AFailureInsideARestorationLeavesNoInequalityResidual) {
    const auto model = [] {
        auto p = make_problem(Vec{{-2.0, 3.0}}, Vec{{1.0, 0.5}});
        p->rows_upper = Vec{{1.0, kInf}};
        p->xl[1] = 0.0;
        p->f = [](ConstVecRef x) { return x[0]; };
        p->gradient = [](ConstVecRef) { return Vec{{1.0, 0.0}}; };
        p->g = [](ConstVecRef x) { return Vec{{x[0] * x[0] - x[1], x[0]}}; };
        p->jacobian = [](ConstVecRef x) { return Mat{{2 * x[0], -1.0}, {1.0, 0.0}}; };
        p->hessian = [](double, ConstVecRef l) { return Mat{{2 * l[0], 0.0}, {0.0, 0.0}}; };
        return p;
    };
    const SolveRun clean = solve(model(), quiet_options());
    ASSERT_FALSE(clean.exits.empty());
    const int before = static_cast<int>(clean.before_entry.size());
    const ProblemPtr p = model();
    p->fails = [before](Callback c, ConstVecRef, int call, int) {
        return c == Callback::kJacobian && call > before;
    };
    const hven::IpmResult r = solve(p, quiet_options()).result;
    ASSERT_EQ(r.stop_reason, StopReason::kNonFiniteIterate) << r.message;
    ASSERT_TRUE(r.history.back().recovering);
    EXPECT_TRUE(std::isnan(r.history.back().diagnostics.ipm->feasibility_ineq));
    EXPECT_TRUE(std::isnan(r.convergence.inequality)) << r.convergence.inequality;
    EXPECT_TRUE(std::isnan(r.convergence.feasibility)) << r.convergence.feasibility;
}

// Only EvaluationError is contained. Any other exception leaves with its own type, and
// last_result() describes the solve it interrupted, the restoration it was in included.
TEST(IpmEvaluationContainment, AnyOtherExceptionPropagatesWithTheResultFilled) {
    for (const int repeat : {8, 11}) {
        SCOPED_TRACE(repeat);
        const ProblemPtr p = waechter(1.0);
        p->how = Failure::kRuntimeError;
        p->fails = at_repeated_objective_call(repeat);
        hven::IpmSolver solver(quiet_options());
        hven::Problem problem(p);
        try {
            solver.solve(problem, p->x0);
            FAIL() << "the exception did not propagate";
        } catch (const hven::Error &) {
            FAIL() << "the exception changed its type";
        } catch (const std::runtime_error &e) {
            EXPECT_STREQ(e.what(), "the model broke");
        }
        const hven::IpmResult &r = solver.last_result();
        EXPECT_EQ(r.status, SolveStatus::kInterrupted);
        EXPECT_EQ(r.stop_reason, StopReason::kException);
        EXPECT_EQ(r.x, p->failed_x);
        EXPECT_EQ(r.lambda.size(), 2);
        EXPECT_GT(r.iterations, 0);
        EXPECT_TRUE(std::isnan(r.f));
        EXPECT_EQ(r.evaluation_errors.count, 0);
        // The first restoration returned; the second is the one interrupted at call 11.
        EXPECT_EQ(r.counters.restoration_entries, repeat == 8 ? 1 : 2);
        EXPECT_GT(r.counters.restoration_iters, 0);
    }
}

// THE START OF A LATER FEASIBILITY PHASE, PURE models whose objective value, gradient or both exist
// at the start point alone: the first phase converges, and the second, which starts where it
// ended, needs neither. Where the objective has failed it is not asked for again (nor the gradient,
// which the program does not serve alone); a gradient that fails there is one count, and the
// phase starts from zero multipliers.
TEST(IpmEvaluationContainment, ALaterFeasibilityPhaseNeedsNoObjective) {
    hven::IpmOptions o = quiet_options();
    o.phases = {IpmPhase::kSolve, IpmPhase::kSolve};
    for (const auto &[no_value, no_gradient] :
         {std::pair{true, false}, std::pair{true, true}, std::pair{false, true}})
        for (const Failure how : {Failure::kThrow, Failure::kNaN}) {
            SCOPED_TRACE(testing::Message()
                         << (no_value ? "no value, " : "") << (no_gradient ? "no gradient, " : "")
                         << (how == Failure::kNaN ? "NaN" : "throw"));
            const ProblemPtr p = waechter(1.0);
            p->how = how;
            const Vec start = p->x0;
            p->fails = [start, no_value = no_value,
                        no_gradient = no_gradient](Callback c, ConstVecRef x, int, int) {
                return ((no_value && c == Callback::kF) ||
                        (no_gradient && c == Callback::kGradient)) &&
                       x != start;
            };
            SolveRun r;
            ASSERT_NO_THROW(r = solve(p, o));
            EXPECT_EQ(r.result.status, SolveStatus::kOptimal) << r.result.message;
            ASSERT_EQ(r.result.phases.size(), 2u);
            for (const hven::IpmPhaseReport &phase : r.result.phases) {
                EXPECT_TRUE(phase.ran);
                EXPECT_EQ(phase.status, SolveStatus::kOptimal);
            }
            EXPECT_EQ(std::isnan(r.result.f), no_value);
            expect_an_honest_report(*p, r.result);
            EXPECT_LE(r.result.feasibility, 1e-6);
            EXPECT_TRUE(r.result.lambda.allFinite());
            EXPECT_EQ(p->failures, 1);
            // Where the gradient alone failed, the value is measured there and reported.
            EXPECT_EQ(p->asked_again, no_value ? 0 : 1);
            EXPECT_EQ(r.result.evaluation_errors.count, 1);
        }
}

// A REFUSED RETURN IS ONE ITERATION: the objective is read before the restoration's iteration is
// noted, so refusing does not note it twice. The converged proximal phase's return
// (undefined_strip, IMPURE, as above).
TEST(IpmEvaluationContainment, ARefusedReturnCountsItsIterationOnce) {
    const hven::IpmOptions o = proximal_options();
    ASSERT_EQ(solve(undefined_strip(), o).exits, std::vector<std::string>{"resumed"})
        << "PREMISE: the solve does not go through one restoration that returns";
    const ProblemPtr p = undefined_strip_without_returns(Failure::kThrow);
    SolveRun r;
    ASSERT_NO_THROW(r = solve(p, o));
    ASSERT_EQ(r.restoration_rows.size(), 1u);
    // As without a refusal: the phase's own exit does not note its row.
    EXPECT_EQ(r.result.counters.restoration_iters, r.restoration_rows.front() - 1);
    EXPECT_EQ(r.result.evaluation_errors.count, p->failures);
}

// THE MARK "FAILED HERE" BELONGS TO THE POINT. Where return_best replaces the failed point, or a
// stop inside a restoration the refused one by the point restoration was entered from, the
// objective of the replacement is asked for and reported. PURE models.
TEST(IpmEvaluationContainment, AReplacedPointIsMeasured) {
    // return_best: neither the Jacobian nor the objective exists past the first iterates.
    {
        hven::IpmOptions o = quiet_options();
        o.phases = {IpmPhase::kSolve};
        o.common.return_best = hven::ReturnBest::kOnAnyNonOptimal;
        const ProblemPtr clean = circle_line();
        solve(clean, o);
        ASSERT_GT(clean->jacobian_points.size(), 3u);
        const std::vector<Vec> known(clean->jacobian_points.begin(),
                                     clean->jacobian_points.begin() + 3);
        for (const Failure how : {Failure::kThrow, Failure::kNaN}) {
            SCOPED_TRACE(how == Failure::kNaN ? "best, NaN" : "best, throw");
            const ProblemPtr p = circle_line();
            p->how = how;
            p->fails = [known](Callback c, ConstVecRef x, int, int) {
                return (c == Callback::kF || c == Callback::kJacobian) &&
                       std::none_of(known.begin(), known.end(),
                                    [&](const Vec &k) { return k == x; });
            };
            SolveRun r;
            ASSERT_NO_THROW(r = solve(p, o));
            EXPECT_EQ(r.result.stop_reason, StopReason::kNonFiniteIterate) << r.result.message;
            EXPECT_TRUE(r.result.returned_best_iterate);
            EXPECT_NE(r.result.x, p->failed_x);
            EXPECT_EQ(r.result.f, p->f(r.result.x));
            EXPECT_EQ(r.result.evaluation_errors.count, p->failures);
        }
    }
    // The stored entry point: the callback stops the solve inside the restoration, which does not
    // return within two iterations here. The objective exists where the solve had been when it
    // entered, and is asked for there alone.
    for (const Failure how : {Failure::kThrow, Failure::kNaN}) {
        SCOPED_TRACE(how == Failure::kNaN ? "entry point, NaN" : "entry point, throw");
        hven::IpmOptions o = quiet_options();
        o.phases = {IpmPhase::kSolve};
        const std::vector<Vec> known = solve(overshooting_row(1.0), o).before_entry;
        ASSERT_FALSE(known.empty()) << "PREMISE: no restoration is entered";
        const ProblemPtr p = overshooting_row(1.0);
        p->how = how;
        p->fails = [known](Callback c, ConstVecRef x, int, int) {
            return c == Callback::kF &&
                   std::none_of(known.begin(), known.end(), [&](const Vec &k) { return k == x; });
        };
        int recovering = 0;
        hven::IpmSolver solver(o);
        solver.set_iteration_callback([&](const hven::IterationEvent &e) {
            return e.recovering && ++recovering > 1 ? hven::CallbackAction::kStop
                                                    : hven::CallbackAction::kContinue;
        });
        hven::Problem problem(p);
        hven::IpmResult r;
        ASSERT_NO_THROW(r = solver.solve(problem, p->x0));
        EXPECT_EQ(r.status, SolveStatus::kInterrupted) << r.message;
        EXPECT_TRUE(r.returned_pre_restoration_point);
        EXPECT_EQ(r.f, p->f(r.x));
        EXPECT_EQ(p->failures, 0);
        EXPECT_EQ(r.evaluation_errors.count, 0);
    }
}

// LOCAL INFEASIBILITY READS THE OBJECTIVE ONCE: the point the restoration ends at is the returned
// one unless return_best replaced it.
TEST(IpmEvaluationContainment, TheInfeasibleExitMeasuresItsPointOnce) {
    const ProblemPtr p = waechter(1.0);
    const SolveRun r = solve(p, quiet_options());
    ASSERT_EQ(r.result.status, SolveStatus::kInfeasible);
    EXPECT_EQ(r.result.f, p->f(r.result.x));
    // The accepted trial's call, and the exit's.
    EXPECT_EQ(std::count(p->objective_points.begin(), p->objective_points.end(), r.result.x), 2);
}

// THE RETURN OF A FEASIBILITY PHASE'S RESTORATION READS NO OBJECTIVE: the phase has none. It is
// asked for at the start point and at the phase's end alone, however often the restoration returns.
TEST(IpmEvaluationContainment, AFeasibilityPhaseReturnsWithoutTheObjective) {
    for (const bool proximal : {false, true}) {
        SCOPED_TRACE(proximal ? "proximal" : "nested");
        hven::IpmOptions o = proximal ? proximal_options() : quiet_options();
        o.phases = {IpmPhase::kSolve};
        o.common.max_iterations = 80;
        const ProblemPtr p = overshooting_row();
        const SolveRun r = solve(p, o);
        ASSERT_GE(std::count(r.exits.begin(), r.exits.end(), "resumed"), 1)
            << "PREMISE: no restoration returns";
        EXPECT_EQ(p->calls[static_cast<std::size_t>(Callback::kF)], 2);
        EXPECT_EQ(r.result.f, p->f(r.result.x));
    }
}

// The experimental gradient scaling evaluates the start point before the solve. Where that fails --
// a throw, or a NaN in any of its values, one Jacobian entry included -- every factor is 1, and
// the result counts it and says so. IMPURE: the solve's own evaluation of the start succeeds, and
// the solve goes on unscaled. Except after a NaN in the gradient, the row values or their Jacobian,
// which the solve keeps for the last x: its start point is not finite then, and it ends there.
TEST(IpmEvaluationContainment, AFailedGradientScalingIsCountedAndSaid) {
    // min 1000 x1 + x2^2  s.t.  x1 + x2 = 1,  x >= 0. The objective's gradient is scaled down to
    // 100, and with it the multiplier of x1's bound: at the same barrier parameter x1 ends ten
    // times as far from it.
    const auto steep = [] {
        auto p = make_problem(Vec{{0.5, 0.25}}, Vec{{1.0}});
        p->xl.setZero();
        p->f = [](ConstVecRef x) { return 1000 * x[0] + x[1] * x[1]; };
        p->gradient = [](ConstVecRef x) { return Vec{{1000.0, 2 * x[1]}}; };
        p->g = [](ConstVecRef x) { return Vec{{x[0] + x[1]}}; };
        p->jacobian = [](ConstVecRef) { return Mat{{1.0, 1.0}}; };
        p->hessian = [](double s, ConstVecRef) { return Mat{{0.0, 0.0}, {0.0, 2 * s}}; };
        return p;
    };
    hven::IpmOptions o = quiet_options();
    o.experimental.set("ipm.gradient_scaling", "true");
    const SolveRun unscaled = solve(steep(), quiet_options());
    ASSERT_EQ(unscaled.result.status, SolveStatus::kOptimal);
    ASSERT_GT((solve(steep(), o).result.x - unscaled.result.x).norm(), 1e-12)
        << "PREMISE: the scaling makes no difference to this solve";
    for (const Callback at :
         {Callback::kF, Callback::kGradient, Callback::kRows, Callback::kJacobian})
        for (const Failure how : {Failure::kThrow, Failure::kNaN}) {
            SCOPED_TRACE(testing::Message() << "callback " << static_cast<int>(at) << ", "
                                            << (how == Failure::kNaN ? "NaN" : "throw"));
            const ProblemPtr p = steep();
            p->how = how;
            p->fails = [at](Callback c, ConstVecRef, int call, int) {
                return c == at && call == 1;
            };
            SolveRun r;
            ASSERT_NO_THROW(r = solve(p, o));
            ASSERT_EQ(p->failures, 1);
            EXPECT_EQ(r.result.evaluation_errors.count, 1);
            EXPECT_NE(r.result.evaluation_errors.last_message.find("scaling"), std::string::npos)
                << r.result.evaluation_errors.last_message;
            if (how == Failure::kNaN && at != Callback::kF) {
                EXPECT_EQ(r.result.stop_reason, StopReason::kNonFiniteStart);
                continue;
            }
            EXPECT_EQ(r.result.status, SolveStatus::kOptimal) << r.result.message;
            EXPECT_EQ(r.result.x, unscaled.result.x);
        }
}

// THE START POINT, EVALUATED AGAIN. The objective exists at the start point alone, so every trial
// is rejected, no step is taken and the next iteration stands at the start point again. A model
// that has answered there and fails at the later evaluation (IMPURE) is contained: the solve has
// left the start point's own evaluation. A failure of that first one still propagates.
TEST(IpmEvaluationContainment, TheStartPointEvaluatedAgain) {
    const std::vector<std::pair<const char *, std::function<ProblemPtr()>>> problems = {
        {"circle_line", circle_line}, {"valley", valley}, {"waechter", [] {
                                                               return waechter(1.0);
                                                           }}};
    for (const auto &[problem_name, make] : problems)
        for (const hven::IpmOptions &options : {quiet_options(), proximal_options()})
            for (const Callback at : {Callback::kRows, Callback::kJacobian, Callback::kHessian})
                for (const Failure how : {Failure::kThrow, Failure::kNaN}) {
                    SCOPED_TRACE(testing::Message()
                                 << problem_name << ", restoration mode "
                                 << static_cast<int>(options.advanced.restoration_mode)
                                 << ", callback " << static_cast<int>(at)
                                 << (how == Failure::kNaN ? ", NaN" : ", throw"));
                    // The premise: with the objective's failures alone the solve moves nowhere and
                    // asks for this callback at the start point again.
                    const ProblemPtr premise = make();
                    premise->how = how;
                    int again = 0;
                    premise->fails = [&again, at, p = premise.get()](Callback c, ConstVecRef x, int,
                                                                     int) {
                        again += c == at && x == p->x0 && p->asked_elsewhere ? 1 : 0;
                        return c == Callback::kF && x != p->x0;
                    };
                    const SolveRun without = solve(premise, options);
                    ASSERT_GT(again, 0);
                    ASSERT_EQ(without.result.x, premise->x0);

                    const ProblemPtr p = make();
                    p->how = how;
                    p->fails = [at, q = p.get()](Callback c, ConstVecRef x, int, int) {
                        return (c == Callback::kF && x != q->x0) ||
                               (c == at && x == q->x0 && q->asked_elsewhere);
                    };
                    SolveRun r;
                    ASSERT_NO_THROW(r = solve(p, options));
                    ASSERT_TRUE(p->failed_x == p->x0);
                    EXPECT_EQ(r.result.status, SolveStatus::kNumericalError) << r.result.message;
                    EXPECT_EQ(r.result.stop_reason, StopReason::kNonFiniteIterate);
                    EXPECT_EQ(r.result.x, p->x0);
                    EXPECT_GT(r.result.evaluation_errors.count, 0);

                    const ProblemPtr first = make();
                    first->how = how;
                    first->fails = [at](Callback c, ConstVecRef, int, int) { return c == at; };
                    if (how == Failure::kThrow) {
                        EXPECT_THROW(solve(first, options), hven::EvaluationError);
                    } else {
                        EXPECT_EQ(solve(first, options).result.stop_reason,
                                  StopReason::kNonFiniteStart);
                    }
                }
}

// Every single model call of a solve fails once (an IMPURE model wherever the point is asked for
// again). Nothing escapes once the solve has asked for another point; no optimality phase ends
// optimal with an unmeasured objective; and past the start point one failure is one count.
TEST(IpmEvaluationContainment, EverySingleFailingCall) {
    const std::vector<std::pair<const char *, std::function<ProblemPtr()>>> problems = {
        {"circle_line", circle_line},
        {"valley", valley},
        {"vanishing_row_gradient", vanishing_row_gradient},
        {"waechter", [] { return waechter(1.0); }},
        {"waechter, near start", [] { return waechter(0.1); }}};
    hven::IpmOptions two_phases = quiet_options();
    two_phases.phases = {IpmPhase::kSolve, IpmPhase::kOptimize};
    // The feasibility phase of an infeasible problem runs to the limit otherwise.
    two_phases.common.max_iterations = 40;
    hven::IpmOptions proximal_two_phases = two_phases;
    proximal_two_phases.advanced.restoration_mode = hven::IpmRestorationMode::kProximalSwitch;
    hven::IpmOptions feasibility_twice = two_phases;
    feasibility_twice.phases = {IpmPhase::kSolve, IpmPhase::kSolve};
    const std::vector<std::pair<const char *, hven::IpmOptions>> configurations = {
        {"default", quiet_options()},
        {"proximal", proximal_options()},
        {"two phases", two_phases},
        {"proximal, two phases", proximal_two_phases},
        {"feasibility twice", feasibility_twice}};
    int runs = 0;
    int several = 0; // runs whose one failed call is more than one count
    for (const auto &[problem_name, make] : problems)
        for (const auto &[configuration, options] : configurations) {
            const ProblemPtr clean = make();
            ASSERT_EQ(solve(clean, options).result.evaluation_errors.count, 0);
            for (int c = 0; c < kCallbacks; ++c)
                for (int call = 1; call <= clean->calls[static_cast<std::size_t>(c)]; ++call)
                    for (const Failure how : {Failure::kThrow, Failure::kNaN}) {
                        SCOPED_TRACE(testing::Message()
                                     << problem_name << ", " << configuration << ", callback " << c
                                     << ", call " << call
                                     << (how == Failure::kNaN ? ", NaN" : ", throw"));
                        const ProblemPtr p = make();
                        p->how = how;
                        p->fails = [c, call](Callback at, ConstVecRef, int k, int) {
                            return static_cast<int>(at) == c && k == call;
                        };
                        ++runs;
                        SolveRun r;
                        try {
                            r = solve(p, options);
                        } catch (const hven::EvaluationError &) {
                            EXPECT_TRUE(p->failed_x == p->x0) << "an escape";
                            EXPECT_FALSE(p->asked_elsewhere) << "an escape";
                            continue;
                        }
                        ASSERT_EQ(p->failures, 1);
                        if (converged(r.result.status) &&
                            options.phases.back() == IpmPhase::kOptimize) {
                            EXPECT_TRUE(std::isfinite(r.result.f));
                        }
                        expect_an_honest_report(*p, r.result);
                        const bool rejected = r.result.stop_reason != StopReason::kNonFiniteStart;
                        // THE STORED VALUE. The solve keeps the row values of the last x, so a NaN
                        // a trial met in them is read again, without a call, by every further trial
                        // that is bitwise the same x (the late rungs of a line search, whose steps
                        // are below the rounding of x), and by the evaluation at such a step where
                        // the exhausted search commits it, which is rolled back or ends the solve.
                        // Each is a rejection of its own. Anywhere else one failure is one count.
                        const bool stored = how == Failure::kNaN && p->failed_in_trial &&
                                            c == static_cast<int>(Callback::kRows);
                        const Index committed =
                            r.result.counters.nonfinite_step_rollbacks +
                            (r.result.stop_reason == StopReason::kNonFiniteIterate ? 1 : 0);
                        const Index reread = stored ? p->asked_at_once + committed : 0;
                        EXPECT_EQ(r.result.evaluation_errors.count, rejected ? 1 + reread : 0);
                        several += r.result.evaluation_errors.count > 1 ? 1 : 0;
                    }
        }
    // At its start the row gradient of vanishing_row_gradient is zero: whatever the direction, the
    // late rungs do not move x1.
    EXPECT_GT(several, 0);
    EXPECT_GT(runs, 1000);
}
