// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_walk_kernel_fix.cpp -- the v0.2.1 repairs of the walk found by the audit of every SQP
// subproblem on the TRAIN problems (fixtures/kernel-fix/README.md). Each test replays a dumped
// subproblem verbatim and reads the kernel's answer against the QP's ORIGINAL data.

#include <algorithm>
#include <cmath>
#include <filesystem>

#include <gtest/gtest.h>

#include <hven/detail/qp/walk/terminal_certificate.h>

#include "qp/support/qp_dump.h"

using namespace hven;

namespace {

std::string fixture(const char *name) {
    return (std::filesystem::path(HVEN_QP_KERNEL_FIX_FIXTURES) / name).string();
}

// Stationarity of x on an equality-only QP with the BEST multipliers (least squares on Ae'), over
// the certificate's data scale max(1, ||g||inf, ||Hx||inf): no returned multiplier can hide a
// residual in it. (The MSS1 fixtures have no inequality rows and no finite bound but the trust
// region, which neither answer below touches; the test asserts that too.)
double best_stationarity(const test_support::QpDump &d, const Vec &x) {
    const Vec hx = d.qp.H.selfadjointView<Eigen::Upper>() * x;
    const Vec r0 = hx + d.qp.g;
    const Eigen::MatrixXd At = Eigen::MatrixXd(d.qp.Ae).transpose();
    const Vec lam = At.completeOrthogonalDecomposition().solve(-r0);
    const double scale =
        std::max({1.0, d.qp.g.lpNorm<Eigen::Infinity>(), hx.lpNorm<Eigen::Infinity>()});
    return (r0 + At * lam).lpNorm<Eigen::Infinity>() / scale;
}

} // namespace

// K1, THE CERTIFICATE'S FLOOR (MSS1, quasi-Newton mode, major 16: H = 90 I, 73 equality rows of
// numerical rank 56, rows of norm down to 1e-35). The regularized walk ends off its rows by
// mu*lambda = 3.7e-6 (a gray row); the certificate's unregularized face re-solve of that singular
// face meets every row but returns multipliers of 1e70 and a point 6.7 off stationarity, and the
// floor c u sum|terms| (8e20) excused the residual (1.8e19): kOptimal at q = 1.33 where the
// optimum is -0.14. Now no kOptimal answer misses stationarity on the original data.
TEST(WalkKernelFix, MSS1CertificateDoesNotPassANonStationaryPoint) {
    const auto d = test_support::load_qp_dump(fixture("Kq_MSS1_m16_main.txt"));
    ASSERT_EQ(d.qp.mi(), 0);
    const auto s = test_support::solve_qp_dump(d, d.opts);
    ASSERT_EQ(s.x.size(), d.qp.n());
    EXPECT_LT(s.x.lpNorm<Eigen::Infinity>(), 0.1); // the trust region (0.1) is inactive
    if (s.status == QpStatus::kOptimal) {
        EXPECT_LE(best_stationarity(d, s.x), 1e-7);
    }
    // The answer is the walk's own: the gray row it cannot remove, reported, not certified.
    EXPECT_EQ(s.status, QpStatus::kInexact);
    EXPECT_EQ(s.certificate.reason, detail::QpCertificateRefusal::kRowGray);
}

// K1, THE MU-FREE RESCUE (MSS1, major 30): the terminal mu-free refinement adopts its answer on
// rows and bounds alone; on the same singular face that answer carries multipliers of 1e90 and is
// not stationary, and the certificate's floor excused it. Now the certificate refuses it.
TEST(WalkKernelFix, MSS1MuFreeRescueIsNotCertified) {
    const auto d = test_support::load_qp_dump(fixture("Kq_MSS1_m30_main.txt"));
    const auto s = test_support::solve_qp_dump(d, d.opts);
    ASSERT_EQ(s.x.size(), d.qp.n());
    EXPECT_LT(s.x.lpNorm<Eigen::Infinity>(), 0.1); // the trust region (0.1) is inactive
    if (s.status == QpStatus::kOptimal) {
        EXPECT_LE(best_stationarity(d, s.x), 1e-7);
    }
    EXPECT_NE(s.status, QpStatus::kOptimal);
}
