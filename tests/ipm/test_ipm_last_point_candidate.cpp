// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The last point of a phase that ends on its iteration limit is a candidate for the best iterate.
//
// The best iterate is chosen by the violation, then f, among the points the iterations started
// from. A restoration that returns in the last allowed iteration, or one entered in a feasibility
// phase's last iteration, leaves the phase on a point no iteration starts from: it was never
// compared, and return_best could replace it by a worse one.
//
// Violations and objectives are computed here from the model's own formulas. The limits are found
// from the trace (a restoration left or entered, no row after it), not written down.

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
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

namespace {

using hven::ConstVecRef;
using hven::Index;
using hven::IpmPhase;
using hven::ReturnBest;
using hven::SolveStatus;
using hven::VecRef;
using Vec = Eigen::VectorXd;
using Mat = Eigen::MatrixXd;

constexpr double kInf = std::numeric_limits<double>::infinity();

enum class Callback { kF, kGradient };
enum class Failure { kThrow, kNaN, kRuntimeError };

// f = offset + sum(q x^2 / 2 + c x), rows a x + d x^2 + e r(x) = b with r(x) = sign(x) |x|^0.49 (e
// empty: without that term), and a box. f and its gradient fail where `fails` says so; `asked` is
// how often that callback was asked for this x, this call too.
struct QuadraticNlp : hven::Nlp {
    double offset = 0.0;
    Vec q, c, b, x0, xl, xu;
    Mat a, d, e;

    std::function<bool(Callback, ConstVecRef, int asked)> fails;
    Failure how = Failure::kThrow;
    mutable std::vector<Vec> f_points, gradient_points;

    Index n() const { return x0.size(); }
    Index m() const { return b.size(); }

    double f(ConstVecRef x) const {
        return offset + (0.5 * q.array() * x.array().square() + c.array() * x.array()).sum();
    }
    Vec gradient(ConstVecRef x) const { return q.cwiseProduct(x) + c; }
    Vec rows(ConstVecRef x) const {
        const Vec polynomial = a * x + d * Vec(x.array().square());
        return e.size() == 0
                   ? polynomial
                   : Vec(polynomial + e * Vec(x.array().sign() * x.array().abs().pow(0.49)));
    }
    Mat jacobian(ConstVecRef x) const {
        const Mat polynomial = a + 2.0 * d * x.asDiagonal();
        const Vec slope = 0.49 * x.array().abs().pow(-0.51);
        return e.size() == 0 ? polynomial : Mat(polynomial + e * slope.asDiagonal());
    }
    double violation(ConstVecRef x) const {
        return std::max(
            {0.0, (rows(x) - b).cwiseAbs().maxCoeff(), (xl - x).maxCoeff(), (x - xu).maxCoeff()});
    }
    double stationarity(ConstVecRef x, ConstVecRef lambda) const {
        return (gradient(x) + jacobian(x).transpose() * lambda).cwiseAbs().maxCoeff();
    }

    static int count(const std::vector<Vec> &points, ConstVecRef x) {
        return static_cast<int>(
            std::count_if(points.begin(), points.end(), [&](const Vec &p) { return p == x; }));
    }
    bool fail(Callback which, std::vector<Vec> &points, ConstVecRef x) const {
        points.push_back(x);
        if (!fails || !fails(which, x, count(points, x)))
            return false;
        if (how == Failure::kThrow)
            throw hven::EvaluationError("the model cannot be evaluated here");
        if (how == Failure::kRuntimeError)
            throw std::runtime_error("the model broke");
        return true;
    }

