// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_sqp_second_order_seams.cpp -- the restoration second-order check's fault paths no real
// backend takes from these fixtures (hven/detail/sqp/globalization/
// second_order_certificate_testing.h; docs/testing.md, "A ninth seam"): a failed, perturbed or
// evidence-free sparse factorization, a NaN solve or residual, and a failing or non-finite LAPACK
// decomposition. Every one must leave the outcome kLimited -- never kPassed, never kRefuted --
// except the evidence-free factorization, which a residual-verified solve may accept.

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/sqp/globalization/second_order_certificate.h>
#include <hven/detail/sqp/globalization/second_order_certificate_testing.h>

namespace hven {
namespace {

using detail::check_restoration_second_order;
using detail::NlpModel;
using detail::SecondOrderCheckInput;
using detail::SecondOrderCheckResult;
using detail::SecondOrderLimitedReason;
using detail::SecondOrderOutcome;
using Seam = detail::testing::SecondOrderCheckSeam;

constexpr double kInf = std::numeric_limits<double>::infinity();

struct SeamReset {
    SeamReset() { Seam::reset(); }
    ~SeamReset() { Seam::reset(); }
};

SpMatRM sp(const Mat &A) {
    SpMatRM S(A.rows(), A.cols());
    for (Index r = 0; r < A.rows(); ++r) {
        for (Index c = 0; c < A.cols(); ++c) {
            if (c >= (A.rows() == A.cols() ? r : 0)) {
                S.insert(r, c) = A(r, c);
            }
        }
    }
    S.makeCompressed();
    return S;
}

// c1 = x1 (kink, price 1/2: a strong row), c2 = 1 - x1/2 - k x2^2/2 + x3^2/2 violated (its x1
// term balances the kink's price: stationary). k = 1: a saddle along e2, refuted; k = -1: convex
// on the cone span{e2, e3}, passed.
class Fixture final : public NlpModel {
  public:
    explicit Fixture(double k) : k_(k) {}
    Index n() const override { return 3; }
    Index me() const override { return 2; }
    Index mi() const override { return 0; }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return Vec::Zero(3); }
    double eval_f(const Vec &) const override { return 0.0; }
    Vec eval_grad(const Vec &) const override { return Vec::Zero(3); }
    Vec eval_ce(const Vec &x) const override {
        return Vec{{x(0), 1 - 0.5 * x(0) - 0.5 * k_ * x(1) * x(1) + 0.5 * x(2) * x(2)}};
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM J(2, 3);
        J.insert(0, 0) = 1.0;
        J.insert(0, 1) = 0.0;
        J.insert(0, 2) = 0.0;
        J.insert(1, 0) = -0.5;
        J.insert(1, 1) = -k_ * x(1);
        J.insert(1, 2) = x(2);
        J.makeCompressed();
        return J;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 3); }
    SpMatRM eval_hess(const Vec &, double, const Vec &le, const Vec &) const override {
        Mat H = Mat::Zero(3, 3);
        H(1, 1) = -k_ * le(1);
        H(2, 2) = le(1);
        return sp(H);
    }

  private:
    double k_;
    Vec lo_ = Vec::Constant(3, -kInf), up_ = Vec::Constant(3, kInf);
};

SecondOrderCheckResult run(const Fixture &m, bool exact) {
    SecondOrderCheckInput in;
    in.model = &m;
    in.x = Vec::Zero(3);
    in.lambda_e = Vec{{0.5, 1.0}};
    in.lambda_i = Vec(0);
    in.feas_tol = 1e-6;
    in.stationarity_tol = 1e-8;
    in.exact_hessian = exact;
    return check_restoration_second_order(in);
}

TEST(SqpSecondOrderSeam, ControlsRefuteAndPassInBothTiers) {
    const SeamReset reset;
    for (const bool large : {false, true}) {
        Seam::force_large_tier = large;
        EXPECT_EQ(run(Fixture(1.0), true).outcome, SecondOrderOutcome::kRefuted) << large;
        EXPECT_EQ(run(Fixture(-1.0), true).outcome, SecondOrderOutcome::kPassed) << large;
        EXPECT_EQ(run(Fixture(1.0), false).outcome, SecondOrderOutcome::kRefuted) << large;
    }
}

