// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The point a limit returns, described by one point: x, multipliers, f, the diagnostics, the
// engine's convergence block, the best-iterate flag and the message.
//
// Two ways they came apart. A restoration that RETURNS in the last allowed iteration hands back a
// point no iteration starts from, so nothing had measured it: f and the convergence block were the
// restoration subproblem's, and with return_best the claim was made without the substitution. And
// the best iterate's row was remembered by the loop's index, which is not its place in the table
// once a restoration's entry or return has dropped a row: the block then came from another row, or
// from past the table's end. A feasibility phase that ENTERS restoration in its last iteration
// drops that iteration's row too: the block was then the iterate's before.
//
// Every expected value is computed here from the model's own formulas at the returned point. The
// limits are found from the trace (a restoration left, no row after it), not written down.

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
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

// f = offset + sum(q x^2 / 2 + c x), rows a x + d x^2 = b, and a box. f and its gradient fail
// where `fails` says so; `asked` is how often that callback was asked for this x, this call too.
struct QuadraticNlp : hven::Nlp {
    double offset = 0.0;
    Vec q, c, b, x0, xl, xu;
    Mat a, d;

    std::function<bool(Callback, ConstVecRef, int asked)> fails;
    Failure how = Failure::kThrow;
    mutable std::vector<Vec> f_points, gradient_points;

    Index n() const { return x0.size(); }
    Index m() const { return b.size(); }

