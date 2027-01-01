// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_column_scaling.cpp — the column (variable) layer of problem
// scaling (detail/sqp/column_scaling.h, SqpOptions::column_scaling) and the
// caller-unit feasibility guard it brought into the convergence test.
//
//   (a) THE RULE: Ruiz's column half, power-of-two factors, the clamp, the gate,
//       the no-data and non-finite cases, the size refusal.
//   (b) THE SCALED MODEL: every evaluation is the caller's reparametrized, and its
//       refusals.
//   (c) THE OPTION: the shipped default is kOff, validation, the dump lines.
//   (d) THE DRIVER: a badly column-scaled fit solves under kAuto and kAlways and
//       reports in the caller's units against an independent measurement (an
//       inequality row too); below the gate kAuto is the kOff solve plus the rule's
//       one counted probe; the scaled solve is the kOff solve of the scaled model,
//       its z mapped on every status (restoration's own price included); the rule
//       reads the point the solve stands on; the trace, the result and the ledger
//       agree; iteration events at depth 0 and 1 carry the caller's x and z; the
//       warm start crosses both ways, natively and as a payload, without a hot
//       factorization.
//   (e) THE GUARD: a row the row layer shrank, and a box violation a column factor
//       hid, are each refused as a convergence and the solve goes on to a point
//       that is feasible in the caller's units.

#include <cmath>
#include <cstdio>
#include <limits>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/errors.h>
#include <hven/core/ledger.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/model/problem_scaling.h>
#include <hven/detail/solver/declared_diagnostics.h>
#include <hven/detail/solver/result_access.h>
#include <hven/detail/sqp/column_scaling.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/detail/warmstart/sqp_warm_access.h>
#include <hven/detail/warmstart/warm_start_access.h>
#include <hven/trace/trace.h>

#include "model/support/hs_problems.h"
#include "support/build_fp_mode.h"
#include "support/sqp_walk.h"

namespace {

using hven::detail::SqpWarmAccess;
using hven::test_support::with_sqp_walk;
} // namespace

namespace {
using hven::detail::WarmStartAccess;
} // namespace

namespace hven {
namespace {

using detail::ColumnScaledModel;
using detail::ColumnScaling;
using detail::ColumnScalingRule;
using detail::compute_column_scaling;

SpMatRM dense_to_sparse(Index rows, Index cols, const std::vector<double> &v) {
    SpMatRM m(rows, cols);
    for (Index i = 0; i < rows; ++i) {
        for (Index j = 0; j < cols; ++j) {
            const double a = v[static_cast<std::size_t>(i * cols + j)];
            if (a != 0.0) {
                m.insert(i, j) = a;
            }
        }
    }
    m.makeCompressed();
    return m;
}

// The column layer off: the shipped default, spelled out so the comparisons below do
// not depend on it.
SqpOptions off_options() {
    SqpOptions o;
    o.column_scaling = SqpColumnScaling::kOff;
    return o;
}

// kAuto's gate for the driver fixtures: below their spreads (2^16 for the fit), which
// the shipped 2^26 is not -- these tests exercise the mechanism, not the default.
constexpr double kFixtureGate = 1e3;

bool is_power_of_two(double v) {
    int e = 0;
    return std::frexp(v, &e) == 0.5;
}

// ===========================================================================
// THE FIT MODEL: SAWPATH's shape in miniature. A quadratic p(t) = a0 + a1 t + a2 t^2
// is pinned to three values p_j at t = 0, 100, 200 by three LINEAR equalities whose
// Vandermonde columns span four orders (1 .. 4e4), and the p_j are fitted to y in
// least squares. Three points and three coefficients: the optimum is unique,
// p = y (f* = 0) and a the interpolating coefficients, (1, 0.0225, -1.25e-4).
// Variables: (a0, a1, a2, p0, p1, p2).
// ===========================================================================
class PolyFitModel : public NlpModel {
  public:
    PolyFitModel() = default;
    /// With p1 capped at @p p1_cap below y1 = 2 the cap is active at the optimum and
    /// carries a nonzero bound price.
    explicit PolyFitModel(double p1_cap) { upper_(4) = p1_cap; }
    Index n() const override { return 6; }
    Index me() const override { return 3; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override {
        double f = 0.0;
        for (int j = 0; j < 3; ++j) {
            f += 0.5 * (x(3 + j) - y_[j]) * (x(3 + j) - y_[j]);
        }
        return f;
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g = Vec::Zero(6);
        for (int j = 0; j < 3; ++j) {
            g(3 + j) = x(3 + j) - y_[j];
        }
        return g;
    }
    Vec eval_ce(const Vec &x) const override {
        Vec c(3);
        for (int j = 0; j < 3; ++j) {
            c(j) = x(3 + j) - (x(0) + x(1) * t_[j] + x(2) * t_[j] * t_[j]);
        }
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(6, 6);
        for (int j = 0; j < 3; ++j) {
            h.insert(3 + j, 3 + j) = obj_scale;
        }
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override {
        SpMatRM jac(3, 6);
        for (int j = 0; j < 3; ++j) {
            jac.insert(j, 0) = -1.0;
            jac.insert(j, 1) = -t_[j];
            jac.insert(j, 2) = -t_[j] * t_[j];
            jac.insert(j, 3 + j) = 1.0;
        }
        jac.makeCompressed();
        return jac;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 6); }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return Vec::Zero(6); }

    Vec x_star() const {
        Vec x(6);
        x << 1.0, 0.0225, -1.25e-4, y_[0], y_[1], y_[2];
        return x;
    }

  private:
    double t_[3] = {0.0, 100.0, 200.0};
    double y_[3] = {1.0, 2.0, 0.5};
    Vec lower_ = Vec::Constant(6, -1e3);
    Vec upper_ = Vec::Constant(6, 1e3);
};

// ===========================================================================
// THE STEEP ROW: one equality 1e8 (x^2 - 1) = 0 from x0 = 3. The row layer shrinks
// it by 100 / (6e8) at the start, so its scaled residual passes feas_tol at a caller
// |c| 6e6 times larger: Newton reaches a point whose scaled residual is inside the
// tolerance and whose caller residual is not, and the guard must refuse it.
// f = 0 keeps stationarity trivially met, so the row is the only thing judged.
// ===========================================================================
class SteepRowModel : public NlpModel {
  public:
    Index n() const override { return 1; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &) const override { return 0.0; }
    Vec eval_grad(const Vec &) const override { return Vec::Zero(1); }
    Vec eval_ce(const Vec &x) const override {
        return Vec::Constant(1, 1.0e8 * (x(0) * x(0) - 1.0));
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double, const Vec &lambda_e, const Vec &) const override {
        SpMatRM h(1, 1);
        h.insert(0, 0) = lambda_e.size() > 0 ? 2.0e8 * lambda_e(0) : 0.0;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM j(1, 1);
        j.insert(0, 0) = 2.0e8 * x(0);
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 1); }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return Vec::Constant(1, 3.0); }

  private:
    Vec lower_ = Vec::Constant(1, 0.5);
    Vec upper_ = Vec::Constant(1, 10.0);
};

// ===========================================================================
// THE HIDDEN BOX VIOLATION: min (x1 - 2)^2 / 2 s.t. x0 - 1e-4 x1 = 0, x1 <= 1. The
// row's 1e-4 column gives x1 the column factor 2^13, so a start 1.5e-5 above x1's
// bound (taken verbatim: project_start_point off) reads 1.9e-9 in the engine's units
// -- inside feas_tol, with the bound active and its price correctly signed, so the
// scaled test passes at the start. In the caller's units the point is infeasible.
// ===========================================================================
class HiddenBoxModel : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return 0.5 * (x(1) - 2.0) * (x(1) - 2.0); }
    Vec eval_grad(const Vec &x) const override {
        Vec g(2);
        g << 0.0, x(1) - 2.0;
        return g;
    }
    Vec eval_ce(const Vec &x) const override { return Vec::Constant(1, x(0) - 1.0e-4 * x(1)); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(1, 1) = obj_scale;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override {
        SpMatRM j(1, 2);
        j.insert(0, 0) = 1.0;
        j.insert(0, 1) = -1.0e-4;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override {
        Vec x(2);
        x(1) = 1.0 + std::ldexp(1.0, -16);
        x(0) = 1.0e-4 * x(1);
        return x;
    }

  private:
    Vec lower_ = (Vec(2) << -10.0, -10.0).finished();
    Vec upper_ = (Vec(2) << 10.0, 1.0).finished();
};

// ===========================================================================
// (a) THE RULE
// ===========================================================================

TEST(ColumnScalingRule, FactorsArePowersOfTwoAndEquilibrateTheColumns) {
    // The fit model's Jacobian: Ruiz's column half is (1, ~0.53, 0.005, 1, ~52, ~198),
    // which rounds to (1, 1/2, 1/256, 1, 64, 256).
    PolyFitModel m;
    const SpMatRM Je = m.eval_jac_e(m.start_point());
    ColumnScalingRule rule;
    rule.threshold = 1.0;
    const ColumnScaling cs = compute_column_scaling(6, Je, SpMatRM(0, 6), rule);
    ASSERT_TRUE(cs.active);
    ASSERT_EQ(6, cs.cols.size());
    const double expected[6] = {1.0, 0.5, 1.0 / 256.0, 1.0, 64.0, 256.0};
    for (Index j = 0; j < 6; ++j) {
        EXPECT_TRUE(is_power_of_two(cs.cols(j))) << j;
        EXPECT_DOUBLE_EQ(expected[j], cs.cols(j)) << j;
    }
    EXPECT_DOUBLE_EQ(1.0 / 256.0, cs.col_min);
    EXPECT_DOUBLE_EQ(256.0, cs.col_max);
    EXPECT_DOUBLE_EQ(65536.0, cs.spread);
}

TEST(ColumnScalingRule, TheGateLeavesAWellEnoughScaledProblemAloneButReportsTheSpread) {
    PolyFitModel m;
    const SpMatRM Je = m.eval_jac_e(m.start_point());
    ColumnScalingRule rule;
    rule.threshold = 1e5; // above the model's 65536
    const ColumnScaling cs = compute_column_scaling(6, Je, SpMatRM(0, 6), rule);
    EXPECT_FALSE(cs.active);
    EXPECT_EQ(0, cs.cols.size());
    EXPECT_DOUBLE_EQ(65536.0, cs.spread) << "reported whether or not the gate fired";
    rule.threshold = 65536.0; // the gate is >=
    EXPECT_TRUE(compute_column_scaling(6, Je, SpMatRM(0, 6), rule).active);
}

TEST(ColumnScalingRule, AnEquilibratedJacobianIsTheIdentityAtAnyThreshold) {
    // Every entry +-1: every row and column norm is already 1, so Ruiz stops on its
    // first reading and no factor moves -- not even kAlways' threshold 1 installs.
    const SpMatRM J = dense_to_sparse(2, 3, {1, -1, 0, 0, 1, 1});
    ColumnScalingRule rule;
    rule.threshold = 1.0;
    const ColumnScaling cs = compute_column_scaling(3, J, SpMatRM(0, 3), rule);
    EXPECT_FALSE(cs.active);
    EXPECT_DOUBLE_EQ(1.0, cs.spread);
}

TEST(ColumnScalingRule, AColumnWithNoDataKeepsTheFactorOneAndLeavesTheSpread) {
    // Column 1 is empty and column 2 holds only a NaN and a zero: neither carries a
    // unit. Column 0's 1e-6 entries are the only data.
    SpMatRM J(2, 3);
    J.insert(0, 0) = 1e-6;
    J.insert(0, 2) = std::numeric_limits<double>::quiet_NaN();
    J.insert(1, 2) = 0.0;
    J.insert(1, 0) = 1e-6;
    J.makeCompressed();
    ColumnScalingRule rule;
    rule.threshold = 1.0;
    const ColumnScaling cs = compute_column_scaling(3, J, SpMatRM(0, 3), rule);
    // One data column: its factor moved, so kAlways' threshold installs it, and the
    // two columns without data keep exactly 1.
    ASSERT_TRUE(cs.active);
    EXPECT_GT(cs.cols(0), 1.0) << "the 1e-6 column, scaled up";
    EXPECT_TRUE(is_power_of_two(cs.cols(0)));
    EXPECT_DOUBLE_EQ(1.0, cs.cols(1));
    EXPECT_DOUBLE_EQ(1.0, cs.cols(2));
    // The spread is over the data columns only: one column, spread 1, so any gate
    // above 1 leaves the problem alone.
    EXPECT_DOUBLE_EQ(1.0, cs.spread);
    EXPECT_DOUBLE_EQ(cs.col_min, cs.col_max);
    rule.threshold = 2.0;
    EXPECT_FALSE(compute_column_scaling(3, J, SpMatRM(0, 3), rule).active);
}

TEST(ColumnScalingRule, TheBothBlocksAreRead) {
    // The equality block alone is equilibrated; the inequality block's 1e4 entry is
    // what makes column 1 large. A rule that read Je only would install nothing.
    const SpMatRM Je = dense_to_sparse(1, 2, {1, 1});
    const SpMatRM Ji = dense_to_sparse(1, 2, {0, 1e4});
    ColumnScalingRule rule;
    rule.threshold = 1.0;
    const ColumnScaling cs = compute_column_scaling(2, Je, Ji, rule);
    ASSERT_TRUE(cs.active);
    EXPECT_LT(cs.cols(1), cs.cols(0));
}

TEST(ColumnScalingRule, TheClampKeepsAPowerOfTwoInsideTheLimit) {
    // 1e-6 of its row: data (above the 2^-40 floor), and its Ruiz factor (~1e6) is past
    // the 1e3 clamp. Before the no-data floor this test used 1e-30, which is now no data.
    const SpMatRM J = dense_to_sparse(1, 2, {1.0, 1e-6});
    ColumnScalingRule rule;
    rule.threshold = 1.0;
    rule.factor_limit = 1e3; // floor(log2 1e3) = 9
    const ColumnScaling cs = compute_column_scaling(2, J, SpMatRM(0, 2), rule);
    ASSERT_TRUE(cs.active);
    EXPECT_DOUBLE_EQ(512.0, cs.cols(1)) << "2^9, the largest power of two <= 1e3";
    EXPECT_TRUE(is_power_of_two(cs.cols(0)));
}

// ---------------------------------------------------------------------------
// THE NO-DATA FLOOR (2026-12, docs/notes/2026-12-scaling-degenerate-column.md): an
// entry at or under kColumnNoDataFloor of its row's largest entry is no data, exactly
// as a stored zero is, so the rule is continuous as an entry goes to zero.
// ---------------------------------------------------------------------------

// HS33's Jacobian at x0 = (a, a, 3): rows (2a, 2a, -6) and (-2a, -2a, -6), the
// structure of the hs033 false-optimal start (a = 2^-48 there).
ColumnScaling hs33_like_rule(double a, double floor = detail::kColumnNoDataFloor) {
    const SpMatRM Ji = dense_to_sparse(2, 3, {2 * a, 2 * a, -6.0, -2 * a, -2 * a, -6.0});
    ColumnScalingRule rule;
    rule.factor_limit = 1e12;
    rule.threshold = 67108864.0; // kAuto's default gate, 2^26
    rule.no_data_floor = floor;
    return compute_column_scaling(3, SpMatRM(0, 3), Ji, rule);
}

TEST(ColumnScalingNoDataFloor, ARoundingLevelColumnIsNoDataLikeAnExactZero) {
    // 0, 1e-300 and 2^-48 (the TRAIN ensemble's rounding-level member) give one answer:
    // columns 0 and 1 carry no data, only column 2 does, spread 1, nothing installed.
    const ColumnScaling zero = hs33_like_rule(0.0);
    for (const double a : {1e-300, std::ldexp(1.0, -48), 1e-14}) {
        const ColumnScaling cs = hs33_like_rule(a);
        EXPECT_FALSE(cs.active) << a;
        EXPECT_EQ(zero.active, cs.active) << a;
        EXPECT_DOUBLE_EQ(zero.spread, cs.spread) << a;
        EXPECT_DOUBLE_EQ(zero.col_min, cs.col_min) << a;
        EXPECT_DOUBLE_EQ(zero.col_max, cs.col_max) << a;
        EXPECT_DOUBLE_EQ(1.0, cs.spread) << a;
    }
}

TEST(ColumnScalingNoDataFloor, TheExactZeroRuleAmplifiedTheRoundingLevelColumn) {
    // The pre-floor rule (floor 0) is discontinuous at zero: 2^-48 is data, its Ruiz
    // factor hits the 1e12 clamp (2^39 after rounding to a power of two, the clamp
    // floor(log2 1e12)) and the gate fires. This is the hs033 false-optimal premise.
    const ColumnScaling cs = hs33_like_rule(std::ldexp(1.0, -48), 0.0);
    ASSERT_TRUE(cs.active);
    EXPECT_GE(cs.cols(0), std::ldexp(1.0, 38));
    EXPECT_GE(cs.spread, 67108864.0);
    EXPECT_FALSE(hs33_like_rule(0.0, 0.0).active) << "exact zero: no data under either rule";
}

TEST(ColumnScalingNoDataFloor, AnEntryAboveTheFloorIsStillData) {
    // 1e-6 of its row is a genuine (if badly scaled) unit: amplified (its spread, ~1e6, is
    // under kAuto's 2^26 gate, so the rule is read at threshold 1 here), a power of two.
    // So is an entry just above the floor; one at the floor is not.
    const SpMatRM Ji6 = dense_to_sparse(2, 3, {6e-6, 6e-6, -6.0, -6e-6, -6e-6, -6.0});
    ColumnScalingRule r1;
    r1.threshold = 1.0;
    r1.factor_limit = 1e12;
    const ColumnScaling cs = compute_column_scaling(3, SpMatRM(0, 3), Ji6, r1);
    ASSERT_TRUE(cs.active);
    EXPECT_GT(cs.cols(0), 1e5);
    EXPECT_TRUE(is_power_of_two(cs.cols(0)));
    EXPECT_DOUBLE_EQ(cs.cols(0), cs.cols(1));

    const SpMatRM above = dense_to_sparse(1, 2, {1.0, 2.0 * detail::kColumnNoDataFloor});
    const SpMatRM at = dense_to_sparse(1, 2, {1.0, detail::kColumnNoDataFloor});
    ColumnScalingRule rule;
    rule.threshold = 1.0;
    rule.factor_limit = 1e12;
    const ColumnScaling a = compute_column_scaling(2, above, SpMatRM(0, 2), rule);
    const ColumnScaling b = compute_column_scaling(2, at, SpMatRM(0, 2), rule);
    ASSERT_TRUE(a.active);
    EXPECT_GT(a.cols(1), 1.0) << "above the floor: a unit, amplified";
    EXPECT_FALSE(b.active) << "at the floor: no data, so one data column and nothing moves";
}

TEST(ColumnScalingNoDataFloor, TheFloorIsRelativeToTheRowNotAbsolute) {
    // A row in tiny units: (1e-20, 1e-26). The second entry is 1e-6 of ITS row, so it
    // is data even though 1e-26 is far under the floor in absolute terms; and a row
    // in huge units does not make a 1e-6-relative entry no data either.
    ColumnScalingRule rule;
    rule.threshold = 1.0;
    rule.factor_limit = 1e30; // keep the clamp out of it: the row factor alone is ~1e10
    const ColumnScaling tiny =
        compute_column_scaling(2, dense_to_sparse(1, 2, {1e-20, 1e-26}), SpMatRM(0, 2), rule);
    const ColumnScaling huge =
        compute_column_scaling(2, dense_to_sparse(1, 2, {1e20, 1e14}), SpMatRM(0, 2), rule);
    ASSERT_TRUE(tiny.active);
    ASSERT_TRUE(huge.active);
    EXPECT_GT(tiny.cols(1), tiny.cols(0)) << "1e-26 is a unit in a row of 1e-20";
    EXPECT_GT(huge.cols(1), huge.cols(0));
    EXPECT_GE(tiny.spread, 1e5);
    EXPECT_GE(huge.spread, 1e5);
    EXPECT_DOUBLE_EQ(tiny.spread, huge.spread) << "power-of-two ratios within one row";
}

TEST(ColumnScalingNoDataFloor, TheFloorOfOneRowDoesNotSilenceTheColumnInAnother) {
    // Column 1 is under the floor in row 0 but carries the whole of row 1: it has data,
    // and the answer is the one with row 0's entry a structural zero.
    const SpMatRM J = dense_to_sparse(2, 2, {1.0, 1e-20, 0.0, 1e-3});
    const SpMatRM J0 = dense_to_sparse(2, 2, {1.0, 0.0, 0.0, 1e-3});
    ColumnScalingRule rule;
    rule.threshold = 1.0;
    const ColumnScaling cs = compute_column_scaling(2, J, SpMatRM(0, 2), rule);
    const ColumnScaling cs0 = compute_column_scaling(2, J0, SpMatRM(0, 2), rule);
    ASSERT_TRUE(cs.active) << "column 1 is data through row 1";
    ASSERT_TRUE(cs0.active);
    EXPECT_TRUE(cs.cols.isApprox(cs0.cols, 0.0));
    EXPECT_GT(cs.cols(1), 1.0);
}

TEST(ColumnScalingNoDataFloor, AFloorOutsideZeroToOneIsRefused) {
    const SpMatRM J = dense_to_sparse(1, 2, {1.0, 2.0});
    ColumnScalingRule rule;
    for (const double f : {-1e-3, 1.0, std::numeric_limits<double>::quiet_NaN()}) {
        rule.no_data_floor = f;
        EXPECT_THROW(compute_column_scaling(2, J, SpMatRM(0, 2), rule), std::invalid_argument) << f;
    }
}

TEST(ColumnScalingNoDataFloor, TheObjectiveFactorIsNotDrivenToZeroByARoundingLevelColumn) {
    // The mechanism of the hs033 false optimal: the one-sided objective factor is read
    // off the COLUMN-SCALED gradient D grad f, and grad f = (11, 0, 1) at x0. Under the
    // exact-zero rule column 0's 2^39 factor makes ||D grad f|| ~ 6e12 and the factor
    // ~1.7e-11, so every scaled stationarity is ~1e-11. Under the floor d = 1 and the
    // factor is min(1, 100 / 11) = 1.
    const double a = std::ldexp(1.0, -48);
    const Vec grad = (Vec(3) << 11.0, 0.0, 1.0).finished();
    detail::ScalingRule rule;
    rule.amplify_objective = false; // kAuto's engagement
    const SpMatRM none(0, 3);
    const ColumnScaling old_rule = hs33_like_rule(a, 0.0);
    ASSERT_TRUE(old_rule.active);
    const double obj_old =
        detail::compute_problem_scaling(old_rule.cols.cwiseProduct(grad), none, none, rule).obj;
    EXPECT_LT(obj_old, 1e-10);
    const ColumnScaling floored = hs33_like_rule(a);
    ASSERT_FALSE(floored.active);
    EXPECT_DOUBLE_EQ(1.0, detail::compute_problem_scaling(grad, none, none, rule).obj);
}

// THE SOLVE-LEVEL REGRESSION: HS33 from x0 = (2^-48, 2^-48, 3), the TRAIN ensemble's
// rounding-level member. Before the floor the gate fired (spread 2^40) and the solve
// returned kOptimal at major 0 with caller-unit stationarity 1 (d/dx3 f = 1, nothing
// active). Now it is the unperturbed solve's problem: unscaled, several majors, a
// stationary point with a small caller-unit residual.
TEST(ColumnScalingNoDataFloor, Hs33FromARoundingLevelPerturbedStartIsSolvedHonestly) {
    test_support::Hs33Model model;
    const double a = std::ldexp(1.0, -48);
    const Vec x0 = (Vec(3) << a, a, 3.0).finished();
    const SqpResult sol = SqpSolver{SqpOptions{}}.solve(hven::detail::problem_ref(model), x0);
    EXPECT_FALSE(sol.scaling.columns_active);
    EXPECT_FALSE(sol.scaling.active);
    EXPECT_LT(sol.scaling.column_spread, 67108864.0);
    ASSERT_EQ(SolveStatus::kOptimal, sol.status);
    EXPECT_GE(sol.counters.major_iters, 1) << "x0 is not stationary: d/dx3 f = 1";
    EXPECT_LE(sol.convergence.stationarity, SqpOptions{}.common.optimality_tol);
    EXPECT_LE(sol.stationarity, SqpOptions{}.common.optimality_tol);
    EXPECT_LT(sol.f, -3.5) << "moved off f(x0) = -3";
    const SqpResult ref =
        SqpSolver{SqpOptions{}}.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(SolveStatus::kOptimal, ref.status);
    EXPECT_NEAR(ref.f, sol.f, 1e-8) << "the same stationary point as the unperturbed start";
}

// ---------------------------------------------------------------------------
// THE CONFIRMATION READ AND THE CALLER-UNIT STATIONARITY GUARD (2026-12,
// docs/notes/2026-12-caller-stationarity-guard.md).
// ---------------------------------------------------------------------------

TEST(ColumnScalingConfirmationRead, TheProbePointStepsInsideTheBox) {
    const Vec x = (Vec(4) << 0.0, 50.0, 1.0, 2.0).finished();
    const Vec lo = (Vec(4) << 0.0, -1e20, 0.0, 2.0).finished();
    const Vec up = (Vec(4) << 1e20, 1e20, 1.05, 2.0).finished();
    const Vec p = *detail::column_probe_point(x, lo, up);
    EXPECT_DOUBLE_EQ(0.1, p(0)) << "+0.1 * max(1, |x|)";
    EXPECT_DOUBLE_EQ(55.0, p(1)) << "relative to |x| above 1";
    EXPECT_DOUBLE_EQ(0.9, p(2)) << "the upper bound is closer: step down";
    EXPECT_DOUBLE_EQ(2.0, p(3)) << "a fixed variable stays put";
    // An unprojected start outside its box is probed where it is, not pulled in.
    const Vec out = (Vec(2) << 200.0, 0.01).finished();
    const Vec q = *detail::column_probe_point(out, (Vec(2) << 1e-3, 0.5).finished(),
                                              (Vec(2) << 1.0, 1e3).finished());
    EXPECT_DOUBLE_EQ(180.0, q(0)) << "above its upper bound: steps down, stays outside";
    EXPECT_DOUBLE_EQ(0.11, q(1)) << "below its lower bound: steps up, stays outside";
    EXPECT_THROW(detail::column_probe_point(x, lo.head(3), up), std::invalid_argument);
    Vec bad = x;
    bad(1) = std::numeric_limits<double>::quiet_NaN();
    EXPECT_THROW(detail::column_probe_point(bad, lo, up), std::invalid_argument);
}

// A model that damages the Jacobian read at ONE exact point -- the confirmation read's
// probe -- and is the forwarded model everywhere else.
class ProbeFaultModel final : public NlpModel {
  public:
    enum class Fault { kThrow, kNaN };
    ProbeFaultModel(const NlpModel &m, Vec at, Fault f) : m_(m), at_(std::move(at)), fault_(f) {}
    mutable long faults = 0;
    Index n() const override { return m_.n(); }
    Index me() const override { return m_.me(); }
    Index mi() const override { return m_.mi(); }
    double eval_f(const Vec &x) const override { return m_.eval_f(x); }
    HVEN_SUPPRESS_DEPRECATED_BEGIN
    Vec eval_grad(const Vec &x) const override { return m_.eval_grad(x); }
    Vec eval_ce(const Vec &x) const override { return m_.eval_ce(x); }
    Vec eval_ci(const Vec &x) const override { return m_.eval_ci(x); }
    SpMatRM eval_hess(const Vec &x, double w, const Vec &a, const Vec &b) const override {
        return m_.eval_hess(x, w, a, b);
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM j = m_.eval_jac_e(x);
        if (me() > 0 && x.size() == at_.size() && (x - at_).cwiseAbs().maxCoeff() == 0.0) {
            ++faults;
            if (fault_ == Fault::kThrow) {
                throw EvaluationError("ProbeFaultModel: cannot evaluate at the probe");
            }
            j.coeffRef(0, 1) = std::numeric_limits<double>::quiet_NaN();
        }
        return j;
    }
    SpMatRM eval_jac_i(const Vec &x) const override { return m_.eval_jac_i(x); }
    HVEN_SUPPRESS_DEPRECATED_END
    const Vec &lower() const override { return m_.lower(); }
    const Vec &upper() const override { return m_.upper(); }
    Vec start_point() const override { return m_.start_point(); }

  private:
    const NlpModel &m_;
    Vec at_;
    Fault fault_;
};

// THE CONFIRMATION READ MAY FAIL, AND THEN NOTHING IS INSTALLED: a probe read that throws
// EvaluationError, or returns a non-finite entry, leaves no usable confirmation, so the
// solve runs as the unscaled one does, the attempted read counted.
TEST(ColumnScalingConfirmationRead, AFailedProbeReadVetoesTheScalingAndIsCounted) {
    PolyFitModel model;
    SqpOptions opts;
    opts.column_scaling = SqpColumnScaling::kAuto;
    opts.column_scaling_threshold = kFixtureGate;
    const Vec x0 = model.start_point();
    const SqpResult clean = SqpSolver{opts}.solve(hven::detail::problem_ref(model), x0);
    ASSERT_TRUE(clean.scaling.columns_active) << "the premise: the rule fires and is confirmed";
    const SqpResult off = SqpSolver{off_options()}.solve(hven::detail::problem_ref(model), x0);
    const Vec probe = *detail::column_probe_point(x0, model.lower(), model.upper());
    for (const auto fault : {ProbeFaultModel::Fault::kThrow, ProbeFaultModel::Fault::kNaN}) {
        ProbeFaultModel faulty(model, probe, fault);
        SqpResult r;
        ASSERT_NO_THROW(r = SqpSolver{opts}.solve(hven::detail::problem_ref(faulty), x0))
            << static_cast<int>(fault);
        EXPECT_EQ(1, faulty.faults) << static_cast<int>(fault);
        EXPECT_FALSE(r.scaling.columns_active) << static_cast<int>(fault);
        EXPECT_EQ(off.status, r.status) << static_cast<int>(fault);
        EXPECT_EQ(off.counters.diagnostics.evals_values + 2, r.counters.diagnostics.evals_values)
            << "the first read and the attempted confirmation read are both charged";
    }
}

TEST(ColumnScalingConfirmationRead, TheProbePointIsOverflowSafeOrAbsent) {
    const double big = std::numeric_limits<double>::max();
    const double inf = std::numeric_limits<double>::infinity();
    // x + 0.1 |x| overflows with no upper bound: the probe steps down instead.
    const Vec x = (Vec(2) << big, -big).finished();
    const auto p = detail::column_probe_point(x, Vec::Constant(2, -inf), Vec::Constant(2, inf));
    ASSERT_TRUE(p.has_value());
    EXPECT_TRUE(p->allFinite());
    EXPECT_LT((*p)(0), big);
    EXPECT_GT((*p)(1), -big);
    // Neither direction is finite and inside the box: no probe, so no confirmation.
    EXPECT_FALSE(detail::column_probe_point(Vec::Constant(1, -big), Vec::Constant(1, -inf),
                                            Vec::Constant(1, -0.95 * big))
                     .has_value());
}

TEST(ColumnScalingConfirmationRead, TheMergeIsTheEntrywiseMaxOverTheUnionPattern) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const SpMatRM a = dense_to_sparse(2, 3, {-2.0, 0.0, nan, 0.0, 1e-10, 0.0});
    const SpMatRM b = dense_to_sparse(2, 3, {1.0, -3.0, 4.0, 0.0, -0.2, 0.0});
    const SpMatRM m = detail::abs_max_merge(a, b);
    EXPECT_DOUBLE_EQ(2.0, m.coeff(0, 0));
    EXPECT_DOUBLE_EQ(3.0, m.coeff(0, 1)) << "a pattern entry of b alone";
    EXPECT_DOUBLE_EQ(4.0, m.coeff(0, 2)) << "a non-finite side gives way to the finite one";
    EXPECT_DOUBLE_EQ(0.2, m.coeff(1, 1));
    EXPECT_THROW(detail::abs_max_merge(a, SpMatRM(3, 3)), std::invalid_argument);
}

