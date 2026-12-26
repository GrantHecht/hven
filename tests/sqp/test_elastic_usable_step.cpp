// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License,
// Version 2.0 (see LICENSE).

// WHEN A STEP OF THE ELASTIC LADDER THAT LEAVES ROWS OPEN IS A STEP (ElasticLadderReport::usable).
// Where the active-set kernel alone solves the main subproblems, and in the restoration phase of
// such a run: if it lowers the linearized violation by a share of it that shrinks with the radius
// (ElasticQp::useful_fall), or if the iterate's rows are met in the solver's units and the model
// promises a fall of f. Otherwise restoration begins. Everywhere else the promise of f is always enough.

#include <cstddef>
#include <initializer_list>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/model/nlp_model.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/sqp/sqp_solver_types.h>
#include <hven/trace/trace.h>

#include "sqp/support/curve_through_points.h"
#include "sqp/support/two_variable_models.h"

namespace {

using namespace hven;
using namespace hven::detail;

constexpr double kInf = std::numeric_limits<double>::infinity();

Vec vec(std::initializer_list<double> v) {
    return Eigen::Map<const Vec>(v.begin(), static_cast<Index>(v.size()));
}

struct Row {
    std::vector<double> a;
    double b;
};

/// min g'x + 1/2 sum h_j x_j^2  s.t.  a'x = b (equalities), a'x <= b
/// (inequalities), from x = 0.
class QuadraticProgram final : public NlpModel {
  public:
    QuadraticProgram(Vec h, Vec g, std::vector<Row> equalities, std::vector<Row> inequalities)
        : h_(std::move(h)), g_(std::move(g)), eq_(std::move(equalities)),
          le_(std::move(inequalities)), lower_(Vec::Constant(g_.size(), -kInf)),
          upper_(Vec::Constant(g_.size(), kInf)) {}
    Index n() const override { return g_.size(); }
    Index me() const override { return static_cast<Index>(eq_.size()); }
    Index mi() const override { return static_cast<Index>(le_.size()); }
    double eval_f(const Vec &x) const override {
        return g_.dot(x) + 0.5 * h_.dot(x.cwiseProduct(x));
    }
    Vec eval_grad(const Vec &x) const override { return g_ + h_.cwiseProduct(x); }
    Vec eval_ce(const Vec &x) const override { return values(eq_, x); }
    Vec eval_ci(const Vec &x) const override { return values(le_, x); }
    SpMatRM eval_hess(const Vec &, double s, const Vec &, const Vec &) const override {
        SpMatRM out(n(), n());
        for (Index j = 0; j < n(); ++j) {
            out.insert(j, j) = s * h_(j);
        }
        out.makeCompressed();
        return out;
    }
    SpMatRM eval_jac_e(const Vec &) const override { return jacobian(eq_); }
    SpMatRM eval_jac_i(const Vec &) const override { return jacobian(le_); }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return Vec::Zero(n()); }

  private:
    static Vec values(const std::vector<Row> &rows, const Vec &x) {
        Vec c(static_cast<Index>(rows.size()));
        for (Index i = 0; i < c.size(); ++i) {
            const Row &r = rows[static_cast<std::size_t>(i)];
            c(i) = Eigen::Map<const Vec>(r.a.data(), x.size()).dot(x) - r.b;
        }
        return c;
    }
    SpMatRM jacobian(const std::vector<Row> &rows) const {
        SpMatRM out(static_cast<Index>(rows.size()), n());
        for (Index i = 0; i < out.rows(); ++i) {
            for (Index j = 0; j < n(); ++j) {
                out.insert(i, j) = rows[static_cast<std::size_t>(i)].a[static_cast<std::size_t>(j)];
            }
        }
        out.makeCompressed();
        return out;
    }
    Vec h_, g_;
    std::vector<Row> eq_, le_;
    Vec lower_, upper_;
};

/// Every entry stored, the zeros too: the pattern of a derivative may not change. Of a Hessian
/// (from_diagonal) the upper triangle.
SpMatRM stored(const Eigen::MatrixXd &a, bool from_diagonal = false) {
    SpMatRM out(a.rows(), a.cols());
    for (Index i = 0; i < a.rows(); ++i) {
        for (Index j = from_diagonal ? i : 0; j < a.cols(); ++j) {
            out.insert(i, j) = a(i, j);
        }
    }
    out.makeCompressed();
    return out;
}

