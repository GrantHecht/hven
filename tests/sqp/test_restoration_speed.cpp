// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The 2026-12 restoration-speed changes (docs/notes/2026-12-restoration-speed.md):
//   - the phase's slack reset (experimental key `sqp.restoration_slack_reset`,
//     RestorationModel::reset_slacks);
//   - the elastic step's funnel restoration (SqpAdvancedOptions::elastic_funnel_restoration).

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

#include <Eigen/SparseCore>
#include <fmt/format.h>
#include <gtest/gtest.h>

#include <hven/core/compiler.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/experimental/options.h>
#include <hven/sqp/sqp_solver_types.h>

// by-value oracle of the in-place hot path; migration is a separate task
HVEN_SUPPRESS_DEPRECATED_BEGIN

using namespace hven;
using hven::Index;
using hven::SpMatRM;
using hven::Vec;
using hven::detail::NlpEval;
using hven::detail::NlpModel;
using hven::detail::RestorationModel;

namespace {

constexpr double kInfBound = 1e20;

// ONE EQUALITY AND ONE INEQUALITY ROW, both nonlinear, with Jacobian rows whose largest entry
// exceeds 1 (so the slack scales sigma are not 1 and the reset's units are exercised):
//   cE(x) = 3 x0^2 + x1 - 2 = 0,   cI(x) = x0 x1 - 4 x1 <= 0.
class TwoRowModel : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 1; }
    double eval_f(const Vec &x) const override { return x.squaredNorm(); }
    Vec eval_grad(const Vec &x) const override { return 2.0 * x; }
    Vec eval_ce(const Vec &x) const override {
        Vec c(1);
        c << 3.0 * x(0) * x(0) + x(1) - 2.0;
        return c;
    }
    Vec eval_ci(const Vec &x) const override {
        Vec c(1);
        c << x(0) * x(1) - 4.0 * x(1);
        return c;
    }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &le, const Vec &li) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = 2.0 * obj_scale + 6.0 * le(0);
        h.insert(1, 1) = 2.0 * obj_scale;
        h.insert(0, 1) = li(0);
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &x) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 2);
        j.insert(0, 0) = 6.0 * x(0);
        j.insert(0, 1) = 1.0;
        j.makeCompressed();
        return j;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &x) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 2);
        j.insert(0, 0) = x(1);
        j.insert(0, 1) = x(0) - 4.0;
        j.makeCompressed();
        return j;
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -kInfBound);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, kInfBound);
        return u;
    }
    Vec start_point() const override {
        Vec x(2);
        x << 2.0, 3.0;
        return x;
    }
};

NlpEval measure(const NlpModel &m, const Vec &x) {
    NlpEval ev;
    ev.f = m.eval_f(x);
    ev.grad = m.eval_grad(x);
    ev.ce = m.eval_ce(x);
    ev.ci = m.eval_ci(x);
    ev.Je = m.eval_jac_e(x);
    ev.Ji = m.eval_jac_i(x);
    return ev;
}

// THE CLOSED FORM. At an arbitrary augmented point (slacks that satisfy nothing), the reset
// leaves x alone, puts each row's violation in the one slack that absorbs it, and then the
// wrapper's rows hold and its objective is the parent's l1 violation at x.
TEST(RestorationSlackReset, IsTheClosedFormForTheOriginalVariables) {
    const TwoRowModel model;
    const Vec x0 = model.start_point();
    const RestorationModel w(model, x0, measure(model, x0));
    ASSERT_EQ(w.n(), 2 + 2 * 1 + 1);
    const double se = w.slack_scale_e()(0);
    const double si = w.slack_scale_i()(0);
    ASSERT_GT(se, 1.0) << "the fixture's row scale must not be the trivial one";
    ASSERT_GT(si, 1.0);

    for (const Vec xs : {Vec{{0.5, -1.0}}, Vec{{-1.5, 2.5}}, Vec{{0.0, 0.0}}}) {
        Vec y(5);
        y << xs(0), xs(1), 0.7, 1.3, 2.9; // slacks unrelated to x
        const Vec ce = w.eval_ce(y);
        const Vec ci = w.eval_ci(y);
        w.reset_slacks(y, ce, ci);

        EXPECT_EQ(y(0), xs(0));
        EXPECT_EQ(y(1), xs(1));
        const double cE = model.eval_ce(xs)(0);
        const double cI = model.eval_ci(xs)(0);
        // The parent rows are read back out of the wrapper's, so equal up to rounding.
        EXPECT_NEAR(y(2), std::max(0.0, -cE) / se, 1e-14); // sp
        EXPECT_NEAR(y(3), std::max(0.0, cE) / se, 1e-14);  // sm
        EXPECT_NEAR(y(4), std::max(0.0, cI) / si, 1e-14);  // si
        EXPECT_NEAR(w.eval_ce(y)(0), 0.0, 1e-14);
        EXPECT_LE(w.eval_ci(y)(0), 1e-14);
        EXPECT_NEAR(w.eval_f(y), std::abs(cE) + std::max(0.0, cI), 1e-13);
    }
}

TEST(RestorationSlackReset, RefusesWrongSizesAndUnmeasuredRows) {
    const TwoRowModel model;
    const Vec x0 = model.start_point();
    const RestorationModel w(model, x0, measure(model, x0));
    Vec y = w.start_point();
    const Vec ce = w.eval_ce(y);
    const Vec ci = w.eval_ci(y);
    Vec short_y = y.head(4);
    EXPECT_THROW(w.reset_slacks(short_y, ce, ci), std::invalid_argument);
    EXPECT_THROW(w.reset_slacks(y, Vec(2), ci), std::invalid_argument);
    Vec bad = ce;
    bad(0) = std::numeric_limits<double>::quiet_NaN();
    EXPECT_THROW(w.reset_slacks(y, bad, ci), std::invalid_argument);
}