TEST(ColumnScalingConfirmationRead, ANearZeroOfTheDerivativeIsNotAUnit) {
    // HS33's rows at x0 = (a, a, 3), a = 1e-10: the columns 2a sit ~3e-11 of their
    // rows, above the no-data floor, so the one-point rule fires (the residual false-opt
    // class). At the probe point (a + 0.1, a + 0.1, 3.3) they are 0.2: the merged read
    // does not fire.
    const double a = 1e-10;
    const ColumnScaling one = hs33_like_rule(a);
    ASSERT_TRUE(one.active) << "the premise: the one-point rule fires";
    const SpMatRM Ji0 = dense_to_sparse(2, 3, {2 * a, 2 * a, -6.0, -2 * a, -2 * a, -6.0});
    const double b = a + 0.1;
    const SpMatRM Ji1 = dense_to_sparse(2, 3, {2 * b, 2 * b, -6.6, -2 * b, -2 * b, -6.6});
    ColumnScalingRule rule;
    rule.factor_limit = 1e12;
    rule.threshold = 67108864.0;
    const ColumnScaling merged =
        compute_column_scaling(3, SpMatRM(0, 3), detail::abs_max_merge(Ji0, Ji1), rule);
    EXPECT_FALSE(merged.active);
    EXPECT_LT(merged.spread, 1e3);
    // A genuinely small unit (a constant coefficient) survives the second read.
    const SpMatRM L = dense_to_sparse(1, 2, {1.0, 1e-11});
    const ColumnScaling lin =
        compute_column_scaling(2, detail::abs_max_merge(L, L), SpMatRM(0, 2), rule);
    EXPECT_TRUE(lin.active);
}

// The guard's arithmetic on hand-built points: one variable, objective factor `obj`,
// column factor `d`, an optional inequality row.
detail::CallerStationarityVerdict guard_at(double g, double jac, double lam, double obj, double d,
                                           double tol = 1e-6, double x = 0.0, double lo = -1e20,
                                           double up = 1e20) {
    detail::NlpEval ev;
    ev.grad = Vec::Constant(1, g);
    ev.ce = Vec(0);
    ev.ci = Vec::Zero(1);
    ev.Je = SpMatRM(0, 1);
    ev.Ji = dense_to_sparse(1, 1, {jac});
    const Vec lam_i = Vec::Constant(1, lam);
    const Vec xv = Vec::Constant(1, x), lov = Vec::Constant(1, lo), upv = Vec::Constant(1, up);
    const detail::SqpKkt kkt =
        detail::evaluate_kkt_over(1, 0, 1, lov, upv, ev, xv, Vec(0), lam_i, 1e-9);
    return detail::caller_stationarity_guard({xv, Vec(0), lam_i, ev, kkt}, lov, upv, 1e-9, Vec(),
                                             obj, Vec::Constant(1, d), tol);
}

TEST(CallerStationarityGuard, AZeroResidualPasses) {
    const auto v = guard_at(0.0, 0.0, 0.0, 1e-11, 1.0);
    EXPECT_TRUE(v.accepted);
    EXPECT_EQ(0.0, v.measure);
    EXPECT_TRUE(guard_at(0.0, 3.0, 0.0, 1.0, 1.0).accepted) << "lambda = 0, grad 0";
}

TEST(CallerStationarityGuard, TheCrushedComponentOfTheHs033FalsePointIsRefused) {
    // d/dx3 f = 1, lambda = 0, the engine reads it through obj * d = 6.6e-11: the scaled
    // residual passes optimality_tol, the caller's is 1.
    const auto v = guard_at(6.6e-11, 0.0, 0.0, 6.6e-11, 1.0);
    EXPECT_FALSE(v.accepted);
    EXPECT_DOUBLE_EQ(1.0, v.measure);
}

TEST(CallerStationarityGuard, AComponentIsHeldToTheToleranceInTheCallersUnits) {
    // s / (obj d) <= tol.
    EXPECT_TRUE(guard_at(5e-7, 0.0, 0.0, 1.0, 1.0).accepted);
    EXPECT_FALSE(guard_at(5e-6, 0.0, 0.0, 1.0, 1.0).accepted);
    EXPECT_TRUE(guard_at(5e-6, 0.0, 0.0, 1.0, 1e2).accepted) << "caller residual 5e-8";
    EXPECT_FALSE(guard_at(5e-6, 0.0, 0.0, 1e-3, 1.0).accepted) << "caller residual 5e-3";
}

TEST(CallerStationarityGuard, AResidualIsNotExcusedByTheSizeOfItsTerms) {
    // Terms of 7.2e12 that cancel to a residual of about 1, 1.4e-13 of their size: a slope of 1 is
    // left whatever they are, so no tolerance below it accepts the point.
    const double g = 7.2e12, r = 0.987;
    for (const double tol : {1e-15, 1e-6, 0.5}) {
        const auto v = guard_at(g + r, -1.0, g, 1.0, 1.0, tol);
        EXPECT_FALSE(v.accepted) << tol;
        EXPECT_NEAR(r, v.measure, 1e-3) << tol;
    }
    EXPECT_TRUE(guard_at(g + r, -1.0, g, 1.0, 1.0, 1.0).accepted);
}

TEST(CallerStationarityGuard, TheVerdictIsInvariantUnderDiagonalScaling) {
    // Engine values for caller (g, J, lambda) = (3 + 9e-7, 2, -1.5): scale the variable by d,
    // the row by s and the objective by w. The measure s_j / (w d) is the caller's residual,
    // 9e-7, in every frame.
    const double g = 3.0 * (1 + 3e-7), J = 2.0, lam = -1.5;
    const auto base = guard_at(g, J, lam, 1.0, 1.0, 1e-9);
    EXPECT_NEAR(9e-7, base.measure, 1e-14);
    for (const double d : {1e-6, 1.0, 1024.0}) {
        for (const double sr : {1e-3, 8.0}) {
            for (const double w : {1e-8, 0.5}) {
                // engine: grad = w d g, J~ = s J d, lambda~ = w lambda / s.
                const auto v = guard_at(w * d * g, sr * J * d, w * lam / sr, w, d, 1e-9);
                EXPECT_FALSE(v.accepted) << d << " " << sr << " " << w;
                EXPECT_TRUE(guard_at(w * d * g, sr * J * d, w * lam / sr, w, d, 1e-6).accepted)
                    << d << " " << sr << " " << w;
                EXPECT_NEAR(base.measure, v.measure, 1e-6 * base.measure)
                    << d << " " << sr << " " << w;
            }
        }
    }
}

// The guard on a general point: grad f, the equality Jacobian (dense rows), the prices, the box,
// one objective factor and the column factors. Engine units throughout.
detail::CallerStationarityVerdict guard_general(const Vec &g,
                                                const std::vector<std::vector<double>> &je,
                                                const Vec &lam_e, const Vec &x, const Vec &lo,
                                                const Vec &up, double obj, const Vec &d,
                                                double tol = 1e-6) {
    const Index n = g.size();
    const Index me = static_cast<Index>(je.size());
    std::vector<double> flat;
    for (const auto &row : je) {
        flat.insert(flat.end(), row.begin(), row.end());
    }
    detail::NlpEval ev;
    ev.grad = g;
    ev.ce = Vec::Zero(me);
    ev.ci = Vec(0);
    ev.Je = me > 0 ? dense_to_sparse(me, n, flat) : SpMatRM(0, n);
    ev.Ji = SpMatRM(0, n);
    const detail::SqpKkt kkt =
        detail::evaluate_kkt_over(n, me, 0, lo, up, ev, x, lam_e, Vec(0), 1e-9);
    return detail::caller_stationarity_guard({x, lam_e, Vec(0), ev, kkt}, lo, up, 1e-9, Vec(), obj,
                                             d, tol);
}

// B2 (stat-guard review): THE RETIRED NORMWISE ARM accepted a component against the largest
// price ANYWHERE, tol (1 + ||lambda||inf). Component 0 below is free and its residual is 1
// (grad f_0 = 1, no row touches it): not stationary to any tolerance under 1. A price of 1e6 on a
// row that does not touch it made that arm's threshold 1 and passed it. Each test now reads only
// component 0's own quantities.
TEST(CallerStationarityGuard, AFarPriceDoesNotMoveAComponentsThreshold) {
    const Vec lo = Vec::Constant(2, -1e20), up = Vec::Constant(2, 1e20);
    const Vec x = Vec::Zero(2), d = Vec::Ones(2);
    // Row 0 touches column 1 only (J = 1, price 1e6), balanced there: grad f_1 = -1e6.
    const Vec g = (Vec(2) << 1.0, -1e6).finished();
    const auto v = guard_general(g, {{0.0, 1.0}}, Vec::Constant(1, 1e6), x, lo, up, 1.0, d);
    EXPECT_FALSE(v.accepted) << "a residual of 1 in a free component";
    EXPECT_EQ(0, v.worst);
    EXPECT_DOUBLE_EQ(1.0, v.measure);
    // A ZERO Jacobian row priced at 1e6 (structurally present, every entry 0) moves no component
    // and no threshold.
    const auto z =
        guard_general(Vec::Constant(1, 1.0), {{0.0}}, Vec::Constant(1, 1e6), Vec::Zero(1),
                      Vec::Constant(1, -1e20), Vec::Constant(1, 1e20), 1.0, Vec::Ones(1));
    EXPECT_FALSE(z.accepted) << "a zero row's price is no evidence about any component";
    EXPECT_DOUBLE_EQ(1.0, z.measure);
    {
        // The same row with an explicitly STORED zero in column 0.
        detail::NlpEval ev;
        ev.grad = Vec::Constant(1, 1.0);
        ev.ce = Vec::Zero(1);
        ev.ci = Vec(0);
        ev.Je = SpMatRM(1, 1);
        ev.Je.insert(0, 0) = 0.0;
        ev.Je.makeCompressed();
        ev.Ji = SpMatRM(0, 1);
        const Vec lam = Vec::Constant(1, 1e6), x1 = Vec::Zero(1);
        const Vec lo1 = Vec::Constant(1, -1e20), up1 = Vec::Constant(1, 1e20);
        const detail::SqpKkt kkt =
            detail::evaluate_kkt_over(1, 1, 0, lo1, up1, ev, x1, lam, Vec(0), 1e-9);
        const auto v0 = detail::caller_stationarity_guard({x1, lam, Vec(0), ev, kkt}, lo1, up1,
                                                          1e-9, Vec(), 1.0, Vec::Ones(1), 1e-6);
        EXPECT_FALSE(v0.accepted) << "a stored zero adds nothing";
        EXPECT_DOUBLE_EQ(1.0, v0.measure);
    }
    // The same under the column layer's units: engine values for obj = 1e-3, d = (8, 1/8).
    const double obj = 1e-3;
    const Vec dd = (Vec(2) << 8.0, 0.125).finished();
    const Vec ge = (Vec(2) << obj * 8.0 * 1.0, obj * 0.125 * -1e6).finished();
    // J~ = J d (no row layer here), lambda~ = obj lambda.
    const auto s =
        guard_general(ge, {{0.0, 0.125}}, Vec::Constant(1, obj * 1e6), x, lo, up, obj, dd);
    EXPECT_FALSE(s.accepted);
    EXPECT_NEAR(1.0, s.measure, 1e-15);
}