    hven::NlpDimensions dimensions() const override {
        return {n(), m(), n() * m(), n() * (n() + 1) / 2};
    }
    void bounds(VecRef lo, VecRef hi, VecRef row_lo, VecRef row_hi) const override {
        lo = xl;
        hi = xu;
        row_lo = b;
        row_hi = b;
    }
    double eval_f(ConstVecRef x) const override {
        return fail(Callback::kF, f_points, x) ? std::numeric_limits<double>::quiet_NaN() : f(x);
    }
    void eval_grad_f(ConstVecRef x, VecRef out) const override {
        const bool bad = fail(Callback::kGradient, gradient_points, x);
        out = gradient(x);
        if (bad)
            out[0] = std::numeric_limits<double>::quiet_NaN();
    }
    void eval_g(ConstVecRef x, VecRef out) const override { out = rows(x); }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef col) const override {
        for (Index i = 0, k = 0; i < m(); ++i)
            for (Index j = 0; j < n(); ++j, ++k) {
                r[k] = i;
                col[k] = j;
            }
    }
    void eval_jacobian(ConstVecRef x, VecRef out) const override {
        const Mat full = jacobian(x);
        for (Index i = 0, k = 0; i < m(); ++i)
            for (Index j = 0; j < n(); ++j, ++k)
                out[k] = full(i, j);
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef col) const override {
        for (Index i = 0, k = 0; i < n(); ++i)
            for (Index j = 0; j <= i; ++j, ++k) {
                r[k] = i;
                col[k] = j;
            }
    }
    void eval_hessian(ConstVecRef x, double obj_factor, ConstVecRef lambda,
                      VecRef out) const override {
        Vec diagonal = obj_factor * q + 2.0 * d.transpose() * lambda;
        if (e.size() != 0) {
            const Vec curvature = -0.2499 * x.array().sign() * x.array().abs().pow(-1.51);
            diagonal += curvature.cwiseProduct(e.transpose() * lambda);
        }
        for (Index i = 0, k = 0; i < n(); ++i)
            for (Index j = 0; j <= i; ++j, ++k)
                out[k] = i == j ? diagonal[i] : 0.0;
    }
    std::string name() const override { return "QuadraticNlp"; }
};

using ProblemPtr = std::shared_ptr<QuadraticNlp>;

// An optimality phase whose restoration returns at iteration 10 (three variables, two equalities;
// the measured fault was f = 1020.09 for a point whose objective is 103.456).
ProblemPtr returning_problem() {
    auto p = std::make_shared<QuadraticNlp>();
    p->offset = 100.0;
    p->q = Vec{{0.55741349903869075, 0.42171759822004029, 1.6484036010212744}};
    p->c = Vec{{-2.5718196283669759, 1.6083348323278046, 2.0924846635914696}};
    p->a = Mat{{-0.079812596565537963, 0.4762713150935669, -0.20050168530618639},
               {0.022076531502747354, -0.41558041303110249, 0.33396579567028462}};
    p->d = Mat{{0.52339928867238195, -1.3676351392534167, 0.45465671859026724},
               {0.18428107476264888, -1.2459795322138771, 0.15503453544130252}};
    p->b = Vec{{-0.92199229754150958, 0.83815375008197091}};
    p->x0 = Vec{{1.2261918525947753, -1.4179737498325595, 2.1404434150843343}};
    p->xl = Vec::Constant(3, -kInf);
    p->xu = Vec::Constant(3, kInf);
    return p;
}

// A feasibility phase that returns from restoration at a better point than the best iterate, by
// construction: r(x1) + 0.001 x2 = 10 from (1, 10^4), where the violation is 1.
// ENTERED: the least step to the linearized row is in x1, and overshoots: x1 becomes -1.04 x1. The
// phase takes every step, so the violation grows by 2 % an iteration without end, which is the
// worsening that phase answers with a restoration; the best iterate is the start.
// RETURNED AT A BETTER POINT: the restoration measures a step relative to the point it starts from,
// and x2 is a thousand times x1 there, so its step is in x2, in which the row is linear: it takes
// away all but a small part of the violation.
ProblemPtr overshooting_problem() {
    auto p = std::make_shared<QuadraticNlp>();
    p->offset = 3.0;
    p->q = Vec{{0.19, 0.0}};
    p->c = Vec{{0.05, 0.001}};
    p->a = Mat{{0.0, 0.001}};
    p->d = Mat::Zero(1, 2);
    p->e = Mat{{1.0, 0.0}};
    p->b = Vec{{10.0}};
    p->x0 = Vec{{1.0, 1e4}};
    p->xl = Vec::Constant(2, -kInf);
    p->xu = Vec::Constant(2, kInf);
    return p;
}

