// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_sqp_second_order_seams.cpp -- the restoration second-order check's fault paths no real
// backend takes from these fixtures (hven/detail/sqp/globalization/
// second_order_certificate_testing.h; docs/testing.md, "A ninth seam"): a failed, perturbed or
// evidence-free sparse factorization, a NaN solve, and a failing or non-finite LAPACK
// decomposition. Every one must leave the outcome kLimited -- never kPassed, never kRefuted --
// except the evidence-free factorization, which a residual-verified solve may accept.

#include <cmath>
#include <limits>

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
            EXPECT_EQ(r.limited_reason, SecondOrderLimitedReason::kRankUnestablished)
                << "the projector, first: " << fault << " " << k;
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

} // namespace
} // namespace hven