    double f(ConstVecRef x) const {
        return offset + (0.5 * q.array() * x.array().square() + c.array() * x.array()).sum();
    }
    Vec gradient(ConstVecRef x) const { return q.cwiseProduct(x) + c; }
    Vec rows(ConstVecRef x) const { return a * x + d * Vec(x.array().square()); }
    Mat jacobian(ConstVecRef x) const { return a + 2.0 * d * x.asDiagonal(); }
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
    void eval_hessian(ConstVecRef, double obj_factor, ConstVecRef lambda,
                      VecRef out) const override {
        const Vec diagonal = obj_factor * q + 2.0 * d.transpose() * lambda;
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

// One row, 0.3 x0 + 0.7 x1 + 0.1 x0^2 - 0.6 x1^2 = 1.5, in the box [0.5, 2.1] x [0.2, 1.6]:
// no point of the box meets it (the nearest miss it by 0.22), so a feasibility phase stalls and
// needs restoration. From (-0.3, -2.5) it enters at iteration 56 and returns at 70.
ProblemPtr stalling_problem() {
    auto p = std::make_shared<QuadraticNlp>();
    p->offset = 3.0;
    p->q = Vec{{1.0, 2.0}};
    p->c = Vec{{-1.0, 1.0}};
    p->a = Mat{{0.3, 0.7}};
    p->d = Mat{{0.1, -0.6}};
    p->b = Vec{{1.5}};
    p->x0 = Vec{{-0.3, -2.5}};
    p->xl = Vec{{0.5, 0.2}};
    p->xu = Vec{{2.1, 1.6}};
    return p;
}

// min x^2/2 + 2x subject to x^2 = 4, from 0. Restoration returns at iteration 5, and at a limit of
// 6 the best iterate's row was read one past the end of the table.
ProblemPtr one_variable_problem() {
    auto p = std::make_shared<QuadraticNlp>();
    p->q = Vec{{1.0}};
    p->c = Vec{{2.0}};
    p->a = Mat{{0.0}};
    p->d = Mat{{1.0}};
    p->b = Vec{{4.0}};
    p->x0 = Vec{{0.0}};
    p->xl = Vec{{-kInf}};
    p->xu = Vec{{kInf}};
    return p;
}

// What the solve ended with: the restoration messages after which no iteration left a row.
// Beside them each phase's exit row, and what to call at a phase's begin.
struct LastEvent : hven::TraceSink {
    std::string last;
    std::vector<hven::IpmIterate> exits;
    std::function<void(Index)> on_phase;
    void on_ipm_phase_begin(const hven::IpmPhaseTraceEvent &e) override {
        if (on_phase)
            on_phase(e.phase);
    }
    void on_ipm_phase_exit(const hven::IpmPhaseExitTraceEvent &e) override {
        exits.push_back(e.iterate);
    }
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
    std::vector<hven::IpmIterate> exits;
};

SolveRun solve(const ProblemPtr &p, const std::vector<IpmPhase> &phases, int limit,
               ReturnBest return_best, const std::function<void(Index)> &on_phase = {}) {
    hven::IpmOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.common.max_iterations = limit;
    o.common.return_best = return_best;
    o.phases = phases;
    LastEvent sink;
    sink.on_phase = on_phase;
    hven::IpmSolver solver(o);
    solver.attach_trace(&sink);
    hven::Problem problem(p);
    SolveRun r;
    r.result = solver.solve(problem, p->x0);
    r.last = sink.last;
    r.exits = sink.exits;
    return r;
}

SolveRun solve(const ProblemPtr &p, IpmPhase phase, int limit, ReturnBest return_best) {
    return solve(p, std::vector<IpmPhase>{phase}, limit, return_best);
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

enum class Has { kEverything, kNoGradient, kNoObjective };

// Every field describes result.x. A feasibility phase has no stationarity to declare.
void expect_one_point(const QuadraticNlp &p, const hven::IpmResult &r, IpmPhase phase, bool best,
                      Has has = Has::kEverything) {
    const double violation = p.violation(r.x);
    const double tolerance = 1e-10 * (1.0 + violation);
    if (has == Has::kNoObjective)
        EXPECT_TRUE(std::isnan(r.f));
    else
        EXPECT_NEAR(r.f, p.f(r.x), 1e-11 * (1.0 + std::fabs(p.f(r.x))));
    EXPECT_NEAR(r.feasibility, violation, tolerance);
    EXPECT_NEAR(r.convergence.equality, violation, tolerance);
    EXPECT_NEAR(r.convergence.feasibility, violation, tolerance);
    EXPECT_EQ(r.convergence.inequality, 0.0);
    if (phase == IpmPhase::kSolve) {
        EXPECT_TRUE(std::isnan(r.stationarity));
    } else {
        ASSERT_EQ(r.lambda.size(), p.m());
        if (has == Has::kNoGradient) {
            EXPECT_TRUE(std::isnan(r.stationarity));
            EXPECT_TRUE(std::isnan(r.convergence.stationarity));
        } else {
            const double own = p.stationarity(r.x, r.lambda);
            EXPECT_NEAR(r.stationarity, own, 1e-9 * (1.0 + own));
            EXPECT_NEAR(r.convergence.stationarity, own, 1e-9 * (1.0 + own));
        }
        EXPECT_EQ(r.complementarity, 0.0); // no bound and no inequality
        EXPECT_EQ(r.convergence.complementarity, 0.0);
    }
    EXPECT_EQ(r.returned_best_iterate, best);
    EXPECT_EQ(r.message.find("returned the best iterate") != std::string::npos, best) << r.message;
    if (best) {
        ASSERT_TRUE(r.best_iterate.has_value());
        EXPECT_TRUE(same(r.x, r.best_iterate->x));
        EXPECT_TRUE(same(r.lambda, r.best_iterate->lambda));
        if (phase == IpmPhase::kOptimize) { // a feasibility phase's iterates carry no objective
            EXPECT_EQ(r.f, r.best_iterate->f);
        }
    }
}

int return_limit() { return limit_ending_with("resumed", returning_problem, IpmPhase::kOptimize); }

TEST(IpmReturnedPoint, AReturnInTheLastIterationIsMeasuredAtTheReturnedPoint) {
    const int limit = return_limit();
    ASSERT_GT(limit, 0);
    const ProblemPtr p = returning_problem();
    const SolveRun r = solve(p, IpmPhase::kOptimize, limit, ReturnBest::kNever);
    EXPECT_EQ(r.result.status, SolveStatus::kIterationLimit);
    EXPECT_EQ(r.result.evaluation_errors.count, 0);
    expect_one_point(*p, r.result, IpmPhase::kOptimize, false);
    // The price is one gradient call at the point.
    EXPECT_EQ(p->count(p->gradient_points, r.result.x), 1);
}

TEST(IpmReturnedPoint, TheConvergenceBlockIsTheBestIteratesOwnRow) {
    const int limit = return_limit();
    ASSERT_GT(limit, 0);
    // Right after the return the row was read past the end of the table, later from another row.
    for (int k = limit + 1; k <= limit + 10; ++k) {
        SCOPED_TRACE(k);
        const ProblemPtr p = returning_problem();
        const SolveRun r = solve(p, IpmPhase::kOptimize, k, ReturnBest::kOnLimit);
        ASSERT_EQ(r.result.status, SolveStatus::kIterationLimit);
        expect_one_point(*p, r.result, IpmPhase::kOptimize, true);
    }
}

TEST(IpmReturnedPoint, TheBestIteratesRowIsInsideTheTable) {
    int covered = 0;
    for (int limit = 4; limit <= 8; ++limit) {
        SCOPED_TRACE(limit);
        const ProblemPtr p = one_variable_problem();
        const SolveRun r = solve(p, IpmPhase::kOptimize, limit, ReturnBest::kOnLimit);
        // A return in the last iteration is the other fault's.
        if (r.result.status != SolveStatus::kIterationLimit || !r.result.returned_best_iterate ||
            r.result.counters.restoration_entries == 0 || r.last == "resumed")
            continue;
        ++covered;
        expect_one_point(*p, r.result, IpmPhase::kOptimize, true);
    }
    EXPECT_GE(covered, 2);
}

TEST(IpmReturnedPoint, AFailedFirstOrderEvaluationCostsTheStationarityAlone) {
    const int limit = return_limit();
    ASSERT_GT(limit, 0);
    const Vec last =
        solve(returning_problem(), IpmPhase::kOptimize, limit, ReturnBest::kNever).result.x;
    // The gradient fails there; or the objective does when it is asked for once more, which leaves
    // the value the return was tested with.
    const ProblemPtr clean = returning_problem();
    solve(clean, IpmPhase::kOptimize, limit, ReturnBest::kNever);
    const int asked_in_all = clean->count(clean->f_points, last);
    for (const Callback which : {Callback::kGradient, Callback::kF})
        for (const Failure how : {Failure::kThrow, Failure::kNaN}) {
            SCOPED_TRACE(testing::Message() << (which == Callback::kF ? "objective" : "gradient")
                                            << (how == Failure::kNaN ? ", NaN" : ", throw"));
            const ProblemPtr p = returning_problem();
            p->how = how;
            p->fails = [&](Callback at, ConstVecRef x, int asked) {
                return at == which && same(x, last) &&
                       (which == Callback::kGradient || asked == asked_in_all);
            };
            const SolveRun r = solve(p, IpmPhase::kOptimize, limit, ReturnBest::kNever);
            EXPECT_EQ(r.result.status, SolveStatus::kIterationLimit);
            EXPECT_TRUE(same(r.result.x, last));
            EXPECT_EQ(r.result.evaluation_errors.count, 1);
            expect_one_point(*p, r.result, IpmPhase::kOptimize, false, Has::kNoGradient);
        }
}

TEST(IpmReturnedPoint, AnyOtherExceptionAtTheReturnedPointPropagates) {
    const int limit = return_limit();
    ASSERT_GT(limit, 0);
    const Vec last =
        solve(returning_problem(), IpmPhase::kOptimize, limit, ReturnBest::kNever).result.x;
    const ProblemPtr p = returning_problem();
    p->how = Failure::kRuntimeError;
    p->fails = [&](Callback at, ConstVecRef x, int) {
        return at == Callback::kGradient && same(x, last);
    };
    EXPECT_THROW(solve(p, IpmPhase::kOptimize, limit, ReturnBest::kNever), std::runtime_error);
}

TEST(IpmReturnedPoint, AFeasibilityPhasesReturnInTheLastIteration) {
    const int limit = limit_ending_with("resumed", stalling_problem, IpmPhase::kSolve);
    ASSERT_GT(limit, 0);
    const ProblemPtr off = stalling_problem();
    const SolveRun last = solve(off, IpmPhase::kSolve, limit, ReturnBest::kNever);
    EXPECT_EQ(last.result.status, SolveStatus::kIterationLimit);
    expect_one_point(*off, last.result, IpmPhase::kSolve, false);
    EXPECT_EQ(off->count(off->f_points, last.result.x), 1);
    EXPECT_TRUE(off->gradient_points.empty() ||
                off->count(off->gradient_points, last.result.x) == 0);

    const ProblemPtr on = stalling_problem();
    const SolveRun best = solve(on, IpmPhase::kSolve, limit, ReturnBest::kOnLimit);
    EXPECT_FALSE(same(best.result.x, last.result.x));
    expect_one_point(*on, best.result, IpmPhase::kSolve, true);

    for (const Failure how : {Failure::kThrow, Failure::kNaN}) {
        SCOPED_TRACE(how == Failure::kNaN ? "NaN" : "throw");
        // The objective fails at the returned point: NaN, one count, the rest stands.
        const ProblemPtr p = stalling_problem();
        p->how = how;
        p->fails = [&](Callback at, ConstVecRef x, int) {
            return at == Callback::kF && same(x, last.result.x);
        };
        const SolveRun r = solve(p, IpmPhase::kSolve, limit, ReturnBest::kNever);
        EXPECT_TRUE(same(r.result.x, last.result.x));
        EXPECT_EQ(r.result.evaluation_errors.count, 1);
        expect_one_point(*p, r.result, IpmPhase::kSolve, false, Has::kNoObjective);
    }
}

// min -5x - 3x^2 - 2x^3 + x^4 subject to 3x - 2x^2 >= 0, from -6. An inequality row: its value, its
// multiplier and its complementarity belong to the returned point too.
struct OneInequality final : hven::Nlp {
    double f(double x) const { return -5 * x - 3 * x * x - 2 * x * x * x + x * x * x * x; }
    double slope(double x) const { return -5 - 6 * x - 6 * x * x + 4 * x * x * x; }
    double row(double x) const { return 3 * x - 2 * x * x; }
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

SolveRun solve_one_inequality(int limit, ReturnBest return_best) {
    hven::IpmOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.common.max_iterations = limit;
    o.common.return_best = return_best;
    o.experimental.set("ipm.line_search_alpha_min", "false");
    o.advanced.max_line_search_backtracks = 0;
    o.barrier_initial = 1e-3;
    LastEvent sink;
    hven::IpmSolver solver(o);
    solver.attach_trace(&sink);
    hven::Problem problem(std::make_shared<OneInequality>());
    SolveRun r;
    r.result = solver.solve(problem, Vec::Constant(1, -6.0));
    r.last = sink.last;
    r.exits = sink.exits;
    return r;
}

void expect_one_point(const OneInequality &p, const hven::IpmResult &r) {
    const double x = r.x[0], row = p.row(x), lambda = r.lambda[0];
    EXPECT_NEAR(r.f, p.f(x), 1e-11 * (1.0 + std::fabs(p.f(x))));
    ASSERT_EQ(r.g.size(), 1);
    EXPECT_NEAR(r.g[0], row, 1e-10 * (1.0 + std::fabs(row)));
    EXPECT_NEAR(r.feasibility, std::max(0.0, -row), 1e-10 * (1.0 + std::fabs(row)));
    const double stationarity = std::fabs(p.slope(x) + lambda * (3 - 4 * x));
    EXPECT_NEAR(r.stationarity, stationarity, 1e-9 * (1.0 + stationarity));
    EXPECT_NEAR(r.convergence.stationarity, stationarity, 1e-9 * (1.0 + stationarity));
    const double product = std::fabs(lambda * row);
    EXPECT_NEAR(r.complementarity, product, 1e-9 * (1.0 + product));
    EXPECT_EQ(r.convergence.equality, 0.0);
    EXPECT_EQ(r.convergence.feasibility, r.convergence.inequality);
    // The engine's own pair: its slack s > 0 has residual |s - row|, and its product is s |lambda|.
    const double slack = r.convergence.complementarity / std::fabs(lambda);
    EXPECT_GT(slack, 0.0);
    EXPECT_NEAR(r.convergence.inequality, std::fabs(slack - row), 1e-8 * (1.0 + std::fabs(row)));
}

TEST(IpmReturnedPoint, AnInequalityRowDescribesTheReturnedPoint) {
    const OneInequality p;
    int returns = 0, substituted = 0;
    for (int limit = 2; limit <= 24; ++limit) {
        const SolveRun off = solve_one_inequality(limit, ReturnBest::kNever);
        const SolveRun on = solve_one_inequality(limit, ReturnBest::kOnLimit);
        if (off.result.status != SolveStatus::kIterationLimit)
            break;
        SCOPED_TRACE(limit);
        if (off.last == "resumed") {
            ++returns;
            expect_one_point(p, off.result);
        }
        const bool best = on.result.returned_best_iterate;
        EXPECT_EQ(on.result.message.find("returned the best iterate") != std::string::npos, best);
        if (best) {
            ++substituted;
            ASSERT_TRUE(on.result.best_iterate.has_value());
            EXPECT_TRUE(same(on.result.x, on.result.best_iterate->x));
            EXPECT_TRUE(same(on.result.lambda, on.result.best_iterate->lambda));
            expect_one_point(p, on.result);
        } else {
            EXPECT_TRUE(same(on.result.x, off.result.x));
        }
    }
    EXPECT_EQ(returns, 2);
    EXPECT_GT(substituted, 10);
}

TEST(IpmReturnedPoint, AnEntryInTheLastIterationReturnsTheBestIterateItClaims) {
    const int limit = limit_ending_with("entered", stalling_problem, IpmPhase::kSolve);
    ASSERT_GT(limit, 0);
    const ProblemPtr p = stalling_problem();
    const SolveRun r = solve(p, IpmPhase::kSolve, limit, ReturnBest::kOnLimit);
    EXPECT_EQ(r.result.status, SolveStatus::kIterationLimit);
    expect_one_point(*p, r.result, IpmPhase::kSolve, true);
}

// The entry takes no step and evaluates nothing: x is the iterate the last iteration started from,
// with the multipliers the entry left.
TEST(IpmReturnedPoint, AnEntryInTheLastIterationIsDescribedByItsOwnRow) {
    const int limit = limit_ending_with("entered", stalling_problem, IpmPhase::kSolve);
    ASSERT_GT(limit, 1);
    const ProblemPtr p = stalling_problem();
    const SolveRun r = solve(p, IpmPhase::kSolve, limit, ReturnBest::kNever);
    const hven::IpmResult &q = r.result;
    EXPECT_EQ(q.status, SolveStatus::kIterationLimit);
    // The row before it, which the block used to be, is another point's.
    const SolveRun before =
        solve(stalling_problem(), IpmPhase::kSolve, limit - 1, ReturnBest::kNever);
    ASSERT_FALSE(same(q.x, before.result.x));
    ASSERT_GT(std::fabs(q.z.cwiseAbs().maxCoeff() - before.result.z.cwiseAbs().maxCoeff()), 1e-3);
    const double violation = p->violation(q.x);
    EXPECT_NEAR(q.convergence.equality, violation, 1e-10 * (1.0 + violation));
    EXPECT_EQ(q.convergence.inequality, 0.0);
    EXPECT_EQ(q.convergence.feasibility, q.convergence.equality);
    // A feasibility phase has no objective gradient: its stationarity is not measured.
    EXPECT_TRUE(std::isnan(q.convergence.stationarity)) << q.convergence.stationarity;
    double product = 0.0;
    for (Index j = 0; j < p->n(); ++j)
        product = std::max(product, q.z[j] > 0 ? q.z[j] * (q.x[j] - p->xl[j])
                                               : -q.z[j] * (p->xu[j] - q.x[j]));
    EXPECT_GE(q.convergence.complementarity, product * (1.0 - 1e-9));
    ASSERT_EQ(r.exits.size(), 1u);
    EXPECT_EQ(r.exits[0].iteration, limit - 1);
    EXPECT_EQ(r.exits[0].factorizations, q.work.factorizations);
    EXPECT_EQ(r.exits[0].econ_inf, q.convergence.equality);
}

// The exit event's row of a measured point: as many factorizations as the solve made, and the
// number the iteration starting from it would have.
TEST(IpmReturnedPoint, TheExitEventCountsTheWorkUpToTheReturnedPoint) {
    const auto expect_event = [](const SolveRun &r, int limit) {
        ASSERT_EQ(r.exits.size(), 1u);
        EXPECT_GT(r.exits[0].factorizations, 0);
        EXPECT_EQ(r.exits[0].factorizations, r.result.work.factorizations);
        EXPECT_EQ(r.exits[0].factorizations_at_point, r.result.work.factorizations);
        EXPECT_EQ(r.exits[0].iteration, limit);
        // Unmeasured in both after a feasibility phase, one number otherwise.
        const double exit = r.exits[0].kkt_inf, reported = r.result.convergence.stationarity;
        EXPECT_TRUE(exit == reported || (std::isnan(exit) && std::isnan(reported)))
            << exit << " and " << reported;
    };
    const int optimize = return_limit();
    expect_event(solve(returning_problem(), IpmPhase::kOptimize, optimize, ReturnBest::kNever),
                 optimize);
    const int feasibility = limit_ending_with("resumed", stalling_problem, IpmPhase::kSolve);
    expect_event(solve(stalling_problem(), IpmPhase::kSolve, feasibility, ReturnBest::kNever),
                 feasibility);
    int returns = 0;
    for (int limit = 2; limit <= 24; ++limit) {
        const SolveRun r = solve_one_inequality(limit, ReturnBest::kNever);
        if (r.result.status != SolveStatus::kIterationLimit)
            break;
        if (r.last == "resumed") {
            ++returns;
            expect_event(r, limit);
        }
    }
    EXPECT_EQ(returns, 2);
}

// With several phases the next one starts from what the phase before returned: under return_best,
// from its best iterate, at a limit right after a restoration return as at any other.
TEST(IpmReturnedPoint, TheNextPhaseStartsFromTheReturnedPoint) {
    const int limit = limit_ending_with("resumed", stalling_problem, IpmPhase::kSolve);
    ASSERT_GT(limit, 0);
    const Vec last =
        solve(stalling_problem(), IpmPhase::kSolve, limit, ReturnBest::kNever).result.x;
    for (const ReturnBest return_best : {ReturnBest::kNever, ReturnBest::kOnLimit}) {
        SCOPED_TRACE(return_best == ReturnBest::kOnLimit);
        const SolveRun one = solve(stalling_problem(), IpmPhase::kSolve, limit, return_best);
        ASSERT_TRUE(one.result.best_iterate.has_value() || return_best == ReturnBest::kNever);
        const Vec start = return_best == ReturnBest::kOnLimit ? one.result.best_iterate->x : last;
        EXPECT_EQ(same(start, last), return_best == ReturnBest::kNever);
        const ProblemPtr p = stalling_problem();
        std::size_t asked = 0;
        solve(p, {IpmPhase::kSolve, IpmPhase::kOptimize}, limit, return_best, [&](Index phase) {
            if (phase == 1)
                asked = p->f_points.size();
        });
        ASSERT_GT(p->f_points.size(), asked);
        EXPECT_LE((p->f_points[asked] - start).cwiseAbs().maxCoeff(), 1e-12);
    }
}

TEST(IpmReturnedPoint, AnExitWithRestorationActiveStillDescribesTheRestoration) {
    const int limit = return_limit() - 1;
    ASSERT_GT(limit, 0);
    const ProblemPtr p = returning_problem();
    const SolveRun r = solve(p, IpmPhase::kOptimize, limit, ReturnBest::kNever);
    EXPECT_EQ(r.result.status, SolveStatus::kIterationLimit);
    ASSERT_FALSE(r.result.history.empty());
    EXPECT_TRUE(r.result.history.back().recovering);
    EXPECT_NEAR(r.result.f, p->f(r.result.x), 1e-9);
    EXPECT_TRUE(std::isnan(r.result.feasibility));
    EXPECT_TRUE(std::isnan(r.result.stationarity));
    // The subproblem's rows are met by its own variables; the problem's are not.
    EXPECT_LT(r.result.convergence.equality, 1e-9);
    EXPECT_GT(p->violation(r.result.x), 0.1);
    EXPECT_FALSE(r.result.returned_best_iterate);
}

TEST(IpmReturnedPoint, ALimitOutsideRestorationIsUnchanged) {
    for (const ReturnBest return_best : {ReturnBest::kNever, ReturnBest::kOnLimit}) {
        const bool best = return_best == ReturnBest::kOnLimit;
        SCOPED_TRACE(best);
        const ProblemPtr p = returning_problem();
        const SolveRun r = solve(p, IpmPhase::kOptimize, 5, return_best);
        ASSERT_EQ(r.result.counters.restoration_entries, 0);
        EXPECT_EQ(r.result.status, SolveStatus::kIterationLimit);
        expect_one_point(*p, r.result, IpmPhase::kOptimize, best);
    }
}

} // namespace
