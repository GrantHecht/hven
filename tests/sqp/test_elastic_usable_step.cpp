// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License,
// Version 2.0 (see LICENSE).

// WHEN A STEP OF THE ELASTIC LADDER THAT LEAVES ROWS OPEN IS A STEP
// (ElasticLadderReport::usable): if it lowers the linearized violation by a
// share of it that shrinks with the radius (ElasticQp::useful_fall), or if the iterate is feasible
// to the tolerance and the model promises a fall of f. Otherwise restoration begins. Whole solves
// on convex quadratic programs: on the walk, and with the active-set kernel alone where the build
// has it.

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

SqpResult solve(const QuadraticProgram &model, bool on_kernel, SqpOptions opts = {}) {
    opts.common.verbosity = Verbosity::kSilent;
    SqpSolver solver(opts);
    if (on_kernel) {
        SqpSolverAccess::impl(solver).use_active_set_kernel(true, false);
    }
    return solver.solve(problem_ref(model), model.start_point());
}

#if defined(HVEN_HAS_QP_KERNEL)
const std::vector<bool> kEngines{false, true};
#else
const std::vector<bool> kEngines{false};
#endif

// min -x  s.t.  1 <= 0: no step approaches the row, and f falls for ever.
TEST(ElasticUsableStep, APromiseOfTheObjectiveDoesNotReplaceAnApproach) {
    const QuadraticProgram model(vec({0.0}), vec({-1.0}), {}, {{{0.0}, -1.0}});
    for (const bool on_kernel : kEngines) {
        SCOPED_TRACE(on_kernel ? "kernel" : "walk");
        const SqpResult r = solve(model, on_kernel);
        EXPECT_EQ(r.status, SolveStatus::kInfeasible);
        EXPECT_TRUE(r.infeasibility_certified);
        EXPECT_EQ(r.iterations, 1);
    }
}

// min 1/2 x^2  s.t.  x = 10, radius 1: ten steps, each of which leaves the row
// open but the last.
TEST(ElasticUsableStep, AnApproachIsNotSentToRestoration) {
    const QuadraticProgram model(vec({1.0}), vec({0.0}), {{{1.0}, 10.0}}, {});
    SqpOptions opts;
    opts.trust_region_initial = 1.0;
    for (const bool on_kernel : kEngines) {
        SCOPED_TRACE(on_kernel ? "kernel" : "walk");
        const SqpResult r = solve(model, on_kernel, opts);
        EXPECT_EQ(r.status, SolveStatus::kOptimal);
        EXPECT_EQ(r.counters.restoration_entries, 0);
        EXPECT_NEAR(r.x(0), 10.0, 1e-6);
    }
}

// A row 100 away from a radius of 1e-5 and of 1e-3, and 1e5 away from a radius of 1. The first
// steps lower the violation by 1e-7, 1e-5 and 1e-5 of it: little, because the radius is small or
// the row far away, but the row can be met.
TEST(ElasticUsableStep, ASmallGainOnARowThatCanBeMetIsAnApproach) {
    for (const auto &[radius, far] : {std::pair{1e-5, 1e2}, {1e-3, 1e2}, {1.0, 1e5}}) {
        const QuadraticProgram model(vec({1.0, 0.0}), vec({-5.0, 0.0}), {{{0.0, 1.0}, far}}, {});
        SqpOptions opts;
        opts.trust_region_initial = radius;
        for (const bool on_kernel : kEngines) {
            SCOPED_TRACE(on_kernel ? "kernel" : "walk");
            SCOPED_TRACE(radius);
            const SqpResult r = solve(model, on_kernel, opts);
            EXPECT_EQ(r.status, SolveStatus::kOptimal);
            ASSERT_GE(r.history.size(), 2u);
            ASSERT_TRUE(r.history[1].diagnostics.sqp->ladder.has_value());
            EXPECT_TRUE(r.history[1].diagnostics.sqp->ladder->reduced);
            EXPECT_FALSE(r.history[1].diagnostics.sqp->ladder->exhausted);
            EXPECT_EQ(r.history[1].sqp->verdict, StepVerdict::kAcceptFeasibilityStep);
            EXPECT_NEAR(r.x(1), far, 1e-5);
        }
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
    for (const bool on_kernel : kEngines) {
        SCOPED_TRACE(on_kernel ? "kernel" : "walk");
        const SqpResult r = solve(model, on_kernel, opts);
        EXPECT_EQ(r.status, SolveStatus::kOptimal);
        EXPECT_EQ(r.counters.restoration_entries, 0);
        EXPECT_NEAR(r.x(1), 5.0, 1e-5);
    }
}

// The ladder of the interior-point fallback reads the same measure from its history row. min -p
// s.t. 0 p <= -6e-7, twice: f falls, no step approaches the rows, and their misses add up
// to 1.2e-6. With the default tolerance of the subproblem the walk's rung would fail: it holds such
// rows.
TEST(ElasticUsableStep, TheFallbacksLadderReadsTheSameFeasibility) {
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
        EXPECT_EQ(report->usable, feasibility <= opts.common.feasibility_tol);
    }
}

#if defined(HVEN_HAS_QP_KERNEL)

// min 1/2 (x1 - 5)^2  s.t.  5e-7 x0 = 3e-6, radius 1. A full step lowers the
// violation by 5e-7, half of the feasibility tolerance and a sixth of the
// violation.
TEST(ElasticUsableStep, TheApproachIsMeasuredInTheUnitOfTheRows) {
    const QuadraticProgram model(vec({0.0, 1.0}), vec({0.0, -5.0}), {{{5e-7, 0.0}, 3e-6}}, {});
    SqpOptions opts;
    opts.trust_region_initial = 1.0;
    const SqpResult r = solve(model, true, opts);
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
    const SqpResult r = solve(model, true, opts);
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
        const SqpResult r = solve(model, true, opts);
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
    const SqpResult r = solve(model, true);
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
    const SqpResult r = solve(model, true);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.counters.restoration_entries, 0);
    EXPECT_NEAR(r.x(0), 5.0, 1e-5);
}

#endif // HVEN_HAS_QP_KERNEL

} // namespace