// B2's sided case: a component AT its lower bound whose grad L is negative (a bound price of the
// wrong sign) is a residual in full, whatever any other row is priced at.
TEST(CallerStationarityGuard, AWrongSignResidualAtAnActiveBoundIsRefusedBesideAHugePrice) {
    const Vec lo = (Vec(2) << 0.0, -1e20).finished(), up = Vec::Constant(2, 1e20);
    const Vec x = Vec::Zero(2), d = Vec::Ones(2);
    const Vec g = (Vec(2) << -1.0, -1e6).finished();
    const auto v = guard_general(g, {{0.0, 1.0}}, Vec::Constant(1, 1e6), x, lo, up, 1.0, d);
    EXPECT_FALSE(v.accepted);
    EXPECT_EQ(0, v.worst);
    // The sign-feasible price is accepted (s = 0) beside the same row.
    const Vec gp = (Vec(2) << 1.0, -1e6).finished();
    EXPECT_TRUE(guard_general(gp, {{0.0, 1.0}}, Vec::Constant(1, 1e6), x, lo, up, 1.0, d).accepted);
}

// SAWPATH under sqp-qn, the component that used to need the normwise arm (terms ~5e-3, one row
// priced 2.7e-3, residual 2.4e-6): refused, as it must be -- the price is off by
// 9e-4 of itself. Its resolution is the polish's (below), never a looser test.
TEST(CallerStationarityGuard, AnInaccuratePriceOnASmallComponentIsRefused) {
    const double lam = 2.7e-3, r = 2.4e-6;
    EXPECT_FALSE(guard_at(lam + r, -1.0, lam, 1.0, 1.0).accepted);
    EXPECT_FALSE(guard_at(lam + r, -1.0, lam, 1e-4, 1.0).accepted)
        << "the same in engine units under obj d = 1e-4";
}

// THE MULTIPLIER POLISH. SAWPATH's shape in two columns: a coefficient column `a` with a
// large entry K in the row that pins a point value `p` (entry -1), grad f = (-K lambda*,
// lambda*). The point is the optimum; the price is off by 2.4e-6 (9e-4 of itself), which the
// guard refuses. The polish re-estimates it at the same x.
struct PolishFixture {
    detail::NlpEval ev;
    Vec x = Vec::Zero(2), lo = Vec::Constant(2, -1e20), up = Vec::Constant(2, 1e20);
    Vec lam;
    detail::SqpKkt kkt;
    // Engine values for objective factor `obj` and column factors `d` (no row layer):
    // grad~ = obj d grad, J~ = J d, lambda~ = obj lambda.
    PolishFixture(double obj, const Vec &d, double lam_star = 2.7e-3, double err = 2.4e-6,
                  double K = 6e10) {
        ev.grad = (Vec(2) << obj * d(0) * (-K * lam_star), obj * d(1) * lam_star).finished();
        ev.ce = Vec::Zero(1);
        ev.ci = Vec(0);
        ev.Je = dense_to_sparse(1, 2, {K * d(0), -d(1)});
        ev.Ji = SpMatRM(0, 2);
        lam = Vec::Constant(1, obj * (lam_star + err));
        kkt = detail::evaluate_kkt_over(2, 1, 0, lo, up, ev, x, lam, Vec(0), 1e-9);
    }
    detail::CallerStationarityVerdict guard(const Vec &le, double obj, const Vec &d) const {
        const detail::SqpKkt k =
            detail::evaluate_kkt_over(2, 1, 0, lo, up, ev, x, le, Vec(0), 1e-9);
        return detail::caller_stationarity_guard({x, le, Vec(0), ev, k}, lo, up, 1e-9, Vec(), obj,
                                                 d, 1e-6);
    }
};

TEST(StationarityPolish, AnInaccuratePriceIsReEstimatedAtTheSameX) {
    for (const double obj : {1.0, 5.1e-5}) {
        for (const Vec &d : {Vec(Vec::Ones(2)), Vec((Vec(2) << 0x1p-30, 2.0).finished())}) {
            const PolishFixture f(obj, d);
            ASSERT_FALSE(f.guard(f.lam, obj, d).accepted) << "the premise: the guard refuses";
            const auto polished = detail::polish_stationarity_multipliers(
                {f.x, f.lam, Vec(0), f.ev, f.kkt}, f.lo, f.up, 1e-9, Vec(), obj, d, 1,
                hven::linear::DensePolicy::kNever);
            ASSERT_TRUE(polished.has_value()) << obj;
            const auto v = f.guard(polished->first, obj, d);
            EXPECT_TRUE(v.accepted) << obj;
            EXPECT_LT(v.measure, 1e-7) << obj << ": the rounding of K lambda = 1.6e8";
            EXPECT_NEAR(obj * 2.7e-3, polished->first(0), 1e-12 * obj * 2.7e-3) << obj;
            EXPECT_EQ(0, polished->second.size());
        }
    }
}

// One row through two free columns whose engine terms differ by five decades (objective
// factor 1e-10, column factors (1, 1e5)); caller units: grad f = (1, -(1 + eta)), J = (-1, 1),
// so column 0 wants lambda = 1 and column 1 wants 1 + eta. With eta = 1.5e-6 no price meets both
// columns at optimality_tol unless the misfit is SHARED in the caller's units: the guard's
// weights split it (7.5e-7 each), unweighted engine least squares puts all of it on the small
// column (1.5e-6, refused).
TEST(StationarityPolish, TheWeightsShareAMisfitInTheCallersUnits) {
    const double obj = 1e-10, eta = 1.5e-6;
    const Vec d = (Vec(2) << 1.0, 1e5).finished();
    detail::NlpEval ev;
    ev.grad = (Vec(2) << obj * d(0), obj * d(1) * -(1.0 + eta)).finished();
    ev.ce = Vec::Zero(1);
    ev.ci = Vec(0);
    ev.Je = dense_to_sparse(1, 2, {-d(0), d(1)});
    ev.Ji = SpMatRM(0, 2);
    const Vec x = Vec::Zero(2), lo = Vec::Constant(2, -1e20), up = Vec::Constant(2, 1e20);
    const Vec lam = Vec::Constant(1, obj);
    const auto guard = [&](const Vec &le) {
        const detail::SqpKkt k =
            detail::evaluate_kkt_over(2, 1, 0, lo, up, ev, x, le, Vec(0), 1e-9);
        return detail::caller_stationarity_guard({x, le, Vec(0), ev, k}, lo, up, 1e-9, Vec(), obj,
                                                 d, 1e-6);
    };
    ASSERT_FALSE(guard(lam).accepted) << "the premise: column 1 is off by 1.5e-6";
    const detail::SqpKkt kkt = detail::evaluate_kkt_over(2, 1, 0, lo, up, ev, x, lam, Vec(0), 1e-9);
    const auto p =
        detail::polish_stationarity_multipliers({x, lam, Vec(0), ev, kkt}, lo, up, 1e-9, Vec(), obj,
                                                d, 1, hven::linear::DensePolicy::kNever);
    ASSERT_TRUE(p.has_value());
    const auto v = guard(p->first);
    EXPECT_TRUE(v.accepted) << v.measure;
    EXPECT_NEAR(0.75e-6, v.measure, 1e-8);
}

// The weights read the caller's units, not the size of a column's terms: caller units, grad f =
// (1e3, -(1 + 5e-7)), J = (-1e3, 1). Column 0 wants lambda = 1 a thousand times more strongly than
// column 1 wants 1 + 5e-7, and at lambda = 1 both residuals pass. Weighed by the size of the terms
// the two would share the misfit in relative size, and column 0 would keep 2.5e-4.
TEST(StationarityPolish, TheWeightsDoNotReadTheSizeOfTheTerms) {
    const double obj = 1e-10, eta = 5e-7;
    detail::NlpEval ev;
    ev.grad = (Vec(2) << obj * 1e3, obj * -(1.0 + eta)).finished();
    ev.ce = Vec::Zero(1);
    ev.ci = Vec(0);
    ev.Je = dense_to_sparse(1, 2, {-1e3, 1.0});
    ev.Ji = SpMatRM(0, 2);
    const Vec x = Vec::Zero(2), lo = Vec::Constant(2, -1e20), up = Vec::Constant(2, 1e20);
    const Vec d = Vec::Ones(2), lam = Vec::Constant(1, obj * (1.0 + eta));
    const detail::SqpKkt kkt = detail::evaluate_kkt_over(2, 1, 0, lo, up, ev, x, lam, Vec(0), 1e-9);
    const auto p =
        detail::polish_stationarity_multipliers({x, lam, Vec(0), ev, kkt}, lo, up, 1e-9, Vec(), obj,
                                                d, 1, hven::linear::DensePolicy::kNever);
    ASSERT_TRUE(p.has_value());
    const detail::SqpKkt k =
        detail::evaluate_kkt_over(2, 1, 0, lo, up, ev, x, p->first, Vec(0), 1e-9);
    const auto v = detail::caller_stationarity_guard({x, p->first, Vec(0), ev, k}, lo, up, 1e-9,
                                                     Vec(), obj, d, 1e-6);
    EXPECT_TRUE(v.accepted) << v.measure;
}

// A bound-active column's residual is its bound price, not an error: the least squares must not
// try to zero it. Column 1 sits at its lower bound with grad L = 5 (a sign-feasible price) on the
// same row as the free column 0, whose price is off by 1e-3.
TEST(StationarityPolish, ABoundActiveColumnIsNotFitted) {
    detail::NlpEval ev;
    ev.grad = (Vec(2) << 1.0, 4.0).finished(); // lambda* = 1: grad L = (1 - lambda, 4 + lambda)
    ev.ce = Vec::Zero(1);
    ev.ci = Vec(0);
    ev.Je = dense_to_sparse(1, 2, {-1.0, 1.0});
    ev.Ji = SpMatRM(0, 2);
    const Vec x = Vec::Zero(2), lo = (Vec(2) << -1e20, 0.0).finished(), up = Vec::Constant(2, 1e20);
    const Vec lam = Vec::Constant(1, 1.001);
    const detail::SqpKkt kkt = detail::evaluate_kkt_over(2, 1, 0, lo, up, ev, x, lam, Vec(0), 1e-9);
    const auto p =
        detail::polish_stationarity_multipliers({x, lam, Vec(0), ev, kkt}, lo, up, 1e-9, Vec(), 1.0,
                                                Vec::Ones(2), 1, hven::linear::DensePolicy::kNever);
    ASSERT_TRUE(p.has_value());
    EXPECT_NEAR(1.0, p->first(0), 1e-12);
    const detail::SqpKkt k =
        detail::evaluate_kkt_over(2, 1, 0, lo, up, ev, x, p->first, Vec(0), 1e-9);
    EXPECT_TRUE(detail::caller_stationarity_guard({x, p->first, Vec(0), ev, k}, lo, up, 1e-9, Vec(),
                                                  1.0, Vec::Ones(2), 1e-6)
                    .accepted);
}

// Two nearly parallel rows (1, 1) and (1, 1.01): the price vector lambda* = 1e3 (1, -1) lies along
// the weak direction (singular value ~3.5e-3 on unit columns), where the quasi-definite
// regularization (delta^2 = 1e-8) leaves ~1e-3 of the fit on the first solve; the refinement steps
// take it to the unregularized least squares. The engine's own test (|grad L|inf <= 1e-6, against
// a starting residual of 10) is what that buys.
TEST(StationarityPolish, RefinementReachesTheUnregularizedLeastSquares) {
    const double eps = 1e-2;
    const Vec lam_star = (Vec(2) << 1e3, -1e3).finished();
    detail::NlpEval ev;
    ev.Je = dense_to_sparse(2, 2, {1.0, 1.0, 1.0, 1.0 + eps});
    ev.grad = -(Mat(ev.Je).transpose() * lam_star);
    ev.ce = Vec::Zero(2);
    ev.ci = Vec(0);
    ev.Ji = SpMatRM(0, 2);
    const Vec x = Vec::Zero(2), lo = Vec::Constant(2, -1e20), up = Vec::Constant(2, 1e20);
    const Vec lam = Vec::Zero(2);
    const detail::SqpKkt kkt = detail::evaluate_kkt_over(2, 2, 0, lo, up, ev, x, lam, Vec(0), 1e-9);
    const auto p =
        detail::polish_stationarity_multipliers({x, lam, Vec(0), ev, kkt}, lo, up, 1e-9, Vec(), 1.0,
                                                Vec::Ones(2), 1, hven::linear::DensePolicy::kNever);
    ASSERT_TRUE(p.has_value());
    const detail::SqpKkt k =
        detail::evaluate_kkt_over(2, 2, 0, lo, up, ev, x, p->first, Vec(0), 1e-9);
    EXPECT_LE(k.stationarity, 1e-6) << k.stationarity;
}

TEST(StationarityPolish, NothingIsProposedWithoutARowToMove) {
    // hs033's crushed component: grad f_j = 1, no row, lambda = 0. No price can fix it.
    detail::NlpEval ev;
    ev.grad = Vec::Constant(1, 1.0);
    ev.ce = Vec(0);
    ev.ci = Vec(0);
    ev.Je = SpMatRM(0, 1);
    ev.Ji = SpMatRM(0, 1);
    const Vec x = Vec::Zero(1), lo = Vec::Constant(1, -1e20), up = Vec::Constant(1, 1e20);
    const detail::SqpKkt kkt =
        detail::evaluate_kkt_over(1, 0, 0, lo, up, ev, x, Vec(0), Vec(0), 1e-9);
    EXPECT_FALSE(detail::polish_stationarity_multipliers({x, Vec(0), Vec(0), ev, kkt}, lo, up, 1e-9,
                                                         Vec(), 1.0, Vec::Ones(1), 1,
                                                         hven::linear::DensePolicy::kNever)
                     .has_value());
}

TEST(StationarityPolish, ASignInfeasibleInequalityPriceIsNoCandidate) {
    // One inequality row on column 0 with price 0.5; stationarity 1 + lambda = 0 wants -1.
    detail::NlpEval ev;
    ev.grad = Vec::Constant(1, 1.0);
    ev.ce = Vec(0);
    ev.ci = Vec::Zero(1);
    ev.Je = SpMatRM(0, 1);
    ev.Ji = dense_to_sparse(1, 1, {1.0});
    const Vec x = Vec::Zero(1), lo = Vec::Constant(1, -1e20), up = Vec::Constant(1, 1e20);
    const Vec li = Vec::Constant(1, 0.5);
    const detail::SqpKkt kkt = detail::evaluate_kkt_over(1, 0, 1, lo, up, ev, x, Vec(0), li, 1e-9);
    EXPECT_FALSE(detail::polish_stationarity_multipliers({x, Vec(0), li, ev, kkt}, lo, up, 1e-9,
                                                         Vec(), 1.0, Vec::Ones(1), 1,
                                                         hven::linear::DensePolicy::kNever)
                     .has_value());
    // A sign-feasible target is proposed (stationarity -1 + lambda = 0 wants 1).
    detail::NlpEval ev2 = ev;
    ev2.grad = Vec::Constant(1, -1.0);
    const detail::SqpKkt k2 = detail::evaluate_kkt_over(1, 0, 1, lo, up, ev2, x, Vec(0), li, 1e-9);
    const auto p =
        detail::polish_stationarity_multipliers({x, Vec(0), li, ev2, k2}, lo, up, 1e-9, Vec(), 1.0,
                                                Vec::Ones(1), 1, hven::linear::DensePolicy::kNever);
    ASSERT_TRUE(p.has_value());
    EXPECT_NEAR(1.0, p->second(0), 1e-12);
}

TEST(StationarityPolish, AnInvalidInputProposesNothing) {
    const PolishFixture f(1.0, Vec::Ones(2));
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const auto run = [&](const Vec &lam, double obj, const Vec &d) {
        return detail::polish_stationarity_multipliers({f.x, lam, Vec(0), f.ev, f.kkt}, f.lo, f.up,
                                                       1e-9, Vec(), obj, d, 1,
                                                       hven::linear::DensePolicy::kNever)
            .has_value();
    };
    ASSERT_TRUE(run(f.lam, 1.0, Vec::Ones(2)));
    EXPECT_FALSE(run(Vec::Constant(1, nan), 1.0, Vec::Ones(2)));
    EXPECT_FALSE(run(f.lam, 0.0, Vec::Ones(2)));
    EXPECT_FALSE(run(f.lam, 1.0, Vec::Ones(3)));
    EXPECT_FALSE(run(f.lam, 1.0, Vec::Constant(2, -1.0)));
    EXPECT_FALSE(run(Vec::Zero(2), 1.0, Vec::Ones(2))) << "prices of the wrong size";
}

TEST(CallerStationarityGuard, TheBoundArmsAreTheMeasurementsOwn) {
    // At the lower bound a positive grad L is a sign-feasible price: s = 0.
    EXPECT_TRUE(guard_at(1.0, 0.0, 0.0, 1e-11, 1.0, 1e-6, 0.0, 0.0).accepted);
    // A negative one is a residual in full.
    EXPECT_FALSE(guard_at(-1e-11, 0.0, 0.0, 1e-11, 1.0, 1e-6, 0.0, 0.0).accepted);
    // Fixed: no direction to certify.
    EXPECT_TRUE(guard_at(-1.0, 0.0, 0.0, 1e-11, 1.0, 1e-6, 0.0, 0.0, 0.0).accepted);
}

TEST(CallerStationarityGuard, BoundActivityIsReadInTheCallersUnits) {
    // d = 2^30. The engine variable x~ = x / d sits 2^-30 (9.3e-10, under the engine-unit
    // tolerance 1e-9) above its lower bound, which is ONE caller unit inside it: nowhere near
    // active in the caller's units (1e-9). Its positive grad L is then a full residual, not a
    // sign-feasible bound price.
    const double d = 0x1p30;
    const auto inside = guard_at(d, 0.0, 0.0, 1.0, d, 1e-6, 0x1p-30, 0.0);
    EXPECT_FALSE(inside.accepted) << "a point one caller unit inside its bound is not active";
    EXPECT_DOUBLE_EQ(1.0, inside.measure);
    // At the bound, or within tol / d_j of it (caller units), it is active.
    EXPECT_TRUE(guard_at(d, 0.0, 0.0, 1.0, d, 1e-6, 0.0, 0.0).accepted);
    EXPECT_TRUE(guard_at(d, 0.0, 0.0, 1.0, d, 1e-6, 0.5e-9 / d, 0.0).accepted);
    EXPECT_FALSE(guard_at(d, 0.0, 0.0, 1.0, d, 1e-6, 2e-9 / d, 0.0).accepted);
    // The upper side reads the same way.
    EXPECT_FALSE(guard_at(-d, 0.0, 0.0, 1.0, d, 1e-6, -0x1p-30, 0.0, 0.0).accepted);
    EXPECT_TRUE(guard_at(-d, 0.0, 0.0, 1.0, d, 1e-6, -0.5e-9 / d, 0.0, 0.0).accepted);
    // A factor below 1 widens the engine-unit window, the same rule: d = 2^-30 makes 1e-9
    // caller units 1e-9 * 2^30 ~ 1.07 engine units.
    EXPECT_TRUE(guard_at(1.0, 0.0, 0.0, 1.0, 0x1p-30, 1e-6, 0.5, 0.0).accepted);
}

TEST(CallerStationarityGuard, TheHistoryRowsMeasureReadsActivityTheSameWay) {
    // detail::caller_unit_stationarity applies the guard's activity rule: at d = 2^30 a
    // variable 2^-30 above its lower bound is interior, its positive grad L a residual of
    // grad_lag / (obj d) = 1 in caller units.
    const double d = 0x1p30;
    detail::SqpKkt k;
    k.finite = true;
    k.grad_lag = Vec::Constant(1, d);
    const Vec dv = Vec::Constant(1, d);
    const Vec lo = Vec::Zero(1), up = Vec::Constant(1, 1e20);
    EXPECT_DOUBLE_EQ(1.0, detail::caller_unit_stationarity(k, Vec::Constant(1, 0x1p-30), lo, up,
                                                           1e-9, Vec(), 1.0, dv));
    EXPECT_DOUBLE_EQ(
        0.0, detail::caller_unit_stationarity(k, Vec::Zero(1), lo, up, 1e-9, Vec(), 1.0, dv));
    EXPECT_DOUBLE_EQ(0.0, detail::caller_unit_stationarity(k, Vec::Constant(1, 0.5e-9 / d), lo, up,
                                                           1e-9, Vec(), 1.0, dv));
    // Per-variable tolerances (caller units) go through the same division.
    EXPECT_DOUBLE_EQ(1.0, detail::caller_unit_stationarity(k, Vec::Constant(1, 0x1p-30), lo, up,
                                                           1e-9, Vec::Constant(1, 1e-9), 1.0, dv));
}