// A FAR LINEAR ROW BESIDE A CURVED ONE -- HS99EXP's structure in two variables. x is boxed,
// q is free and enters the first row linearly, with a right-hand side far from the start:
//   min x^2   s.t.  cE1 = q - kW sin(x) - kB = 0,   x in [0, 1.5].
// The feasible set is a curve; reaching it takes |dq| ~ kB = 1e5 against a starting trust
// radius of 1. The elastic tier's steps reduce the violation by about the radius each, the
// funnel's h-type test wants 1% of the width, and the curvature of kW sin(x) is the phase's
// linearization error.
constexpr double kW = 4.0e3;
constexpr double kB = 1.0e5;
class FarRowModel : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return x(0) * x(0); }
    Vec eval_grad(const Vec &x) const override { return Vec{{2.0 * x(0), 0.0}}; }
    Vec eval_ce(const Vec &x) const override { return Vec{{x(1) - kW * std::sin(x(0)) - kB}}; }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &x, double obj_scale, const Vec &le, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = 2.0 * obj_scale + le(0) * kW * std::sin(x(0));
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &x) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 2);
        j.insert(0, 0) = -kW * std::cos(x(0));
        j.insert(0, 1) = 1.0;
        j.makeCompressed();
        return j;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    const Vec &lower() const override {
        static const Vec l{{0.0, -kInfBound}};
        return l;
    }
    const Vec &upper() const override {
        static const Vec u{{1.5, kInfBound}};
        return u;
    }
    Vec start_point() const override { return Vec{{0.5, 0.0}}; }
};

SqpResult solve_far(bool slack_reset, bool funnel_restoration) {
    const FarRowModel model;
    SqpOptions opts;
    opts.common.max_iterations = 300;
    opts.experimental.set<hven::experimental::SqpRestorationSlackReset>(slack_reset);
    opts.advanced.elastic_funnel_restoration = funnel_restoration;
    SqpSolver driver(opts);
    return driver.solve(hven::detail::problem_ref(model), model.start_point());
}

// THE SHIPPED DEFAULTS solve it: the elastic step that cannot pass the funnel's decrease
// requests restoration at once, and the phase reaches the curve. The optimum is x = 0, q = kB
// (sin(0) = 0).
TEST(RestorationSpeed, TheShippedDefaultsReachTheFarRow) {
    const SqpResult r = solve_far(false, true);
    ASSERT_EQ(r.status, SolveStatus::kOptimal) << "majors " << r.counters.major_iters;
    EXPECT_NEAR(r.x(0), 0.0, 1e-6);
    EXPECT_NEAR(r.x(1), kB, 1e-3);
    EXPECT_GE(r.counters.restoration_entries, 1);
    ::testing::Test::RecordProperty(
        "far_row", fmt::format("majors={} restoration={} entries={}", r.counters.major_iters,
                               r.counters.restoration_iters, r.counters.restoration_entries));
}

// EACH LEVER'S SHARE, measured on the same fixture: with both off the solve is the m8 one.
TEST(RestorationSpeed, EachLeverShortensTheWayToTheRow) {
    const SqpResult both = solve_far(true, true);
    const SqpResult none = solve_far(false, false);
    const SqpResult reset_only = solve_far(true, false);
    const SqpResult early_only = solve_far(false, true);
    ::testing::Test::RecordProperty(
        "arms", fmt::format("both {}/{} none {}/{} reset {}/{} early {}/{}",
                            static_cast<int>(both.status), both.counters.major_iters,
                            static_cast<int>(none.status), none.counters.major_iters,
                            static_cast<int>(reset_only.status), reset_only.counters.major_iters,
                            static_cast<int>(early_only.status), early_only.counters.major_iters));
    ASSERT_EQ(both.status, SolveStatus::kOptimal);
    const auto cost = [](const SqpResult &r) {
        return r.status == SolveStatus::kOptimal ? r.counters.major_iters
                                                 : std::numeric_limits<Index>::max();
    };
    EXPECT_LT(cost(both), cost(none));
    EXPECT_LE(cost(both), cost(reset_only));
    EXPECT_LE(cost(both), cost(early_only));
}

// THE SAME FAR ROW TWICE: two identical equality rows, so the equality basis drops one and the
// QP carries fewer rows than the model. The violation of its rows is not the funnel's h, and no
// request may rest on it: the trigger reads the violation over both rows, and with that it fires
// where the single row's does.
class DupFarRowModel : public FarRowModel {
  public:
    Index me() const override { return 2; }
    Vec eval_ce(const Vec &x) const override {
        const double c = x(1) - kW * std::sin(x(0)) - kB;
        return Vec{{c, c}};
    }
    SpMatRM eval_hess(const Vec &x, double obj_scale, const Vec &le, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = 2.0 * obj_scale + (le(0) + le(1)) * kW * std::sin(x(0));
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &x) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(2, 2);
        for (int r = 0; r < 2; ++r) {
            j.insert(r, 0) = -kW * std::cos(x(0));
            j.insert(r, 1) = 1.0;
        }
        j.makeCompressed();
        return j;
    }
};

SqpResult solve_model(const NlpModel &model, const Vec &x0, bool slack_reset,
                      bool funnel_restoration) {
    SqpOptions opts;
    opts.common.max_iterations = 300;
    opts.experimental.set<hven::experimental::SqpRestorationSlackReset>(slack_reset);
    opts.advanced.elastic_funnel_restoration = funnel_restoration;
    SqpSolver driver(opts);
    return driver.solve(hven::detail::problem_ref(model), x0);
}