// The same family with its restoration returning at a WORSE point than the best iterate.
ProblemPtr worse_return_problem() {
    auto p = returning_problem();
    p->q = Vec{{1.7180354327209673, 1.4659280560970798, 1.4415019750969362}};
    p->c = Vec{{3.2292100945824664, -3.1708083592938503, -1.1458801656575768}};
    p->a = Mat{{0.35015252840146482, 0.6250567880118858, 0.14560405060069259},
               {-0.62822723885230092, 0.37746596942756216, 0.093786982148778897}};
    p->d = Mat{{0.36902732102962066, 0.87298346287531103, 1.6653723487102652},
               {-1.7061652539233281, 0.17350057399261054, 1.4861738477792574}};
    p->b = Vec{{-0.44998533814550268, 0.99356377144679509}};
    p->x0 = Vec{{2.3265876753553458, -1.5657760200851714, 3.5312039462507583}};
    return p;
}

// What the solve ended with: the restoration messages after which no iteration left a row.
struct LastEvent : hven::TraceSink {
    std::string last;
    void on_iter(const hven::IterTraceEvent &) override { last.clear(); }
    void on_message(const hven::MessageTraceEvent &e) override {
        if (e.kind == hven::MessageKind::kRestorationEntered)
            last += "entered";
        if (e.kind == hven::MessageKind::kRestorationExited)
            last += e.s.value_or("");
    }
};

struct SolveRun {
    hven::IpmResult result;
    std::string last;
};

SolveRun solve(const ProblemPtr &p, IpmPhase phase, int limit, ReturnBest return_best) {
    hven::IpmOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.common.max_iterations = limit;
    o.common.return_best = return_best;
    o.phases = {phase};
    LastEvent sink;
    hven::IpmSolver solver(o);
    solver.attach_trace(&sink);
    hven::Problem problem(p);
    SolveRun r;
    r.result = solver.solve(problem, p->x0);
    r.last = sink.last;
    return r;
}

// The first limit at which the solve ends with `event` in its last iteration; 0 when there is
// none. (A restoration still open is left at the end, which is a message of its own.)
int limit_ending_with(const std::string &event, ProblemPtr (*make)(), IpmPhase phase) {
    for (int limit = 2; limit <= 90; ++limit)
        if (solve(make(), phase, limit, ReturnBest::kNever).last.rfind(event, 0) == 0)
            return limit;
    return 0;
}

bool same(ConstVecRef a, ConstVecRef b) { return a.size() == b.size() && a == b; }

// min -5x - 3x^2 - 2x^3 + x^4 subject to 3x - 2x^2 >= 0, from -6.
struct OneInequality final : hven::Nlp {
    double f(double x) const { return -5 * x - 3 * x * x - 2 * x * x * x + x * x * x * x; }
    double slope(double x) const { return -5 - 6 * x - 6 * x * x + 4 * x * x * x; }
    double row(double x) const { return 3 * x - 2 * x * x; }
    double violation(ConstVecRef x) const { return std::max(0.0, -row(x[0])); }
    hven::NlpDimensions dimensions() const override { return {1, 1, 1, 1}; }
    void bounds(VecRef lo, VecRef hi, VecRef row_lo, VecRef row_hi) const override {
        lo[0] = -kInf;
        hi[0] = kInf;
        row_lo[0] = 0.0;
        row_hi[0] = kInf;
    }
    double eval_f(ConstVecRef x) const override { return f(x[0]); }
    void eval_grad_f(ConstVecRef x, VecRef out) const override { out[0] = slope(x[0]); }
    void eval_g(ConstVecRef x, VecRef out) const override { out[0] = row(x[0]); }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r[0] = c[0] = 0;
    }
    void eval_jacobian(ConstVecRef x, VecRef out) const override { out[0] = 3 - 4 * x[0]; }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r[0] = c[0] = 0;
    }
    void eval_hessian(ConstVecRef x, double obj_factor, ConstVecRef lambda,
                      VecRef out) const override {
        out[0] = obj_factor * (-6 - 12 * x[0] + 12 * x[0] * x[0]) - 4 * lambda[0];
    }
};

