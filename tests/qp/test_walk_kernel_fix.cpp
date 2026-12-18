// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_walk_kernel_fix.cpp -- the v0.2.1 repairs of the walk found by the audit of every SQP
// subproblem on the TRAIN problems (fixtures/kernel-fix/README.md). Each test replays a dumped
// subproblem verbatim and reads the kernel's answer against the QP's ORIGINAL data.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <vector>

#include <gtest/gtest-spi.h>
#include <gtest/gtest.h>

#include <hven/detail/qp/walk/exact_sum.h>
#include <hven/detail/qp/walk/terminal_certificate.h>

#include "qp/support/qp_dump.h"

using namespace hven;

namespace {

std::string fixture(const char *name) {
    return (std::filesystem::path(HVEN_QP_KERNEL_FIX_FIXTURES) / name).string();
}

// What the terminal certificate guarantees for a kOptimal answer, checked here in error-free
// arithmetic on the stored data and the RETURNED x, lambda_e, lambda_i, z, with no rank decision
// anywhere (terminal_certificate.h, conditions P and S):
//   S: every column's residual Hx + g + Ae'le + Ai'li - z (a trust-region-held column excepted),
//      summed exactly (ExactAccumulator: the integer long accumulator, checked against an
//      independent integer reference in test_exact_sum.cpp) and rounded once, is within 3 tau_S s,
//      s = max(1, ||g||inf, ||Hx||inf),
//      tau_S = kCertificateStationarityFactor * optimality_tol;
//   P: every equality row's exact residual a_j x - b_j is within twice its rounding floor
//      (nnz_j + 1) u (|a_j||x| + |b_j|) plus tau_P max(1, |b_j|, ||a_j||_1 ||x||inf) (the
//      certificate allows one floor on the residual it computes in double, which is itself within
//      one floor of the exact one),
//      tau_P = kCertificateRowFactor * feasibility_tol.
// A non-kOptimal answer carries a failed reading whose reason matches its status
// (certificate_reason_is_inexact; else a structural row, a bound or the cap).
void expect_certified_or_refused(const test_support::QpDump &d, const detail::QpSolution &s) {
    const detail::QpProblem &qp = d.qp;
    if (s.status != QpStatus::kOptimal) {
        EXPECT_TRUE(s.certificate.read);
        EXPECT_FALSE(s.certificate.holds);
        const auto r = s.certificate.reason;
        if (s.status == QpStatus::kInexact) {
            EXPECT_TRUE(detail::certificate_reason_is_inexact(r))
                << detail::certificate_refusal_name(r);
        } else if (s.status == QpStatus::kNumericalError) {
            EXPECT_TRUE(r == detail::QpCertificateRefusal::kRowStructural ||
                        r == detail::QpCertificateRefusal::kBound ||
                        r == detail::QpCertificateRefusal::kRowAccuracyCap)
                << detail::certificate_refusal_name(r);
        } else {
            ADD_FAILURE() << "status " << static_cast<int>(s.status);
        }
        return;
    }
    const Index n = qp.n();
    ASSERT_EQ(s.x.size(), n);
    ASSERT_EQ(s.lambda_e.size(), qp.me());
    ASSERT_EQ(s.lambda_i.size(), qp.mi());
    const bool has_z = s.z.size() == n;
    std::vector<detail::ExactAccumulator> col(static_cast<std::size_t>(n));
    for (Index i = 0; i < n; ++i) {
        col[i].add_product({qp.g(i)});
        if (has_z)
            col[i].add_product({s.z(i)}, /*negate=*/true);
    }
    for (Index r = 0; r < qp.H.outerSize(); ++r) // the stored upper triangle, mirrored
        for (SpMatRM::InnerIterator it(qp.H, r); it; ++it) {
            col[it.row()].add_product({it.value(), s.x(it.col())});
            if (it.row() != it.col())
                col[it.col()].add_product({it.value(), s.x(it.row())});
        }
    const auto add_rows = [&](const SpMatRM &A, const Vec &lambda) {
        for (Index j = 0; j < A.outerSize(); ++j)
            for (SpMatRM::InnerIterator it(A, j); it; ++it)
                col[it.col()].add_product({it.value(), lambda(j)});
    };
    add_rows(qp.Ae, s.lambda_e);
    add_rows(qp.Ai, s.lambda_i);
    const Vec hx = qp.H.selfadjointView<Eigen::Upper>() * s.x;
    const double scale =
        std::max({1.0, qp.g.lpNorm<Eigen::Infinity>(), hx.lpNorm<Eigen::Infinity>()});
    const double tau_s = detail::kCertificateStationarityFactor * d.opts.optimality_tol;
    // A trust-region-held column is exported without its bound's price (QpSolution::tr_active):
    // its residual is that multiplier, which the certificate signs but does not bound.
    int read_columns = 0;
    for (Index i = 0; i < n; ++i) {
        if (static_cast<Index>(s.tr_active.size()) == n && s.tr_active[i])
            continue;
        ++read_columns;
        EXPECT_LE(std::abs(col[i].value()), 3.0 * tau_s * scale) << "column " << i;
    }
    EXPECT_GT(read_columns, 0);

    const double u = std::numeric_limits<double>::epsilon() / 2.0;
    const double tau_p = detail::kCertificateRowFactor * d.opts.feasibility_tol;
    const double xinf = s.x.lpNorm<Eigen::Infinity>();
    for (Index j = 0; j < qp.Ae.outerSize(); ++j) {
        detail::ExactAccumulator row;
        row.add_product({qp.be(j)}, /*negate=*/true);
        double ax_abs = 0.0, a1 = 0.0;
        int nnz = 0;
        for (SpMatRM::InnerIterator it(qp.Ae, j); it; ++it) {
            row.add_product({it.value(), s.x(it.col())});
            ax_abs += std::abs(it.value() * s.x(it.col()));
            a1 += std::abs(it.value());
            ++nnz;
        }
        const double floor = (nnz + 1) * u * (ax_abs + std::abs(qp.be(j)));
        const double row_scale = std::max({1.0, std::abs(qp.be(j)), a1 * xinf});
        EXPECT_LE(std::abs(row.value()), 2.0 * floor + tau_p * row_scale) << "row " << j;
    }
}

} // namespace