/// The radius of the history row before the first that asks for restoration.
double radius_before_restoration(const SqpResult &r) {
    for (std::size_t k = 1; k < r.history.size(); ++k) {
        if (r.history[k].sqp->verdict == hven::StepVerdict::kRestore) {
            return r.history[k - 1].sqp->trust_radius;
        }
    }
    return std::numeric_limits<double>::quiet_NaN();
}

TEST(ElasticFunnelRestorationIntegration, ARowThatTheEqualityBasisDropsCountsForTheTrigger) {
    const DupFarRowModel model;
    const SqpResult on = solve_model(model, model.start_point(), false, true);
    const SqpResult off = solve_model(model, model.start_point(), false, false);
    ASSERT_TRUE(on.equality_basis.computed);
    ASSERT_EQ(on.equality_basis.dropped_rows.size(), 1u) << "the basis must be reduced";
    EXPECT_EQ(on.status, SolveStatus::kOptimal);
    EXPECT_EQ(on.status, off.status);
    EXPECT_NEAR(on.x(0), off.x(0), 1e-6);
    EXPECT_NEAR(on.x(1), off.x(1), 1e-3);
    EXPECT_EQ(on.counters.restoration_entries, off.counters.restoration_entries);
    EXPECT_EQ(on.counters.rejected_steps, 0);
    EXPECT_GT(off.counters.rejected_steps, on.counters.rejected_steps);
    // Without the lever the walk shrinks the radius until the fall of the kept row, which is the
    // radius here, is under the feasibility tolerance, and restoration starts only then. With it
    // the request comes at once.
    EXPECT_LE(radius_before_restoration(off), 1e-5 * off.history.front().sqp->trust_radius);
    EXPECT_GT(radius_before_restoration(on), 1e-5 * on.history.front().sqp->trust_radius);
    EXPECT_LT(on.counters.major_iters, off.counters.major_iters);
}

// DEPENDENT ROWS FAR FROM THE START. Every row is a multiple of one function of x1:
//   min 1/2 x0^2 + x0 - slope x1  s.t.  c = 0,  2 c = 0,  -weight c <= 0,
//   c(x1) = x1 - far - bend max(0, x1 - 10)^2,  from 0.
// The equality basis keeps one of the two equalities, the funnel measures all three rows: at a
// point with c < 0 its h is (3 + weight) |c|, and the rows of the subproblem have at least one
// |c| less.
class DependentFarRows final : public NlpModel {
  public:
    DependentFarRows(double far, double slope, double bend, double weight)
        : far_(far), slope_(slope), bend_(bend), weight_(weight) {}
    Index n() const override { return 2; }
    Index me() const override { return 2; }
    Index mi() const override { return 1; }
    double eval_f(const Vec &x) const override { return 0.5 * x(0) * x(0) + x(0) - slope_ * x(1); }
    Vec eval_grad(const Vec &x) const override { return Vec{{x(0) + 1.0, -slope_}}; }
    Vec eval_ce(const Vec &x) const override { return Vec{{row(x), 2.0 * row(x)}}; }
    Vec eval_ci(const Vec &x) const override { return Vec{{-weight_ * row(x)}}; }
    SpMatRM eval_hess(const Vec &x, double obj_scale, const Vec &le, const Vec &li) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale;
        h.insert(1, 1) = x(1) > 10.0 ? -2.0 * bend_ * (le(0) + 2.0 * le(1) - weight_ * li(0)) : 0.0;
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &x) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(2, 2);
        j.insert(0, 1) = slope_of_row(x);
        j.insert(1, 1) = 2.0 * slope_of_row(x);
        j.makeCompressed();
        return j;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &x) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 2);
        j.insert(0, 1) = -weight_ * slope_of_row(x);
        j.makeCompressed();
        return j;
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -kInfBound);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, kInfBound);
        return u;
    }
    Vec start_point() const override { return Vec::Zero(2); }

  private:
    double beyond(const Vec &x) const { return std::max(0.0, x(1) - 10.0); }
    double row(const Vec &x) const { return x(1) - far_ - bend_ * beyond(x) * beyond(x); }
    double slope_of_row(const Vec &x) const { return 1.0 - 2.0 * bend_ * beyond(x); }
    double far_, slope_, bend_, weight_;
};

#if defined(HVEN_HAS_QP_KERNEL)
const std::vector<bool> kEngines{false, true};
#else
const std::vector<bool> kEngines{false};
#endif

SqpResult solve_dependent(const DependentFarRows &model, bool on_kernel, double radius) {
    SqpOptions opts;
    opts.common.verbosity = Verbosity::kSilent;
    opts.trust_region_initial = radius;
    SqpSolver solver(opts);
    if (on_kernel) {
        hven::detail::SqpSolverAccess::impl(solver).use_active_set_kernel(true, false);
    }
    return solver.solve(hven::detail::problem_ref(model), model.start_point());
}

// The verdict of the first step that is not taken, and the row it stands in.
std::pair<std::size_t, std::optional<hven::StepVerdict>> first_not_taken(const SqpResult &r) {
    for (std::size_t k = 0; k < r.history.size(); ++k) {
        const auto &row = r.history[k];
        if (row.sqp && row.sqp->verdict &&
            (*row.sqp->verdict == hven::StepVerdict::kReject ||
             *row.sqp->verdict == hven::StepVerdict::kRestore)) {
            return {k, row.sqp->verdict};
        }
    }
    return {r.history.size(), std::nullopt};
}