TEST(SqpSecondOrderSeam, AFailedOrPerturbedSparseFactorizationIsLimited) {
    const SeamReset reset;
    Seam::force_large_tier = true;
    for (const int fault : {1, 2}) {
        Seam::sparse_fault = fault;
        for (const double k : {1.0, -1.0}) {
            const SecondOrderCheckResult r = run(Fixture(k), true);
            EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited) << fault << " " << k;
            EXPECT_EQ(r.limited_reason, SecondOrderLimitedReason::kNumerical) << fault << " " << k;
        }
    }
}

TEST(SqpSecondOrderSeam, MissingPerturbationEvidenceIsAcceptedOnlyOnAVerifiedResidual) {
    const SeamReset reset;
    Seam::force_large_tier = true;
    Seam::sparse_fault = 3; // Accelerate's shape: no perturbed-pivot count at all
    EXPECT_EQ(run(Fixture(1.0), true).outcome, SecondOrderOutcome::kRefuted);
    EXPECT_EQ(run(Fixture(-1.0), true).outcome, SecondOrderOutcome::kPassed);
}

// COUPLED ROWS, n = 106: x_(2i) - x_(2i+1) = 0 at price 0, and the violated
// cI = 1 + |x|^2 / 2 + 2 s x_0 x_1: s = 1 is a strict local minimizer of h on the rows, s = -1 has
// a way down along (1, 1, 0, ...).
class CoupledRows final : public NlpModel {
  public:
    static constexpr Index kN = 106;
    explicit CoupledRows(double s) : s_(s) {}
    Index n() const override { return kN; }
    Index me() const override { return kN / 2; }
    Index mi() const override { return 1; }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return Vec::Zero(kN); }
    double eval_f(const Vec &) const override { return 0.0; }
    Vec eval_grad(const Vec &) const override { return Vec::Zero(kN); }
    Vec eval_ce(const Vec &x) const override {
        Vec c(kN / 2);
        for (Index i = 0; i < c.size(); ++i) {
            c(i) = x(2 * i) - x(2 * i + 1);
        }
        return c;
    }
    Vec eval_ci(const Vec &x) const override {
        return Vec{{1.0 + 0.5 * x.squaredNorm() + 2.0 * s_ * x(0) * x(1)}};
    }
    SpMatRM eval_jac_e(const Vec &) const override {
        SpMatRM J(kN / 2, kN);
        for (Index i = 0; i < kN / 2; ++i) {
            J.insert(i, 2 * i) = 1.0;
            J.insert(i, 2 * i + 1) = -1.0;
        }
        J.makeCompressed();
        return J;
    }
    SpMatRM eval_jac_i(const Vec &x) const override {
        SpMatRM J(1, kN);
        for (Index i = 0; i < kN; ++i) {
            J.insert(0, i) = x(i) + (i < 2 ? 2.0 * s_ * x(1 - i) : 0.0);
        }
        J.makeCompressed();
        return J;
    }
    SpMatRM eval_hess(const Vec &, double, const Vec &, const Vec &li) const override {
        SpMatRM H(kN, kN);
        for (Index i = 0; i < kN; ++i) {
            H.insert(i, i) = li(0);
            if (i == 0) {
                H.insert(0, 1) = 2.0 * s_ * li(0);
            }
        }
        H.makeCompressed();
        return H;
    }

  private:
    double s_;
    Vec lo_ = Vec::Constant(kN, -kInf), up_ = Vec::Constant(kN, kInf);
};

