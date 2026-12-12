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
//
// THE EXIT SEAM's ANCHOR (re-homed from the deleted test_qp_certificate_data.cpp, settler C601 A7):
// `witness_reads` is incremented at the walk's call site, inside the option-on branch, apart from
// the tiers it audits, and is anchored on the exit seam's own counts. On m8 nothing refuses at the
// certified exit, so over a run whose every walk has the option on and no forced refusal,
//   ExitSeam::witness_reads == ExitSeam::gate_reads,  ExitSeam::gate_refusals == 0,
// and a seam-forced refusal is read before it is forced (AMENDMENT-QPCS-M8 sections 4 and 5 row 7).
// With the option off the walk takes no reading at all (QpWitnessSeam.OptionOffTakesNoReading).

#include <cmath>
#include <utility>

#include <Eigen/Dense>
#include <gtest/gtest.h>

#include <hven/core/solver_counters.h>
#include <hven/detail/qp/walk/walk_engine.h>

#include "qp/support/witness_view.h"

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

/// min 1/2|x|^2 + (-c, -c, big)'x  s.t.  x0 + x1 <= 1, x2 >= 0: the row decoupled from x2's bound
/// (x2 pinned at 0 with z2 = big). Copied verbatim from the B-era test_qp_certificate_data.cpp.
QpProblem decoupled_ineq_qp(double c, double big) {
    QpProblem qp;
    const Index n = 3;
    qp.H = Eigen::MatrixXd::Identity(n, n).sparseView();
    qp.g = Vec(n);
    qp.g << -c, -c, big;
    Eigen::MatrixXd A(1, n);
    A << 1.0, 1.0, 0.0;
    qp.Ai = A.sparseView();
    qp.bi = Vec::Constant(1, 1.0);
    qp.Ae.resize(0, n);
    qp.be = Vec(0);
    qp.lower = Vec(n);
    qp.lower << -10.0, -10.0, 0.0;
    qp.upper = Vec::Constant(n, 10.0);
    return qp;
}

constexpr std::pair<double, double> kDecoupledCases[] = {{1.0, 1e9}, {1.0, 1e8}, {0.5, 0.0}};

/// The 11 tier counters plus witness_contract_errors: one per read verdict.
Index tier_sum(const hven::test::WitnessView &w) {
    return w.witness_column_local_passes + w.witness_exact_passes + w.witness_floor_passes +
           w.witness_component_only_k4 + w.witness_component_only_k8 +
           w.witness_component_only_k16 + w.witness_component_only_kinf +
           w.witness_rowless_refusals + w.witness_refusals + w.witness_size_skips +
           w.witness_numerical_skips + w.witness_contract_errors;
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
    hven::detail::QpExperimental x;
    x.stationarity_witness_reading = witness_on;
    QpEngine engine(opts, 0, hven::linear::DensePolicy::kNever, x);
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
        EXPECT_EQ(s.counters.diagnostics.certificate_gate_refusals, 0);
        EXPECT_EQ(s.counters.diagnostics.certificate_bound_refusals, 0);
        EXPECT_EQ(s.counters.diagnostics.certificate_sign_refusals, 0);
        EXPECT_GE(Cert::presentations, 1) << "the certificate never read the presented point";
        ASSERT_EQ(s.x.size(), 2);
        // DECLARED RE-PIN, qp-cert-contract (docs/notes/2026-12-qp-certificate-driver-contract.md
        // section 3.4): the presented point is 1.01x tau_S off stationarity by construction, so the
        // terminal certificate refuses it and its unregularized face re-solve REPAIRS it: the exit
        // is kOptimal at the face's exact minimizer (0.5, 0.5), not at the presented point the old
        // gate certified.
        EXPECT_NEAR(s.x(0), 0.5, 1e-14);
        EXPECT_NEAR(s.x(1), 0.5, 1e-14);
        EXPECT_EQ(s.counters.diagnostics.terminal_certificate.resolve_adoptions, 1);
        EXPECT_EQ(hven::test::witness_view(s.counters.diagnostics.experimental),
                  hven::test::WitnessView{});
    }
}

TEST(QpWitnessSeam, WitnessReadsAnchorTheExitSeamCounts) {
    for (const auto alg : kAlgebras) {
        SCOPED_TRACE(static_cast<int>(alg));
        QpOptions opts;
        opts.working_set_algebra = alg;
        hven::detail::QpExperimental x;
        x.stationarity_witness_reading = true;
        SeamGuard guard;
        Index reads = 0, tiers = 0;
        for (const auto &[c, big] : kDecoupledCases) {
            QpEngine engine{opts, 0, hven::linear::DensePolicy::kNever, x};
            const QpSolution s = engine.solve(decoupled_ineq_qp(c, big));
            ASSERT_EQ(static_cast<int>(s.status), static_cast<int>(QpStatus::kOptimal));
            reads += hven::test::witness_view(s.counters.diagnostics.experimental).witness_reads;
            tiers += tier_sum(hven::test::witness_view(s.counters.diagnostics.experimental));
        }
        EXPECT_GT(reads, 0);
        EXPECT_EQ(tiers, reads);
        EXPECT_EQ(ExitSeam::witness_reads, reads);
        // m8's form of the old `== gate_reads - gate_refusals`: nothing refuses unarmed.
        EXPECT_EQ(ExitSeam::witness_reads, ExitSeam::gate_reads);
        EXPECT_EQ(ExitSeam::gate_refusals, 0);
        // A forced refusal is still read.
        ExitSeam::reset();
        ExitSeam::armed = true;
        ExitSeam::refuse_from = 0;
        ExitSeam::refuse_to = 1;
        QpEngine forced{opts, 0, hven::linear::DensePolicy::kNever, x};
        const QpSolution s = forced.solve(decoupled_ineq_qp(1.0, 1e8));
        ExitSeam::armed = false;
        EXPECT_EQ(static_cast<int>(s.status), static_cast<int>(QpStatus::kNumericalError));
        EXPECT_EQ(ExitSeam::gate_refusals, 1);
        EXPECT_EQ(hven::test::witness_view(s.counters.diagnostics.experimental).witness_reads, 1);
        EXPECT_EQ(tier_sum(hven::test::witness_view(s.counters.diagnostics.experimental)), 1);
        EXPECT_EQ(ExitSeam::witness_reads, 1);
        EXPECT_EQ(ExitSeam::witness_reads, ExitSeam::gate_reads - ExitSeam::gate_refusals + 1);
        EXPECT_EQ(s.counters.diagnostics.certificate_gate_refusals, 0);
    }
}