// The options that make the quartic's restoration return where it does.
void quartic_options(hven::IpmOptions &o) {
    o.experimental.set("ipm.line_search_alpha_min", "false");
    o.advanced.max_line_search_backtracks = 0;
    o.barrier_initial = 1e-3;
}

struct QuarticRun : SolveRun {
    // The smallest violation among the iterates a step was taken from (not a restoration's entry).
    double best_tracked = kInf;
};

QuarticRun solve_quartic(int limit, ReturnBest return_best, bool watch = false) {
    const auto model = std::make_shared<OneInequality>();
    hven::IpmOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.common.max_iterations = limit;
    o.common.return_best = return_best;
    quartic_options(o);
    LastEvent sink;
    QuarticRun r;
    hven::IpmSolver solver(o);
    solver.attach_trace(&sink);
    double pending = kInf;
    if (watch)
        solver.set_iteration_callback([&](const hven::IterationEvent &e) {
            if (!e.recovering) {
                r.best_tracked = std::min(r.best_tracked, pending);
                pending = model->violation(e.x);
            } else {
                pending = kInf;
            }
            return hven::CallbackAction::kContinue;
        });
    hven::Problem problem(model);
    r.result = solver.solve(problem, Vec::Constant(1, -6.0));
    r.last = sink.last;
    return r;
}

void expect_best(const hven::IpmResult &r) {
    EXPECT_TRUE(r.returned_best_iterate);
    EXPECT_NE(r.message.find("returned the best iterate"), std::string::npos) << r.message;
    ASSERT_TRUE(r.best_iterate.has_value());
    EXPECT_TRUE(same(r.x, r.best_iterate->x));
    EXPECT_TRUE(same(r.lambda, r.best_iterate->lambda));
}

// The block, the diagnostics and f are the returned point's.
void expect_own_row(const QuadraticNlp &p, const hven::IpmResult &r) {
    const double violation = p.violation(r.x), stationarity = p.stationarity(r.x, r.lambda);
    EXPECT_NEAR(r.f, p.f(r.x), 1e-11 * (1.0 + std::fabs(p.f(r.x))));
    EXPECT_NEAR(r.feasibility, violation, 1e-10 * (1.0 + violation));
    EXPECT_NEAR(r.convergence.equality, violation, 1e-10 * (1.0 + violation));
    EXPECT_NEAR(r.stationarity, stationarity, 1e-9 * (1.0 + stationarity));
    EXPECT_NEAR(r.convergence.stationarity, stationarity, 1e-9 * (1.0 + stationarity));
}

TEST(IpmLastPointCandidate, AFeasibleLastPointIsNotReplacedByAViolatingIterate) {
    const OneInequality p;
    int found = 0;
    for (int limit = 2; limit <= 24; ++limit) {
        const QuarticRun off = solve_quartic(limit, ReturnBest::kNever, true);
        if (off.result.status != SolveStatus::kIterationLimit)
            break;
        if (off.last != "resumed" || p.violation(off.result.x) > 0.0)
            continue;
        SCOPED_TRACE(limit);
        ++found;
        // The premise: the last point is feasible, the best iterate before it violates by 1.098.
        EXPECT_GT(p.row(off.result.x[0]), 0.0);
        EXPECT_NEAR(off.best_tracked, 1.098, 1e-3);
        const QuarticRun on = solve_quartic(limit, ReturnBest::kOnLimit);
        EXPECT_EQ(on.result.status, SolveStatus::kIterationLimit);
        EXPECT_TRUE(same(on.result.x, off.result.x));
        expect_best(on.result);
        EXPECT_EQ(on.result.feasibility, 0.0);
        EXPECT_EQ(on.result.f, off.result.f);
        EXPECT_EQ(on.result.stationarity, off.result.stationarity);
        EXPECT_EQ(on.result.convergence.inequality, off.result.convergence.inequality);
        EXPECT_EQ(on.result.iterations, off.result.iterations);
    }
    EXPECT_EQ(found, 1);
}