// Rows without a bend, 1e5 away, radius 1. When the funnel has closed in on h, a step of length 1
// does not pass, and none of a smaller radius does: the first refused step asks for restoration.
// The rows of the subproblem alone have at most three quarters of h, far inside the funnel: read
// over them the step would not ask.
TEST(ElasticFunnelRestorationIntegration, OnAReducedBasisTheStepIsReadOverAllRows) {
    const DependentFarRows model(1e5, 0.0, 0.0, 1.0);
    for (const bool on_kernel : kEngines) {
        SCOPED_TRACE(on_kernel ? "kernel" : "walk");
        const SqpResult r = solve_dependent(model, on_kernel, 1.0);
        ASSERT_EQ(r.equality_basis.dropped_rows.size(), 1u) << "the basis must be reduced";
        EXPECT_EQ(r.status, SolveStatus::kOptimal);
        EXPECT_NEAR(r.x(0), -1.0, 1e-6);
        EXPECT_NEAR(r.x(1), 1e5, 1e-3);
        EXPECT_EQ(r.counters.restoration_entries, 1);
        EXPECT_EQ(first_not_taken(r).second, hven::StepVerdict::kRestore)
            << "a smaller radius was tried";
    }
}

// Rows 1000 away that bend beyond x1 = 10. The radius doubles from 5/32 to 5, which takes x1 to
// 10 - 5/32. By then the funnel has closed in to 0.7 percent above h, so a step has to lower h by
// 0.3 percent. The next one has length 10 and lowers the linearized rows by 1 percent, which would
// pass; the bend takes the gain away. That is no reason for a restoration: the step is
// refused, and the next radius is 5. Each set of rows is once nearly all of h.
TEST(ElasticFunnelRestorationIntegration, OnAReducedBasisAStepWhoseLinearRowsPassIsOnlyRefused) {
    for (const double weight : {0.01, 100.0}) {
        const DependentFarRows model(1000.0, 1e-3, 0.1, weight);
        for (const bool on_kernel : kEngines) {
            SCOPED_TRACE(on_kernel ? "kernel" : "walk");
            SCOPED_TRACE(weight);
            const SqpResult r = solve_dependent(model, on_kernel, 5.0 / 32.0);
            ASSERT_EQ(r.equality_basis.dropped_rows.size(), 1u) << "the basis must be reduced";
            const auto [k, verdict] = first_not_taken(r);
            ASSERT_TRUE(verdict.has_value());
            ASSERT_EQ(r.history[k].sqp->trust_radius, 5.0)
                << "the radius after the step across the bend";
            EXPECT_EQ(*verdict, hven::StepVerdict::kReject);
        }
    }
}

// At 0 the rows are c = -1000, 2 c = -2000 and -c = 1000. A step that is not finite has no
// violation: an infinite one would be a reason to ask for restoration.
TEST(ElasticFunnelRestorationTrigger, AStepThatIsNotFiniteHasNoViolation) {
    using hven::detail::linearized_violation_all_rows;
    const NlpEval ev = measure(DependentFarRows(1000.0, 0.0, 0.0, 1.0), Vec::Zero(2));
    EXPECT_EQ(linearized_violation_all_rows(ev, Vec{{0.0, 0.0}}), 4000.0);
    EXPECT_EQ(linearized_violation_all_rows(ev, Vec{{7.0, 400.0}}), 2400.0);
    EXPECT_EQ(linearized_violation_all_rows(ev, Vec{{0.0, 1001.0}}), 3.0);
    const double inf = std::numeric_limits<double>::infinity();
    for (const double bad : {inf, -inf, std::numeric_limits<double>::quiet_NaN()}) {
        EXPECT_EQ(linearized_violation_all_rows(ev, Vec{{0.0, bad}}), std::nullopt);
        EXPECT_EQ(linearized_violation_all_rows(ev, Vec{{bad, 0.0}}), std::nullopt);
    }
    EXPECT_EQ(linearized_violation_all_rows(ev, Vec{{1.0}}), std::nullopt);
}

TEST(ElasticFunnelRestorationIntegration, AFeasibleStartNeverRestores) {
    const FarRowModel model;
    const Vec x0{{0.0, kB}}; // cE = kB - 0 - kB = 0, the optimum
    const SqpResult on = solve_model(model, x0, false, true);
    const SqpResult off = solve_model(model, x0, false, false);
    EXPECT_EQ(on.status, SolveStatus::kOptimal);
    EXPECT_EQ(on.counters.restoration_entries, 0);
    EXPECT_EQ(on.counters.major_iters, off.counters.major_iters);
}

// A CURVED ROW THE PHASE MUST WALK ALONG: min (x - s)^2  s.t.  a (x^2 - 100) = 0. The row's
// root is x = 10; from x = s the Newton step is long and the row's linearization error over it
// (a d^2) is far above the phase funnel's absolute ceiling, so the phase's trials are refused by
// the ceiling until the slack reset judges them by the parent violation.
struct SquareRowModel : public NlpModel {
    SquareRowModel(double a_, double s_) : a(a_), s(s_) {}
    double a, s;
    Index n() const override { return 1; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return (x(0) - s) * (x(0) - s); }
    Vec eval_grad(const Vec &x) const override { return Vec{{2.0 * (x(0) - s)}}; }
    Vec eval_ce(const Vec &x) const override { return Vec{{a * (x(0) * x(0) - 100.0)}}; }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &le, const Vec &) const override {
        SpMatRM h(1, 1);
        h.insert(0, 0) = 2.0 * obj_scale + 2.0 * a * le(0);
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &x) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 1);
        j.insert(0, 0) = 2.0 * a * x(0);
        j.makeCompressed();
        return j;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 1);
    }
    const Vec &lower() const override {
        static const Vec l{{-kInfBound}};
        return l;
    }
    const Vec &upper() const override {
        static const Vec u{{kInfBound}};
        return u;
    }
    Vec start_point() const override { return Vec{{s}}; }
};