// THE GUARD'S INPUT CONTRACT: anything non-finite or mis-sized fails closed.
TEST(CallerStationarityGuard, AnInvalidInputFailsClosed) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    detail::NlpEval ev;
    ev.grad = Vec::Zero(1);
    ev.ce = Vec(0);
    ev.ci = Vec::Zero(1);
    ev.Je = SpMatRM(0, 1);
    ev.Ji = SpMatRM(1, 1); // one structurally empty row
    const Vec lo = Vec::Constant(1, -1e20), up = Vec::Constant(1, 1e20), x = Vec::Zero(1);
    const detail::SqpKkt kkt =
        detail::evaluate_kkt_over(1, 0, 1, lo, up, ev, x, Vec(0), Vec::Zero(1), 1e-9);
    ASSERT_TRUE(kkt.finite);
    const auto run = [&](double tol, double bound_tol, const Vec &per_var, const Vec &d,
                         const Vec &lam_i, const Vec &lo_, const Vec &up_, const Vec &x_) {
        return detail::caller_stationarity_guard({x_, Vec(0), lam_i, ev, kkt}, lo_, up_, bound_tol,
                                                 per_var, 1.0, d, tol)
            .accepted;
    };
    const Vec one = Vec::Ones(1), zero = Vec::Zero(1);
    ASSERT_TRUE(run(1e-6, 1e-9, Vec(), one, zero, lo, up, x)) << "the control passes";
    EXPECT_TRUE(run(1e-6, 1e-9, Vec::Constant(1, 1e-9), one, zero, lo, up, x));
    for (const double bad : {nan, inf, 0.0, -1e-6}) {
        EXPECT_FALSE(run(bad, 1e-9, Vec(), one, zero, lo, up, x)) << "tol " << bad;
        EXPECT_FALSE(run(1e-6, bad, Vec(), one, zero, lo, up, x)) << "bound_tol " << bad;
        EXPECT_FALSE(run(1e-6, 1e-9, Vec::Constant(1, bad), one, zero, lo, up, x))
            << "per_var_tol " << bad;
        EXPECT_FALSE(run(1e-6, 1e-9, Vec(), Vec::Constant(1, bad), zero, lo, up, x)) << "d " << bad;
    }
    EXPECT_FALSE(run(1e-6, 1e-9, Vec::Ones(2), one, zero, lo, up, x)) << "per_var_tol of size 2";
    EXPECT_FALSE(run(1e-6, 1e-9, Vec(), one, Vec::Constant(1, nan), lo, up, x))
        << "a NaN price on a structurally empty row";
    EXPECT_FALSE(run(1e-6, 1e-9, Vec(), one, Vec::Constant(1, inf), lo, up, x));
    EXPECT_FALSE(run(1e-6, 1e-9, Vec(), one, Vec::Zero(2), lo, up, x)) << "lambda_i of size 2";
    EXPECT_FALSE(run(1e-6, 1e-9, Vec(), one, zero, Vec::Constant(1, nan), up, x)) << "NaN lower";
    EXPECT_FALSE(run(1e-6, 1e-9, Vec(), one, zero, lo, Vec::Constant(1, nan), x)) << "NaN upper";
    EXPECT_FALSE(run(1e-6, 1e-9, Vec(), one, zero, lo, up, Vec::Constant(1, nan))) << "NaN x";
    EXPECT_FALSE(run(1e-6, 1e-9, Vec(), one, zero, lo, up, Vec::Constant(1, inf))) << "inf x";
    // A infinite bound is the absence of one, and stays legal.
    EXPECT_TRUE(
        run(1e-6, 1e-9, Vec(), one, zero, Vec::Constant(1, -inf), Vec::Constant(1, inf), x));
}

// AN ALLOWANCE THAT IS NOT FINITE LETS NOTHING PASS, whatever finite factors make it so.
TEST(CallerStationarityGuard, AnAllowanceThatOverflowsIsRefused) {
    const double inf = std::numeric_limits<double>::infinity();
    detail::NlpEval ev;
    ev.grad = Vec::Constant(1, 5.0);
    ev.ce = Vec(0);
    ev.ci = Vec(0);
    ev.Je = SpMatRM(0, 1);
    ev.Ji = SpMatRM(0, 1);
    const Vec lo = Vec::Constant(1, -inf), up = Vec::Constant(1, inf), x = Vec::Zero(1);
    const detail::SqpKkt kkt =
        detail::evaluate_kkt_over(1, 0, 0, lo, up, ev, x, Vec(0), Vec(0), 1e-9);
    ASSERT_TRUE(kkt.finite);
    const auto run = [&](double obj, double d, double bound_tol) {
        return detail::caller_stationarity_guard({x, Vec(0), Vec(0), ev, kkt}, lo, up, bound_tol,
                                                 Vec(), obj, Vec::Constant(1, d), 1e-6)
            .accepted;
    };
    EXPECT_FALSE(run(1.0, 1.0, 1e-9)) << "the control: a slope of 5";
    EXPECT_FALSE(run(1e200, 1e200, 1e-9)) << "optimality_tol * obj * d is infinite";
    EXPECT_FALSE(run(1e300, 1e-300, 1e10))
        << "bound_tol / d is infinite: a variable without bounds would be on both";
}

TEST(CallerStationarityGuard, ANonFiniteOrMisSizedMeasurementIsRefused) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const auto v = guard_at(nan, 0.0, 0.0, 1.0, 1.0);
    EXPECT_FALSE(v.accepted);
    EXPECT_TRUE(std::isnan(v.measure));
    detail::NlpEval ev;
    ev.grad = Vec::Zero(1);
    ev.ce = Vec(0);
    ev.ci = Vec(0);
    ev.Je = SpMatRM(0, 1);
    ev.Ji = SpMatRM(0, 1);
    const Vec z1 = Vec::Zero(1);
    const detail::SqpKkt kkt = detail::evaluate_kkt_over(
        1, 0, 0, Vec::Constant(1, -1e20), Vec::Constant(1, 1e20), ev, z1, Vec(0), Vec(0), 1e-9);
    EXPECT_FALSE(detail::caller_stationarity_guard({z1, Vec(0), Vec(0), ev, kkt},
                                                   Vec::Constant(1, -1e20), Vec::Constant(1, 1e20),
                                                   1e-9, Vec(), 1.0, Vec::Ones(2), 1e-6)
                     .accepted)
        << "d of the wrong size";
    EXPECT_FALSE(detail::caller_stationarity_guard({z1, Vec(0), Vec(0), ev, kkt},
                                                   Vec::Constant(1, -1e20), Vec::Constant(1, 1e20),
                                                   1e-9, Vec(), 0.0, Vec::Ones(1), 1e-6)
                     .accepted)
        << "a zero objective factor";
}

// THE SOLVE-LEVEL REGRESSION OF THE RESIDUAL CLASS: HS33 from x0 = (a, a, 3) with a in
// the 1e-10..1e-8 band, above the no-data floor. The one-point rule fires there and
// crushed the objective factor to ~1e-10, and the old ceiling (<= 1) passed the start
// at major 0. The confirmation read un-fires it: the solve is the unperturbed one.
TEST(ColumnScalingConfirmationRead, Hs33FromTheLargePerturbationBandIsSolvedHonestly) {
    test_support::Hs33Model model;
    const SqpResult ref =
        SqpSolver{SqpOptions{}}.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(SolveStatus::kOptimal, ref.status);
    for (const double a : {1e-10, 3e-9, 1e-8}) {
        const Vec x0 = (Vec(3) << a, 0.7 * a, 3.0).finished();
        const SqpResult sol = SqpSolver{SqpOptions{}}.solve(hven::detail::problem_ref(model), x0);
        EXPECT_FALSE(sol.scaling.columns_active) << a;
        ASSERT_EQ(SolveStatus::kOptimal, sol.status) << a;
        EXPECT_GE(sol.counters.major_iters, 1) << a;
        EXPECT_LE(sol.convergence.stationarity, SqpOptions{}.common.optimality_tol) << a;
        // HS33's two KKT points reachable from here: (0, 0, 2), f = -4, the unperturbed
        // start's answer, and the global (0, sqrt2, sqrt2), f = -6 + sqrt2 = -4.5858.
        EXPECT_TRUE(std::abs(sol.f - ref.f) <= 1e-7 || std::abs(sol.f + 4.585786437626905) <= 1e-7)
            << a << " " << sol.f;
    }
}

// The guard on its own: kAlways keeps the one-point premise out of the confirmation
// read's reach (it re-reads, but the caller asked for the factors), so a column-scaled
// solve from the band is judged by the guard alone. Whatever the solve's outcome, it is
// never kOptimal with an O(1) caller-unit residual.
TEST(CallerStationarityGuard, NoKOptimalWithAnOrderOneCallerResidual) {
    test_support::Hs33Model model;
    SqpOptions opts;
    opts.column_scaling = SqpColumnScaling::kAlways;
    opts.column_scaling_factor_max = 1e12;
    for (const double a : {1e-10, 1e-8}) {
        const Vec x0 = (Vec(3) << a, 0.7 * a, 3.0).finished();
        const SqpResult sol = SqpSolver{opts}.solve(hven::detail::problem_ref(model), x0);
        if (sol.status == SolveStatus::kOptimal) {
            EXPECT_LE(sol.convergence.stationarity, 1e-3) << a;
        }
    }
}

// ===========================================================================
// THE CRUSHED, UNPRICED COMPONENT: the bounded honest exit. Variables (a, b, y, z);
// one equality K a + b = 1 (K = 1e6: the gate fires, the confirmation read agrees, the
// Jacobian is constant); f = G y + 0.5 b^2 - eps z with y >= 0 (active, priced G) and
// z <= 1e6. The row layer's objective factor is ~100 / G, so z's engine gradient is
// ~1e-8 eps: under the scaled test, while its caller-unit residual is eps, and no row
// touches z, so no price can fix it. The scaled iteration converges
// everywhere else and inches z along at the regularization's pace; every major is refused
// with the same measure.
// ===========================================================================
class CrushedComponentModel : public NlpModel {
  public:
    // eps: the crushed component's caller-unit residual at z = z0. z0: the start of z.
    // zub: z's upper bound. zs > 0 makes the residual FALL as z advances, eps (1 - z / zs), so the
    // iterate inches toward its optimum z = zs: a SLOW-PROGRESS solve (the model reports no
    // z-curvature, as the base fixture's, so the step stays at the regularization's pace).
    explicit CrushedComponentModel(double eps, double z0 = 0.0, double zub = 1e6, double zs = 0.0)
        : eps_(eps), z0_(z0), zs_(zs) {
        lower_(2) = 0.0;
        upper_(3) = zub;
    }
    Index n() const override { return 4; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override {
        return kG * x(2) + 0.5 * x(1) * x(1) -
               eps_ * (x(3) - (zs_ > 0.0 ? 0.5 * x(3) * x(3) / zs_ : 0.0));
    }
    Vec eval_grad(const Vec &x) const override {
        return (Vec(4) << 0.0, x(1), kG, -eps_ * (zs_ > 0.0 ? 1.0 - x(3) / zs_ : 1.0)).finished();
    }
    Vec eval_ce(const Vec &x) const override { return Vec::Constant(1, kK * x(0) + x(1) - 1.0); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(4, 4);
        h.insert(1, 1) = obj_scale;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override {
        return dense_to_sparse(1, 4, {kK, 1.0, 0, 0});
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 4); }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return (Vec(4) << 0.0, 1.0, 0.0, z0_).finished(); }

  private:
    static constexpr double kK = 1e6;
    static constexpr double kG = 1e10;
    double eps_;
    double z0_;
    double zs_;
    Vec lower_ = Vec::Constant(4, -1e20);
    Vec upper_ = Vec::Constant(4, 1e20);
};

// TRUE STASIS: x has stopped, and the refusal window ends the solve. Two ways x is stopped:
// eps = 1e-3 -- the iterate takes one step and then does not move at all; and eps = 0.1 with z
// at 1e14, where the 0.1 it advances per major is 1e-15 of z, under 10 eps_machine max(1, |z|).
// (The base fixture, z advancing 0.1 per major from 0, is moving: SlowProgressDoesNotStall.)
TEST(CallerStationarityGuard, AnUnresolvableRefusalEndsStalledNotAtTheCap) {
    struct Case {
        double eps, z0, zub;
    };
    for (const Case c : {Case{1e-3, 0.0, 1e6}, Case{0.1, 1e14, 1e30}}) {
        const double eps = c.eps;
        CrushedComponentModel model(eps, c.z0, c.zub);
        SqpOptions opts = with_sqp_walk();
        opts.column_scaling = SqpColumnScaling::kAuto;
        opts.column_scaling_threshold = kFixtureGate;
        opts.common.max_iterations = 300;
        const SqpResult sol =
            SqpSolver{opts}.solve(hven::detail::problem_ref(model), model.start_point());
        // Never kOptimal, never the cap: the guard's measure is eps every major, so the streak
        // ends after the window.
        ASSERT_TRUE(sol.scaling.columns_active) << eps;
        EXPECT_EQ(0, sol.counters.diagnostics.stationarity_polish_adoptions)
            << "no price touches z";
        // Not estimated again while x and the prices stand.
        EXPECT_GE(sol.counters.diagnostics.stationarity_polishes, 1);
        // In SAFER_FAST at z > 0, x moves in its last bits each major, so each refusal is
        // polished again; the exact relation is asserted in STRICT.
        if (!hven::test_support::kSaferFast || c.z0 == 0.0) {
            EXPECT_LT(sol.counters.diagnostics.stationarity_polishes,
                      sol.counters.scaled_convergence_refusals);
        }
        EXPECT_GE(sol.counters.scaled_convergence_refusals, hven::detail::kRefusalStallWindow);
        EXPECT_LT(sol.counters.major_iters, 50) << "bounded: not the 300-major cap";
        EXPECT_NEAR(eps, sol.convergence.stationarity, 1e-12 * eps) << "the caller-unit residual";
        // Both residuals are above the default acceptable_stationarity_tol (1e-4), so both solves
        // keep the stall's status. At default options the eps = 1e-3 case is kStalled since
        // v0.2.2; under the 0.2.1 default (1e-2) it was kAcceptable. The labelled side is
        // AnUnresolvableRefusalInsideTheAcceptableTierIsLabelled, below.
        ASSERT_GT(eps, SqpOptions{}.termination.acceptable_stationarity_tol);
        EXPECT_EQ(SolveStatus::kStalled, sol.status) << eps;
        EXPECT_EQ(StopReason::kCallerStationarityStalled, sol.stop_reason) << eps;
        EXPECT_EQ(sol.message,
                  "stalled: the scaled iteration converged in its own units but not in yours: a "
                  "stationarity component stayed above optimality_tol")
            << "the message names the refusing measure";
    }
}

// The guard's stall exit inside the acceptable tier: the eps = 1e-3 case above with
// acceptable_stationarity_tol = 1e-2 is labelled kAcceptable, the exit named. The label's
// caller-unit half re-measures the returned point (one evaluation, counted in evals_full): the
// same solve with the tier at its default (1e-4, below the residual 1e-3) is refused by the
// guard's own verdict before that measurement, so the labelled solve reads exactly one more
// full evaluation and nothing else moves.
TEST(CallerStationarityGuard, AnUnresolvableRefusalInsideTheAcceptableTierIsLabelled) {
    const double eps = 1e-3;
    CrushedComponentModel model(eps);
    SqpOptions opts = with_sqp_walk();
    opts.column_scaling = SqpColumnScaling::kAuto;
    opts.column_scaling_threshold = kFixtureGate;
    opts.common.max_iterations = 300;
    const SqpResult tight =
        SqpSolver{opts}.solve(hven::detail::problem_ref(model), model.start_point());
    opts.termination.acceptable_stationarity_tol = 1e-2;
    const SqpResult wide =
        SqpSolver{opts}.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_TRUE(wide.scaling.columns_active);
    ASSERT_EQ(SolveStatus::kStalled, tight.status);
    ASSERT_EQ(StopReason::kCallerStationarityStalled, tight.stop_reason);
    EXPECT_EQ(SolveStatus::kAcceptable, wide.status) << wide.message;
    EXPECT_EQ(StopReason::kNone, wide.stop_reason);
    EXPECT_NE(std::string::npos, wide.message.find("caller_stationarity_stalled")) << wide.message;
    EXPECT_EQ(tight.counters.evals_full + 1, wide.counters.evals_full)
        << "the label's caller-unit re-measurement";
    EXPECT_EQ(tight.counters.major_iters, wide.counters.major_iters);
    EXPECT_EQ(tight.counters.factorizations, wide.counters.factorizations);
    EXPECT_EQ(tight.counters.scaled_convergence_refusals,
              wide.counters.scaled_convergence_refusals);
    ASSERT_EQ(tight.x.size(), wide.x.size());
    EXPECT_TRUE((tight.x.array() == wide.x.array()).all());
    EXPECT_NEAR(eps, wide.convergence.stationarity, 1e-12 * eps);
}

// THE STASIS RULE (the 2026-12 re-review): the refusal window ends the solve only when x has
// stopped. Each case runs the crushed-component fixture under the column gate.
SqpResult solve_crushed(const CrushedComponentModel &model, Index max_iterations = 300,
                        std::optional<Index> max_factorizations = std::nullopt) {
    SqpOptions opts = with_sqp_walk();
    opts.column_scaling = SqpColumnScaling::kAuto;
    opts.column_scaling_threshold = kFixtureGate;
    opts.common.max_iterations = max_iterations;
    opts.common.max_factorizations = max_factorizations;
    return SqpSolver{opts}.solve(hven::detail::problem_ref(model), model.start_point());
}

// A SLOW-PROGRESS SOLVE: eps = 100 puts the crushed component's engine gradient well above the
// QP's tolerance, where the iterate's behaviour is the same in every build (at small eps its
// step sits on a tolerance and flips between builds). z advances every major -- by far more than
// rounding -- with the guard's measure constant (zs = 0) or falling slowly (zs = 1e7: 100 -> 24
// over the 300 majors, well under 10% per window), and every major is refused. The window
// never completes, so no stalled exit is taken: the solve ends at the cap, its own honest end.
// (On the pre-fix rule both stalled after 11 majors.)
TEST(CallerStationarityGuard, SlowProgressDoesNotStall) {
    for (const double zs : {0.0, 1e7}) {
        CrushedComponentModel model(100.0, 0.0, 1e12, zs);
        const SqpResult sol = solve_crushed(model);
        ASSERT_TRUE(sol.scaling.columns_active) << zs;
        EXPECT_NE(SolveStatus::kStalled, sol.status) << zs;
        EXPECT_NE(StopReason::kCallerStationarityStalled, sol.stop_reason) << zs;
        EXPECT_EQ(std::string::npos, sol.message.find("caller_stationarity_stalled")) << zs;
        EXPECT_GT(sol.counters.scaled_convergence_refusals, 5 * hven::detail::kRefusalStallWindow)
            << zs << ": the premise, many refusals while moving";
        EXPECT_EQ(SolveStatus::kIterationLimit, sol.status) << zs;
        EXPECT_GT(sol.x(3), 1e6) << zs << ": z advanced";
    }
}

// The window's stasis rule on its own (detail::RefusalWindow).
TEST(RefusalWindow, FiresOnlyOnAWindowOfUnmovedRefusals) {
    const Vec x = (Vec(2) << 1.0, 1e3).finished();
    detail::RefusalWindow w;
    // The first refusal sets the best and has no predecessor; then kRefusalStallWindow unmoved
    // refusals at a constant measure complete the window, on the last and not before.
    EXPECT_FALSE(w.refuse(0.5, x));
    for (Index k = 1; k < detail::kRefusalStallWindow; ++k) {
        EXPECT_FALSE(w.refuse(0.5, x)) << k;
    }
    EXPECT_TRUE(w.refuse(0.5, x));
}

TEST(RefusalWindow, MovementBeyondRoundingRestartsTheWindow) {
    Vec x = (Vec(2) << 1.0, 1e3).finished();
    detail::RefusalWindow w;
    EXPECT_FALSE(w.refuse(0.5, x));
    for (Index k = 1; k < detail::kRefusalStallWindow; ++k) {
        EXPECT_FALSE(w.refuse(0.5, x));
    }
    // One component moves by 1e-9 (>> 10 eps max(1, |x_j|) = 2.2e-15 on x_0): not stationary.
    x(0) += 1e-9;
    EXPECT_FALSE(w.refuse(0.5, x));
    EXPECT_EQ(0, w.since_best());
    // The window restarts at that refusal: a full window of unmoved refusals is needed again.
    for (Index k = 1; k < detail::kRefusalStallWindow; ++k) {
        EXPECT_FALSE(w.refuse(0.5, x)) << k;
    }
    EXPECT_TRUE(w.refuse(0.5, x));
}

TEST(RefusalWindow, RoundingLevelMovementIsStasis) {
    Vec x = (Vec(2) << 1.0, 1e14).finished();
    detail::RefusalWindow w;
    bool fired = false;
    for (Index k = 0; k <= detail::kRefusalStallWindow; ++k) {
        // x_1 moves by 0.1 per refusal: 1e-15 of its size, under 10 eps max(1, |x_1|) = 0.22.
        x(1) += 0.1;
        fired = w.refuse(0.5, x);
    }
    EXPECT_TRUE(fired);
}

TEST(RefusalWindow, AFallingMeasureRestartsAndResetClearsEverything) {
    const Vec x = Vec::Ones(2);
    detail::RefusalWindow w;
    EXPECT_FALSE(w.refuse(1.0, x));
    for (Index k = 1; k < detail::kRefusalStallWindow; ++k) {
        EXPECT_FALSE(w.refuse(1.0, x));
    }
    // A fall of more than 10% (the measure 0.85) restarts the window rather than ending it.
    EXPECT_FALSE(w.refuse(0.85, x));
    EXPECT_EQ(0, w.since_best());
    // THE PHASE-ENTRY RESET (enter_restoration calls reset()): a window nine refusals deep
    // is gone, including the previous x, so the next refusal is a first one again.
    for (Index k = 1; k < detail::kRefusalStallWindow; ++k) {
        EXPECT_FALSE(w.refuse(0.85, x));
    }
    w.reset();
    EXPECT_EQ(0, w.since_best());
    EXPECT_FALSE(w.refuse(0.85, x));
    for (Index k = 1; k < detail::kRefusalStallWindow; ++k) {
        EXPECT_FALSE(w.refuse(0.85, x)) << k;
    }
    EXPECT_TRUE(w.refuse(0.85, x));
}