TEST(IpmLastPointCandidate, TheBetterLastPointIsMeasuredOnce) {
    const int limit = limit_ending_with("resumed", returning_problem, IpmPhase::kOptimize);
    ASSERT_GT(limit, 0);
    const ProblemPtr off = returning_problem(), on = returning_problem();
    const SolveRun last = solve(off, IpmPhase::kOptimize, limit, ReturnBest::kNever);
    const SolveRun best = solve(on, IpmPhase::kOptimize, limit, ReturnBest::kOnLimit);
    EXPECT_TRUE(same(best.result.x, last.result.x));
    expect_best(best.result);
    expect_own_row(*on, best.result);
    EXPECT_EQ(best.result.f, best.result.best_iterate->f);
    EXPECT_EQ(on->count(on->gradient_points, last.result.x), 1);
    EXPECT_EQ(on->f_points.size(), off->f_points.size());
    EXPECT_EQ(on->gradient_points.size(), off->gradient_points.size());
}

TEST(IpmLastPointCandidate, AWorseLastPointIsReplacedAndItsGradientIsNotAskedFor) {
    const int limit = limit_ending_with("resumed", worse_return_problem, IpmPhase::kOptimize);
    ASSERT_GT(limit, 0);
    const Vec last =
        solve(worse_return_problem(), IpmPhase::kOptimize, limit, ReturnBest::kNever).result.x;
    const ProblemPtr p = worse_return_problem();
    const SolveRun r = solve(p, IpmPhase::kOptimize, limit, ReturnBest::kOnLimit);
    EXPECT_LT(p->violation(r.result.x), p->violation(last));
    expect_best(r.result);
    expect_own_row(*p, r.result);
    EXPECT_EQ(p->count(p->gradient_points, last), 0);
}

TEST(IpmLastPointCandidate, AFailedGradientCostsTheBetterLastPointItsStationarityAlone) {
    const int limit = limit_ending_with("resumed", returning_problem, IpmPhase::kOptimize);
    ASSERT_GT(limit, 0);
    const Vec last =
        solve(returning_problem(), IpmPhase::kOptimize, limit, ReturnBest::kNever).result.x;
    const ProblemPtr p = returning_problem();
    p->fails = [&](Callback at, ConstVecRef x, int) {
        return at == Callback::kGradient && same(x, last);
    };
    const SolveRun r = solve(p, IpmPhase::kOptimize, limit, ReturnBest::kOnLimit);
    EXPECT_EQ(r.result.status, SolveStatus::kIterationLimit);
    EXPECT_TRUE(same(r.result.x, last));
    expect_best(r.result);
    EXPECT_EQ(r.result.evaluation_errors.count, 1);
    EXPECT_TRUE(std::isnan(r.result.stationarity));
    EXPECT_NEAR(r.result.feasibility, p->violation(last), 1e-10);
    EXPECT_NEAR(r.result.f, p->f(last), 1e-9);
}

TEST(IpmLastPointCandidate, AFeasibilityPhasesLastPointIsOrderedByItsViolationAlone) {
    const int limit = limit_ending_with("resumed", overshooting_problem, IpmPhase::kSolve);
    ASSERT_GT(limit, 0) << "PREMISE: no limit ends on a return";
    const ProblemPtr off = overshooting_problem(), on = overshooting_problem();
    const Vec last = solve(off, IpmPhase::kSolve, limit, ReturnBest::kNever).result.x;
    ASSERT_LT(off->violation(last), 0.5 * off->violation(off->x0))
        << "PREMISE: the last point is not better than the start";
    const SolveRun best = solve(on, IpmPhase::kSolve, limit, ReturnBest::kOnLimit);
    EXPECT_TRUE(same(best.result.x, last));
    expect_best(best.result);
    EXPECT_NEAR(best.result.feasibility, on->violation(last), 1e-10);
    // f is measured for the result, once, and no gradient at all.
    EXPECT_NEAR(best.result.f, on->f(last), 1e-11);
    EXPECT_EQ(on->count(on->f_points, last), 1);
    EXPECT_EQ(on->gradient_points.size(), off->gradient_points.size());
}