// THE RESET BLOCK IS EXERCISED (deleting it makes the two arms identical and this fail). From
// x = 1000 the Newton step is ~500 long against a linearization error a d^2 = 5e6: every phase
// trial is a ceiling refusal, and with the reset the phase judges them by the parent violation
// and finishes in about half the phase iterations (19 against 37 measured), same majors.
TEST(RestorationSlackReset, ShortensThePhaseOnACurvedRow) {
    const SquareRowModel model(20.0, 1000.0);
    const SqpResult on = solve_model(model, model.start_point(), true, true);
    const SqpResult off = solve_model(model, model.start_point(), false, true);
    ASSERT_EQ(on.status, SolveStatus::kOptimal);
    ASSERT_EQ(off.status, SolveStatus::kOptimal);
    EXPECT_NEAR(on.x(0), 10.0, 1e-6);
    EXPECT_LT(on.counters.restoration_iters, off.counters.restoration_iters);
    ::testing::Test::RecordProperty(
        "reset", fmt::format("on maj{} ri{} ev{} off maj{} ri{} ev{}", on.counters.major_iters,
                             on.counters.restoration_iters, on.counters.diagnostics.evals_values,
                             off.counters.major_iters, off.counters.restoration_iters,
                             off.counters.diagnostics.evals_values));
}

// THE F1 COUNTEREXAMPLE FAMILY (review of the first guarded trigger): min slope * x s.t.
// x = dist. With slope above the penalty cap (kElasticRhoMax = 1e8) every rung of the elastic
// ladder answers x = -radius: flat in the weight, so "exhausted" by the ladder's own evidence,
// yet the step is NOT the linearized-violation minimizer and a smaller radius gives a step the
// funnel accepts. A trigger that fires there may meet a restoration entry the entry rule refuses
// (right after a resume) and end the solve kNumericalError where shrinking succeeds. The trigger
// is gated on the entry rule, so the lever ON must never end worse than OFF.
struct SteepLinearRowModel : public NlpModel {
    SteepLinearRowModel(double slope_, double dist_) : slope(slope_), dist(dist_) {}
    double slope, dist;
    Index n() const override { return 1; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return slope * x(0); }
    Vec eval_grad(const Vec &) const override { return Vec{{slope}}; }
    Vec eval_ce(const Vec &x) const override { return Vec{{x(0) - dist}}; }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double, const Vec &, const Vec &) const override {
        SpMatRM h(1, 1);
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 1);
        j.insert(0, 0) = 1.0;
        j.makeCompressed();
        return j;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 1);
    }
    const Vec &lower() const override {
        static const Vec l{{-kInfBound}};
        return l;
    }
    const Vec &upper() const override {
        static const Vec u{{kInfBound}};
        return u;
    }
    Vec start_point() const override { return Vec{{0.0}}; }
};

SqpResult solve_steep(const NlpModel &model, bool lever, double resume_reduction, double radius) {
    SqpOptions opts;
    opts.common.max_iterations = 300;
    opts.trust_region_initial = radius;
    opts.advanced.restoration_resume_reduction = resume_reduction;
    opts.advanced.elastic_funnel_restoration = lever;
    SqpSolver driver(opts);
    return driver.solve(hven::detail::problem_ref(model), model.start_point());
}

// The same far row as FarRowModel with a steep objective on the free variable: the elastic
// ladder's every rung moves q the wrong way (slope above kElasticRhoMax).
class SteepFarRowModel : public FarRowModel {
  public:
    explicit SteepFarRowModel(double slope) : slope_(slope) {}
    double eval_f(const Vec &x) const override { return x(0) * x(0) + slope_ * x(1); }
    Vec eval_grad(const Vec &x) const override { return Vec{{2.0 * x(0), slope_}}; }

  private:
    double slope_;
};

// WHAT THE TRIGGER MAY NOT DO: end a solve worse than the shrink route. Driven here over the
// F1 family, the resume fraction (a resume before feasibility leaves the next elastic refusal
// right after a resume, where the entry rule refuses a request) and the starting radius. The
// scan RECORDS every cell; the assertion is the invariant, one-sided: lever ON never ends
// kNumericalError where OFF does not, and never loses an OFF solve.
TEST(ElasticFunnelRestorationIntegration, NeverEndsWorseThanTheShrinkRouteOnTheSteepRowFamily) {
    int cells = 0;
    int on_entries_more = 0;
    int on_ne = 0;
    int off_ne = 0;
    const double resumes[] = {0.1, 0.5, 0.9, 0.99};
    const double radii[] = {1.0, 1e3, 1e6};
    const auto check = [&](const char *tag, const NlpModel &model, double resume, double radius) {
        const SqpResult on = solve_steep(model, true, resume, radius);
        const SqpResult off = solve_steep(model, false, resume, radius);
        ++cells;
        on_ne += on.status == SolveStatus::kNumericalError;
        off_ne += off.status == SolveStatus::kNumericalError;
        on_entries_more += on.counters.restoration_entries > off.counters.restoration_entries;
        std::fprintf(stderr,
                     "STEEP %s resume %g radius %g: on %d maj %d ent %d | off %d maj %d ent %d\n",
                     tag, resume, radius, static_cast<int>(on.status),
                     static_cast<int>(on.counters.major_iters),
                     static_cast<int>(on.counters.restoration_entries),
                     static_cast<int>(off.status), static_cast<int>(off.counters.major_iters),
                     static_cast<int>(off.counters.restoration_entries));
        if (on.status == SolveStatus::kNumericalError) {
            EXPECT_EQ(off.status, SolveStatus::kNumericalError)
                << tag << ": lever ON ended kNumericalError where OFF did not";
        }
        if (off.status == SolveStatus::kOptimal) {
            EXPECT_EQ(on.status, SolveStatus::kOptimal) << tag;
        }
    };
    for (const double resume : resumes) {
        for (const double radius : radii) {
            check("lin2e8_1e8", SteepLinearRowModel(2e8, 1e8), resume, radius);
            check("lin2e8_1e10", SteepLinearRowModel(2e8, 1e10), resume, radius);
            check("far2e8", SteepFarRowModel(2e8), resume, radius);
        }
    }
    std::fprintf(stderr,
                 "STEEP cells %d on_numerical_error %d off_numerical_error %d on_more_entries %d\n",
                 cells, on_ne, off_ne, on_entries_more);
    ::testing::Test::RecordProperty("steep_scan",
                                    fmt::format("cells {} on_ne {} off_ne {} on_more_entries {}",
                                                cells, on_ne, off_ne, on_entries_more));
}