// THE WORK CEILING AND THE POLISH (the 2026-12 re-review): the polish factorizes, so it is
// polled against CommonOptions::max_factorizations before it runs and charged to
// `factorizations` after. The fixture refuses every major (z keeps moving), so the polish is
// entered at each.
TEST(CallerStationarityGuard, ThePolishRespectsTheFactorizationCeiling) {
    CrushedComponentModel model(100.0, 0.0, 1e12);
    const SqpResult ref = solve_crushed(model, 30);
    ASSERT_EQ(ref.counters.diagnostics.stationarity_polishes,
              ref.counters.scaled_convergence_refusals);
    // The premise: one ordinary factorization per major, and every polish charged one more.
    ASSERT_EQ(ref.counters.major_iters,
              ref.counters.factorizations - ref.counters.diagnostics.stationarity_polishes);
    // Zero cap: no polish runs, nothing is charged, the work limit ends the solve.
    {
        const SqpResult sol = solve_crushed(model, 30, 0);
        EXPECT_EQ(SolveStatus::kWorkLimit, sol.status);
        EXPECT_EQ(0, sol.counters.diagnostics.stationarity_polishes);
        EXPECT_EQ(0, sol.counters.factorizations);
    }
    // At the cap (the first major's ordinary factorization equals it): the polish is not
    // entered; the refusal stands and the limit ends the solve.
    {
        const SqpResult sol = solve_crushed(model, 30, 1);
        EXPECT_EQ(SolveStatus::kWorkLimit, sol.status);
        EXPECT_EQ(0, sol.counters.diagnostics.stationarity_polishes);
        EXPECT_EQ(1, sol.counters.factorizations);
    }
    // Under the cap each polish is charged: the solve ends with exactly the cap spent, the
    // factorizations being the majors' ordinary one each plus one per polish (a polish at
    // or over the cap is never entered, so the count never passes it).
    for (Index cap = 2; cap <= 20; ++cap) {
        const SqpResult sol = solve_crushed(model, 60, cap);
        EXPECT_EQ(SolveStatus::kWorkLimit, sol.status) << cap;
        EXPECT_EQ(cap, sol.counters.factorizations) << cap;
        EXPECT_EQ(sol.counters.major_iters,
                  sol.counters.factorizations - sol.counters.diagnostics.stationarity_polishes)
            << cap;
        EXPECT_GE(sol.counters.diagnostics.stationarity_polishes, 1) << cap;
    }
}

// THE HISTORY ROW'S CALLER-UNIT STATIONARITY (`stationarity_caller`) ON A COLUMN-SCALED
// SOLVE divides each variable's residual by its own obj * d_j (2026-12, false-opt (c)).
// At the returned point it therefore agrees with the caller-unit re-measurement the
// result carries; before, it was the engine maximum over obj alone, a column factor still
// in it.
TEST(ColumnScalingDriver, TheHistoryRowsCallerStationarityRemovesTheColumnFactors) {
    PolyFitModel model;
    SqpOptions opts;
    opts.column_scaling = SqpColumnScaling::kAuto;
    opts.column_scaling_threshold = kFixtureGate;
    const SqpResult sol =
        SqpSolver{opts}.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_TRUE(sol.scaling.columns_active);
    ASSERT_FALSE(sol.history.empty());
    const auto &first = sol.history.front();
    const auto &last = sol.history.back();
    EXPECT_NEAR(sol.convergence.stationarity, last.stationarity_caller,
                1e-9 * std::max(1.0, sol.convergence.stationarity));
    // The start row: the caller-unit residual is the engine one with the factors taken
    // out, so the two differ by more than the objective factor whenever d is not 1.
    const double engine_over_obj = first.stationarity / sol.scaling.objective;
    EXPECT_NE(engine_over_obj, first.stationarity_caller);
    EXPECT_TRUE(std::isfinite(first.stationarity_caller));
}

TEST(ColumnScalingRule, AJacobianOfTheWrongWidthIsRefused) {
    const SpMatRM J = dense_to_sparse(1, 2, {1.0, 2.0});
    EXPECT_THROW(compute_column_scaling(3, J, SpMatRM(0, 3), ColumnScalingRule{}),
                 std::invalid_argument);
    EXPECT_THROW(compute_column_scaling(2, SpMatRM(0, 2), dense_to_sparse(1, 3, {1, 1, 1}),
                                        ColumnScalingRule{}),
                 std::invalid_argument);
    // A 0-row block must still have n columns.
    EXPECT_THROW(compute_column_scaling(2, dense_to_sparse(1, 2, {1, 1}), SpMatRM(0, 3),
                                        ColumnScalingRule{}),
                 std::invalid_argument);
}

// ===========================================================================
// (b) THE SCALED MODEL
// ===========================================================================

TEST(ColumnScaledModel, EveryEvaluationIsTheCallersReparametrized) {
    test_support::Hs14Model base;
    Vec d(2);
    d << 0.5, 4.0;
    const ColumnScaledModel m(base, d);
    const Vec x = base.start_point();
    const Vec xs = m.to_scaled(x);
    ASSERT_TRUE(m.to_caller(xs).isApprox(x, 0.0)) << "exact: the factors are powers of two";

    EXPECT_EQ(base.eval_f(x), m.eval_f(xs));
    Vec g, gs;
    base.eval_grad_in_place(x, g);
    m.eval_grad_in_place(xs, gs);
    EXPECT_TRUE(gs.isApprox(Vec(g.cwiseProduct(d)), 0.0));
    Vec ce, ces, ci, cis;
    base.eval_ce_in_place(x, ce);
    m.eval_ce_in_place(xs, ces);
    base.eval_ci_in_place(x, ci);
    m.eval_ci_in_place(xs, cis);
    EXPECT_TRUE(ces.isApprox(ce, 0.0));
    EXPECT_TRUE(cis.isApprox(ci, 0.0));

    SpMatRM je, jes;
    base.eval_jac_e_in_place(x, je);
    m.eval_jac_e_in_place(xs, jes);
    EXPECT_TRUE(Eigen::MatrixXd(jes).isApprox(Eigen::MatrixXd(je) * d.asDiagonal(), 0.0));
    SpMatRM ji, jis;
    base.eval_jac_i_in_place(x, ji);
    m.eval_jac_i_in_place(xs, jis);
    EXPECT_TRUE(Eigen::MatrixXd(jis).isApprox(Eigen::MatrixXd(ji) * d.asDiagonal(), 0.0));

    const Vec le = Vec::Constant(base.me(), 0.5), li = Vec::Constant(base.mi(), 2.0);
    SpMatRM h, hs;
    base.eval_hess_in_place(x, 0.75, le, li, h);
    m.eval_hess_in_place(xs, 0.75, le, li, hs);
    EXPECT_TRUE(Eigen::MatrixXd(hs).isApprox(
        Eigen::MatrixXd(d.asDiagonal() * Eigen::MatrixXd(h) * d.asDiagonal()), 0.0));
    EXPECT_EQ(h.nonZeros(), hs.nonZeros()) << "the pattern is the model's own";

    double f = 0.0;
    Vec vce, vci;
    m.eval_values(xs, f, vce, vci);
    EXPECT_EQ(base.eval_f(x), f);
    EXPECT_TRUE(vce.isApprox(ce, 0.0));

    // The box as the absent-bound rule reads it at the default threshold,
    // divided by d: an absent side is an infinity and stays one.
    Vec lower_read = base.lower();
    Vec upper_read = base.upper();
    hven::detail::normalize_bounds(lower_read, hven::detail::kDefaultInfiniteBound);
    hven::detail::normalize_bounds(upper_read, hven::detail::kDefaultInfiniteBound);
    EXPECT_TRUE(m.lower().cwiseEqual(Vec(lower_read.cwiseQuotient(d))).all());
    EXPECT_TRUE(m.upper().cwiseEqual(Vec(upper_read.cwiseQuotient(d))).all());
    EXPECT_TRUE(m.start_point().isApprox(xs, 0.0));
    HVEN_SUPPRESS_DEPRECATED_BEGIN
    EXPECT_TRUE(m.eval_grad(xs).isApprox(gs, 0.0));
    EXPECT_TRUE(m.eval_ce(xs).isApprox(ce, 0.0));
    EXPECT_TRUE(m.eval_ci(xs).isApprox(ci, 0.0));
    EXPECT_TRUE(Eigen::MatrixXd(m.eval_jac_e(xs)).isApprox(Eigen::MatrixXd(jes), 0.0));
    EXPECT_TRUE(Eigen::MatrixXd(m.eval_jac_i(xs)).isApprox(Eigen::MatrixXd(jis), 0.0));
    EXPECT_TRUE(Eigen::MatrixXd(m.eval_hess(xs, 0.75, le, li)).isApprox(Eigen::MatrixXd(hs), 0.0));
    HVEN_SUPPRESS_DEPRECATED_END
}

TEST(ColumnScaledModel, AnInfiniteBoundStaysInfinite) {
    PolyFitModel base;
    class Unbounded final : public NlpModel {
      public:
        explicit Unbounded(const NlpModel &m) : m_(m) {}
        Index n() const override { return m_.n(); }
        Index me() const override { return m_.me(); }
        Index mi() const override { return m_.mi(); }
        double eval_f(const Vec &x) const override { return m_.eval_f(x); }
        HVEN_SUPPRESS_DEPRECATED_BEGIN
        Vec eval_grad(const Vec &x) const override { return m_.eval_grad(x); }
        Vec eval_ce(const Vec &x) const override { return m_.eval_ce(x); }
        Vec eval_ci(const Vec &x) const override { return m_.eval_ci(x); }
        SpMatRM eval_hess(const Vec &x, double w, const Vec &a, const Vec &b) const override {
            return m_.eval_hess(x, w, a, b);
        }
        SpMatRM eval_jac_e(const Vec &x) const override { return m_.eval_jac_e(x); }
        SpMatRM eval_jac_i(const Vec &x) const override { return m_.eval_jac_i(x); }
        HVEN_SUPPRESS_DEPRECATED_END
        const Vec &lower() const override { return lo_; }
        const Vec &upper() const override { return up_; }
        Vec start_point() const override { return m_.start_point(); }

      private:
        const NlpModel &m_;
        Vec lo_ = Vec::Constant(6, -std::numeric_limits<double>::infinity());
        Vec up_ = Vec::Constant(6, std::numeric_limits<double>::infinity());
    } unbounded(base);
    const ColumnScaledModel m(unbounded, Vec::Constant(6, 0.25));
    EXPECT_TRUE(std::isinf(m.lower()(2)) && m.lower()(2) < 0.0);
    EXPECT_TRUE(std::isinf(m.upper()(5)) && m.upper()(5) > 0.0);
}

TEST(ColumnScaledModel, BadFactorsAreRefused) {
    PolyFitModel base;
    EXPECT_THROW(ColumnScaledModel(base, Vec::Ones(5)), std::invalid_argument);
    Vec d = Vec::Ones(6);
    d(2) = 0.0;
    EXPECT_THROW(ColumnScaledModel(base, d), std::invalid_argument);
    d(2) = -1.0;
    EXPECT_THROW(ColumnScaledModel(base, d), std::invalid_argument);
    d(2) = std::numeric_limits<double>::quiet_NaN();
    EXPECT_THROW(ColumnScaledModel(base, d), std::invalid_argument);
    d(2) = std::numeric_limits<double>::infinity();
    EXPECT_THROW(ColumnScaledModel(base, d), std::invalid_argument);
}

// ===========================================================================
// (c) THE OPTION
// ===========================================================================

TEST(ColumnScalingOption, TheShippedDefaultIsAutoAtTheHalfPrecisionGate) {
    const SqpOptions o;
    EXPECT_EQ(SqpColumnScaling::kAuto, o.column_scaling);
    EXPECT_FALSE(o.row_scaling) << "the row layer stays opt-in";
    EXPECT_DOUBLE_EQ(std::ldexp(1.0, 26), o.column_scaling_threshold);
    EXPECT_DOUBLE_EQ(1.0 / std::sqrt(std::numeric_limits<double>::epsilon()),
                     o.column_scaling_threshold);
}

TEST(ColumnScalingOption, ValidationRefusesTheSentinelAndABadThreshold) {
    SqpOptions o;
    o.column_scaling = static_cast<SqpColumnScaling>(3);
    EXPECT_THROW(SqpSolver{o}, std::invalid_argument);
    for (const double t : {0.5, 0.0, -1.0, std::numeric_limits<double>::quiet_NaN(),
                           std::numeric_limits<double>::infinity()}) {
        SqpOptions p;
        p.column_scaling_threshold = t;
        EXPECT_THROW(SqpSolver{p}, std::invalid_argument) << t;
    }
    SqpOptions ok;
    ok.column_scaling_threshold = 1.0;
    EXPECT_NO_THROW(SqpSolver{ok});
}

TEST(ColumnScalingOption, TheDumpCarriesBothFields) {
    SqpOptions o;
    o.column_scaling = SqpColumnScaling::kAuto;
    o.column_scaling_threshold = 4096.0;
    std::ostringstream os;
    dump_options(o, os);
    const std::string s = os.str();
    EXPECT_NE(std::string::npos, s.find("column_scaling = kAuto")) << s;
    EXPECT_NE(std::string::npos, s.find("column_scaling_threshold = 4096")) << s;
    for (const auto mode : {SqpColumnScaling::kOff, SqpColumnScaling::kAlways}) {
        SqpOptions p;
        p.column_scaling = mode;
        std::ostringstream q;
        dump_options(p, q);
        EXPECT_NE(std::string::npos,
                  q.str().find(mode == SqpColumnScaling::kOff ? "column_scaling = kOff"
                                                              : "column_scaling = kAlways"));
    }
}

// ===========================================================================
// (d) THE DRIVER
// ===========================================================================

void expect_caller_certified(const NlpModel &model, const SqpResult &sol) {
    // AN INDEPENDENT MEASUREMENT of the caller's own problem at the returned point
    // and prices: the model-taking evaluate_kkt knows nothing about any factor.
    const SqpKkt k =
        evaluate_kkt(model, sol.x, hven::detail::engine_rows(sol).lambda_e,
                     hven::detail::engine_rows(sol).lambda_i, SqpOptions{}.common.feasibility_tol);
    EXPECT_DOUBLE_EQ(k.stationarity, sol.convergence.stationarity);
    EXPECT_DOUBLE_EQ(k.feasibility, sol.convergence.feasibility);
    EXPECT_DOUBLE_EQ(k.complementarity, sol.convergence.complementarity);
    EXPECT_DOUBLE_EQ(k.residual(), sol.convergence.kkt_residual);
    ASSERT_EQ(k.z.size(), sol.z.size());
    for (Index i = 0; i < sol.z.size(); ++i) {
        EXPECT_DOUBLE_EQ(k.z(i), sol.z(i)) << "bound price " << i;
    }
    EXPECT_LE(k.feasibility, SqpOptions{}.common.feasibility_tol)
        << "feasible in the caller's units";
    EXPECT_DOUBLE_EQ(model.eval_f(sol.x), sol.f);
    // THE SHARED FOUR, by their one definition, on the caller's own evaluations.
    Vec g, ce, ci;
    SpMatRM je, ji;
    model.eval_grad_in_place(sol.x, g);
    model.eval_ce_in_place(sol.x, ce);
    model.eval_ci_in_place(sol.x, ci);
    model.eval_jac_e_in_place(sol.x, je);
    model.eval_jac_i_in_place(sol.x, ji);
    const hven::detail::DeclaredDiagnostics dd = hven::detail::compute_declared_diagnostics(
        sol.x, hven::detail::engine_rows(sol).lambda_e, hven::detail::engine_rows(sol).lambda_i,
        sol.z, g, je, ji, ce, ci, model.lower(), model.upper(), {});
    EXPECT_DOUBLE_EQ(dd.stationarity, sol.stationarity);
    EXPECT_DOUBLE_EQ(dd.feasibility_e, hven::detail::engine_rows(sol).feasibility_e);
    EXPECT_DOUBLE_EQ(dd.feasibility_i, hven::detail::engine_rows(sol).feasibility_i);
    EXPECT_DOUBLE_EQ(dd.complementarity, sol.complementarity);
}

TEST(ColumnScalingDriver, AutoSolvesTheBadlyScaledFitInTheCallersUnits) {
    PolyFitModel model;
    SqpOptions opts;
    opts.column_scaling = SqpColumnScaling::kAuto;
    opts.column_scaling_threshold = kFixtureGate;
    SqpSolver driver{opts};
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(SolveStatus::kOptimal, sol.status);
    EXPECT_TRUE(sol.scaling.columns_active);
    EXPECT_TRUE(sol.scaling.active) << "kAuto engages the row/objective layer when it fires";
    EXPECT_DOUBLE_EQ(65536.0, sol.scaling.column_spread);
    EXPECT_DOUBLE_EQ(1.0 / 256.0, sol.scaling.column_min);
    EXPECT_DOUBLE_EQ(256.0, sol.scaling.column_max);
    const Vec xs = model.x_star();
    for (Index i = 0; i < 6; ++i) {
        EXPECT_NEAR(xs(i), sol.x(i), 1e-6 * std::max(1e-4, std::abs(xs(i)))) << i;
    }
    expect_caller_certified(model, sol);
    // The warm start carries the caller's point and prices, and none of the
    // scaled-space state.
    ASSERT_TRUE(SqpWarmAccess::state(sol.sqp_warm_start).valid);
    EXPECT_TRUE(SqpWarmAccess::state(sol.sqp_warm_start).x.isApprox(sol.x, 0.0));
    EXPECT_TRUE(SqpWarmAccess::state(sol.sqp_warm_start).z.isApprox(sol.z, 0.0));
    EXPECT_DOUBLE_EQ(-1.0, SqpWarmAccess::state(sol.sqp_warm_start).tr_radius);
    EXPECT_DOUBLE_EQ(-1.0, SqpWarmAccess::state(sol.sqp_warm_start).funnel_width);
    EXPECT_EQ(nullptr, SqpWarmAccess::state(sol.sqp_warm_start).hot);
    EXPECT_FALSE(SqpWarmAccess::state(sol.sqp_warm_start).has_prox_center);
}

TEST(ColumnScalingDriver, AnActiveBoundsPriceIsReMeasuredInTheCallersUnits) {
    // p1 <= 1.5 binds (y1 = 2): the optimum interpolates (1, 1.5, 0.5), a = (1, 0.0125,
    // -7.5e-5), and the cap's price is the objective's pull, |p1 - y1| = 0.5. The
    // engine's price is z~ = d z with d = 64 on that column; the export must be the
    // caller's, measured on its own model.
    PolyFitModel model(1.5);
    SqpOptions opts;
    opts.column_scaling = SqpColumnScaling::kAuto;
    opts.column_scaling_threshold = kFixtureGate;
    SqpSolver driver{opts};
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(SolveStatus::kOptimal, sol.status);
    ASSERT_TRUE(sol.scaling.columns_active);
    const double xs[6] = {1.0, 0.0125, -7.5e-5, 1.0, 1.5, 0.5};
    for (Index i = 0; i < 6; ++i) {
        EXPECT_NEAR(xs[i], sol.x(i), 1e-6 * std::max(1e-4, std::abs(xs[i]))) << i;
    }
    EXPECT_NEAR(0.5, std::abs(sol.z(4)), 1e-6) << "the cap's price, in the caller's units";
    expect_caller_certified(model, sol);
}

TEST(ColumnScalingDriver, AlwaysScalesTheColumnsAloneWhenTheRowLayerIsOff) {
    PolyFitModel model;
    SqpOptions opts;
    opts.column_scaling = SqpColumnScaling::kAlways;
    SqpSolver driver{opts};
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(SolveStatus::kOptimal, sol.status);
    EXPECT_TRUE(sol.scaling.columns_active);
    EXPECT_FALSE(sol.scaling.active) << "kAlways leaves the row layer to enable_scaling";
    expect_caller_certified(model, sol);
}

void expect_same_solve(const SqpResult &a, const SqpResult &b) {
    EXPECT_EQ(a.status, b.status);
    EXPECT_TRUE(a.x.isApprox(b.x, 0.0));
    EXPECT_TRUE(
        hven::detail::engine_rows(a).lambda_e.isApprox(hven::detail::engine_rows(b).lambda_e, 0.0));
    EXPECT_TRUE(
        hven::detail::engine_rows(a).lambda_i.isApprox(hven::detail::engine_rows(b).lambda_i, 0.0));
    EXPECT_TRUE(a.z.isApprox(b.z, 0.0));
    EXPECT_EQ(a.f, b.f);
    EXPECT_EQ(a.convergence.kkt_residual, b.convergence.kkt_residual);
    EXPECT_EQ(a.history.size(), b.history.size());
    EXPECT_EQ(a.counters.major_iters, b.counters.major_iters);
    EXPECT_EQ(a.counters.qp_minor_iters, b.counters.qp_minor_iters);
    EXPECT_EQ(a.counters.factorizations, b.counters.factorizations);
    EXPECT_EQ(a.counters.diagnostics.evals_values + 1, b.counters.diagnostics.evals_values)
        << "the rule's Jacobian probe is counted as the warm probe is";
    EXPECT_EQ(a.counters.evals_full, b.counters.evals_full)
        << "the rule's Jacobian call is not a full evaluation";
    EXPECT_EQ(a.counters.diagnostics.eval_hess_calls, b.counters.diagnostics.eval_hess_calls);
    EXPECT_EQ(a.counters.scaled_convergence_refusals, b.counters.scaled_convergence_refusals);
    EXPECT_FALSE(b.scaling.columns_active);
    EXPECT_FALSE(b.scaling.active);
}

// Forwards every call to a model and counts the derivative calls by kind.
class CountingModel final : public NlpModel {
  public:
    explicit CountingModel(const NlpModel &m) : m_(m) {}
    mutable long grads = 0, jacs = 0, hess = 0, values = 0;
    Index n() const override { return m_.n(); }
    Index me() const override { return m_.me(); }
    Index mi() const override { return m_.mi(); }
    double eval_f(const Vec &x) const override {
        ++values;
        return m_.eval_f(x);
    }
    HVEN_SUPPRESS_DEPRECATED_BEGIN
    Vec eval_grad(const Vec &x) const override {
        ++grads;
        return m_.eval_grad(x);
    }
    Vec eval_ce(const Vec &x) const override { return m_.eval_ce(x); }
    Vec eval_ci(const Vec &x) const override { return m_.eval_ci(x); }
    SpMatRM eval_hess(const Vec &x, double w, const Vec &a, const Vec &b) const override {
        ++hess;
        return m_.eval_hess(x, w, a, b);
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        ++jacs;
        return m_.eval_jac_e(x);
    }
    SpMatRM eval_jac_i(const Vec &x) const override {
        ++jacs;
        return m_.eval_jac_i(x);
    }
    HVEN_SUPPRESS_DEPRECATED_END
    const Vec &lower() const override { return m_.lower(); }
    const Vec &upper() const override { return m_.upper(); }
    Vec start_point() const override { return m_.start_point(); }