TEST(IpmLastPointCandidate, APointWhoseObjectiveFailsIsNoCandidate) {
    const int limit = limit_ending_with("resumed", overshooting_problem, IpmPhase::kSolve);
    ASSERT_GT(limit, 0) << "PREMISE: no limit ends on a return";
    const Vec last =
        solve(overshooting_problem(), IpmPhase::kSolve, limit, ReturnBest::kNever).result.x;
    ASSERT_LT(overshooting_problem()->violation(last),
              0.5 * overshooting_problem()->violation(overshooting_problem()->x0))
        << "PREMISE: the last point is not better than the start";
    for (const Failure how : {Failure::kThrow, Failure::kNaN}) {
        SCOPED_TRACE(how == Failure::kNaN ? "NaN" : "throw");
        const ProblemPtr p = overshooting_problem();
        p->how = how;
        p->fails = [&](Callback at, ConstVecRef x, int) {
            return at == Callback::kF && same(x, last);
        };
        const SolveRun r = solve(p, IpmPhase::kSolve, limit, ReturnBest::kOnLimit);
        EXPECT_FALSE(same(r.result.x, last));
        EXPECT_GT(p->violation(r.result.x), p->violation(last));
        expect_best(r.result);
        EXPECT_NEAR(r.result.f, p->f(r.result.x), 1e-11);
        EXPECT_EQ(r.result.evaluation_errors.count, 1);
    }
}

TEST(IpmLastPointCandidate, ACallbacksBestIterateIsTheLastPointToo) {
    const int limit = limit_ending_with("resumed", returning_problem, IpmPhase::kOptimize);
    ASSERT_GT(limit, 0);
    const ProblemPtr p = returning_problem();
    hven::IpmOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.common.max_iterations = limit;
    hven::IpmSolver solver(o);
    solver.set_iteration_callback(
        [](const hven::IterationEvent &) { return hven::CallbackAction::kContinue; });
    hven::Problem problem(p);
    const hven::IpmResult r = solver.solve(problem, p->x0);
    EXPECT_FALSE(r.returned_best_iterate);
    ASSERT_TRUE(r.best_iterate.has_value());
    EXPECT_TRUE(same(r.best_iterate->x, r.x));
    EXPECT_NEAR(r.best_iterate->feasibility, p->violation(r.x), 1e-10);
}

// A limit on the work or the time stops at the top of an iteration, at a point the callback has
// just shown. It is a candidate too: no point shown is better than the returned one.
TEST(IpmLastPointCandidate, AWorkOrTimeLimitsLastPointIsACandidate) {
    const auto stopped = [](const std::optional<Index> work, const std::optional<double> seconds) {
        const auto p = returning_problem();
        hven::IpmOptions o;
        o.common.verbosity = hven::Verbosity::kSilent;
        o.common.threads = 1;
        o.common.return_best = ReturnBest::kOnLimit;
        o.common.max_factorizations = work;
        o.common.time_limit_seconds = seconds;
        std::vector<Vec> shown;
        bool recovering = false;
        hven::IpmSolver solver(o);
        solver.set_iteration_callback([&](const hven::IterationEvent &e) {
            recovering = recovering || e.recovering;
            shown.push_back(e.x);
            return hven::CallbackAction::kContinue;
        });
        hven::Problem problem(p);
        const hven::IpmResult r = solver.solve(problem, p->x0);
        if (recovering ||
            (r.status != SolveStatus::kWorkLimit && r.status != SolveStatus::kTimeLimit))
            return -1; // past the entry of the restoration, or not stopped by the limit
        EXPECT_TRUE(r.returned_best_iterate) << r.message;
        EXPECT_EQ(r.f, p->f(r.x));
        const double tol = o.common.feasibility_tol;
        for (const Vec &x : shown) {
            const double v = p->violation(x), best = p->violation(r.x);
            EXPECT_FALSE(v < best && best > tol) << v << " given up for " << best;
        }
        return same(r.x, shown.back()) ? 1 : 0;
    };
    int last_returned = 0;
    for (Index work = 1; work <= 12; ++work) {
        SCOPED_TRACE(work);
        last_returned += stopped(work, std::nullopt) == 1 ? 1 : 0;
    }
    EXPECT_GE(last_returned, 2) << "vacuous: the last point was never the best";
    // The limit is used up at the first iterate: that one is returned, and claimed.
    EXPECT_EQ(stopped(std::nullopt, 1e-12), 1);
}

} // namespace
