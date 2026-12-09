// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The 2026-12 restoration-speed changes (docs/notes/2026-12-restoration-speed.md):
//   - the phase's slack reset (SqpAdvancedOptions::restoration_slack_reset,
//     RestorationModel::reset_slacks);
//   - the elastic step's funnel restoration (SqpAdvancedOptions::elastic_funnel_restoration).

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

#include <Eigen/SparseCore>
#include <fmt/format.h>
#include <gtest/gtest.h>

#include <hven/core/compiler.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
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
    opts.advanced.restoration_slack_reset = slack_reset;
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

} // namespace

HVEN_SUPPRESS_DEPRECATED_END