// ---------------------------------------------------------------------------------------------
// THE ELASTIC FUNNEL RESTORATION'S TRIGGER (elastic_step_requests_restoration).

// One firing configuration; each test below changes exactly one argument.
bool fires(double h_lin, double width = 100.0, double h_old = 1e4, bool weight_exhausted = true,
           bool may_restore = true, bool lever = true, bool elastic = true, bool decrease = true,
           std::optional<double> h_lin_override = std::nullopt, bool use_override = false,
           bool entry_admissible = true) {
    return hven::detail::elastic_step_requests_restoration(
        lever, may_restore, entry_admissible, elastic, weight_exhausted, decrease, h_old > 1e-6,
        use_override ? h_lin_override : std::optional<double>(h_lin), width);
}

TEST(ElasticFunnelRestorationTrigger, BoundaryIsStrictlyBetaTimesTheWidth) {
    const double width = 100.0;
    const double edge = hven::detail::kFunnelBeta * width;
    EXPECT_TRUE(fires(std::nextafter(edge, 1e300), width)) << "just above the boundary fires";
    EXPECT_TRUE(fires(edge * (1.0 + 1e-9), width));
    EXPECT_FALSE(fires(edge, width)) << "at the boundary it does not (the step can pass (12))";
    EXPECT_FALSE(fires(edge * (1.0 - 1e-9), width)) << "just below the boundary does not fire";
    EXPECT_FALSE(fires(std::nextafter(edge, 0.0), width));
}

TEST(ElasticFunnelRestorationTrigger, DoesNotFireAtAFeasibleIterate) {
    // h_old at or below feasibility_tol (1e-6 in `fires`): there is nothing to restore.
    EXPECT_FALSE(fires(1e4, 100.0, /*h_old=*/1e-6));
    EXPECT_FALSE(fires(1e4, 100.0, /*h_old=*/0.0));
    EXPECT_FALSE(fires(1e4, 100.0, /*h_old=*/1e-9));
    EXPECT_TRUE(fires(1e4, 100.0, /*h_old=*/std::nextafter(1e-6, 1.0)));
}

TEST(ElasticFunnelRestorationTrigger, DoesNotFireWhileThePenaltyCouldStillRise) {
    EXPECT_FALSE(fires(1e4, 100.0, 1e4, /*weight_exhausted=*/false));
    EXPECT_TRUE(fires(1e4, 100.0, 1e4, /*weight_exhausted=*/true));
}

TEST(ElasticFunnelRestorationTrigger, EveryOtherConjunctIsNecessary) {
    EXPECT_TRUE(fires(1e4));
    EXPECT_FALSE(fires(1e4, 100.0, 1e4, true, /*may_restore=*/false)) << "restoration sub-driver";
    EXPECT_FALSE(fires(1e4, 100.0, 1e4, true, true, /*lever=*/false));
    EXPECT_FALSE(fires(1e4, 100.0, 1e4, true, true, true, /*elastic=*/false));
    EXPECT_FALSE(fires(1e4, 100.0, 1e4, true, true, true, true, /*decrease=*/false));
    // nullopt h_lin is a non-finite step: no number of the funnel's own problem, no trigger.
    EXPECT_FALSE(fires(0.0, 100.0, 1e4, true, true, true, true, true, std::nullopt, true));
    EXPECT_FALSE(fires(1e4, 100.0, 1e4, true, true, true, true, true, std::nullopt, false,
                       /*entry_admissible=*/false))
        << "an entry the restoration entry rule would refuse";
}

// THE ENTRY RULE (restoration_entry_admissible), the one predicate `enter_restoration` and the
// trigger share: each condition is necessary.
TEST(RestorationEntryRule, EachConditionIsNecessary) {
    using hven::detail::restoration_entry_admissible;
    // First request: serviced whatever the accepted-step counts say (cap permitting).
    EXPECT_TRUE(restoration_entry_admissible(0, 10, 0, 0));
    EXPECT_TRUE(restoration_entry_admissible(0, 1, 0, 5)) << "entries == 0 needs no accepted step";
    // The cap: at entries == max, refused even with accepted steps since the resume.
    EXPECT_TRUE(restoration_entry_admissible(9, 10, 7, 3));
    EXPECT_FALSE(restoration_entry_admissible(10, 10, 7, 3));
    EXPECT_FALSE(restoration_entry_admissible(11, 10, 7, 3));
    EXPECT_FALSE(restoration_entry_admissible(0, 0, 0, 0)) << "a cap of 0 admits nothing";
    // A later request needs a step accepted since the resume (strictly).
    EXPECT_TRUE(restoration_entry_admissible(1, 10, 4, 3));
    EXPECT_FALSE(restoration_entry_admissible(1, 10, 3, 3)) << "nothing accepted since the resume";
    EXPECT_FALSE(restoration_entry_admissible(1, 10, 2, 3));
}

