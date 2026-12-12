// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// QpEngine::terminal_certificate_gate is the walk's kOptimal certification sequence (bound half,
// sign half, the 1x row contract) extracted from the walk's kOptimal site. It reads no data half:
// QPC shipped C1 alone (191b6d310), and the extraction is a pure refactor of that exit. This file
// pins its contract on hand-built exported points: which half refuses first, that a refused half
// stops the sequence, that a gray row either defers to the caller (the gray return) or is
// recorded, and that a point failing the data half is still certified (Gate.DataHalfIsNotRead).
// Neutrality of the extraction against the walk's inline sequence is not claimed here; it is the
// corpus replay's bar (docs/notes/data/2026-11-m8-qpcs, DECLARATION-QPCS-legs-r3 L1).

#include <algorithm>

#include <gtest/gtest.h>

#include <hven/detail/qp/walk/walk_engine.h>

#include "qp/support/witness_view.h"

using namespace hven;
using namespace hven::detail;
using hven::Index;
using hven::Vec;

namespace {

// min 1/2||x||^2 + g'x  s.t. x0 + x1 <= 1, 0 <= x <= 10, g = (-1, -1.5): the row is active at
// x = (0.25, 0.75) with lambda_i = 0.75 (x + g + a*lambda = 0 on both columns), both bounds free.
QpProblem active_row_qp() {
    QpProblem qp;
    Eigen::MatrixXd Hd = Eigen::MatrixXd::Identity(2, 2);
    qp.H = Hd.triangularView<Eigen::Upper>().toDenseMatrix().sparseView();
    qp.g = Vec(2);
    qp.g << -1.0, -1.5;
    qp.Ae.resize(0, 2);
    qp.be = Vec(0);
    Eigen::MatrixXd Aid(1, 2);
    Aid << 1, 1;
    qp.Ai = Aid.sparseView();
    qp.bi = Vec::Constant(1, 1.0);
    qp.lower = Vec::Zero(2);
    qp.upper = Vec::Constant(2, 10.0);
    return qp;
}

struct Point {
    Vec x, lambda_e, lambda_i, z;
};

Point optimal_point() {
    Point p;
    p.x = Vec(2);
    p.x << 0.25, 0.75;
    p.lambda_e = Vec(0);
    p.lambda_i = Vec::Constant(1, 0.75);
    p.z = Vec::Zero(2);
    return p;
}

class Gate : public ::testing::Test {
  protected:
    Gate() : qp_(active_row_qp()), ws_(qp_.n(), qp_.mi()) {
        ws_.add_ineq(0);
        opts_.dual_regularization =
            0.0; // row_tolerance = feas_tol * row_scale: a gray row is easy to place
        ai_norm1_ = Vec::Constant(1, 2.0);
        ae_norm1_ = Vec(0);
    }

    TerminalGateVerdict gate(const Point &p, bool defer) const {
        const QpEngine engine(opts_, 0, hven::linear::DensePolicy::kNever,
                              hven::detail::QpExperimental{});
        return engine.terminal_certificate_gate(qp_, ws_, p.x, p.lambda_e, p.lambda_i, p.z,
                                                ai_norm1_, ae_norm1_, defer, opts_);
    }

    QpProblem qp_;
    WorkingSet ws_;
    QpOptions opts_;
    Vec ai_norm1_, ae_norm1_;
};

} // namespace

TEST_F(Gate, HoldsOnAnExactPoint) {
    const TerminalGateVerdict v = gate(optimal_point(), /*defer=*/false);
    EXPECT_TRUE(v.holds);
    EXPECT_EQ(v.kind, CertificateRefusal::kNone);
    EXPECT_TRUE(v.signs_hold);
    EXPECT_EQ(v.bound_worst, 0.0);
    EXPECT_FALSE(v.row_gray);
}

TEST_F(Gate, BoundHalfRefusesFirstAndStopsTheSequence) {
    Point p = optimal_point();
    p.x(0) = -1.0;        // far off its box: a structural violation
    p.lambda_i(0) = -1.0; // also wrong-signed: the bound half is read first
    const TerminalGateVerdict v = gate(p, false);
    EXPECT_FALSE(v.holds);
    EXPECT_EQ(v.kind, CertificateRefusal::kBound);
    EXPECT_GT(v.bound_worst, 0.0);
}

TEST_F(Gate, SignHalfRefusesAWrongSignedRow) {
    Point p = optimal_point();
    p.lambda_i(0) = -0.75;
    const TerminalGateVerdict v = gate(p, false);
    EXPECT_FALSE(v.holds);
    EXPECT_EQ(v.kind, CertificateRefusal::kSign);
    EXPECT_FALSE(v.signs_hold);
}