  private:
    const NlpModel &m_;
};

TEST(ColumnScalingDriver, TheRuleCostsOneJacobianCallAndNothingElse) {
    test_support::Hs14Model base;
    CountingModel off_model(base), on_model(base);
    SqpSolver off{off_options()};
    const SqpResult a = off.solve(hven::detail::problem_ref(off_model), base.start_point());
    SqpOptions opts;
    opts.column_scaling = SqpColumnScaling::kAuto;
    opts.column_scaling_threshold = kFixtureGate;
    SqpSolver on{opts};
    const SqpResult b = on.solve(hven::detail::problem_ref(on_model), base.start_point());
    ASSERT_FALSE(b.scaling.columns_active);
    EXPECT_EQ(off_model.values, on_model.values);
    EXPECT_EQ(off_model.grads, on_model.grads);
    EXPECT_EQ(off_model.hess, on_model.hess);
    EXPECT_EQ(off_model.jacs + 2, on_model.jacs) << "one call per Jacobian block (me, mi > 0)";
}

TEST(ColumnScalingDriver, BelowTheGateAutoIsTheOffSolve) {
    test_support::Hs14Model model;
    SqpSolver off{off_options()};
    const SqpResult a = off.solve(hven::detail::problem_ref(model), model.start_point());
    SqpOptions opts;
    opts.column_scaling = SqpColumnScaling::kAuto;
    opts.column_scaling_threshold = kFixtureGate;
    SqpSolver on{opts};
    const SqpResult b = on.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(SolveStatus::kOptimal, a.status);
    EXPECT_LT(b.scaling.column_spread, opts.column_scaling_threshold);
    EXPECT_GE(b.scaling.column_spread, 1.0);
    expect_same_solve(a, b);
}

TEST(ColumnScalingDriver, TheIterationEventCarriesTheCallersPointAndPrices) {
    PolyFitModel model(1.5); // the cap binds, so a bound price is nonzero (z~ = 64 z)
    SqpOptions opts;
    opts.column_scaling = SqpColumnScaling::kAuto;
    opts.column_scaling_threshold = kFixtureGate;
    SqpSolver driver{opts};
    Vec last_x, last_z;
    driver.set_iteration_callback([&](const IterationEvent &ev) {
        last_x = ev.x;
        last_z = ev.z;
        return CallbackAction::kContinue;
    });
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(SolveStatus::kOptimal, sol.status);
    ASSERT_EQ(6, last_x.size());
    // The terminal row's event describes the returned point, in the caller's units:
    // the same doubles (the factors are powers of two).
    EXPECT_TRUE(last_x.isApprox(sol.x, 0.0)) << last_x.transpose() << " vs " << sol.x.transpose();
    ASSERT_GT(std::abs(sol.z(4)), 0.1) << "the fixture's premise: a live bound price";
    for (Index i = 0; i < 6; ++i) {
        EXPECT_NEAR(sol.z(i), last_z(i), 1e-9) << i;
    }
}

// THE WARM START'S SCALED-SPACE STATE IS NOT CARRIED IN. A radius is an l-infinity
// box in the variables the solve ran in; a caller-space radius read as a scaled one
// would be wrong by the factors, so the column-scaled solve starts at trust_region_initial.
TEST(ColumnScalingDriver, ACallerSpaceRadiusIsNotCarriedIntoAScaledSolve) {
    PolyFitModel model;
    SqpSolver plain{off_options()};
    SqpResult cold = plain.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(SolveStatus::kOptimal, cold.status);
    hven::detail::SqpWarmState warm = SqpWarmAccess::state(cold.sqp_warm_start);
    warm.tr_radius = 0.125; // a carried radius distinct from trust_region_initial
    warm.x = model.start_point();
    // the control: an unscaled warm solve takes the radius
    SqpOptions off_warm = off_options();
    off_warm.common.start_level = StartLevel::kWarm;
    SqpSolver control{off_warm};
    const SqpResult c = control.solve(hven::detail::problem_ref(model), model.start_point(),
                                      SqpWarmAccess::wrap(warm), SolveBudget{});
    ASSERT_FALSE(c.history.empty());
    ASSERT_DOUBLE_EQ(0.125, c.history.front().sqp->trust_radius) << "the premise: kWarm carries it";
    SqpOptions opts = off_warm;
    opts.column_scaling =
        SqpColumnScaling::kAlways; // the row layer off: its own ingest refusal would hide this one
    SqpSolver scaled{opts};
    const SqpResult s = scaled.solve(hven::detail::problem_ref(model), model.start_point(),
                                     SqpWarmAccess::wrap(warm), SolveBudget{});
    ASSERT_TRUE(s.scaling.columns_active);
    ASSERT_FALSE(s.history.empty());
    EXPECT_DOUBLE_EQ(opts.trust_region_initial, s.history.front().sqp->trust_radius);
    EXPECT_EQ(SolveStatus::kOptimal, s.status);
}

// ===========================================================================
// THE INFEASIBLE CIRCLE AND LINE, one variable in units of 1e-4: x0^2 + (1e-4 y)^2 = 1
// and x0 + 1e-4 y = 2 have no common point, so the solve ends in restoration. The
// column-scaled solve must be EXACTLY the unscaled solve of the column-scaled model
// -- restoration included, whose feasibility model is built around the scaled model
// and must not scale its variables a second time -- mapped back.
// ===========================================================================
class ScaledInfeasibleModel : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 2; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return x(0) + 1e-4 * x(1); }
    Vec eval_grad(const Vec &) const override { return (Vec(2) << 1.0, 1e-4).finished(); }
    Vec eval_ce(const Vec &x) const override {
        const double y = 1e-4 * x(1);
        return (Vec(2) << x(0) * x(0) + y * y - 1.0, x(0) + y - 2.0).finished();
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double, const Vec &lambda_e, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = 2.0 * lambda_e(0);
        h.insert(1, 1) = 2.0e-8 * lambda_e(0);
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM j(2, 2);
        j.insert(0, 0) = 2.0 * x(0);
        j.insert(0, 1) = 2.0e-8 * x(1);
        j.insert(1, 0) = 1.0;
        j.insert(1, 1) = 1.0e-4;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return (Vec(2) << 2.0, 2.0e4).finished(); }

  private:
    Vec lower_ = (Vec(2) << -10.0, -1e5).finished();
    Vec upper_ = (Vec(2) << 0.5, 1e5).finished(); // x0's cap binds in restoration
};

// THE EQUIVALENCE, every exported vector: the scaled solve's x, lambda and z are the
// reference's mapped (x = d x~, z = z~ / d), on EVERY status -- a bound price the
// inner finish exported from the feasibility problem (any restoration exit that
// adopted its prices) is mapped, grad L's is re-measured, and on these fixtures the
// re-measure is bit-equal to the map (power-of-two d). scaled_kkt_residual is the
// inner residual under the column layer alone.
struct Equivalence {
    SqpResult ref;
    SqpResult sol;
    Vec d;
};

template <class Model> Equivalence expect_scaled_equivalence(const Model &model, int max_iter) {
    const Vec x0 = model.start_point();
    // The rule reads the start PROJECTED onto the box, as the solve starts there.
    SpMatRM je;
    model.eval_jac_e_in_place(x0.cwiseMax(model.lower()).cwiseMin(model.upper()), je);
    ColumnScalingRule rule;
    rule.threshold = 1.0;
    rule.factor_limit = SqpOptions{}.column_scaling_factor_max; // the driver\'s kAlways clamp
    const ColumnScaling cs = compute_column_scaling(model.n(), je, SpMatRM(0, model.n()), rule);
    EXPECT_TRUE(cs.active);
    Equivalence e;
    e.d = cs.active ? cs.cols : Vec::Ones(model.n());

    SqpOptions opts = off_options();
    opts.common.max_iterations = max_iter;
    SqpSolver plain{opts};
    const ColumnScaledModel scaled_model(model, e.d);
    e.ref = plain.solve(hven::detail::problem_ref(scaled_model), scaled_model.to_scaled(x0));

    opts.column_scaling = SqpColumnScaling::kAlways;
    SqpSolver driver{opts};
    e.sol = driver.solve(hven::detail::problem_ref(model), x0);
    const SqpResult &ref = e.ref;
    const SqpResult &sol = e.sol;
    EXPECT_TRUE(sol.scaling.columns_active);
    EXPECT_FALSE(sol.scaling.active);

    EXPECT_EQ(ref.status, sol.status);
    EXPECT_EQ(ref.infeasibility_certified, sol.infeasibility_certified);
    EXPECT_EQ(ref.counters.major_iters, sol.counters.major_iters);
    EXPECT_EQ(ref.counters.restoration_iters, sol.counters.restoration_iters);
    EXPECT_EQ(ref.counters.restoration_entries, sol.counters.restoration_entries);
    EXPECT_EQ(ref.counters.qp_minor_iters, sol.counters.qp_minor_iters);
    EXPECT_EQ(ref.counters.factorizations, sol.counters.factorizations);
    EXPECT_EQ(ref.counters.diagnostics.restoration_h_out,
              sol.counters.diagnostics.restoration_h_out);
    EXPECT_EQ(ref.counters.evals_full + 1, sol.counters.evals_full) << "the re-measurement";
    EXPECT_EQ(ref.counters.diagnostics.evals_values + 2, sol.counters.diagnostics.evals_values)
        << "the rule's read and its confirmation read";
    EXPECT_EQ(ref.history.size(), sol.history.size());
    EXPECT_TRUE(sol.x.isApprox(scaled_model.to_caller(ref.x), 0.0));
    EXPECT_TRUE(hven::detail::engine_rows(sol).lambda_e.isApprox(
        hven::detail::engine_rows(ref).lambda_e, 0.0));
    EXPECT_TRUE(hven::detail::engine_rows(sol).lambda_i.isApprox(
        hven::detail::engine_rows(ref).lambda_i, 0.0));
    EXPECT_EQ(ref.z.size(), sol.z.size());
    if (ref.z.size() == sol.z.size()) {
        EXPECT_TRUE(sol.z.isApprox(Vec(ref.z.cwiseQuotient(e.d)), 0.0))
            << sol.z.transpose() << " vs " << ref.z.transpose() << " / d";
    }
    EXPECT_EQ(ref.convergence.kkt_residual, sol.scaling.scaled_kkt_residual)
        << "the inner residual, under the column layer alone";
    return e;
}

TEST(ColumnScalingDriver, TheScaledSolveIsTheUnscaledSolveOfTheScaledModel) {
    ScaledInfeasibleModel model;
    const Equivalence e = expect_scaled_equivalence(model, 60);
    ASSERT_GE(e.ref.counters.restoration_iters, 1) << "the premise: restoration runs";
    std::printf("[ SCL ] scaled-model equivalence: status %d majors %ld resto %ld\n",
                static_cast<int>(e.sol.status), static_cast<long>(e.sol.counters.major_iters),
                static_cast<long>(e.sol.counters.restoration_iters));
}

// ===========================================================================
// THE BOX-BLOCKED EQUALITY, one variable in units of 1e4: 1e-4 x0 = 5 with
// 0 <= x0 <= 1e4 is out of reach, so restoration ends on x0's cap, where the
// feasibility problem's bound price (the certificate's, -1 in the row's units) and
// grad L's (0: lambda_e cancels the objective there) differ. min 1/2 (1e-4 x0)^2 +
// 1/2 x1^2, x1 in [0, 1].
// ===========================================================================
class ScaledBoxBlockedModel : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override {
        const double y = 1e-4 * x(0);
        return 0.5 * (y * y + x(1) * x(1));
    }
    Vec eval_grad(const Vec &x) const override { return (Vec(2) << 1e-8 * x(0), x(1)).finished(); }
    Vec eval_ce(const Vec &x) const override { return Vec::Constant(1, 1e-4 * x(0) - 5.0); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = 1e-8 * obj_scale;
        h.insert(1, 1) = obj_scale;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override {
        SpMatRM j(1, 2);
        j.insert(0, 0) = 1e-4;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return (Vec(2) << 5e3, 0.5).finished(); }

  private:
    Vec lower_ = Vec::Zero(2);
    Vec upper_ = (Vec(2) << 1e4, 1.0).finished();
};

// THE MIRROR, on the floor: 1e-4 x0 = -5 with 0 <= x0 <= 1e4 is out of reach the other
// way, so restoration ends on x0's LOWER bound and the price sits in z_lower.
class ScaledFloorBlockedModel final : public ScaledBoxBlockedModel {
  public:
    Vec eval_ce(const Vec &x) const override { return Vec::Constant(1, 1e-4 * x(0) + 5.0); }
};

TEST(ColumnScalingDriver, ACertifiedExitMapsTheFeasibilityPrice) {
    // Restoration ends on x0's cap: the certificate's price there is not grad L's,
    // which a re-measurement would have exported instead.
    ScaledBoxBlockedModel model;
    const Equivalence e = expect_scaled_equivalence(model, 60);
    ASSERT_EQ(SolveStatus::kInfeasible, e.sol.status);
    ASSERT_TRUE(e.sol.infeasibility_certified);
    const SqpKkt k = evaluate_kkt(model, e.sol.x, hven::detail::engine_rows(e.sol).lambda_e,
                                  hven::detail::engine_rows(e.sol).lambda_i, 1e-6);
    ASSERT_LT(e.sol.z(0), 0.0) << "the premise: the cap carries the certificate's price";
    EXPECT_NE(k.z(0), e.sol.z(0)) << "the premise: grad L's price differs";
}

TEST(ColumnScalingDriver, ARestorationExitAtTheCapMapsTheFeasibilityPriceToo) {
    // THE SAME EXPORT ON EVERY STATUS: restoration adopts its own prices on every
    // exit that moved x, so a solve the iteration cap stops inside restoration
    // (kIterationLimit) exports the feasibility problem's price as the certified exit does.
    // Swept over the caps that end before, inside and after the phase.
    ScaledInfeasibleModel model;
    bool saw_discriminating_max_iter = false;
    for (int cap = 1; cap <= 8; ++cap) {
        SCOPED_TRACE(cap);
        const Equivalence c = expect_scaled_equivalence(model, cap);
        const SqpKkt k = evaluate_kkt(model, c.sol.x, hven::detail::engine_rows(c.sol).lambda_e,
                                      hven::detail::engine_rows(c.sol).lambda_i, 1e-6);
        if (c.sol.status == SolveStatus::kIterationLimit && c.sol.counters.restoration_iters > 0 &&
            k.z.size() == c.sol.z.size() && !k.z.isApprox(c.sol.z, 1e-6)) {
            saw_discriminating_max_iter = true;
        }
    }
    EXPECT_TRUE(saw_discriminating_max_iter)
        << "the premise: a kMaxIter restoration exit whose price is not grad L's";
}

TEST(ColumnScalingDriver, TheWarmStartCrossesBothWays) {
    PolyFitModel model;
    SqpOptions opts;
    opts.column_scaling = SqpColumnScaling::kAuto;
    opts.column_scaling_threshold = kFixtureGate;
    SqpSolver first{opts};
    const SqpResult cold = first.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(SolveStatus::kOptimal, cold.status);

    // INTO A COLUMN-SCALED SOLVE: x / d, z * d on the way in.
    SqpOptions warm_opts = opts;
    warm_opts.common.start_level = StartLevel::kWarm;
    SqpSolver second{warm_opts};
    Vec first_x;
    second.set_iteration_callback([&](const IterationEvent &ev) {
        if (first_x.size() == 0) {
            first_x = ev.x;
        }
        return CallbackAction::kContinue;
    });
    const SqpResult again = second.solve(hven::detail::problem_ref(model), model.start_point(),
                                         cold.sqp_warm_start, SolveBudget{});
    // The first major stands on the warm point: x~ = x / d in, x = d x~ out, the same
    // doubles (power-of-two d).
    EXPECT_TRUE(first_x.isApprox(SqpWarmAccess::state(cold.sqp_warm_start).x, 0.0))
        << first_x.transpose() << " vs " << SqpWarmAccess::state(cold.sqp_warm_start).x.transpose();
    EXPECT_NE(StartLevel::kCold, again.counters.start_level_used);
    ASSERT_EQ(SolveStatus::kOptimal, again.status);
    EXPECT_TRUE(again.scaling.columns_active);
    std::printf("[ SCL ] warm re-solve: cold majors %ld, warm majors %ld\n",
                static_cast<long>(cold.counters.major_iters),
                static_cast<long>(again.counters.major_iters));
    EXPECT_LE(again.counters.major_iters, 1) << "it starts at the optimum, in the right units";
    for (Index i = 0; i < 6; ++i) {
        EXPECT_NEAR(cold.x(i), again.x(i), 1e-8 * std::max(1e-4, std::abs(cold.x(i)))) << i;
    }

    // INTO AN UNSCALED SOLVE: the export is in the caller's units.
    SqpOptions plain = off_options();
    plain.common.start_level = StartLevel::kWarm;
    SqpSolver third{plain};
    const SqpResult crossed = third.solve(hven::detail::problem_ref(model), model.start_point(),
                                          cold.sqp_warm_start, SolveBudget{});
    EXPECT_NE(StartLevel::kCold, crossed.counters.start_level_used);
    ASSERT_EQ(SolveStatus::kOptimal, crossed.status);
    EXPECT_FALSE(crossed.scaling.columns_active);
    for (Index i = 0; i < 6; ++i) {
        EXPECT_NEAR(cold.x(i), crossed.x(i), 1e-8 * std::max(1e-4, std::abs(cold.x(i)))) << i;
    }
}

// ===========================================================================
// THE BILINEAR ROW: x0 x1 = 2, so the Jacobian (x1, x0) -- and with it the rule's
// spread -- depends on the point read. Near (1, 2) it is 2 (below kAuto's gate); at
// (1/100, 200) it is ~2^14 (above it). min 1/2 ||x - (1, 2)||^2.
// ===========================================================================
class BilinearRowModel : public NlpModel {
  public:
    BilinearRowModel() = default;
    BilinearRowModel(Vec lower, Vec upper) : lower_(std::move(lower)), upper_(std::move(upper)) {}
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override {
        return 0.5 * ((x(0) - 1.0) * (x(0) - 1.0) + (x(1) - 2.0) * (x(1) - 2.0));
    }
    Vec eval_grad(const Vec &x) const override {
        return (Vec(2) << x(0) - 1.0, x(1) - 2.0).finished();
    }
    Vec eval_ce(const Vec &x) const override { return Vec::Constant(1, x(0) * x(1) - 2.0); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &lambda_e,
                      const Vec &) const override {
        SpMatRM h(2, 2);
        const double l = lambda_e.size() > 0 ? lambda_e(0) : 0.0;
        h.insert(0, 0) = obj_scale;
        h.insert(0, 1) = l; // the upper triangle only (nlp_model.h)
        h.insert(1, 1) = obj_scale;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM j(1, 2);
        j.insert(0, 0) = x(1);
        j.insert(0, 1) = x(0);
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return (Vec(2) << 1.0, 2.0).finished(); }

  private:
    Vec lower_ = Vec::Constant(2, 1e-3);
    Vec upper_ = Vec::Constant(2, 1e3);
};

double rule_spread_at(const NlpModel &model, const Vec &x) {
    SpMatRM je;
    model.eval_jac_e_in_place(x, je);
    return compute_column_scaling(model.n(), je, SpMatRM(0, model.n()), ColumnScalingRule{}).spread;
}

TEST(ColumnScalingDriver, TheRuleReadsTheWarmPointWhenTheIngestWouldTakeIt) {
    BilinearRowModel model;
    const Vec far = (Vec(2) << 0.01, 200.0).finished();
    const double spread_x0 = rule_spread_at(model, model.start_point());
    const double spread_warm = rule_spread_at(model, far);
    ASSERT_LT(spread_x0, 1e3) << "the premise: x0 is below the gate";
    ASSERT_GE(spread_warm, 1e3) << "the premise: the warm point is above it";

    // A valid warm object (dimensions and working set from a real solve), moved to
    // the far point.
    SqpSolver plain{off_options()};
    const SqpResult seed = plain.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_TRUE(SqpWarmAccess::state(seed.sqp_warm_start).valid);
    hven::detail::SqpWarmState warm = SqpWarmAccess::state(seed.sqp_warm_start);
    warm.x = far;

    SqpOptions opts;
    opts.column_scaling = SqpColumnScaling::kAuto;
    opts.column_scaling_threshold = kFixtureGate;
    opts.common.start_level = StartLevel::kWarm;
    SqpSolver warm_driver{opts};
    const SqpResult w = warm_driver.solve(hven::detail::problem_ref(model), model.start_point(),
                                          SqpWarmAccess::wrap(warm), SolveBudget{});
    EXPECT_NE(StartLevel::kCold, w.counters.start_level_used);
    EXPECT_TRUE(w.scaling.columns_active) << "the rule read warm.x";
    EXPECT_DOUBLE_EQ(spread_warm, w.scaling.column_spread);

    // AT A kCold CEILING the ingest never takes warm.x, so neither does the rule.
    opts.common.start_level = StartLevel::kCold;
    SqpSolver cold_driver{opts};
    const SqpResult c = cold_driver.solve(hven::detail::problem_ref(model), model.start_point(),
                                          SqpWarmAccess::wrap(warm), SolveBudget{});
    EXPECT_EQ(StartLevel::kCold, c.counters.start_level_used);
    EXPECT_FALSE(c.scaling.columns_active) << "the rule read x0";
    EXPECT_DOUBLE_EQ(spread_x0, c.scaling.column_spread);

    // AN INVALID warm object: x0 is read.
    opts.common.start_level = StartLevel::kWarm;
    SqpSolver invalid_driver{opts};
    const SqpResult i =
        invalid_driver.solve(hven::detail::problem_ref(model), model.start_point(),
                             SqpWarmAccess::wrap(hven::detail::SqpWarmState{}), SolveBudget{});
    EXPECT_FALSE(i.scaling.columns_active);
    EXPECT_DOUBLE_EQ(spread_x0, i.scaling.column_spread);
}