// ---------------------------------------------------------------------------------------------
// THE LADDER'S EVIDENCE (ElasticLadderReport::weight_exhausted).

// min g p + p^2/2   s.t.  p = 5,  |p| <= window (the elastic box). The relaxed row's violation is
// 5 - p. With g = 0 and window 1 the least violation is 4 at p = 1 for every penalty >= 1.
hven::detail::QpProblem one_row_qp(double g) {
    hven::detail::QpProblem qp;
    qp.H = SpMatRM(1, 1);
    qp.H.insert(0, 0) = 1.0;
    qp.H.makeCompressed();
    qp.g = Vec::Constant(1, g);
    qp.Ae = SpMatRM(1, 1);
    qp.Ae.insert(0, 0) = 1.0;
    qp.Ae.makeCompressed();
    qp.be = Vec::Constant(1, 5.0);
    qp.Ai = SpMatRM(0, 1);
    qp.bi = Vec(0);
    qp.lower = Vec::Constant(1, -1e6);
    qp.upper = Vec::Constant(1, 1e6);
    return qp;
}

hven::detail::ElasticLadderReport run_ladder(const hven::detail::QpProblem &qp, double window,
                                             bool early_exit = false) {
    SqpOptions opts;
    opts.advanced.elastic_ladder_early_exit = early_exit;
    hven::detail::QpEngine engine(opts.qp, 0, hven::linear::DensePolicy::kNever,
                                  hven::detail::QpExperimental{});
    SqpCounters counters;
    return hven::detail::run_elastic_ladder(engine, qp, hven::detail::ElasticSeedSource{}, window,
                                            opts, counters);
}

TEST(ElasticLadderWeightEvidence, AClimbToTheCapWithNothingGainedIsExhausted) {
    // The relaxation cannot close inside the radius (violation 4 at best) and the penalty is
    // past the point where it matters: every rung from the first returns the same p = 1.
    const auto r = run_ladder(one_row_qp(0.0), 1.0);
    ASSERT_EQ(r.qp_status, hven::QpStatus::kOptimal);
    EXPECT_FALSE(r.closed);
    EXPECT_DOUBLE_EQ(r.rho_final, hven::detail::kElasticRhoMax);
    EXPECT_NEAR(r.slack_l1, 4.0, 1e-6);
    EXPECT_TRUE(r.weight_exhausted);
}

// THE STALL EARLY-EXIT IS NOT EVIDENCE. With g = 5e7 the minimizer is p = -1 at rho = 100 and at
// rho = 1000 (two equal rungs, so the early exit fires before the cap), yet p = +1 -- a
// lower violation -- at the cap. Two equal rungs do not say a higher weight cannot help.
TEST(ElasticLadderWeightEvidence, TheStallEarlyExitBeforeTheCapIsNotExhausted) {
    const auto r = run_ladder(one_row_qp(5e7), 1.0, /*early_exit=*/true);
    ASSERT_EQ(r.qp_status, hven::QpStatus::kOptimal);
    EXPECT_LT(r.rho_final, hven::detail::kElasticRhoMax) << "the early exit fired";
    EXPECT_FALSE(r.weight_exhausted);
    // And the same fixture without the early exit climbs to the cap and finds the lower-violation
    // step the early exit stopped short of (p = +1, violation 4): the weight still helped.
    const auto full = run_ladder(one_row_qp(5e7), 1.0, /*early_exit=*/false);
    ASSERT_EQ(full.qp_status, hven::QpStatus::kOptimal);
    EXPECT_DOUBLE_EQ(full.rho_final, hven::detail::kElasticRhoMax);
    EXPECT_LT(full.slack_l1 + 0.5, r.slack_l1) << "the early exit's step is the worse one";
    EXPECT_FALSE(full.weight_exhausted);
    // A flat ladder with the early exit on still stops early and is not exhausted: only a final
    // rung AT the cap counts.
    const auto flat = run_ladder(one_row_qp(0.0), 1.0, /*early_exit=*/true);
    ASSERT_EQ(flat.qp_status, hven::QpStatus::kOptimal);
    EXPECT_LT(flat.rho_final, hven::detail::kElasticRhoMax);
    EXPECT_FALSE(flat.weight_exhausted);
}

