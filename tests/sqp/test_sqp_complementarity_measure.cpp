// The SQP convergence test's complementarity measure (detail::evaluate_kkt_over), one-sided since
// v0.2.2: each inequality price is charged against its row's slack on the FEASIBLE side,
// |lambda_j| * max(0, -cI_j(x)), and a violated row's price is charged nothing (its violation is
// the feasibility measure's). Rows read cI(x) <= 0; a range row is two such rows; an equality row
// has no complementarity term. Hand-built evaluations, no model and no solve.

#include <cmath>
#include <limits>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/sqp/sqp_solver_impl.h>

namespace {

using hven::Index;
using hven::Vec;
namespace detail = hven::detail;

using SpMatRM = Eigen::SparseMatrix<double, Eigen::RowMajor>;

SpMatRM column(const std::vector<double> &v) {
    SpMatRM m(static_cast<Index>(v.size()), 1);
    std::vector<Eigen::Triplet<double>> t;
    for (std::size_t i = 0; i < v.size(); ++i) {
        t.emplace_back(static_cast<Index>(i), 0, v[i]);
    }
    m.setFromTriplets(t.begin(), t.end());
    return m;
}

// One free variable at x = 0, gradient g; equality rows ce with Jacobian column je, inequality
// rows ci with Jacobian column ji.
detail::SqpKkt measure(double g, const std::vector<double> &ce, const std::vector<double> &je,
                       const std::vector<double> &le, const std::vector<double> &ci,
                       const std::vector<double> &ji, const std::vector<double> &li,
                       bool drop_zero_jacobian_entries = false) {
    detail::NlpEval ev;
    ev.f = 0.0;
    ev.grad = Vec::Constant(1, g);
    ev.ce = Eigen::Map<const Vec>(ce.data(), static_cast<Index>(ce.size()));
    ev.ci = Eigen::Map<const Vec>(ci.data(), static_cast<Index>(ci.size()));
    ev.Je = column(je);
    ev.Ji = column(ji);
    if (drop_zero_jacobian_entries) {
        // No stored entries: a non-finite price then reaches grad L only through 0 * inf terms
        // the sparse product never forms, so only the multiplier check itself can see it.
        ev.Je.prune([](Index, Index, double v) { return v != 0.0; });
        ev.Ji.prune([](Index, Index, double v) { return v != 0.0; });
    }
    ev.all_finite = true;
    const Vec lam_e = Eigen::Map<const Vec>(le.data(), static_cast<Index>(le.size()));
    const Vec lam_i = Eigen::Map<const Vec>(li.data(), static_cast<Index>(li.size()));
    return detail::evaluate_kkt_over(1, static_cast<Index>(ce.size()),
                                     static_cast<Index>(ci.size()), Vec::Constant(1, -1e20),
                                     Vec::Constant(1, 1e20), ev, Vec::Zero(1), lam_e, lam_i, 1e-9);
}

TEST(SqpComplementarityMeasure, AFeasibleRowIsChargedItsSlackTimesItsPrice) {
    const detail::SqpKkt k = measure(0.0, {}, {}, {}, {-0.5}, {0.0}, {2.0});
    EXPECT_EQ(1.0, k.complementarity);
    EXPECT_EQ(0.0, k.feasibility);
}

TEST(SqpComplementarityMeasure, AViolatedRowIsChargedToFeasibilityOnly) {
    // The case the one-sided measure exists for: a row violated inside feas_tol with a large
    // price. The two-sided |lambda c| read 5e-6 here and failed a 1e-6 test at a point whose
    // stationarity and feasibility pass.
    const detail::SqpKkt k = measure(0.0, {}, {}, {}, {5e-9}, {0.0}, {1e3});
    EXPECT_EQ(0.0, k.complementarity);
    EXPECT_EQ(5e-9, k.feasibility);
}

TEST(SqpComplementarityMeasure, AnActiveRowIsChargedNothing) {
    const detail::SqpKkt k = measure(0.0, {}, {}, {}, {0.0}, {0.0}, {7.0});
    EXPECT_EQ(0.0, k.complementarity);
}

TEST(SqpComplementarityMeasure, ARangeRowIsTwoRowsEachAgainstItsOwnBound) {
    // g(x) in [gl, gu] laid as g - gu <= 0 and gl - g <= 0. With g 0.25 under gu and 0.75 over
    // gl, the upper part's price is charged against 0.25 and the lower part's against 0.75.
    const detail::SqpKkt both = measure(0.0, {}, {}, {}, {-0.25, -0.75}, {0.0, 0.0}, {4.0, 2.0});
    EXPECT_EQ(1.5, both.complementarity);
    // The upper part violated by 1e-8: its price (10) is not charged; the lower part's slack is
    // the whole range, and with a zero price it contributes nothing.
    const detail::SqpKkt over = measure(0.0, {}, {}, {}, {1e-8, -1.0}, {0.0, 0.0}, {10.0, 0.0});
    EXPECT_EQ(0.0, over.complementarity);
    EXPECT_EQ(1e-8, over.feasibility);
}

TEST(SqpComplementarityMeasure, AWrongSignedPriceIsChargedByMagnitudeAndToTheDualSign) {
    // The measure reads |lambda|; the sign itself is the dual-sign conjunct's.
    const detail::SqpKkt k = measure(0.0, {}, {}, {}, {-0.5}, {2.0}, {-3.0});
    EXPECT_EQ(1.5, k.complementarity);
    EXPECT_GT(k.dual_sign, 0.0);
    // A wrong-signed price on a violated row: no complementarity charge, the sign still counted.
    const detail::SqpKkt v = measure(0.0, {}, {}, {}, {1e-9}, {2.0}, {-3.0});
    EXPECT_EQ(0.0, v.complementarity);
    EXPECT_GT(v.dual_sign, 0.0);
}

TEST(SqpComplementarityMeasure, AnEqualityRowHasNoComplementarityTerm) {
    const detail::SqpKkt k = measure(0.0, {0.3}, {1.0}, {100.0}, {}, {}, {});
    EXPECT_EQ(0.0, k.complementarity);
    EXPECT_EQ(0.3, k.feasibility);
}

TEST(SqpComplementarityMeasure, TheMeasureIsTheLargestRowCharge) {
    const detail::SqpKkt k =
        measure(0.0, {}, {}, {}, {-0.5, 1e-7, -2.0}, {0.0, 0.0, 0.0}, {1.0, 1e6, 0.25});
    EXPECT_EQ(0.5, k.complementarity);
}

// The measure of one variable with bounds [lo, up], gradient g, no rows, activity 1e-6.
detail::SqpKkt bound_measure(double g, double x, double lo, double up) {
    detail::NlpEval ev;
    ev.f = 0.0;
    ev.grad = Vec::Constant(1, g);
    ev.ce = Vec(0);
    ev.ci = Vec(0);
    ev.Je = column({});
    ev.Ji = column({});
    ev.all_finite = true;
    return detail::evaluate_kkt_over(1, 0, 0, Vec::Constant(1, lo), Vec::Constant(1, up), ev,
                                     Vec::Constant(1, x), Vec(0), Vec(0), 1e-6);
}

TEST(SqpComplementarityMeasure, ABoundsPriceIsChargedTimesTheDistanceToTheSideItPaysFor) {
    const double inf = std::numeric_limits<double>::infinity();
    const double d = 0x1p-21; // exact, inside the activity tolerance
    EXPECT_EQ(8.0 * d, bound_measure(8.0, d, 0.0, 1.0).complementarity);
    EXPECT_EQ(8.0 * d, bound_measure(-8.0, -d, -1.0, 0.0).complementarity);
    // Both sides active: each sign pays for its own side.
    EXPECT_EQ(8.0 * d, bound_measure(8.0, d, 0.0, 2.0 * d).complementarity);
    EXPECT_EQ(8.0 * d, bound_measure(-8.0, d, 0.0, 2.0 * d).complementarity);
    EXPECT_EQ(8.0 * d, bound_measure(8.0, d, 0.0, 0.0).complementarity) << "l = u";
    EXPECT_EQ(0.0, bound_measure(8.0, -d, 0.0, 1.0).complementarity) << "beyond the side";
    EXPECT_EQ(0.0, bound_measure(8.0, 0.5, 0.0, 1.0).complementarity) << "no side active";
    EXPECT_EQ(0.0, bound_measure(8.0, d, -inf, inf).complementarity) << "no side";
}

TEST(SqpComplementarityMeasure, ABoundProductAboveTheAcceptableToleranceIsNotAcceptable) {
    const detail::SqpKkt k = bound_measure(2e3, 0x1p-21, 0.0, 1.0);
    const hven::SqpTerminationOptions t =
        detail::effective_acceptable_tolerances(hven::SqpOptions{});
    EXPECT_FALSE(detail::sqp_point_acceptable(k, 0.0, 0.0, t));
}

// A constraint violated by 5 whose slope -1e7 is absorbed by an upper side 5e-7 away: the sign
// test passes there, the price times the distance is 5.
TEST(SqpComplementarityMeasure, AnAbsorbedSlopeBesideASideIsNoStatementOfInfeasibility) {
    detail::NlpEval rows;
    rows.ce = Vec::Constant(1, 5.0);
    rows.ci = Vec(0);
    rows.Je = column({-1e7});
    rows.Ji = column({});
    const Vec x = Vec::Constant(1, 1.0);
    const Vec lo = Vec::Constant(1, 0.0), up = Vec::Constant(1, 1.0 + 5e-7);
    const Vec price = Vec::Constant(1, 1.0), z = Vec::Constant(1, -1e7);
    EXPECT_EQ(
        detail::InfeasibleExitFault::kBoundPrices,
        detail::infeasible_exit_fault(rows, x, lo, up, price, Vec(0), z, 1e-6, 1e-6, nullptr));
    // The same point in a column scaled by 2^-30: only the caller's activity tolerance reaches
    // the side.
    const Vec d = Vec::Constant(1, 0x1p-30);
    detail::NlpEval scaled = rows;
    scaled.Je = column({-1e7 * 0x1p-30});
    EXPECT_EQ(detail::InfeasibleExitFault::kBoundPrices,
              detail::infeasible_exit_fault(scaled, x / 0x1p-30, lo / 0x1p-30, up / 0x1p-30, price,
                                            Vec(0), z * 0x1p-30, 1e-6, 1e-6, &d));
}

TEST(SqpComplementarityMeasure, AnInfinitePriceOnAViolatedRowIsNotFinite) {
    // The violated row's price is charged nothing by the measure and a Jacobian row with no
    // entries adds nothing to grad L, so without the multiplier check the point would read
    // converged at an infinite price.
    const detail::SqpKkt k =
        measure(0.0, {}, {}, {}, {5e-9}, {0.0}, {std::numeric_limits<double>::infinity()}, true);
    EXPECT_FALSE(k.finite);
    EXPECT_TRUE(std::isnan(k.complementarity));
}

TEST(SqpComplementarityMeasure, ANanPriceIsNotFinite) {
    const detail::SqpKkt on_row =
        measure(0.0, {}, {}, {}, {-0.5}, {0.0}, {std::numeric_limits<double>::quiet_NaN()}, true);
    EXPECT_FALSE(on_row.finite);
    EXPECT_TRUE(std::isnan(on_row.complementarity));
    const detail::SqpKkt on_equality =
        measure(0.0, {0.0}, {0.0}, {std::numeric_limits<double>::quiet_NaN()}, {}, {}, {}, true);
    EXPECT_FALSE(on_equality.finite);
    EXPECT_TRUE(std::isnan(on_equality.stationarity));
}

} // namespace