// K1 (MSS1, quasi-Newton mode: H = 90 I, 73 equality rows of norms 1e-35 to 2, numerically
// dependent; no inequality row, no finite bound but the trust region, which neither answer below
// touches). THE DEFECT: on MKL Pardiso the certificate's unregularized face re-solve (major 16)
// and the terminal mu-free rescue (major 30) returned multipliers of 1e70 and 1e90 and points far
// off stationarity, and the rounding floor c u sum|terms| (8e20) excused the residual (1.8e19):
// kOptimal at q = 1.33 where the optimum is -0.14. The certificate now reads such a column exactly
// and refuses it; that is pinned at its own interface, with constructed (x, lambda), by
// QpTerminalCertificate.HugeMultipliersDoNotExcuseAResidual and
// QpTerminalCertificate.HugeMultipliersHideHalfTheDataScale (test_qp_terminal_certificate.cpp).
//
// THE ANSWER IS BACKEND-DEPENDENT AND BOTH ARE RIGHT. On Pardiso major 16 ends kInexact on a gray
// row (the walk's own answer) and major 30 is refused. Accelerate's LDL^T solves the same face as
// a nonsingular KKT system and returns the exact KKT point of the stored data, with multipliers of
// 1e13 to 1e23 on rows of norm 1e-14 to 1e-23; H = 90 I is positive definite and the rows are
// equalities only, so that point is the QP's unique solution (major 16: f = -0.14149, the optimum
// above) and the certificate holds on an exact residual of 1e-10 absolute, 1.5e-11 of the data
// scale (major 30: 5e-12, 7e-13). So these tests pin no status: a kOptimal answer must meet the
// certificate's guarantee on its RETURNED multipliers, checked here in exact arithmetic, and any
// other answer must be a documented refusal. (The earlier oracle -- least-squares multipliers by a
// rank-thresholded complete orthogonal decomposition of the raw rows -- dropped the tiny rows that
// carry those multipliers and read the exact solution as 0.56 off stationarity; no rank decision is
// made here.)
TEST(WalkKernelFix, MSS1CertificateDoesNotPassANonStationaryPoint) {
    const auto d = test_support::load_qp_dump(fixture("Kq_MSS1_m16_main.txt"));
    ASSERT_EQ(d.qp.mi(), 0);
    const auto s = test_support::solve_qp_dump(d, d.opts);
    ASSERT_EQ(s.x.size(), d.qp.n());
    EXPECT_LT(s.x.lpNorm<Eigen::Infinity>(), 0.1); // the trust region (0.1) is inactive
    expect_certified_or_refused(d, s);
}

