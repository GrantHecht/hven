// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_qp_witness_seams.cpp -- walk-level fixtures for M8 QPC-S on the certificate seams
// (hven/detail/qp/walk/certificate_seam.h): the certificate seam (QpCertificateSeam) presents an
// exported point to the walk's certified exit, and the exit seam (QpCertificateGateSeam, alias
// `ExitSeam`) counts every certified-exit verdict. Compiled only into hven_qp_seam_tests.
//
// THE C2 GUARD. QPC shipped C1 alone (191b6d310): the certificate's data half is not enforced.
// QpWitnessSeam.C2Guard_* presents a point the data half refused when it was enforced (B-era
// fixture QpCertificateData.AnOffStationaryExportedPointIsRefused, d = 10.1 opt_tol) and asserts
// the walk certifies it kOptimal on both working-set algebras with no refusal counted. A gate that
// re-reads the data half fails it. (AMENDMENT-QPCS-M8 section 1.3.)

#include <cmath>

#include <Eigen/Dense>
#include <gtest/gtest.h>

#include <hven/core/solver_counters.h>
#include <hven/detail/qp/walk/walk_engine.h>

using namespace hven;
using namespace hven::detail;
using hven::Index;
using hven::Vec;

namespace {

using Cert = hven::detail::testing::QpCertificateSeam;
using ExitSeam = hven::detail::testing::QpCertificateGateSeam;

struct SeamGuard {
    SeamGuard() {
        Cert::reset();
        ExitSeam::reset();
    }
    ~SeamGuard() {
        Cert::reset();
        ExitSeam::reset();
    }
};

constexpr QpWorkingSetAlgebra kAlgebras[] = {QpWorkingSetAlgebra::kSchurBorder,
                                             QpWorkingSetAlgebra::kRefactorize};

/// min 1/2|x|^2 - c (x0 + x1)  s.t.  x0 + x1 = 1. Optimum x = (0.5, 0.5), lambda_e = c - 0.5
/// (stationarity x + g + lambda a = 0 with g = (-c, -c)); row scale max(1, |b|, |a|_1 |x|inf) = 1.
/// Copied verbatim from the B-era test_qp_certificate_data.cpp.
QpProblem line_qp(double c) {
    QpProblem qp;
    const Index n = 2;
    qp.H = Eigen::MatrixXd::Identity(n, n).sparseView();
    qp.g = Vec::Constant(n, -c);
    Eigen::MatrixXd A(1, n);
    A << 1.0, 1.0;
    qp.Ae = A.sparseView();
    qp.be = Vec::Constant(1, 1.0);
    qp.Ai.resize(0, n);
    qp.bi = Vec(0);
    qp.lower = Vec::Constant(n, -10.0);
    qp.upper = Vec::Constant(n, 10.0);
    return qp;
}

/// The frozen presentation (AMENDMENT-QPCS-M8 section 3.6): x = (0.5 + d, 0.5 - d) with
/// d = 10.1 opt_tol, z = 0, lambda_e = (0.5), lambda_i the walk's own (size 0), every read.
/// On the row (residual 0 up to rounding), off-stationary by d relative.
Vec presented_x() {
    const double d = 10.1 * QpOptions{}.optimality_tol;
    Vec x(2);
    x << 0.5 + d, 0.5 - d;
    return x;
}

QpSolution solve_presented(QpWorkingSetAlgebra alg, bool witness_on) {
    Cert::reset();
    Cert::x = presented_x();
    Cert::z = Vec::Zero(2);
    Cert::lambda_e = Vec::Constant(1, 0.5);
    Cert::first_only = false;
    Cert::armed = true;
    QpOptions opts;
    opts.working_set_algebra = alg;
    opts.stationarity_witness_reading = witness_on;
    QpEngine engine(opts, 0, hven::linear::DensePolicy::kNever);
    QpSolution s = engine.solve(line_qp(1.0));
    Cert::armed = false;
    return s;
}

} // namespace

TEST(QpWitnessSeam, C2Guard_DataHalfFailingPointCertifiesKOptimal) {
    for (const auto alg : kAlgebras) {
        SCOPED_TRACE(static_cast<int>(alg));
        SeamGuard guard;
        const QpSolution s = solve_presented(alg, /*witness_on=*/false);
        EXPECT_EQ(static_cast<int>(s.status), static_cast<int>(QpStatus::kOptimal));
        EXPECT_EQ(s.counters.certificate_gate_refusals, 0);
        EXPECT_EQ(s.counters.certificate_bound_refusals, 0);
        EXPECT_EQ(s.counters.certificate_sign_refusals, 0);
        EXPECT_GE(Cert::presentations, 1) << "the certificate never read the presented point";
        ASSERT_EQ(s.x.size(), 2);
        const Vec px = presented_x();
        EXPECT_EQ(s.x(0), px(0));
        EXPECT_EQ(s.x(1), px(1));
        EXPECT_EQ(s.counters.witness, StationarityWitnessCounters{});
    }
}