// THE CAP RUNG'S TEST (elastic_weight_gain_exhausted): the gain must satisfy |gain| <= rel *
// max(1, bound) -- flat within tolerance, SYMMETRIC, so the sign of rounding noise cannot decide.
// Four edges: +tol and -tol each exhaust and just past either does not; NaN never does; no
// predecessor always does.
TEST(ElasticLadderWeightEvidence, TheGainTestHasBothEdges) {
    using hven::detail::elastic_weight_gain_exhausted;
    using hven::detail::kElasticWeightGainRel;
    EXPECT_TRUE(elastic_weight_gain_exhausted(false, 0.0, 7.0)) << "no earlier rung";
    EXPECT_TRUE(elastic_weight_gain_exhausted(true, 4.0, 4.0)) << "no gain at all";
    // The edges are probed a hair either side of the tolerance (an exact-edge probe would test
    // the rounding of the subtraction, which is the thing the symmetric test exists to ignore).
    const double tol = kElasticWeightGainRel * 4.0;
    EXPECT_TRUE(elastic_weight_gain_exhausted(true, 4.0 + 0.5 * tol, 4.0));
    EXPECT_TRUE(elastic_weight_gain_exhausted(true, 4.0 + tol * (1.0 - 1e-6), 4.0))
        << "just inside the positive edge";
    EXPECT_FALSE(elastic_weight_gain_exhausted(true, 4.0 + tol * (1.0 + 1e-6), 4.0))
        << "just past the positive edge: a real gain";
    // The negative side mirrors it: rounding-level worsening is flat; a real worsening is not.
    EXPECT_TRUE(elastic_weight_gain_exhausted(true, 4.0 - 1e-9, 4.0)) << "rounding-level worsening";
    EXPECT_TRUE(elastic_weight_gain_exhausted(true, 4.0 - 0.5 * tol, 4.0));
    EXPECT_TRUE(elastic_weight_gain_exhausted(true, 4.0 - tol * (1.0 - 1e-6), 4.0))
        << "just inside the negative edge";
    EXPECT_FALSE(elastic_weight_gain_exhausted(true, 4.0 - tol * (1.0 + 1e-6), 4.0))
        << "just past the negative edge: a real worsening";
    // HS99EXP, major 8, as measured (Release and Debug): bound 1066558.6, gain -4.2e-8 -- flat.
    EXPECT_TRUE(elastic_weight_gain_exhausted(true, 1066558.5989279444, 1066558.598927987));
    EXPECT_TRUE(elastic_weight_gain_exhausted(true, 1066558.598927987, 1066558.5989279444));
    EXPECT_FALSE(elastic_weight_gain_exhausted(true, 1.0, 9.0)) << "the bound worsened a lot";
    EXPECT_FALSE(
        elastic_weight_gain_exhausted(true, std::numeric_limits<double>::quiet_NaN(), 4.0));
    EXPECT_FALSE(
        elastic_weight_gain_exhausted(true, 4.0, std::numeric_limits<double>::quiet_NaN()));
    // Relative to max(1, bound): a tiny bound uses an absolute scale of 1.
    EXPECT_TRUE(elastic_weight_gain_exhausted(true, 0.5 * kElasticWeightGainRel, 0.0));
}

TEST(ElasticLadderWeightEvidence, ALadderThatClosesIsNotExhausted) {
    // Window 10 holds the root p = 5: the ladder shuts below the cap.
    const auto r = run_ladder(one_row_qp(0.0), 10.0);
    ASSERT_EQ(r.qp_status, hven::QpStatus::kOptimal);
    EXPECT_TRUE(r.closed);
    EXPECT_LT(r.rho_final, hven::detail::kElasticRhoMax);
    EXPECT_FALSE(r.weight_exhausted);
}

TEST(ElasticLadderWeightEvidence, TheLastIncreaseStillBuyingViolationIsNotExhausted) {
    // g = 5e7 pushes p to -1 (violation 6) until the penalty passes it: at rho = 1e7 the
    // minimizer is p = -1, at the cap rho = 1e8 it is p = 1 (violation 4). The step AT THE CAP
    // is not the one the weight has finished with, so the trigger must not read it as the minimum.
    const auto r = run_ladder(one_row_qp(5e7), 1.0);
    ASSERT_EQ(r.qp_status, hven::QpStatus::kOptimal);
    EXPECT_DOUBLE_EQ(r.rho_final, hven::detail::kElasticRhoMax);
    EXPECT_FALSE(r.weight_exhausted) << "slack_l1 " << r.slack_l1;
}

// ---------------------------------------------------------------------------------------------
// THE SLACK RESET'S ACCEPTANCE reads the PARENT violation.

TEST(RestorationSlackReset, RefusesATrialWhoseWrapperObjectiveFallsButParentViolationRises) {
    const TwoRowModel model;
    const Vec xa = model.start_point(); // cE = 12 + 3 - 2 = 13, cI = 6 - 12 = -6
    const RestorationModel w(model, xa, measure(model, xa));
    // The current phase iterate: a point with a small parent violation but slacks far from their
    // closed form (so the wrapper's rows are violated and its objective is large).
    const Vec xo{{0.8, 0.1}}; // cE = 1.92 + 0.1 - 2 = 0.02
    Vec y_old(5);
    y_old << xo(0), xo(1), 9.0, 9.0, 9.0;
    // The trial: a point with a LARGER parent violation, its slacks at the closed form.
    const Vec xn{{1.5, 0.5}}; // cE = 6.75 + 0.5 - 2 = 5.25
    Vec y_new(5);
    y_new << xn(0), xn(1), 0.0, 0.0, 0.0;
    w.reset_slacks(y_new, w.eval_ce(y_new), w.eval_ci(y_new));

    const double f_old = w.eval_f(y_old);
    const double f_new = w.eval_f(y_new);
    const double h_old = w.original_violation_l1(y_old, w.eval_ce(y_old), w.eval_ci(y_old));
    const double h_new = w.original_violation_l1(y_new, w.eval_ce(y_new), w.eval_ci(y_new));
    ASSERT_LT(f_new, f_old) << "the wrapper objective falls";
    ASSERT_GT(h_new, h_old) << "while the parent violation rises";
    EXPECT_FALSE(hven::detail::slack_reset_admits(true, h_old, h_new));
    EXPECT_FALSE(hven::detail::slack_reset_admits(false, h_new, h_old)) << "not judged acceptable";
    EXPECT_TRUE(hven::detail::slack_reset_admits(true, h_new, h_old));
    EXPECT_FALSE(hven::detail::slack_reset_admits(true, h_old, h_old)) << "strictly lower";
    EXPECT_FALSE(
        hven::detail::slack_reset_admits(true, h_old, std::numeric_limits<double>::quiet_NaN()));
}

} // namespace

HVEN_SUPPRESS_DEPRECATED_END