// A backend may perturb the pivots of a matrix with a zero block; the check then has no clean
// factorization of it. The verdicts above the dense bound do not rest on such a matrix.
TEST(SqpSecondOrderSeam, CoupledRowsAreDecidedWhereAZeroBlockWouldBePerturbed) {
    const SeamReset reset;
    Seam::sparse_fault = 5;
    for (const bool exact : {true, false}) {
        for (const double s : {1.0, -1.0}) {
            const CoupledRows m(s);
            SecondOrderCheckInput in;
            in.model = &m;
            in.x = Vec::Zero(CoupledRows::kN);
            in.lambda_e = Vec::Zero(m.me());
            in.lambda_i = Vec{{1.0}};
            in.feas_tol = 1e-6;
            in.stationarity_tol = 1e-8;
            in.exact_hessian = exact;
            const SecondOrderCheckResult r = check_restoration_second_order(in);
            const SecondOrderOutcome expected = s < 0.0 ? SecondOrderOutcome::kRefuted
                                                : exact ? SecondOrderOutcome::kPassed
                                                        : SecondOrderOutcome::kLimited;
            EXPECT_EQ(r.outcome, expected) << "exact " << exact << " s " << s << " reason "
                                           << static_cast<int>(r.limited_reason);
        }
    }
}

// A residual with a NaN at any place verifies nothing: the test solve of the large tier's matrices
// and what its projector solves leave over. Without the fault s = 1 passes and s = -1 is refuted.
TEST(SqpSecondOrderSeam, ANaNAtAnyPlaceOfAResidualIsLimited) {
    const SeamReset reset;
    for (const double s : {1.0, -1.0}) {
        const CoupledRows m(s);
        SecondOrderCheckInput in;
        in.model = &m;
        in.x = Vec::Zero(CoupledRows::kN);
        in.lambda_e = Vec::Zero(m.me());
        in.lambda_i = Vec{{1.0}};
        in.feas_tol = 1e-6;
        in.stationarity_tol = 1e-8;
        in.exact_hessian = true;
        EXPECT_EQ(check_restoration_second_order(in).outcome,
                  s > 0.0 ? SecondOrderOutcome::kPassed : SecondOrderOutcome::kRefuted);
        for (const int which : {1, 2}) {
            if (which == 2 && s > 0.0) {
                continue; // passes on the inertia, without a projector
            }
            Seam::sparse_fault = which == 1 ? 3 : 0;
            Seam::nan_residual = which;
            for (int entry = 0; entry < CoupledRows::kN; entry += 7) {
                Seam::nan_entry = entry;
                EXPECT_EQ(check_restoration_second_order(in).outcome, SecondOrderOutcome::kLimited)
                    << "s " << s << " residual " << which << " entry " << entry;
            }
        }
        Seam::reset();
    }
}

// h = |1 - x0^2/2| + sum_k |x_k - x0^2/2| at 0, the prices of the last rows 0: h falls along the
// arc (t, t^2/2, ..., t^2/2) alone, which holds those rows.
class ArcRows final : public NlpModel {
  public:
    explicit ArcRows(Index held) : n_(held + 1) {}
    Index n() const override { return n_; }
    Index me() const override { return n_; }
    Index mi() const override { return 0; }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return Vec::Zero(n_); }
    double eval_f(const Vec &) const override { return 0.0; }
    Vec eval_grad(const Vec &) const override { return Vec::Zero(n_); }
    Vec eval_ce(const Vec &x) const override {
        Vec c = x.array() - 0.5 * x(0) * x(0);
        c(0) = 1.0 - 0.5 * x(0) * x(0);
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM S(n_, n_);
        for (Index r = 0; r < n_; ++r) {
            S.insert(r, 0) = -x(0);
            if (r > 0) {
                S.insert(r, r) = 1.0;
            }
        }
        S.makeCompressed();
        return S;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, n_); }
    SpMatRM eval_hess(const Vec &, double, const Vec &le, const Vec &) const override {
        Mat H = Mat::Zero(n_, n_);
        H(0, 0) = -le.sum();
        return sp(H);
    }

  private:
    Index n_;
    Vec lo_ = Vec::Constant(n_, -kInf), up_ = Vec::Constant(n_, kInf);
};