/// min (x - c)'(x - c)  s.t. one or two curved rows, with dense derivatives.
struct CurvedModel : NlpModel {
    Vec centre, start, lo, up;
    explicit CurvedModel(Vec c, Vec x0, double bound)
        : centre(std::move(c)), start(std::move(x0)), lo(Vec::Constant(start.size(), -bound)),
          up(-lo) {}
    Index n() const override { return start.size(); }
    double eval_f(const Vec &x) const override { return (x - centre).squaredNorm(); }
    Vec eval_grad(const Vec &x) const override { return 2.0 * (x - centre); }
    const Vec &lower() const override { return lo; }
    const Vec &upper() const override { return up; }
    Vec start_point() const override { return start; }
};

/// x1 <= x0^2 and 1 - x1 <= x0^2, min (x0 - 2)^2 + x1^2: solved at (2, 0).
struct TwoParabolas final : CurvedModel {
    TwoParabolas() : CurvedModel(vec({2.0, 0.0}), vec({0.0, 0.5}), 5.0) {}
    Index me() const override { return 0; }
    Index mi() const override { return 2; }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override {
        return vec({x(1) - x(0) * x(0), 1.0 - x(1) - x(0) * x(0)});
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_jac_i(const Vec &x) const override {
        Eigen::MatrixXd j(2, 2);
        j << -2.0 * x(0), 1.0, -2.0 * x(0), -1.0;
        return stored(j);
    }
    SpMatRM eval_hess(const Vec &, double s, const Vec &, const Vec &li) const override {
        Eigen::MatrixXd h(2, 2);
        h << 2.0 * s - 2.0 * li.sum(), 0.0, 0.0, 2.0 * s;
        return stored(h, true);
    }
};

/// x0 x1 x2 = 1, min |x|^2 within |x| <= 2: four solutions with f = 3.
struct ProductIsOne final : CurvedModel {
    explicit ProductIsOne(Vec x0) : CurvedModel(Vec::Zero(3), std::move(x0), 2.0) {}
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    Vec eval_ce(const Vec &x) const override { return vec({x.prod() - 1.0}); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_jac_e(const Vec &x) const override {
        Eigen::MatrixXd j(1, 3);
        j << x(1) * x(2), x(0) * x(2), x(0) * x(1);
        return stored(j);
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 3); }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &le, const Vec &) const override {
        Eigen::MatrixXd h = 2.0 * s * Eigen::MatrixXd::Identity(3, 3);
        h(0, 1) = le(0) * x(2);
        h(0, 2) = le(0) * x(1);
        h(1, 2) = le(0) * x(0);
        return stored(h, true);
    }
};

/// The walk, or the active-set kernel with or without the walk behind it.
enum class Engine { kWalk, kKernel, kKernelAndWalk };

SqpResult solve(const NlpModel &model, Engine engine, SqpOptions opts = {},
                const std::optional<Vec> &x0 = std::nullopt) {
    opts.common.verbosity = Verbosity::kSilent;
    SqpSolver solver(opts);
    if (engine != Engine::kWalk) {
        SqpSolverAccess::impl(solver).use_active_set_kernel(true, engine == Engine::kKernelAndWalk);
    }
    return solver.solve(problem_ref(model), x0.value_or(model.start_point()));
}

/// min -x  s.t.  1 <= 0: no step approaches the row, and f falls for ever.
QuadraticProgram falls_for_ever() {
    return QuadraticProgram(vec({0.0}), vec({-1.0}), {}, {{{0.0}, -1.0}});
}

// WHERE THE FORMER RULE HOLDS the promise of f is a step at every iterate.
void expect_every_promise_is_taken(Engine engine, SqpOptions opts) {
    opts.common.max_iterations = 20;
    const SqpResult r = solve(falls_for_ever(), engine, opts);
    EXPECT_EQ(r.status, SolveStatus::kIterationLimit) << r.message;
    EXPECT_EQ(r.iterations, 20);
    EXPECT_EQ(r.counters.restoration_entries, 0);
}

TEST(ElasticUsableStep, TheWalkTakesEveryPromiseOfTheObjective) {
    expect_every_promise_is_taken(Engine::kWalk, {});
}