TEST(QpWitnessSeam, OptionOffTakesNoReading) {
    for (const auto alg : kAlgebras) {
        SCOPED_TRACE(static_cast<int>(alg));
        QpOptions opts;
        opts.working_set_algebra = alg;
        ASSERT_FALSE(hven::detail::QpExperimental{}.stationarity_witness_reading);
        SeamGuard guard;
        for (const auto &[c, big] : kDecoupledCases) {
            QpEngine engine{opts, 0, hven::linear::DensePolicy::kNever,
                            hven::detail::QpExperimental{}};
            const QpSolution s = engine.solve(decoupled_ineq_qp(c, big));
            EXPECT_EQ(hven::test::witness_view(s.counters.diagnostics.experimental),
                      hven::test::WitnessView{})
                << c << " " << big;
            EXPECT_EQ(hven::test::witness_written_count(s.counters.diagnostics.experimental), 0)
                << "the key off writes no witness counter: " << c << " " << big;
        }
        const QpSolution p = solve_presented(alg, /*witness_on=*/false);
        EXPECT_EQ(hven::test::witness_view(p.counters.diagnostics.experimental),
                  hven::test::WitnessView{});
        EXPECT_EQ(ExitSeam::witness_reads, 0);
        EXPECT_GT(ExitSeam::gate_reads, 0);
    }
}

// FX3 (AMENDMENT-QPCS-M8 section 3.6, frozen; MUTATION KILLERS ME2, ME3 at engine level): the C2
// guard's presentation with the reading on. m8 certifies it kOptimal (bound half: inside the box,
// z = 0; sign half: no inequality rows; row contract: on the row up to rounding). The reading's
// tier is kRefusal (residual d = 10.1 opt_tol on both columns at the best multiplier, both
// columns touching e0), and the exported point fails the data half's stationarity bound, so the
// exit data-half reading counts it once.
TEST(QpWitnessSeam, FX3_KnownC2RefusalIsReadAndCountedOnBothAlgebras) {
    for (const auto alg : kAlgebras) {
        SCOPED_TRACE(static_cast<int>(alg));
        SeamGuard guard;
        const QpSolution s = solve_presented(alg, /*witness_on=*/true);
        EXPECT_EQ(static_cast<int>(s.status), static_cast<int>(QpStatus::kOptimal));
        EXPECT_EQ(s.counters.diagnostics.certificate_gate_refusals, 0);
        EXPECT_EQ(s.counters.diagnostics.certificate_bound_refusals, 0);
        EXPECT_EQ(s.counters.diagnostics.certificate_sign_refusals, 0);
        EXPECT_GE(Cert::presentations, 1) << "the certificate never read the presented point";
        ASSERT_EQ(s.x.size(), 2);
        // DECLARED RE-PIN, qp-cert-contract (docs/notes/2026-12-qp-certificate-driver-contract.md
        // section 3.4): the presented point is 1.01x tau_S off stationarity by construction, so the
        // terminal certificate refuses it and its unregularized face re-solve REPAIRS it: the exit
        // is kOptimal at the face's exact minimizer (0.5, 0.5), not at the presented point the old
        // gate certified.
        EXPECT_NEAR(s.x(0), 0.5, 1e-14);
        EXPECT_NEAR(s.x(1), 0.5, 1e-14);
        EXPECT_EQ(s.counters.diagnostics.terminal_certificate.resolve_adoptions, 1);
        const hven::test::WitnessView &w =
            hven::test::witness_view(s.counters.diagnostics.experimental);
        EXPECT_EQ(w.witness_reads, 1);
        EXPECT_EQ(w.witness_refusals, 1);
        EXPECT_EQ(w.witness_column_local_passes, 0);
        EXPECT_EQ(w.witness_exact_passes, 0);
        EXPECT_EQ(w.witness_floor_passes, 0);
        EXPECT_EQ(w.witness_component_only_k4, 0);
        EXPECT_EQ(w.witness_component_only_k8, 0);
        EXPECT_EQ(w.witness_component_only_k16, 0);
        EXPECT_EQ(w.witness_component_only_kinf, 0);
        EXPECT_EQ(w.witness_rowless_refusals, 0);
        EXPECT_EQ(w.witness_size_skips, 0);
        EXPECT_EQ(w.witness_numerical_skips, 0);
        EXPECT_EQ(w.witness_contract_errors, 0);
        EXPECT_EQ(w.witness_exit_data_half_refusals, 1);
        EXPECT_EQ(w.witness_data_half_refusals, 0);
        EXPECT_EQ(ExitSeam::witness_reads, 1);
    }
}