TEST(SqpSecondOrderSeam, AnArcThatMissesItsRowsByNaNRefutesNothing) {
    const SeamReset reset;
    Seam::force_large_tier = true;
    for (Index held = 1; held <= 3; ++held) { // the search takes no more kinks
        const ArcRows m(held);
        SecondOrderCheckInput in;
        in.model = &m;
        in.x = Vec::Zero(m.n());
        in.lambda_e = Vec::Unit(m.n(), 0);
        in.lambda_i = Vec(0);
        in.feas_tol = 1e-6;
        in.stationarity_tol = 1e-6;
        in.exact_hessian = true;
        Seam::nan_residual = 0;
        EXPECT_EQ(check_restoration_second_order(in).outcome, SecondOrderOutcome::kRefuted) << held;
        Seam::nan_residual = 3;
        for (int entry = 0; entry < held; ++entry) {
            Seam::nan_entry = entry;
            EXPECT_EQ(check_restoration_second_order(in).outcome, SecondOrderOutcome::kLimited)
                << held << " " << entry;
        }
    }
}

// The inertia matrix of m held rows has at least m negative pivots. Fewer show a factorization that
// is wrong, and nothing passes on it: only exactly m pass.
TEST(SqpSecondOrderSeam, FewerNegativePivotsThanHeldRowsNeverPass) {
    const SeamReset reset;
    Seam::force_large_tier = true;
    Seam::sparse_fault = 6;
    const SecondOrderCheckResult r = run(Fixture(-1.0), true);
    EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
    EXPECT_EQ(r.limited_reason, SecondOrderLimitedReason::kNumerical);
}

TEST(SqpSecondOrderSeam, ANonFiniteSolveIsLimitedNeverPassed) {
    const SeamReset reset;
    Seam::force_large_tier = true;
    Seam::sparse_fault = 4;
    for (const bool exact : {true, false}) {
        const SecondOrderCheckResult r = run(Fixture(1.0), exact);
        EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited) << exact;
        EXPECT_EQ(r.limited_reason, SecondOrderLimitedReason::kNumerical) << exact;
    }
}

TEST(SqpSecondOrderSeam, AFailingOrNonFiniteDenseDecompositionIsLimited) {
    const SeamReset reset;
    for (const int fault : {1, 2, 3}) {
        Seam::dense_fault = fault;
        for (const double k : {1.0, -1.0}) {
            for (const bool exact : {true, false}) {
                const SecondOrderCheckResult r = run(Fixture(k), exact);
                EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited)
                    << fault << " " << k << " " << exact;
                EXPECT_EQ(r.limited_reason, SecondOrderLimitedReason::kNumerical)
                    << fault << " " << k << " " << exact;
            }
        }
    }
}

// ---------------------------------------------------------------------------
// THE LARGE TIER'S DIFFERENCE INSIDE THE BOX (v0.2.2). A fixed variable (l = u) is a held
// coordinate with no room either way; the Lanczos vectors carry roundoff on it, which must not
// shorten the difference step to 0 (that left the differenced check kLimited on every model with
// a fixed variable). The Fixture above with a fourth, fixed variable x3 = 0.3 entering both rows
// linearly (fixed, it is held whatever its price; coupled to x0 through the kink row, so the
// projector's solve mixes it with a free coordinate).
// ---------------------------------------------------------------------------
class FixedVariableFixture final : public NlpModel {
  public:
    Index n() const override { return 4; }
    Index me() const override { return 2; }
    Index mi() const override { return 0; }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return Vec{{0.0, 0.0, 0.0, 0.3}}; }
    double eval_f(const Vec &) const override { return 0.0; }
    Vec eval_grad(const Vec &) const override { return Vec::Zero(4); }
    Vec eval_ce(const Vec &x) const override {
        return Vec{{x(0) + 0.37 * (x(3) - 0.3),
                    1 - 0.5 * x(0) - 0.5 * x(1) * x(1) + 0.5 * x(2) * x(2) + 0.1 * (x(3) - 0.3)}};
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM J(2, 4);
        J.insert(0, 0) = 1.0;
        J.insert(0, 3) = 0.37;
        J.insert(1, 0) = -0.5;
        J.insert(1, 1) = -x(1);
        J.insert(1, 2) = x(2);
        J.insert(1, 3) = 0.1;
        J.makeCompressed();
        return J;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 4); }
    SpMatRM eval_hess(const Vec &, double, const Vec &le, const Vec &) const override {
        Mat H = Mat::Zero(4, 4);
        H(1, 1) = -le(1);
        H(2, 2) = le(1);
        return sp(H);
    }

  private:
    Vec lo_ = Vec{{-kInf, -kInf, -kInf, 0.3}}, up_ = Vec{{kInf, kInf, kInf, 0.3}};
};