// The ladder of the interior-point fallback has the former rule at every iterate. min -p
// s.t. 0 p <= -6e-7, twice: f falls, no step approaches the rows, and their misses add up
// to 1.2e-6. With the default tolerance of the subproblem the walk's rung would fail: it holds such
// rows.
TEST(ElasticUsableStep, TheFallbacksLadderTakesEveryPromise) {
    QpProblem qp;
    qp.H = SpMatRM(1, 1);
    qp.g = vec({-1.0});
    qp.Ae = SpMatRM(0, 1);
    qp.be = Vec(0);
    qp.Ai = SpMatRM(2, 1);
    qp.bi = vec({-6e-7, -6e-7});
    qp.lower = vec({-1.0});
    qp.upper = vec({1.0});
    IpqpInfeasibilityEvidence evidence;
    evidence.fired = true;
    evidence.dual_norm_start = 1.0;
    SqpOptions opts;
    opts.qp.feasibility_tol = 1e-6;
    for (const double feasibility : {6e-7, 1.2e-6}) {
        SCOPED_TRACE(feasibility);
        QpEngine engine(opts.qp, 0, linear::DensePolicy::kNever, QpExperimental{});
        SqpCounters counters;
        SqpMajorRow row;
        row.tested_feasibility = feasibility;
        std::optional<ElasticLadderReport> report;
        SqpFallbackVerdictTraceEvent verdict;
        (void)certified_feasibility_fallback(engine, qp, NlpEval{}, nullptr, evidence, {}, opts,
                                             10.0, counters, row, report, verdict);
        ASSERT_TRUE(report.has_value());
        EXPECT_TRUE(report->promises_f);
        EXPECT_FALSE(report->closed);
        EXPECT_FALSE(report->reduced);
        EXPECT_TRUE(report->usable);
    }
}

#if defined(HVEN_HAS_QP_KERNEL)

// Under a quasi-Newton Hessian, and with the walk behind the kernel, the walk solves subproblems of
// the run: the former rule, though the kernel is switched on.
TEST(ElasticUsableStep, AQuasiNewtonRunTakesEveryPromise) {
    SqpOptions opts;
    opts.hessian_mode = SqpHessianMode::kLbfgsDamped;
    expect_every_promise_is_taken(Engine::kKernel, opts);
}

TEST(ElasticUsableStep, TheWalkBehindTheKernelTakesEveryPromise) {
    expect_every_promise_is_taken(Engine::kKernelAndWalk, {});
}

// The semismooth mode too, though the kernel is switched on: it solves none of the subproblems.
TEST(ElasticUsableStep, TheSemismoothModeTakesEveryPromise) {
    SqpOptions opts;
    opts.qp_mode = QpMode::kSsn;
    expect_every_promise_is_taken(Engine::kKernel, opts);
}

/// min x^2  s.t.  c(x) = 0, q(x) <= 0, from 0. At 0 the first row falls along x and the second,
/// which holds, forbids the way: no step, and restoration begins. Restoration may miss both rows,
/// and its first step goes the whole radius, 1/64. There c lies half a unit above its linear model,
/// far more than one step can close. A run of the phase that starts there meets the same at 2/64.
/// Each step of x is the only solution of a linear program.
struct RowThatJumps final : CurvedModel {
    static constexpr double kRadius = 1.0 / 64.0;
    RowThatJumps() : CurvedModel(vec({0.0}), vec({0.0}), 1.0) {}
    static test_support::CurveValue c(double x) {
        return test_support::curve_through(
            {{0.0, 1.0, -1.0}, {kRadius, 1.5, -1.0}, {2.0 * kRadius, 2.0, 0.0}}, x);
    }
    static test_support::CurveValue q(double x) {
        return test_support::curve_through({{0.0, 0.0, 0.25}, {kRadius, -1.0, 0.0}}, x);
    }
    Index me() const override { return 1; }
    Index mi() const override { return 1; }
    Vec eval_ce(const Vec &x) const override { return vec({c(x(0)).value}); }
    Vec eval_ci(const Vec &x) const override { return vec({q(x(0)).value}); }
    SpMatRM eval_jac_e(const Vec &x) const override {
        return stored(Eigen::MatrixXd::Constant(1, 1, c(x(0)).slope));
    }
    SpMatRM eval_jac_i(const Vec &x) const override {
        return stored(Eigen::MatrixXd::Constant(1, 1, q(x(0)).slope));
    }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &le, const Vec &li) const override {
        return stored(Eigen::MatrixXd::Constant(
            1, 1, 2.0 * s + le(0) * c(x(0)).curvature + li(0) * q(x(0)).curvature));
    }
};