TEST(ColumnScalingDriver, TheRuleReadsTheStartAsTheSolveDoes) {
    // x0 = (1/100, 200) is outside x1 <= 1: projected it is (1/2, 1), below the gate;
    // verbatim it is above it. The rule follows project_start_point.
    const BilinearRowModel model((Vec(2) << 0.5, 1e-3).finished(), (Vec(2) << 1e3, 1.0).finished());
    const Vec x0 = (Vec(2) << 0.01, 200.0).finished();
    const Vec projected = x0.cwiseMax(model.lower()).cwiseMin(model.upper());
    ASSERT_LT(rule_spread_at(model, projected), 1e3);
    ASSERT_GE(rule_spread_at(model, x0), 1e3);
    SqpOptions opts;
    opts.column_scaling = SqpColumnScaling::kAuto;
    opts.column_scaling_threshold = kFixtureGate;
    opts.common.max_iterations = 5;
    SqpSolver projecting{opts};
    const SqpResult p = projecting.solve(hven::detail::problem_ref(model), x0);
    EXPECT_FALSE(p.scaling.columns_active);
    EXPECT_DOUBLE_EQ(rule_spread_at(model, projected), p.scaling.column_spread);
    opts.project_start_point = false;
    SqpSolver verbatim{opts};
    const SqpResult v = verbatim.solve(hven::detail::problem_ref(model), x0);
    EXPECT_TRUE(v.scaling.columns_active);
    EXPECT_DOUBLE_EQ(rule_spread_at(model, x0), v.scaling.column_spread);
}

TEST(ColumnScalingDriver, TheArgumentRefusalsAreSolveImplsOwn) {
    PolyFitModel model;
    SqpOptions opts;
    opts.column_scaling = SqpColumnScaling::kAuto;
    opts.column_scaling_threshold = kFixtureGate;
    SqpSolver driver{opts};
    EXPECT_THROW(driver.solve(hven::detail::problem_ref(model), Vec::Zero(5)),
                 std::invalid_argument);
    Vec bad = Vec::Zero(6);
    bad(1) = std::numeric_limits<double>::quiet_NaN();
    EXPECT_THROW(driver.solve(hven::detail::problem_ref(model), bad), std::invalid_argument);
}

// ===========================================================================
// THE THREE CONSUMERS OF ONE COUNTERS OBJECT AGREE on a fired solve: the
// `sqp.solve.end` event, the returned result and the ledger record. The column
// layer's re-measurement (+1 evals_full) and its probe (+1 evals_values) are both
// made before the emission.
// ===========================================================================
class EndSink final : public TraceSink {
  public:
    std::vector<SqpCounters> ends;
    std::vector<std::pair<bool, double>> columns; // (columns_active, col_spread) per end
    void on_ipqp_iter(const IpqpIterTraceEvent &) override {}
    void on_ipqp_reg(const IpqpRegTraceEvent &) override {}
    void on_ipqp_restart(const IpqpRestartTraceEvent &) override {}
    void on_ipqp_route(const IpqpRouteTraceEvent &) override {}
    void on_ipqp_certify(const IpqpCertifyTraceEvent &) override {}
    void on_ipqp_escape(const IpqpEscapeTraceEvent &) override {}
    void on_qp_mode(const QpModeTraceEvent &) override {}
    void on_fallback_verdict(const SqpFallbackVerdictTraceEvent &) override {}
    void on_solve_end(const SolveEndTraceEvent &e) override {
        ends.push_back(*e.sqp->counters);
        columns.emplace_back(e.sqp->columns_active, e.sqp->column_spread);
    }
};

void expect_three_consumers_agree(const SqpResult &sol, const EndSink &sink, const Ledger &ledger) {
    ASSERT_FALSE(sink.ends.empty());
    ASSERT_EQ(1u, ledger.sqp_records().size());
    const SqpCounters &t = sink.ends.back(); // the outer solve closes last
    const SqpCounters &l = ledger.sqp_records()[0].counters;
    // The column pair rides the end line: fired or not, and the spread.
    EXPECT_EQ(sol.scaling.columns_active, sink.columns.back().first);
    EXPECT_EQ(sol.scaling.column_spread, sink.columns.back().second);
    EXPECT_EQ(sol.counters.evals_full, t.evals_full);
    EXPECT_EQ(sol.counters.evals_full, l.evals_full);
    EXPECT_EQ(sol.counters.diagnostics.evals_values, t.diagnostics.evals_values);
    EXPECT_EQ(sol.counters.diagnostics.evals_values, l.diagnostics.evals_values);
    EXPECT_EQ(sol.counters.major_iters, t.major_iters);
    EXPECT_EQ(sol.counters.major_iters, l.major_iters);
    EXPECT_EQ(sol.counters.scaled_convergence_refusals, t.scaled_convergence_refusals);
    EXPECT_EQ(sol.counters.scaled_convergence_refusals, l.scaled_convergence_refusals);
}

TEST(ColumnScalingDriver, TheTraceTheResultAndTheLedgerAgreeOnAFiredSolve) {
    PolyFitModel model;
    SqpSolver plain{off_options()};
    const SqpResult ref = plain.solve(hven::detail::problem_ref(model), model.start_point());
    SqpOptions opts;
    opts.column_scaling = SqpColumnScaling::kAlways;
    SqpSolver driver{opts};
    EndSink sink;
    Ledger ledger;
    driver.attach_trace(&sink);
    driver.attach_ledger(&ledger, "scl");
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_TRUE(sol.scaling.columns_active);
    EXPECT_GT(sol.scaling.column_spread, 1.0);
    expect_three_consumers_agree(sol, sink, ledger);
    EXPECT_GE(sol.counters.diagnostics.evals_values, 1) << "the probe is in it";
    EXPECT_EQ(ref.counters.diagnostics.evals_values, 0) << "the kOff solve has no probe";

    // AND ON A SOLVE THE GATE LEFT ALONE: the probe alone, in all three.
    test_support::Hs14Model hs;
    SqpOptions auto_opts;
    auto_opts.column_scaling = SqpColumnScaling::kAuto;
    auto_opts.column_scaling_threshold = kFixtureGate;
    SqpSolver quiet{auto_opts};
    EndSink sink2;
    Ledger ledger2;
    quiet.attach_trace(&sink2);
    quiet.attach_ledger(&ledger2, "scl");
    const SqpResult q = quiet.solve(hven::detail::problem_ref(hs), hs.start_point());
    ASSERT_FALSE(q.scaling.columns_active);
    EXPECT_GE(q.scaling.column_spread, 1.0) << "the rule ran and its spread is reported";
    expect_three_consumers_agree(q, sink2, ledger2);
}

// THE DEPTH-1 EVENTS carry the caller's units in the caller's variables: each one
// is the reference's (the kOff solve of the scaled model) with its first n entries
// of x multiplied by d and of z divided by d, and nothing else moved.
template <class Model>
void expect_mapped_events(const Model &model, int max_iter, bool scaled_bound_price,
                          bool lower_side_price = false) {
    const Vec x0 = model.start_point();
    SpMatRM je;
    model.eval_jac_e_in_place(x0.cwiseMax(model.lower()).cwiseMin(model.upper()), je);
    ColumnScalingRule rule;
    rule.threshold = 1.0;
    rule.factor_limit = SqpOptions{}.column_scaling_factor_max; // the driver\'s kAlways clamp
    const ColumnScaling cs = compute_column_scaling(2, je, SpMatRM(0, 2), rule);
    ASSERT_TRUE(cs.active);
    struct Seen {
        Index depth;
        Vec x, z, lambda_e, z_lower, z_upper;
    };
    auto record = [](std::vector<Seen> &into) {
        return [&into](const IterationEvent &ev) {
            into.push_back(Seen{(ev.sqp ? ev.sqp->depth : Index{-1}), ev.x, ev.z, ev.lambda,
                                ev.z_lower, ev.z_upper});
            return CallbackAction::kContinue;
        };
    };
    SqpOptions opts = off_options();
    opts.common.max_iterations = max_iter;
    std::vector<Seen> ref_events, events;
    SqpSolver plain{opts};
    plain.set_iteration_callback(record(ref_events), IterationPayload::kAll,
                                 CallbackScope::kIncludeRestoration);
    const ColumnScaledModel scaled_model(model, cs.cols);
    (void)plain.solve(hven::detail::problem_ref(scaled_model), scaled_model.to_scaled(x0));
    opts.column_scaling = SqpColumnScaling::kAlways;
    SqpSolver driver{opts};
    driver.set_iteration_callback(record(events), IterationPayload::kAll,
                                  CallbackScope::kIncludeRestoration);
    (void)driver.solve(hven::detail::problem_ref(model), x0);
    ASSERT_EQ(ref_events.size(), events.size());
    Index depth1 = 0;
    bool depth1_bound_price = false;
    bool depth1_lower_price = false;
    for (std::size_t k = 0; k < events.size(); ++k) {
        SCOPED_TRACE(k);
        const Seen &r = ref_events[k];
        const Seen &e = events[k];
        ASSERT_EQ(r.depth, e.depth);
        ASSERT_EQ(r.x.size(), e.x.size());
        ASSERT_EQ(r.z.size(), e.z.size());
        ASSERT_GE(e.x.size(), 2);
        Vec x_expect = r.x;
        x_expect.head(2).array() *= cs.cols.array();
        Vec z_expect = r.z;
        z_expect.head(2).array() /= cs.cols.array();
        EXPECT_TRUE(e.x.isApprox(x_expect, 0.0))
            << e.x.transpose() << " vs " << x_expect.transpose();
        EXPECT_TRUE(e.z.isApprox(z_expect, 0.0))
            << e.z.transpose() << " vs " << z_expect.transpose();
        EXPECT_TRUE(e.lambda_e.isApprox(r.lambda_e, 0.0));
        // THE PER-SIDE PRICES (kBoundMultipliers) take the same column map as z, at
        // every depth: z_lower and z_upper of the scaled solve, divided by d.
        ASSERT_EQ(r.z_lower.size(), e.z_lower.size());
        ASSERT_EQ(r.z_upper.size(), e.z_upper.size());
        ASSERT_EQ(e.z_lower.size(), e.z.size());
        Vec zl_expect = r.z_lower;
        Vec zu_expect = r.z_upper;
        zl_expect.head(2).array() /= cs.cols.array();
        zu_expect.head(2).array() /= cs.cols.array();
        EXPECT_TRUE(e.z_lower.isApprox(zl_expect, 0.0))
            << e.z_lower.transpose() << " vs " << zl_expect.transpose();
        EXPECT_TRUE(e.z_upper.isApprox(zu_expect, 0.0))
            << e.z_upper.transpose() << " vs " << zu_expect.transpose();
        if (e.depth == 1) {
            ++depth1;
            for (Index j = 0; j < 2; ++j) {
                depth1_bound_price = depth1_bound_price || (cs.cols(j) != 1.0 && r.z(j) != 0.0);
                depth1_lower_price =
                    depth1_lower_price || (cs.cols(j) != 1.0 && r.z_lower(j) != 0.0);
            }
            EXPECT_GT(e.x.size(), 2) << "the feasibility problem carries slacks beyond x";
        }
    }
    EXPECT_GE(depth1, 1) << "the premise: restoration rows were seen";
    if (scaled_bound_price) {
        EXPECT_TRUE(depth1_bound_price) << "the premise: a depth-1 bound price on a scaled column";
    }
    if (lower_side_price) {
        EXPECT_TRUE(depth1_lower_price)
            << "the premise: a depth-1 LOWER-side price on a scaled column (z_lower's map)";
    }
}

TEST(ColumnScalingDriver, RestorationEventsCarryTheCallersUnitsInTheCallersVariables) {
    {
        SCOPED_TRACE("infeasible circle and line");
        expect_mapped_events(ScaledInfeasibleModel{}, 60, false);
    }
    {
        SCOPED_TRACE("box-blocked equality"); // restoration ends on x0's scaled cap
        expect_mapped_events(ScaledBoxBlockedModel{}, 60, true);
    }
    {
        SCOPED_TRACE("box-blocked equality, floor"); // restoration ends on x0's lower bound
        expect_mapped_events(ScaledFloorBlockedModel{}, 60, true, true);
    }
}

// A HOT FACTORIZATION IS A FACTORIZATION OF A DIFFERENT KKT MATRIX in the scaled
// variables; its structure hash matches (a positive diagonal scaling keeps every
// pattern), so the hand-off must drop it rather than let the hash resolve kHot.
TEST(ColumnScalingDriver, AnUnscaledHotFactorizationDoesNotResolveHotInAScaledSolve) {
    PolyFitModel model;
    SqpOptions hot_opts = with_sqp_walk(off_options());
    hot_opts.common.start_level = StartLevel::kHot;
    SqpSolver first{hot_opts};
    const SqpResult cold = first.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(SolveStatus::kOptimal, cold.status);
    ASSERT_NE(nullptr, SqpWarmAccess::state(cold.sqp_warm_start).hot)
        << "the premise: a hot handle was exported";
    // The control: the unscaled solve takes it.
    SqpSolver control{hot_opts};
    const SqpResult c = control.solve(hven::detail::problem_ref(model), model.start_point(),
                                      cold.sqp_warm_start, SolveBudget{});
    ASSERT_EQ(StartLevel::kHot, c.counters.start_level_used) << "the premise: kHot resolves";

    SqpOptions opts = hot_opts;
    opts.column_scaling = SqpColumnScaling::kAlways;
    SqpSolver scaled{opts};
    const SqpResult s = scaled.solve(hven::detail::problem_ref(model), model.start_point(),
                                     cold.sqp_warm_start, SolveBudget{});
    ASSERT_TRUE(s.scaling.columns_active);
    EXPECT_NE(StartLevel::kHot, s.counters.start_level_used);
    EXPECT_NE(StartLevel::kCold, s.counters.start_level_used) << "the values still cross";
    EXPECT_EQ(nullptr, SqpWarmAccess::state(s.sqp_warm_start).hot);
    EXPECT_EQ(SolveStatus::kOptimal, s.status);
    expect_caller_certified(model, s);
}

// THE SSN PROX BLOCK lives in the scaled dual space: a column-scaled solve exports
// none of it (the hand-off clears what record_solve would attach).
TEST(ColumnScalingDriver, TheSsnProxBlockIsNotExportedFromAScaledSolve) {
    // HS27, whose SSN ladder arms (test_warm_start.cpp's prox-block fixture).
    auto problem = test_support::make_hs(27);
    const NlpModel &model = *problem.model;
    SqpOptions opts = off_options();
    opts.common.max_iterations = 60;
    opts.qp_mode = QpMode::kSsn;
    SqpSolver plain{opts};
    const SqpResult ref = plain.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(SolveStatus::kOptimal, ref.status);
    ASSERT_GT(SqpWarmAccess::state(ref.sqp_warm_start).prox_sigma, 0.0)
        << "the premise: the unscaled solve exports one";
    opts.column_scaling = SqpColumnScaling::kAlways;
    SqpSolver scaled{opts};
    const SqpResult sol = scaled.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(SolveStatus::kOptimal, sol.status);
    ASSERT_TRUE(sol.scaling.columns_active);
    EXPECT_EQ(0.0, SqpWarmAccess::state(sol.sqp_warm_start).prox_sigma);
    EXPECT_FALSE(SqpWarmAccess::state(sol.sqp_warm_start).has_prox_center);
    EXPECT_EQ(0, SqpWarmAccess::state(sol.sqp_warm_start).prox_center_x.size());
}

// THE FIT WITH AN INEQUALITY ROW: 100 a1 + 1e4 a2 <= 1/2 (the slope-like row) cuts
// the interpolant (where it reads 1), so the row binds with a positive price.
class PolyFitIneqModel final : public PolyFitModel {
  public:
    Index mi() const override { return 1; }
    Vec eval_ci(const Vec &x) const override {
        return Vec::Constant(1, 100.0 * x(1) + 1e4 * x(2) - 0.5);
    }
    SpMatRM eval_jac_i(const Vec &) const override {
        SpMatRM j(1, 6);
        j.insert(0, 1) = 100.0;
        j.insert(0, 2) = 1e4;
        j.makeCompressed();
        return j;
    }
};

TEST(ColumnScalingDriver, AnInequalityRowSolvesInTheCallersUnits) {
    PolyFitIneqModel model;
    SqpSolver plain{off_options()};
    const SqpResult ref = plain.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(SolveStatus::kOptimal, ref.status);
    for (const auto mode : {SqpColumnScaling::kAlways, SqpColumnScaling::kAuto}) {
        SCOPED_TRACE(mode == SqpColumnScaling::kAlways ? "kAlways" : "kAuto");
        SqpOptions opts;
        opts.column_scaling = mode;
        opts.column_scaling_threshold = kFixtureGate;
        SqpSolver driver{opts};
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), model.start_point());
        ASSERT_EQ(SolveStatus::kOptimal, sol.status);
        ASSERT_TRUE(sol.scaling.columns_active);
        ASSERT_EQ(1, hven::detail::engine_rows(sol).lambda_i.size());
        EXPECT_GT(hven::detail::engine_rows(sol).lambda_i(0), 1e-3) << "the row binds";
        EXPECT_NEAR(hven::detail::engine_rows(ref).lambda_i(0),
                    hven::detail::engine_rows(sol).lambda_i(0),
                    1e-6 * std::abs(hven::detail::engine_rows(ref).lambda_i(0)));
        for (Index i = 0; i < 6; ++i) {
            EXPECT_NEAR(ref.x(i), sol.x(i), 1e-6 * std::max(1e-4, std::abs(ref.x(i)))) << i;
        }
        EXPECT_LE(model.eval_ci(sol.x)(0), opts.common.feasibility_tol);
        expect_caller_certified(model, sol);
    }
}

// THE SHARED PAYLOAD ROUTE (consume_payload) into a column-scaled solve: the
// declared-space currency a column-scaled solve exports is in the caller's units,
// and a column-scaled solve ingests it as it ingests the native warm start.
TEST(ColumnScalingDriver, ThePayloadRouteCrossesAColumnScaledSolve) {
    PolyFitModel model(1.5); // a live bound price, so z crosses too
    SqpOptions opts;
    opts.column_scaling = SqpColumnScaling::kAlways;
    SqpSolver first{opts};
    const SqpResult cold = first.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(SolveStatus::kOptimal, cold.status);
    const WarmStart &data = cold.warm_start;
    ASSERT_EQ(6, WarmStartAccess::primal(data).size());
    EXPECT_TRUE(WarmStartAccess::primal(data).isApprox(cold.x, 0.0))
        << "exported in the caller's units";
    EXPECT_TRUE(WarmStartAccess::bound(data).isApprox(cold.z, 0.0));

    SqpSolver second{opts};
    const SqpResult again =
        second.solve(hven::detail::problem_ref(model), model.start_point(), data, SolveBudget{});
    EXPECT_NE(StartLevel::kCold, again.counters.start_level_used);
    ASSERT_EQ(SolveStatus::kOptimal, again.status);
    EXPECT_TRUE(again.scaling.columns_active);
    EXPECT_LE(again.counters.major_iters, 1) << "it starts at the optimum, in the right units";
    for (Index i = 0; i < 6; ++i) {
        EXPECT_NEAR(cold.x(i), again.x(i), 1e-8 * std::max(1e-4, std::abs(cold.x(i)))) << i;
    }
    expect_caller_certified(model, again);

    // And into an unscaled solve.
    SqpSolver third{off_options()};
    const SqpResult crossed =
        third.solve(hven::detail::problem_ref(model), model.start_point(), data, SolveBudget{});
    EXPECT_NE(StartLevel::kCold, crossed.counters.start_level_used);
    ASSERT_EQ(SolveStatus::kOptimal, crossed.status);
    EXPECT_LE(crossed.counters.major_iters, 1);
}

// ===========================================================================
// (e) THE GUARD
// ===========================================================================

/// Counts the `message` records of one kind (TR-B).
struct KindCountingSink final : hven::TraceSink {
    hven::MessageKind kind;
    int seen = 0;
    explicit KindCountingSink(hven::MessageKind k) : kind(k) {}
    void on_message(const hven::MessageTraceEvent &e) override { seen += e.kind == kind ? 1 : 0; }
};

TEST(ScaledConvergenceGuard, AShrunkRowIsNotConvergedUntilTheCallersResidualIs) {
    // At feas_tol = 1e-3 the scaled test accepts |x^2 - 1| <= 6e-5 and the caller's
    // only |x^2 - 1| <= 1e-11. Newton squares the error, so the first iterate inside
    // the scaled band is at least ~(6e-5)^2 / 4 away -- inside the band and outside
    // the caller's tolerance whatever path the radius makes it take.
    SteepRowModel model;
    SqpOptions opts = off_options(); // the row layer alone
    opts.row_scaling = true;
    opts.common.feasibility_tol = 1e-3;
    SqpSolver driver{opts};
    KindCountingSink refusals(hven::MessageKind::kScaledConvergenceRefused);
    driver.attach_trace(&refusals);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(SolveStatus::kOptimal, sol.status);
    ASSERT_TRUE(sol.scaling.active);
    EXPECT_EQ(refusals.seen, sol.counters.scaled_convergence_refusals) << "TR-B: one line each";
    EXPECT_LT(sol.scaling.row_min, 1e-6) << "the row was shrunk";
    EXPECT_GE(sol.counters.scaled_convergence_refusals, 1)
        << "a scaled-feasible, caller-infeasible iterate was met and refused";
    const double c = model.eval_ce(sol.x)(0);
    EXPECT_LE(std::abs(c), opts.common.feasibility_tol)
        << "the caller's own residual at the returned point";
    EXPECT_LE(sol.convergence.feasibility, opts.common.feasibility_tol);

    // UNSCALED, the guard is never entered.
    SqpOptions plain_opts = off_options();
    plain_opts.common.feasibility_tol = opts.common.feasibility_tol;
    SqpSolver plain{plain_opts};
    const SqpResult ref = plain.solve(hven::detail::problem_ref(model), model.start_point());
    EXPECT_EQ(0, ref.counters.scaled_convergence_refusals);
}