// A behavioural check, not a pin: whether the old defect trips it depends on the projector's
// roundoff on the fixed variable. TheBoxDifferenceIgnoresRoundoffOnAHeldFixedVariable is the
// regression guard for the fixed-variable defect.
TEST(SqpSecondOrderSeam, TheDifferencedLargeTierRefutesASaddleBesideAFixedVariable) {
    const SeamReset reset;
    const FixedVariableFixture m;
    for (const bool large : {false, true}) {
        Seam::force_large_tier = large;
        SecondOrderCheckInput in;
        in.model = &m;
        in.x = m.start_point();
        in.lambda_e = Vec{{0.5, 1.0}};
        in.lambda_i = Vec(0);
        in.feas_tol = 1e-6;
        in.stationarity_tol = 1e-8;
        in.exact_hessian = false;
        const SecondOrderCheckResult r = check_restoration_second_order(in);
        EXPECT_EQ(r.outcome, SecondOrderOutcome::kRefuted)
            << "large " << large << ", limited reason " << static_cast<int>(r.limited_reason);
        ASSERT_EQ(r.x_escape.size(), 4);
        EXPECT_EQ(r.x_escape(3), 0.3) << "the fixed variable stays where it is";
    }
}

// box_differenced_hv against a known Hessian: g = grad phi, phi(y) = y0^3 + y0 y1^2 + 2 y2^2 +
// y1 y3, H(y) = [6y0 2y1 0 0; 2y1 2y0 0 1; 0 0 4 0; 0 1 0 0]. The error of a first-order
// difference with step t is at most t ||v||^2 max|third derivative| (6 here) for the truncation
// plus 2 eps max|g| / t for the cancellation; the tolerance is ten times their sum. Every point
// the gradient is read at must lie in the box.
namespace {

Vec phi_grad(const Vec &y) {
    return Vec{{3.0 * y(0) * y(0) + y(1) * y(1), 2.0 * y(0) * y(1) + y(3), 4.0 * y(2), y(1)}};
}

Mat phi_hess(const Vec &y) {
    Mat H = Mat::Zero(4, 4);
    H(0, 0) = 6.0 * y(0);
    H(0, 1) = H(1, 0) = 2.0 * y(1);
    H(1, 1) = 2.0 * y(0);
    H(1, 3) = H(3, 1) = 1.0;
    H(2, 2) = 4.0;
    return H;
}

struct HvCase {
    detail::BoxDifferencedProduct d;
    Vec expected;
    double tol = 0.0;
    int outside = 0; // evaluated points outside the box (the library hands in clamped points)
    int off_ulp = 0; // evaluated coordinates more than one ulp from every unclamped candidate
};

constexpr double kEps = std::numeric_limits<double>::epsilon();

HvCase hv_case(const Vec &x, const Vec &lo, const Vec &up, const std::vector<char> &held,
               const Vec &v) {
    HvCase c;
    const Vec g0 = phi_grad(x);
    double gmax = g0.lpNorm<Eigen::Infinity>();
    Vec vz = v;
    for (Index i = 0; i < v.size(); ++i) {
        if (held[static_cast<std::size_t>(i)] != 0) {
            vz(i) = 0.0;
        }
    }
    std::vector<Vec> points;
    c.d = detail::box_differenced_hv(x, lo, up, held, v, std::sqrt(kEps), g0, [&](const Vec &y) {
        points.push_back(y);
        for (Index i = 0; i < y.size(); ++i) {
            c.outside += (y(i) < lo(i) || y(i) > up(i)) ? 1 : 0;
        }
        const Vec g = phi_grad(y);
        gmax = std::max(gmax, g.lpNorm<Eigen::Infinity>());
        return g;
    });
    // The outside count cannot fail (the points are already clamped); this is the check that the
    // clamp only absorbed rounding: each coordinate of each evaluated point is within one ulp of
    // the unclamped x + t vz_i (forward part), x - t vz_i (backward part) or x_i (not in the part).
    const auto within_ulp = [](double y, double e) {
        return y >= std::nextafter(e, -kInf) && y <= std::nextafter(e, kInf);
    };
    for (const Vec &y : points) {
        for (Index i = 0; i < y.size(); ++i) {
            const double t = c.d.t, xi = x(i);
            if (!within_ulp(y(i), xi + t * vz(i)) && !within_ulp(y(i), xi - t * vz(i)) &&
                !within_ulp(y(i), xi)) {
                ++c.off_ulp;
            }
        }
    }
    c.expected = phi_hess(x) * vz;
    if (c.d.t > 0.0) {
        c.tol = 10.0 * (c.d.t * vz.squaredNorm() * 6.0 + 2.0 * kEps * gmax / c.d.t);
    }
    return c;
}

} // namespace