/// The iterations of the restoration phases.
struct PhaseRows final : TraceSink {
    std::vector<IterationRecord> rows;
    void on_iter(const IterTraceEvent &e) override {
        if (e.record.sqp.has_value() && e.record.sqp->depth > 0) {
            rows.push_back(e.record);
        }
    }
};

// The phase of a run that is not the kernel's alone keeps the former rule: a step that approaches
// its rows by less than the (here loose) tolerance and promises no fall of its objective is none.
// The phase ends there, begins once more from that point, ends in the same way, and the solve with
// it, without a claim. In a run of the kernel the same step is one: the phase goes on to a point
// where the violation is least, and the solve ends infeasible.
TEST(ElasticUsableStep, ThePhaseOfAnyOtherRunKeepsTheFormerRule) {
    const RowThatJumps model;
    SqpOptions opts;
    opts.common.verbosity = Verbosity::kSilent;
    opts.common.feasibility_tol = 0.1;
    opts.trust_region_initial = RowThatJumps::kRadius;
    for (const Engine engine : {Engine::kWalk, Engine::kKernelAndWalk, Engine::kKernel}) {
        SCOPED_TRACE(static_cast<int>(engine));
        SqpSolver solver(opts);
        if (engine != Engine::kWalk) {
            SqpSolverAccess::impl(solver).use_active_set_kernel(true,
                                                                engine == Engine::kKernelAndWalk);
        }
        PhaseRows phase;
        solver.attach_trace(&phase);
        const SqpResult r = solver.solve(problem_ref(model), model.start_point());
        ASSERT_GE(phase.rows.size(), 3u) << "the premise";
        const double open = phase.rows[1].sqp->violation_l1;
        ASSERT_NEAR(open, 0.5 + RowThatJumps::kRadius, 1e-12) << "the premise: the first jump";
        ASSERT_TRUE(phase.rows[2].diagnostics.sqp->ladder.has_value()) << "the premise";
        const SqpElasticLadderRow &ladder = *phase.rows[2].diagnostics.sqp->ladder;
        ASSERT_EQ(ladder.rung_status, QpStatus::kOptimal) << "the premise";
        ASSERT_GT(open - ladder.slack_l1, RowThatJumps::kRadius) << "the premise: an approach";
        ASSERT_LT(open - ladder.slack_l1, 0.8 * opts.common.feasibility_tol) << "the premise";
        ASSERT_FALSE(ladder.promises_f) << "the premise";
        const bool must_approach = engine == Engine::kKernel;
        EXPECT_EQ(ladder.reduced, must_approach);
        EXPECT_EQ(ladder.exhausted, !must_approach);
        EXPECT_EQ(r.status, must_approach ? SolveStatus::kInfeasible : SolveStatus::kNumericalError)
            << r.message;
        EXPECT_EQ(r.counters.restoration_entries, 1);
    }
}

TEST(ElasticUsableStep, APromiseOfTheObjectiveDoesNotReplaceAnApproach) {
    const SqpResult r = solve(falls_for_ever(), Engine::kKernel);
    EXPECT_EQ(r.status, SolveStatus::kInfeasible);
    EXPECT_TRUE(r.infeasibility_certified);
    EXPECT_EQ(r.iterations, 1);
}

// min 1/2 x^2  s.t.  x = 10, radius 1: ten steps, each of which leaves the row
// open but the last.
TEST(ElasticUsableStep, AnApproachIsNotSentToRestoration) {
    const QuadraticProgram model(vec({1.0}), vec({0.0}), {{{1.0}, 10.0}}, {});
    SqpOptions opts;
    opts.trust_region_initial = 1.0;
    const SqpResult r = solve(model, Engine::kKernel, opts);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.counters.restoration_entries, 0);
    EXPECT_NEAR(r.x(0), 10.0, 1e-6);
}