TEST_F(Gate, GrayRowDefersOrIsRecorded) {
    Point p = optimal_point();
    // Row residual of 3 feas_tol row-scales: past 1x, inside the 10x structural margin.
    const double row_scale = 2.0 * p.x.lpNorm<Eigen::Infinity>();
    p.x(1) += 3.0 * opts_.feasibility_tol * std::max(1.0, row_scale);
    const TerminalGateVerdict deferred = gate(p, /*defer=*/true);
    EXPECT_FALSE(deferred.holds);
    EXPECT_EQ(deferred.kind, CertificateRefusal::kRowGrayDefer);
    EXPECT_FALSE(deferred.row_gray); // deferral is the caller's action, not a recorded exit

    const TerminalGateVerdict recorded = gate(p, /*defer=*/false);
    EXPECT_TRUE(recorded.row_gray);
    EXPECT_NE(recorded.kind, CertificateRefusal::kRowGrayDefer);
}

TEST_F(Gate, DataHalfIsNotRead) {
    // The inverse of the B-era premise: a point whose data half refuses is certified, because the
    // gate reads no data half (QPC shipped C1 alone). A gate that re-reads it fails here.
    Point p = optimal_point();
    p.lambda_i(0) = 0.5; // right sign, wrong size: only the data half (stationarity) could refuse
    const CertificateReading r = certificate_reading(qp_, ws_, p.x, p.lambda_e, p.lambda_i, p.z);
    ASSERT_FALSE(certificate_data_half_holds(r, opts_.feasibility_tol, opts_.optimality_tol));
    const TerminalGateVerdict v = gate(p, false);
    EXPECT_TRUE(v.holds);
    EXPECT_EQ(v.kind, CertificateRefusal::kNone);
}

TEST_F(Gate, ExtractedNeutral) {
    // A DETERMINISM check, nothing more: the gate is const and returns a value, so a second call
    // on the same inputs is the same verdict. It has no reference sequence and says nothing about
    // the walk's inline order (that is the corpus replay's bar, DECLARATION-QPCS-legs-r3 L1).
    const Point p = optimal_point();
    const TerminalGateVerdict a = gate(p, false);
    const TerminalGateVerdict b = gate(p, false);
    EXPECT_TRUE(a.holds);
    EXPECT_EQ(a.holds, b.holds);
    EXPECT_EQ(a.kind, b.kind);
    EXPECT_EQ(a.bound_worst, b.bound_worst);
}

TEST_F(Gate, SignPrecedesRowContract) {
    // Hand-derived order: SignHalfRefusesAWrongSignedRow's wrong sign (lambda_i = -0.75) AND
    // GrayRowDefersOrIsRecorded's gray shift (3 feas_tol row-scales, past 1x, inside the 10x
    // structural margin), read with defer: the sign half is read before the row contract, so the
    // verdict is kSign, not kRowGrayDefer.
    Point p = optimal_point();
    p.lambda_i(0) = -0.75;
    const double row_scale = 2.0 * p.x.lpNorm<Eigen::Infinity>();
    p.x(1) += 3.0 * opts_.feasibility_tol * std::max(1.0, row_scale);
    const TerminalGateVerdict v = gate(p, /*defer=*/true);
    EXPECT_FALSE(v.holds);
    EXPECT_EQ(v.kind, CertificateRefusal::kSign);
    EXPECT_FALSE(v.signs_hold);
}

TEST(Witness, ScaffoldingIsNeutral) {
    // M8 QPC-S: the option on or off returns the same QpCounters with `.witness` zeroed
    // (whole-struct operator==, never a hand-listed field set). Off writes no witness counter; on
    // reads this optimal point once (witness_reads = 1) and it passes column-locally: the
    // multipliers the walk exports already meet the stationarity residual, so no search runs.
    const QpProblem qp = active_row_qp();
    QpOptions off;
    hven::detail::QpExperimental on;
    on.stationarity_witness_reading = true;
    QpSolution a =
        QpEngine(off, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{})
            .solve(qp);
    QpSolution b = QpEngine(off, 0, hven::linear::DensePolicy::kNever, on).solve(qp);
    ASSERT_EQ(a.status, QpStatus::kOptimal);
    EXPECT_EQ(a.status, b.status);
    EXPECT_EQ(hven::test::witness_view(a.counters.diagnostics.experimental),
              hven::test::WitnessView{});
    EXPECT_EQ(hven::test::witness_written_count(a.counters.diagnostics.experimental), 0);
    EXPECT_EQ(hven::test::witness_written_count(b.counters.diagnostics.experimental),
              hven::test::kWitnessCounterCount);
    EXPECT_EQ(hven::test::witness_view(b.counters.diagnostics.experimental).witness_reads, 1);
    EXPECT_EQ(
        hven::test::witness_view(b.counters.diagnostics.experimental).witness_column_local_passes,
        1);
    EXPECT_EQ(hven::test::witness_view(b.counters.diagnostics.experimental).witness_contract_errors,
              0);
    EXPECT_EQ(hven::test::witness_view(b.counters.diagnostics.experimental)
                  .witness_exit_data_half_refusals,
              0); // the exact point holds
    a.counters.diagnostics.experimental = ExperimentalCounters{};
    b.counters.diagnostics.experimental = ExperimentalCounters{};
    EXPECT_TRUE(a.counters == b.counters);
    EXPECT_EQ((a.x - b.x).lpNorm<Eigen::Infinity>(), 0.0);
}