// A held coordinate on its bound carrying roundoff pointing outward (1e-17) is zeroed before the
// difference, so the product is the single forward difference of the rest: one evaluation, no
// split.
TEST(SqpSecondOrderSeam, ARoundoffOutwardOnAHeldCoordinateDoesNotForceTheSplit) {
    const Vec x{{1.0, 0.5, -0.25, 0.75}};
    const Vec lo = Vec::Constant(4, -2.0);
    const Vec up{{1.0, 2.0, 2.0, 2.0}}; // x0 on its upper bound
    const Vec v{{1.0e-17, -0.8, 0.3, 1.0}};
    const std::vector<char> held{1, 0, 0, 0};
    const HvCase c = hv_case(x, lo, up, held, v);
    EXPECT_FALSE(c.d.split);
    EXPECT_EQ(c.d.gradient_evals, 1);
    EXPECT_EQ(c.outside, 0);
    EXPECT_LE((c.d.hv - c.expected).lpNorm<Eigen::Infinity>(), c.tol);
    const std::vector<char> none(4, 0);
    EXPECT_TRUE(hv_case(x, lo, up, none, v).d.split) << "premise: unheld, the same v splits";
}

TEST(SqpSecondOrderSeam, TheBoxDifferenceRefusesArgumentsOfDifferentLengths) {
    const Vec x{{1.0, 0.5}};
    const Vec lo = Vec::Constant(2, -2.0);
    const Vec up = Vec::Constant(2, 2.0);
    const Vec g0 = Vec::Zero(2);
    const auto grad = [](const Vec &y) { return y; };
    const std::vector<char> held(2, 0);
    EXPECT_NO_THROW(detail::box_differenced_hv(x, lo, up, held, x, 1e-8, g0, grad));
    EXPECT_THROW(detail::box_differenced_hv(x, lo, up, std::vector<char>(3, 0), x, 1e-8, g0, grad),
                 std::invalid_argument);
    EXPECT_THROW(detail::box_differenced_hv(x, Vec::Zero(3), up, held, x, 1e-8, g0, grad),
                 std::invalid_argument);
    EXPECT_THROW(detail::box_differenced_hv(x, lo, Vec::Zero(1), held, x, 1e-8, g0, grad),
                 std::invalid_argument);
    EXPECT_THROW(detail::box_differenced_hv(x, lo, up, held, Vec::Zero(3), 1e-8, g0, grad),
                 std::invalid_argument);
    EXPECT_THROW(detail::box_differenced_hv(x, lo, up, held, x, 1e-8, Vec::Zero(3), grad),
                 std::invalid_argument);
}