// A row 100 away from a radius of 1e-5 and of 1e-3, and 1e5 away from a radius of 1. The first
// steps lower the violation by 1e-7, 1e-5 and 1e-5 of it: little, because the radius is small or
// the row far away, but the row can be met.
TEST(ElasticUsableStep, ASmallGainOnARowThatCanBeMetIsAnApproach) {
    for (const auto &[radius, far] : {std::pair{1e-5, 1e2}, {1e-3, 1e2}, {1.0, 1e5}}) {
        const QuadraticProgram model(vec({1.0, 0.0}), vec({-5.0, 0.0}), {{{0.0, 1.0}, far}}, {});
        SqpOptions opts;
        opts.trust_region_initial = radius;
        SCOPED_TRACE(radius);
        const SqpResult r = solve(model, Engine::kKernel, opts);
        EXPECT_EQ(r.status, SolveStatus::kOptimal);
        ASSERT_GE(r.history.size(), 2u);
        ASSERT_TRUE(r.history[1].diagnostics.sqp->ladder.has_value());
        EXPECT_TRUE(r.history[1].diagnostics.sqp->ladder->reduced);
        EXPECT_FALSE(r.history[1].diagnostics.sqp->ladder->exhausted);
        EXPECT_EQ(r.history[1].sqp->verdict, StepVerdict::kAcceptFeasibilityStep);
        EXPECT_NEAR(r.x(1), far, 1e-5);
    }
}

// min 1/2 (x1 - 5)^2  s.t.  5e-4 x0 = 3e-3, radius 1, feasibility tolerance 1e-3:
// a full step lowers the violation by 5e-4, half of the tolerance and a sixth of the
// violation.
TEST(ElasticUsableStep, TheApproachIsNotMeasuredByTheTolerance) {
    const QuadraticProgram model(vec({0.0, 1.0}), vec({0.0, -5.0}), {{{5e-4, 0.0}, 3e-3}}, {});
    SqpOptions opts;
    opts.trust_region_initial = 1.0;
    opts.common.feasibility_tol = 1e-3;
    const SqpResult r = solve(model, Engine::kKernel, opts);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.counters.restoration_entries, 0);
    EXPECT_NEAR(r.x(1), 5.0, 1e-5);
}

// min 1/2 (x1 - 5)^2  s.t.  5e-7 x0 = 3e-6, radius 1. A full step lowers the
// violation by 5e-7, half of the feasibility tolerance and a sixth of the
// violation.
TEST(ElasticUsableStep, TheApproachIsMeasuredInTheUnitOfTheRows) {
    const QuadraticProgram model(vec({0.0, 1.0}), vec({0.0, -5.0}), {{{5e-7, 0.0}, 3e-6}}, {});
    SqpOptions opts;
    opts.trust_region_initial = 1.0;
    const SqpResult r = solve(model, Engine::kKernel, opts);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.counters.restoration_entries, 0);
    EXPECT_NEAR(r.x(1), 5.0, 1e-5);
}

// One row is 1e5 away and the radius 1: the first steps lower the violation by
// 1e-5 of it.
TEST(ElasticUsableStep, ASmallShareIsAnApproachWhenARowIsFarAway) {
    const QuadraticProgram model(vec({0.0, 1.0, 0.0}), vec({0.0, -5.0, 0.0}),
                                 {{{1e-6, 0.0, 0.0}, 1e-5}, {{0.0, 0.0, 1.0}, 1e5}}, {});
    SqpOptions opts;
    opts.trust_region_initial = 1.0;
    opts.common.max_iterations = 200;
    const SqpResult r = solve(model, Engine::kKernel, opts);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_NEAR(r.x(2), 1e5, 1e-4);
}

// min 1/2 (x1 - 5)^2 + 1e-3 x0  s.t.  2e-7 x0 = b, radius 0.1, rows scaled: the
// first step can lower the violation by 2e-8. That is less than the 1e-7 to
// which the multiplier stop proves a violation least, and only the weight after
// the one at which it would stop finds the step.
TEST(ElasticUsableStep, TheMultiplierStopDoesNotHideAnApproach) {
    SqpOptions opts;
    opts.trust_region_initial = 0.1;
    opts.row_scaling = true;
    for (const double b : {3e-6, 3e-5}) {
        SCOPED_TRACE(b);
        const QuadraticProgram model(vec({0.0, 1.0}), vec({1e-3, -5.0}), {{{2e-7, 0.0}, b}}, {});
        const SqpResult r = solve(model, Engine::kKernel, opts);
        EXPECT_EQ(r.status, SolveStatus::kOptimal);
        EXPECT_EQ(r.counters.restoration_entries, 0);
    }
}