TEST(ScaledConvergenceGuard, ABoxViolationAColumnFactorHidIsRefused) {
    HiddenBoxModel model;
    SqpOptions opts;
    opts.column_scaling = SqpColumnScaling::kAuto;
    opts.column_scaling_threshold = kFixtureGate;
    opts.project_start_point = false;
    SqpSolver driver{opts};
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_TRUE(sol.scaling.columns_active);
    EXPECT_GE(sol.scaling.column_max, 4096.0) << "x1's 1e-4 column, scaled up";
    EXPECT_GE(sol.counters.scaled_convergence_refusals, 1)
        << "the start passes the scaled test and is infeasible in the caller's units";
    ASSERT_EQ(SolveStatus::kOptimal, sol.status);
    EXPECT_LE(sol.x(1), model.upper()(1) + opts.common.feasibility_tol)
        << "the returned point is in the box";
    EXPECT_LE(sol.convergence.feasibility, opts.common.feasibility_tol);
}

// ===========================================================================
// THE HIDDEN GRADIENT: min 3 x0 + x1^2 / 2 s.t. 1e16 x0 + x1 = 1. The
// rule shrinks x0's column to ~2^-27, so its stationarity component is read through
// that factor: a warm start at x* whose price is off by 2e-15 carries a caller-unit
// gradient of 20 in x0 and passes the scaled test at major 0.
// ===========================================================================
class HiddenGradientModel : public NlpModel {
  public:
    // k is x0's row coefficient. The default 1e16 puts x1's entry (1) at 1e-16 of its
    // row: under the column rule's no-data floor (2^-40) x1 then carries no data and
    // only x0 is scaled. A fixture that needs BOTH columns read passes a k whose ratio
    // sits above the floor (1e8).
    // x1_lower is x1's lower bound; the default is none.
    explicit HiddenGradientModel(double k = 1e16, double x1_lower = -1e20) : k_(k) {
        lower_(1) = x1_lower;
    }
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return 3.0 * x(0) + 0.5 * x(1) * x(1); }
    Vec eval_grad(const Vec &x) const override { return (Vec(2) << 3.0, x(1)).finished(); }
    Vec eval_ce(const Vec &x) const override { return Vec::Constant(1, k_ * x(0) + x(1) - 1.0); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(1, 1) = obj_scale;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override {
        SpMatRM j(1, 2);
        j.insert(0, 0) = k_;
        j.insert(0, 1) = 1.0;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return Vec::Zero(2); }

  private:
    double k_;
    Vec lower_ = Vec::Constant(2, -1e20);
    Vec upper_ = Vec::Constant(2, 1e20);
};

// The guard refuses the warm prices; the polish re-estimates them at the same x and the
// solve ends kOptimal there, with the prices the certificate was read at.
TEST(ScaledConvergenceGuard, ACallerUnitGradientAColumnFactorHidIsRefusedThenPolished) {
    HiddenGradientModel model;
    SqpSolver plain{off_options()};
    const SqpResult cold = plain.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(SolveStatus::kOptimal, cold.status);
    ASSERT_TRUE(SqpWarmAccess::state(cold.sqp_warm_start).valid);
    ASSERT_EQ(0, SqpWarmAccess::state(cold.sqp_warm_start).column_factors.size())
        << "kOff records no decision";
    hven::detail::SqpWarmState warm = SqpWarmAccess::state(cold.sqp_warm_start);
    warm.lambda_e(0) += 2e-15; // caller-unit grad L in x0: 1e16 * 2e-15 = 20

    SqpOptions opts;
    opts.column_scaling = SqpColumnScaling::kAlways;
    opts.column_scaling_factor_max =
        1e12; // the premise needs a factor of 2^-26; the default clamp is 2^10
    opts.common.start_level = StartLevel::kWarm;
    SqpSolver driver{opts};
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), model.start_point(),
                                       SqpWarmAccess::wrap(warm), SolveBudget{});
    ASSERT_TRUE(sol.scaling.columns_active);
    ASSERT_LE(sol.scaling.column_min, std::ldexp(1.0, -26)) << "the premise: x0's column shrunk";
    EXPECT_NE(StartLevel::kCold, sol.counters.start_level_used);
    EXPECT_EQ(1, sol.counters.diagnostics.stationarity_polishes)
        << "the warm point passes the scaled test with a caller-unit gradient of 20";
    EXPECT_EQ(1, sol.counters.diagnostics.stationarity_polish_adoptions);
    EXPECT_EQ(0, sol.counters.scaled_convergence_refusals);
    ASSERT_EQ(SolveStatus::kOptimal, sol.status);
    EXPECT_EQ(0, sol.counters.major_iters) << "adopted at the warm point itself";
    // Re-measured in the caller's units at the returned point and prices: x0's component is
    // 3 + 1e16 lambda; the polish resolves it, the warm price did not.
    EXPECT_LE(sol.convergence.stationarity, 1e-6) << sol.convergence.stationarity;
    EXPECT_NEAR(-3e-16, hven::detail::engine_rows(sol).lambda_e(0), 1e-12 * 3e-16);
}

// ===========================================================================
// THE SHIPPED DEFAULT: kAuto at 2^26. Below the gate it is the kOff solve
// plus one Jacobian read per row block, bit for bit.
// ===========================================================================
TEST(ColumnScalingDefault, BelowTheGateTheDefaultIsTheOffSolvePlusTheProbe) {
    test_support::Hs14Model base;
    CountingModel off_model(base), on_model(base);
    const SqpResult a =
        SqpSolver{off_options()}.solve(hven::detail::problem_ref(off_model), base.start_point());
    const SqpResult b =
        SqpSolver{SqpOptions{}}.solve(hven::detail::problem_ref(on_model), base.start_point());
    ASSERT_FALSE(b.scaling.columns_active);
    EXPECT_FALSE(b.scaling.active);
    EXPECT_EQ(a.status, b.status);
    EXPECT_TRUE(a.x.isApprox(b.x, 0.0));
    EXPECT_TRUE(
        hven::detail::engine_rows(a).lambda_i.isApprox(hven::detail::engine_rows(b).lambda_i, 0.0));
    EXPECT_EQ(a.counters.major_iters, b.counters.major_iters);
    EXPECT_EQ(a.counters.factorizations, b.counters.factorizations);
    EXPECT_EQ(a.counters.evals_full, b.counters.evals_full);
    EXPECT_EQ(a.counters.diagnostics.evals_values + 1, b.counters.diagnostics.evals_values);
    EXPECT_EQ(off_model.values, on_model.values);
    EXPECT_EQ(off_model.grads, on_model.grads);
    EXPECT_EQ(off_model.hess, on_model.hess);
    EXPECT_EQ(off_model.jacs + 2, on_model.jacs);
    EXPECT_EQ(SqpWarmAccess::state(a.sqp_warm_start).column_factors.size(), 0);
    ASSERT_EQ(SqpWarmAccess::state(b.sqp_warm_start).column_factors.size(), base.n());
    EXPECT_TRUE((SqpWarmAccess::state(b.sqp_warm_start).column_factors.array() == 1.0).all())
        << "decided: unscaled";
}

// ===========================================================================
// THE ENGAGED ROW LAYER DOES NOT AMPLIFY THE OBJECTIVE. kAuto's own
// engagement takes IPOPT's one-sided objective rule; the explicit toggle keeps the
// two-sided one.
// ===========================================================================
// The caller's model with its objective weighted by w (gradient and Hessian with it).
class WeightedObjective final : public NlpModel {
  public:
    WeightedObjective(const NlpModel &m, double w) : m_(m), w_(w) {}
    Index n() const override { return m_.n(); }
    Index me() const override { return m_.me(); }
    Index mi() const override { return m_.mi(); }
    double eval_f(const Vec &x) const override { return w_ * m_.eval_f(x); }
    HVEN_SUPPRESS_DEPRECATED_BEGIN
    Vec eval_grad(const Vec &x) const override { return w_ * m_.eval_grad(x); }
    Vec eval_ce(const Vec &x) const override { return m_.eval_ce(x); }
    Vec eval_ci(const Vec &x) const override { return m_.eval_ci(x); }
    SpMatRM eval_hess(const Vec &x, double obj_scale, const Vec &a, const Vec &b) const override {
        return m_.eval_hess(x, w_ * obj_scale, a, b);
    }
    SpMatRM eval_jac_e(const Vec &x) const override { return m_.eval_jac_e(x); }
    SpMatRM eval_jac_i(const Vec &x) const override { return m_.eval_jac_i(x); }
    HVEN_SUPPRESS_DEPRECATED_END
    const Vec &lower() const override { return m_.lower(); }
    const Vec &upper() const override { return m_.upper(); }
    Vec start_point() const override { return m_.start_point(); }

  private:
    const NlpModel &m_;
    double w_;
};

TEST(ColumnScalingDriver, TheEngagedRowLayerNeverAmplifiesTheObjective) {
    detail::ScalingRule rule;
    const Vec small = Vec::Constant(2, 1e-3);
    const SpMatRM none(0, 2);
    EXPECT_DOUBLE_EQ(1e5, detail::compute_problem_scaling(small, none, none, rule).obj);
    rule.amplify_objective = false;
    EXPECT_DOUBLE_EQ(1.0, detail::compute_problem_scaling(small, none, none, rule).obj);
    const Vec large = Vec::Constant(2, 1e4);
    EXPECT_DOUBLE_EQ(1e-2, detail::compute_problem_scaling(large, none, none, rule).obj)
        << "shrinking is unchanged";

    // The fit with its objective weighted 1e-4: the column-scaled start gradient is
    // then ~1e-2, far below max_gradient = 100, which the two-sided rule amplifies.
    const PolyFitModel fit;
    const WeightedObjective model(fit, 1e-4);
    SqpOptions opts;
    opts.column_scaling = SqpColumnScaling::kAuto;
    opts.column_scaling_threshold = kFixtureGate;
    const SqpResult engaged =
        SqpSolver{opts}.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_TRUE(engaged.scaling.columns_active);
    ASSERT_TRUE(engaged.scaling.active);
    EXPECT_DOUBLE_EQ(1.0, engaged.scaling.objective) << "not amplified";
    opts.row_scaling = true;
    const SqpResult asked =
        SqpSolver{opts}.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_TRUE(asked.scaling.active);
    EXPECT_GT(asked.scaling.objective, 1.0) << "the caller's own toggle keeps the two-sided rule";
}

// The divisor of the guard's absolute test carries the objective factor: a hidden caller-unit
// gradient is measured against obj * d(i), so dropping obj from it would pass this solve.
TEST(ScaledConvergenceGuard, TheCeilingDividesByTheObjectiveFactorOnTheDefaultPath) {
    // k = 1e8 (re-derived 2026-12 from 1e16): kAuto must read BOTH columns for its gate
    // to fire, and at 1e16 the no-data floor makes x1's entry no data.
    // x1 >= 1 is active at the solution (0, 1), so the objective's gradient in x1 is 1e4 there,
    // above max_gradient: the row layer reads its factors where the solve starts, which for a warm
    // solve is the warm point and not the start argument.
    HiddenGradientModel base(1e8, 1.0);
    const WeightedObjective model(base, 1e4);
    SqpSolver plain{off_options()};
    const SqpResult cold = plain.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(SolveStatus::kOptimal, cold.status);
    hven::detail::SqpWarmState warm = SqpWarmAccess::state(cold.sqp_warm_start);
    // Caller-unit grad L in x0: 1e8 * 2.5e-9 = 0.25, above optimality_tol absolutely and relative
    // to its terms (3e4 each). Times the objective factor, about 1e-6, it is below the tolerance.
    warm.lambda_e(0) += 2.5e-9;

    SqpOptions opts;
    opts.column_scaling = SqpColumnScaling::kAuto;
    opts.column_scaling_threshold = kFixtureGate;
    opts.common.start_level = StartLevel::kWarm;
    const SqpResult sol =
        SqpSolver{opts}.solve(hven::detail::problem_ref(model), model.start_point(),
                              SqpWarmAccess::wrap(warm), SolveBudget{});
    ASSERT_TRUE(sol.scaling.columns_active);
    ASSERT_TRUE(sol.scaling.active);
    EXPECT_LT(sol.scaling.objective, 1.0) << "the premise: the row layer shrank the objective";
    // The guard engaged (a polish ran): without obj in its divisor it would have passed the
    // point outright.
    EXPECT_GE(sol.counters.diagnostics.stationarity_polishes, 1)
        << "scaled stationarity / (obj * d) is 0.25 in the caller's units";
    EXPECT_GE(sol.counters.scaled_convergence_refusals +
                  sol.counters.diagnostics.stationarity_polish_adoptions,
              1);
}

// ===========================================================================
// THE DECISION TRAVELS WITH THE WARM START (SqpWarmState::column_factors).
// ===========================================================================
TEST(ColumnScalingWarmChain, AFiredDecisionIsCarriedWithoutAProbe) {
    PolyFitModel model;
    SqpOptions opts;
    opts.column_scaling = SqpColumnScaling::kAuto;
    opts.column_scaling_threshold = kFixtureGate;
    const SqpResult cold =
        SqpSolver{opts}.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_TRUE(cold.scaling.columns_active);
    const Vec &d = SqpWarmAccess::state(cold.sqp_warm_start).column_factors;
    ASSERT_EQ(model.n(), d.size());
    EXPECT_FALSE((d.array() == 1.0).all());
    for (Index j = 0; j < d.size(); ++j) {
        EXPECT_TRUE(is_power_of_two(d(j))) << j;
    }

    opts.common.start_level = StartLevel::kWarm;
    const SqpResult carried = SqpSolver{opts}.solve(
        hven::detail::problem_ref(model), model.start_point(), cold.sqp_warm_start, SolveBudget{});
    hven::detail::SqpWarmState cleared = SqpWarmAccess::state(cold.sqp_warm_start);
    cleared.column_factors = Vec();
    const SqpResult reread =
        SqpSolver{opts}.solve(hven::detail::problem_ref(model), model.start_point(),
                              SqpWarmAccess::wrap(cleared), SolveBudget{});
    ASSERT_TRUE(carried.scaling.columns_active);
    ASSERT_TRUE(reread.scaling.columns_active);
    EXPECT_TRUE(SqpWarmAccess::state(carried.sqp_warm_start).column_factors.isApprox(d, 0.0))
        << "the chain keeps d";
    EXPECT_EQ(reread.counters.diagnostics.evals_values,
              carried.counters.diagnostics.evals_values + 2)
        << "a carried decision costs no probe (a re-read fired one costs two: the rule's read "
           "and its confirmation read)";
    EXPECT_EQ(SolveStatus::kOptimal, carried.status);
}

// A CARRIED DECISION IS TAKEN ONLY UNDER THE POLICY THAT PRODUCED IT (the record's
// provenance: mode, effective threshold, effective factor limit). Anything else re-reads
// the rule, both reads, at the warm point.
TEST(ColumnScalingWarmChain, ADecisionIsNotCarriedAcrossAChangeOfPolicy) {
    PolyFitModel model;
    const Vec x0 = model.start_point();
    SqpOptions auto_opts;
    auto_opts.column_scaling = SqpColumnScaling::kAuto;
    auto_opts.column_scaling_threshold = kFixtureGate;
    SqpOptions always_opts;
    always_opts.column_scaling = SqpColumnScaling::kAlways;
    const SqpResult cold_auto = SqpSolver{auto_opts}.solve(hven::detail::problem_ref(model), x0);
    const SqpResult cold_always =
        SqpSolver{always_opts}.solve(hven::detail::problem_ref(model), x0);
    ASSERT_TRUE(cold_auto.scaling.columns_active);
    ASSERT_TRUE(cold_always.scaling.columns_active);

    const auto warm_solve = [&](SqpOptions o, const SqpResult &from, bool keep_factors = true) {
        o.common.start_level = StartLevel::kWarm;
        hven::detail::SqpWarmState w = SqpWarmAccess::state(from.sqp_warm_start);
        if (!keep_factors) {
            w.column_factors = Vec();
        }
        return SqpSolver{o}.solve(hven::detail::problem_ref(model), x0, SqpWarmAccess::wrap(w),
                                  SolveBudget{});
    };
    // The control: the same policy carries (no probe), and costs 2 evals_values less than a
    // re-read.
    const SqpResult same = warm_solve(auto_opts, cold_auto);
    const SqpResult reread = warm_solve(auto_opts, cold_auto, false);
    EXPECT_EQ(reread.counters.diagnostics.evals_values, same.counters.diagnostics.evals_values + 2);

    // kAlways' decision into a kAuto solve: a different policy, so the rule runs.
    const SqpResult across = warm_solve(auto_opts, cold_always);
    EXPECT_EQ(reread.counters.diagnostics.evals_values, across.counters.diagnostics.evals_values);

    // A kAuto decision under a threshold the rule would not fire at: re-read, unscaled.
    SqpOptions high = auto_opts;
    high.column_scaling_threshold = 1e12;
    const SqpResult gated = warm_solve(high, cold_auto);
    EXPECT_FALSE(gated.scaling.columns_active) << "the new gate is not bypassed by the record";

    // A different factor limit is a different policy too (the factors are the same either way
    // here, so the re-read's cost is the whole difference).
    SqpOptions wide = auto_opts;
    wide.scaling_factor_max = 4096.0;
    const SqpResult limited = warm_solve(wide, cold_auto);
    EXPECT_EQ(reread.counters.diagnostics.evals_values, limited.counters.diagnostics.evals_values);

    // A record with no provenance (a hand-built one) is not taken either.
    hven::detail::SqpWarmState bare = SqpWarmAccess::state(cold_auto.sqp_warm_start);
    bare.column_policy = hven::detail::ColumnDecisionPolicy{};
    SqpOptions o = auto_opts;
    o.common.start_level = StartLevel::kWarm;
    const SqpResult hand = SqpSolver{o}.solve(hven::detail::problem_ref(model), x0,
                                              SqpWarmAccess::wrap(bare), SolveBudget{});
    EXPECT_EQ(reread.counters.diagnostics.evals_values, hand.counters.diagnostics.evals_values);
}

TEST(ColumnScalingWarmChain, AnUnscaledDecisionIsNotReReadAtTheWarmPoint) {
    BilinearRowModel model;
    const Vec far = (Vec(2) << 0.01, 200.0).finished();
    ASSERT_GE(rule_spread_at(model, far), kFixtureGate) << "the premise: far fires";
    SqpOptions opts;
    opts.column_scaling = SqpColumnScaling::kAuto;
    opts.column_scaling_threshold = kFixtureGate;
    const SqpResult cold =
        SqpSolver{opts}.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_FALSE(cold.scaling.columns_active);
    ASSERT_EQ(2, SqpWarmAccess::state(cold.sqp_warm_start).column_factors.size());
    hven::detail::SqpWarmState warm = SqpWarmAccess::state(cold.sqp_warm_start);
    warm.x = far;

    opts.common.start_level = StartLevel::kWarm;
    const SqpResult w = SqpSolver{opts}.solve(hven::detail::problem_ref(model), model.start_point(),
                                              SqpWarmAccess::wrap(warm), SolveBudget{});
    EXPECT_NE(StartLevel::kCold, w.counters.start_level_used);
    EXPECT_FALSE(w.scaling.columns_active) << "the chain's decision, not the far point's";
    EXPECT_DOUBLE_EQ(1.0, w.scaling.column_spread);

    // A record this problem cannot use is ignored: the rule runs at warm.x, here the
    // cold answer, where it does not fire -- so a bad record taken would show. The
    // subnormal and huge powers of two are outside [1/limit, limit]: taken, they
    // would overflow the scaled start.
    for (const Vec &bad : {Vec(Vec::Constant(1, 0.5)), Vec((Vec(2) << 1.0, 3.0).finished()),
                           Vec((Vec(2) << 0.5, -2.0).finished()),
                           Vec((Vec(2) << 1.0, std::ldexp(1.0, -1074)).finished()),
                           Vec((Vec(2) << std::ldexp(1.0, 1000), 1.0).finished())}) {
        hven::detail::SqpWarmState b = SqpWarmAccess::state(cold.sqp_warm_start);
        b.column_factors = bad;
        const SqpResult r =
            SqpSolver{opts}.solve(hven::detail::problem_ref(model), model.start_point(),
                                  SqpWarmAccess::wrap(b), SolveBudget{});
        EXPECT_FALSE(r.scaling.columns_active) << bad.transpose();
        EXPECT_DOUBLE_EQ(rule_spread_at(model, SqpWarmAccess::state(cold.sqp_warm_start).x),
                         r.scaling.column_spread)
            << bad.transpose();
    }

    // At a kCold ceiling the ingest takes nothing, the record included: the rule reads x0.
    opts.common.start_level = StartLevel::kCold;
    hven::detail::SqpWarmState fired = warm;
    fired.column_factors = (Vec(2) << 1.0, 1.0 / 128.0).finished();
    const SqpResult c = SqpSolver{opts}.solve(hven::detail::problem_ref(model), model.start_point(),
                                              SqpWarmAccess::wrap(fired), SolveBudget{});
    EXPECT_FALSE(c.scaling.columns_active);
    EXPECT_DOUBLE_EQ(rule_spread_at(model, model.start_point()), c.scaling.column_spread);

    // kOff never reads it, and records nothing.
    SqpOptions off = off_options();
    off.common.start_level = StartLevel::kWarm;
    const SqpResult o = SqpSolver{off}.solve(hven::detail::problem_ref(model), model.start_point(),
                                             SqpWarmAccess::wrap(fired), SolveBudget{});
    EXPECT_FALSE(o.scaling.columns_active);
    EXPECT_EQ(0, SqpWarmAccess::state(o.sqp_warm_start).column_factors.size());
}

} // namespace
} // namespace hven