TEST(SqpSecondOrderSeam, TheBoxDifferenceSplitsAtABoundAndMatchesTheHessian) {
    const Vec x{{1.0, 0.5, -0.25, 0.75}};
    const Vec lo = Vec::Constant(4, -2.0);
    const Vec up{{1.0, 2.0, 2.0, 2.0}}; // x0 on its upper bound
    const std::vector<char> none(4, 0);
    // v0 > 0 points out of x0's bound: differenced backward, the rest forward.
    const Vec v{{0.6, -0.8, 0.3, 1.0}};
    const HvCase c = hv_case(x, lo, up, none, v);
    ASSERT_EQ(c.d.hv.size(), 4);
    EXPECT_TRUE(c.d.split);
    EXPECT_EQ(c.d.gradient_evals, 2);
    EXPECT_EQ(c.d.t, std::sqrt(kEps) / 1.0) << "both parts fit at the nominal step";
    EXPECT_EQ(c.outside, 0);
    EXPECT_EQ(c.off_ulp, 0);
    EXPECT_LE((c.d.hv - c.expected).lpNorm<Eigen::Infinity>(), c.tol)
        << c.d.hv.transpose() << " vs " << c.expected.transpose();
    // Every coordinate pointing inward or free: the plain forward difference, one evaluation.
    const Vec v_in{{-0.6, -0.8, 0.3, 1.0}};
    const HvCase f = hv_case(x, lo, up, none, v_in);
    ASSERT_EQ(f.d.hv.size(), 4);
    EXPECT_FALSE(f.d.split);
    EXPECT_EQ(f.d.gradient_evals, 1);
    EXPECT_EQ(f.outside, 0);
    EXPECT_EQ(f.off_ulp, 0);
    EXPECT_LE((f.d.hv - f.expected).lpNorm<Eigen::Infinity>(), f.tol);
}

TEST(SqpSecondOrderSeam, TheBoxDifferenceShortensItsStepToANarrowBox) {
    const Vec x{{0.5, 0.5, -0.25, 0.75}};
    // x1 sits in a box of half-width 1e-9: neither side holds the nominal step (about 1.5e-8).
    Vec lo = Vec::Constant(4, -2.0), up = Vec::Constant(4, 2.0);
    lo(1) = 0.5 - 1e-9;
    up(1) = 0.5 + 1e-9;
    const std::vector<char> none(4, 0);
    const Vec v{{0.6, -0.8, 0.3, 1.0}};
    const HvCase c = hv_case(x, lo, up, none, v);
    ASSERT_EQ(c.d.hv.size(), 4);
    const double room = std::max(up(1) - x(1), x(1) - lo(1));
    EXPECT_EQ(c.d.t, 0.5 * room / 0.8) << "half the larger room over |v_1|";
    EXPECT_FALSE(c.d.split) << "at the shortened step every coordinate fits forward";
    EXPECT_EQ(c.outside, 0);
    EXPECT_EQ(c.off_ulp, 0);
    EXPECT_LE((c.d.hv - c.expected).lpNorm<Eigen::Infinity>(), c.tol)
        << c.d.hv.transpose() << " vs " << c.expected.transpose();
}

TEST(SqpSecondOrderSeam, TheBoxDifferenceIgnoresRoundoffOnAHeldFixedVariable) {
    const Vec x{{0.5, 0.5, -0.25, 0.3}};
    Vec lo = Vec::Constant(4, -2.0), up = Vec::Constant(4, 2.0);
    lo(3) = up(3) = 0.3; // x3 fixed: no room either way
    const std::vector<char> held{0, 0, 0, 1};
    const Vec v{{0.6, -0.8, 0.3, 1e-17}}; // a projected vector's roundoff on x3
    const HvCase c = hv_case(x, lo, up, held, v);
    ASSERT_EQ(c.d.hv.size(), 4) << "a step must exist";
    EXPECT_GT(c.d.t, 0.0);
    EXPECT_FALSE(c.d.split);
    EXPECT_EQ(c.d.gradient_evals, 1);
    EXPECT_EQ(c.outside, 0);
    EXPECT_EQ(c.off_ulp, 0);
    EXPECT_LE((c.d.hv - c.expected).lpNorm<Eigen::Infinity>(), c.tol);
    // Not held, the same roundoff leaves no step: the failure the zeroing removes.
    const HvCase u = hv_case(x, lo, up, std::vector<char>(4, 0), v);
    EXPECT_EQ(u.d.hv.size(), 0);
}

} // namespace
} // namespace hven