// min 1/2 x^2 - 300 x  s.t.  x <= -4.5e-7, -0.1 x <= -4.5e-7: no point meets
// both rows, x = 0 misses each by less than the tolerance. The first weight
// ends at misses of 9e-7 and 4.1e-7: the ladder is over, and the sum is above
// the tolerance. There is nothing to restore.
TEST(ElasticUsableStep, AtAFeasibleIterateThePromiseIsEnough) {
    const QuadraticProgram model(vec({1.0}), vec({-300.0}), {},
                                 {{{1.0}, -4.5e-7}, {{-0.1}, -4.5e-7}});
    const SqpResult r = solve(model, Engine::kKernel);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.counters.restoration_entries, 0);
}

// min 1/2 (x0 - 5)^2  s.t.  x1 <= -m and -x1 <= -m, each twice, m = 4.5e-7. The
// convergence test reads the largest miss, 4.5e-7, and calls x = 0 feasible;
// the sum is 1.8e-6.
TEST(ElasticUsableStep, FeasibleIsWhatTheConvergenceTestCallsFeasible) {
    const Row up{{0.0, 1.0}, -4.5e-7};
    const Row down{{0.0, -1.0}, -4.5e-7};
    const QuadraticProgram model(vec({1.0, 0.0}), vec({-5.0, 0.0}), {}, {up, down, up, down});
    const SqpResult r = solve(model, Engine::kKernel);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.counters.restoration_entries, 0);
    EXPECT_NEAR(r.x(0), 5.0, 1e-5);
}

// The start is a stationary point of the violation: the gradients cancel, and no step lowers the
// linearized violation, 1. The last rung's step (1, -0.5) only promises a lower f; the solve
// restores instead of taking it.
TEST(ElasticUsableStep, AStationaryPointOfTheViolationIsRestored) {
    const SqpResult r = solve(TwoParabolas(), Engine::kKernel);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_NEAR(r.x(0), 2.0, 1e-6);
    EXPECT_NEAR(r.x(1), 0.0, 1e-6);
    EXPECT_EQ(r.counters.restoration_entries, 1);
    ASSERT_GE(r.history.size(), 2u);
    EXPECT_EQ(r.history[1].sqp->verdict, StepVerdict::kRestore);
    ASSERT_TRUE(r.history[1].diagnostics.sqp->ladder.has_value());
    const SqpElasticLadderRow &ladder = *r.history[1].diagnostics.sqp->ladder;
    EXPECT_EQ(ladder.rung_status, QpStatus::kOptimal);
    EXPECT_NEAR(ladder.slack_l1, 1.0, 1e-9);
    EXPECT_FALSE(ladder.reduced);
    EXPECT_TRUE(ladder.promises_f);
    EXPECT_TRUE(ladder.exhausted);
}

// From (1, 0, 1) the second subproblem cannot approach the row, only the objective can fall, and
// the step that makes it fall leads to the origin, a stationary point of the violation. Restoration
// begins there instead, and the solve ends at one of the four solutions.
TEST(ElasticUsableStep, AStepThatOnlyPromisesFDoesNotLeadToTheOrigin) {
    const SqpResult r = solve(ProductIsOne(vec({1.0, 0.0, 1.0})), Engine::kKernel);
    ASSERT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_NEAR(r.x.prod(), 1.0, 1e-6);
    EXPECT_NEAR(r.f, 3.0, 1e-5);
}

// The restoration phase of a run on the kernel follows the rule too, though the walk solves its
// subproblems. With the loose tolerance a step within the small radius approaches the phase's rows
// by less than the tolerance and promises no fall of the phase's objective: by the former rule the
// phase ends there, and with it the solve.
TEST(ElasticUsableStep, ThePhaseOfAKernelRunFollowsTheRun) {
    SqpOptions opts;
    opts.common.feasibility_tol = 0.1;
    opts.trust_region_initial = 1.0;
    const SqpResult r =
        solve(test_support::ValleyProblem(), Engine::kKernel, opts, vec({-1.0, 3.5}));
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.counters.restoration_entries, 1);
    EXPECT_NEAR(r.x(1), -2.5e-10, 1e-6);
}

#endif // HVEN_HAS_QP_KERNEL

} // namespace