TEST(WalkKernelFix, MSS1MuFreeRescueIsNotCertified) {
    const auto d = test_support::load_qp_dump(fixture("Kq_MSS1_m30_main.txt"));
    ASSERT_EQ(d.qp.mi(), 0);
    const auto s = test_support::solve_qp_dump(d, d.opts);
    ASSERT_EQ(s.x.size(), d.qp.n());
    EXPECT_LT(s.x.lpNorm<Eigen::Infinity>(), 0.1); // the trust region (0.1) is inactive
    expect_certified_or_refused(d, s);
}

// K3, PRICING OFF THE FACE (HS92, exact mode under sqp.trust_region_shrink_to_step, major 105):
// at a KKT point of the regularized system the working row of norm 2.2e-3 is missed by
// mu*lambda = 3e-6 (mu 1e-8, lambda ~ 3e2; feas_tol 1e-9); the Dantzig rule releases a bound there,
// the next direction is dominated by the correction of that residual (a primal move of 1.3e-3),
// ascends, and re-enters the released bound at alpha = 0: kNumericalError, at four majors in a
// row. Under qp.restore_face_before_pricing the face is re-solved mu-free before pricing and the
// walk reaches a KKT point of the original data.
TEST(WalkKernelFix, HS92FaceRestoredBeforePricing) {
    const auto d = test_support::load_qp_dump(fixture("Kd_HS92_m105_main.txt"));
    // The default walk: the failure the repair removes (pinned so a change to it is seen).
    const auto off = test_support::solve_qp_dump(d, d.opts, detail::QpExperimental{});
    EXPECT_EQ(off.status, QpStatus::kNumericalError);

    detail::QpExperimental on;
    on.restore_face_before_pricing = true;
    const auto s = test_support::solve_qp_dump(d, d.opts, on);
    ASSERT_EQ(s.status, QpStatus::kOptimal);
    EXPECT_TRUE(s.certificate.holds);
    EXPECT_GE(s.counters.diagnostics.terminal_mu_refine_rescues, 1);
    // Every row met on the original data, to the certificate's own row tolerance.
    const Vec ax = d.qp.Ai * s.x;
    for (Index j = 0; j < d.qp.mi(); ++j) {
        EXPECT_LE(ax(j) - d.qp.bi(j), 1e-8) << "row " << j;
    }
    EXPECT_LE(s.certificate.stationarity, 1e-7);
    // The exact check the MSS1 tests apply to a kOptimal answer, here on one this backend returns,
    // and it refuses the same answer with its row multiplier moved by 1e-3 of the data scale.
    expect_certified_or_refused(d, s);
    ASSERT_EQ(d.qp.mi(), 1);
    detail::QpSolution moved = s;
    moved.lambda_i(0) += 1e-3 * std::max(1.0, d.qp.g.lpNorm<Eigen::Infinity>()) /
                         Vec(d.qp.Ai.row(0).transpose()).cwiseAbs().maxCoeff();
    testing::TestPartResultArray refusals;
    {
        testing::ScopedFakeTestPartResultReporter capture(
            testing::ScopedFakeTestPartResultReporter::INTERCEPT_ONLY_CURRENT_THREAD, &refusals);
        expect_certified_or_refused(d, moved);
    }
    EXPECT_GT(refusals.size(), 0) << "the exact check passed a moved multiplier";
}
