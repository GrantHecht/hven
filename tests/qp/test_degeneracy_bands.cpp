// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_degeneracy_bands.cpp -- QPD, the walk engine's degeneracy mechanisms R1a-R1d
// (detail/qp/walk/degeneracy_band.h). One section per mechanism. Every test named in
// tests/qp/qpd_mutations.py is a killer of at least one registered mutation: the runner applies
// each mutation, rebuilds this executable and requires a named killer to fail.

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

#include <Eigen/Dense>
#include <gtest/gtest.h>

#include <hven/detail/qp/walk/degeneracy_band.h>
#include <hven/detail/qp/walk/walk_engine.h>

using namespace hven;
using hven::Index;
using hven::Vec;
using hven::detail::QpEngine;
using hven::detail::QpProblem;
using hven::detail::QpSolution;
using hven::detail::WorkingSet;

namespace {

SpMatRM upper_from(const Eigen::MatrixXd &full) {
    return Eigen::MatrixXd(full.triangularView<Eigen::Upper>()).sparseView();
}

QpProblem box_qp(const Eigen::MatrixXd &H, const Vec &g, double lo, double up) {
    const Index n = H.rows();
    QpProblem qp;
    qp.H = upper_from(H);
    qp.g = g;
    qp.Ae.resize(0, n);
    qp.be = Vec(0);
    qp.Ai.resize(0, n);
    qp.bi = Vec(0);
    qp.lower = Vec::Constant(n, lo);
    qp.upper = Vec::Constant(n, up);
    return qp;
}

Vec diag_of(const QpProblem &qp) {
    Vec d = Vec::Zero(qp.n());
    for (Index i = 0; i < qp.n(); ++i) {
        d(i) = qp.H.coeff(i, i);
    }
    return d;
}

std::vector<Index> all_indices(Index n) {
    std::vector<Index> v(static_cast<std::size_t>(n));
    for (Index i = 0; i < n; ++i) {
        v[static_cast<std::size_t>(i)] = i;
    }
    return v;
}

// ---------------------------------------------------------------------------------------------
// R1d: the fixed key on the repair ordering
// ---------------------------------------------------------------------------------------------

// M1d-1 killer. Two diagonal entries are rounding noise next to the Hessian's scale (1e-26 against
// 1); production orders by their sign, the fixed key by their index.
TEST(RepairOrder, NoiseSnap) {
    Eigen::MatrixXd H = Eigen::MatrixXd::Zero(4, 4);
    H(0, 0) = 1e-26;
    H(1, 1) = -1e-26;
    H(2, 2) = -1.0;
    // H(3,3) = 0 exactly.
    const QpProblem qp = box_qp(H, Vec::Zero(4), -1.0, 1.0);

    Index snapped = -1;
    EXPECT_EQ(detail::repair_pin_order(qp, diag_of(qp), all_indices(4), false, &snapped),
              (std::vector<Index>{2, 1, 3, 0}));
    EXPECT_EQ(snapped, 0);

    EXPECT_EQ(detail::repair_pin_order(qp, diag_of(qp), all_indices(4), true, &snapped),
              (std::vector<Index>{2, 0, 1, 3}));
    EXPECT_EQ(snapped, 2); // entries 0 and 1; the exact zero at 3 was not "snapped"
}

// M1d-2 killer. The floor is RELATIVE to the Hessian's largest entry: an all-small diagonal next to
// a large off-diagonal is noise (1e-12 <= 1e-20 * 1e10), though far above an absolute 1e-20.
TEST(RepairOrder, RelativeScale) {
    Eigen::MatrixXd H = Eigen::MatrixXd::Zero(4, 4);
    H(0, 1) = H(1, 0) = 1e10;
    H(0, 0) = 1e-12;
    H(1, 1) = -2e-12;
    H(2, 2) = -3e-12;
    const QpProblem qp = box_qp(H, Vec::Zero(4), -1.0, 1.0);

    EXPECT_EQ(detail::repair_pin_order(qp, diag_of(qp), all_indices(4), false),
              (std::vector<Index>{2, 1, 3, 0}));
    Index snapped = 0;
    EXPECT_EQ(detail::repair_pin_order(qp, diag_of(qp), all_indices(4), true, &snapped),
              (std::vector<Index>{0, 1, 2, 3}));
    EXPECT_EQ(snapped, 3);
}

// A genuine (non-noise) diagonal still orders most-negative first under the fixed key, ties by
// index, and a zero Hessian (s_H = 0) orders by index. The fixed key never reorders what the raw
// order already ranked by a real difference.
TEST(RepairOrder, RealCurvatureKeepsItsOrder) {
    Eigen::MatrixXd H = Eigen::MatrixXd::Zero(5, 5);
    H(0, 0) = 2.0;
    H(1, 1) = -3.0;
    H(2, 2) = -3.0;
    H(3, 3) = -1e-3;
    H(4, 4) = 1e-3;
    const QpProblem qp = box_qp(H, Vec::Zero(5), -1.0, 1.0);
    const std::vector<Index> want{1, 2, 3, 4, 0};
    EXPECT_EQ(detail::repair_pin_order(qp, diag_of(qp), all_indices(5), false), want);
    Index snapped = 7;
    EXPECT_EQ(detail::repair_pin_order(qp, diag_of(qp), all_indices(5), true, &snapped), want);
    EXPECT_EQ(snapped, 0);

    const QpProblem zero = box_qp(Eigen::MatrixXd::Zero(3, 3), Vec::Zero(3), -1.0, 1.0);
    EXPECT_EQ(detail::repair_pin_order(zero, diag_of(zero), all_indices(3), true),
              (std::vector<Index>{0, 1, 2}));
    // A subset (the free variables only) is ordered the same way and nothing is invented.
    EXPECT_EQ(detail::repair_pin_order(qp, diag_of(qp), {4, 3, 0}, true),
              (std::vector<Index>{3, 4, 0}));
}

// The engine reads the option: the start repair of an indefinite H whose diagonal is rounding noise
// counts its snaps (and only with the option on); the answer is a local minimizer either way and
// the option off leaves the counter at zero.
TEST(RepairOrder, EngineCountsSnaps) {
    Eigen::MatrixXd H(2, 2);
    H << 1e-26, 1.0, 1.0, -1e-26;
    const QpProblem qp = box_qp(H, Vec::Zero(2), -1.0, 1.0);

    QpOptions off;
    const QpSolution s_off = QpEngine(off, 0, hven::linear::DensePolicy::kNever).solve(qp);
    EXPECT_EQ(s_off.counters.repair_order_snaps, 0);

    QpOptions on;
    on.degeneracy_repair_key = true;
    const QpSolution s_on = QpEngine(on, 0, hven::linear::DensePolicy::kNever).solve(qp);
    EXPECT_GE(s_on.counters.repair_order_snaps, 2);
    EXPECT_EQ(s_on.status, s_off.status);
}

// Neutrality: on a diagonal whose raw order has no noise-class entries the option changes nothing
// (identical iterate, identical counters apart from the new field, which stays 0).
TEST(RepairOrder, NoNoiseIsNeutral) {
    Eigen::MatrixXd H(3, 3);
    H << -2.0, 0.0, 0.0, 0.0, -1.0, 0.0, 0.0, 0.0, 4.0;
    const QpProblem qp = box_qp(H, Vec::Constant(3, 0.1), -1.0, 1.0);

    QpOptions off;
    QpOptions on;
    on.degeneracy_repair_key = true;
    const QpSolution a = QpEngine(off, 0, hven::linear::DensePolicy::kNever).solve(qp);
    const QpSolution b = QpEngine(on, 0, hven::linear::DensePolicy::kNever).solve(qp);
    EXPECT_EQ(a.status, b.status);
    EXPECT_TRUE((a.x.array() == b.x.array()).all());
    EXPECT_EQ(a.counters.factorizations, b.counters.factorizations);
    EXPECT_EQ(b.counters.repair_order_snaps, 0);
}

// ---------------------------------------------------------------------------------------------
// R1b: the drop rule's angle band
// ---------------------------------------------------------------------------------------------

// M1b-1 killer (the helper half). The candidates arrive in the fixed key order. Production takes
// the first of the LARGEST angle; the band takes the first whose angle is within kBandEtaD of it.
TEST(DropBand, AngleNearTie) {
    const double eta = detail::kBandEtaD;
    // A later candidate's angle is larger by 1e-7 relative: inside the band, so the EARLIER key
    // wins.
    EXPECT_EQ(detail::drop_band_pick({1.0 - 1e-7, 1.0}, eta), 0U);
    // Outside the band the larger angle stands.
    EXPECT_EQ(detail::drop_band_pick({1.0 - 1e-4, 1.0}, eta), 1U);
    // The band edge is inclusive and relative: just inside, just outside.
    EXPECT_EQ(detail::drop_band_pick({(1.0 - 0.5 * eta) * 7.0, 7.0}, eta), 0U);
    EXPECT_EQ(detail::drop_band_pick({(1.0 - 2.0 * eta) * 7.0, 7.0}, eta), 1U);
    // Exact ties are the first candidate, as production's first-of-ties.
    EXPECT_EQ(detail::drop_band_pick({3.0, 3.0, 3.0}, eta), 0U);
    // The first of the band, not the first of the largest: only the middle and last are in it.
    EXPECT_EQ(detail::drop_band_pick({0.5, 1.0 - 1e-7, 1.0}, eta), 1U);
    EXPECT_EQ(detail::drop_band_pick({1.0}, eta), 0U);
}

// The engine half. Two working rows with equal violation (multipliers -1 each) whose norms differ
// by 1e-7: production drops the row of the larger angle (the later one, norm 1), the band drops the
// earlier one. The counter says which rule ran.
//
//   min x0*s + x1 + (x0^2 + x1^2)/2  with  s*x0 <= 0, x1 <= 0, s = 1 + 1e-7, seeded at 0 with both
//   rows working: lambda = (-1, -1) up to rounding, so both are wrong-signed ties.
TEST(DropBand, EngineRepicksOnNearEqualAngles) {
    const double s = 1.0 + 1e-7;
    QpProblem qp;
    Eigen::MatrixXd H = Eigen::MatrixXd::Identity(2, 2);
    qp.H = upper_from(H);
    qp.g = Vec(2);
    qp.g << s, 1.0;
    qp.Ae.resize(0, 2);
    qp.be = Vec(0);
    Eigen::MatrixXd A(2, 2);
    A << s, 0.0, 0.0, 1.0;
    qp.Ai = A.sparseView();
    qp.bi = Vec::Zero(2);
    qp.lower = Vec::Constant(2, -10.0);
    qp.upper = Vec::Constant(2, 10.0);

    QpSolution seed;
    seed.status = QpStatus::kOptimal;
    seed.x = Vec::Zero(2);
    seed.lambda_e = Vec(0);
    seed.lambda_i = Vec::Zero(2);
    seed.z = Vec::Zero(2);
    seed.bound_state = {BoundState::kFree, BoundState::kFree};
    seed.ineq_active = {true, true};
    seed.tr_active.assign(2, false);

    QpOptions off;
    const QpSolution a = QpEngine(off, 0, hven::linear::DensePolicy::kNever).solve(qp, seed);
    EXPECT_EQ(a.counters.drop_band_repicks, 0);
    EXPECT_GE(a.counters.drop_ties, 1);

    QpOptions on;
    on.degeneracy_drop_band = true;
    const QpSolution b = QpEngine(on, 0, hven::linear::DensePolicy::kNever).solve(qp, seed);
    EXPECT_EQ(b.counters.drop_band_repicks, 1);
    EXPECT_EQ(b.status, a.status);
}

// Neutrality: with no angle difference to resolve (equal row norms) the band changes no pick, the
// repick counter stays 0 and the solve is identical.
TEST(DropBand, EqualNormsAreNeutral) {
    QpProblem qp;
    qp.H = upper_from(Eigen::MatrixXd::Identity(2, 2));
    qp.g = Vec::Constant(2, 1.0);
    qp.Ae.resize(0, 2);
    qp.be = Vec(0);
    qp.Ai = Eigen::MatrixXd::Identity(2, 2).sparseView();
    qp.bi = Vec::Zero(2);
    qp.lower = Vec::Constant(2, -10.0);
    qp.upper = Vec::Constant(2, 10.0);
    QpSolution seed;
    seed.status = QpStatus::kOptimal;
    seed.x = Vec::Zero(2);
    seed.lambda_e = Vec(0);
    seed.lambda_i = Vec::Zero(2);
    seed.z = Vec::Zero(2);
    seed.bound_state = {BoundState::kFree, BoundState::kFree};
    seed.ineq_active = {true, true};
    seed.tr_active.assign(2, false);
    QpOptions off;
    QpOptions on;
    on.degeneracy_drop_band = true;
    const QpSolution a = QpEngine(off, 0, hven::linear::DensePolicy::kNever).solve(qp, seed);
    const QpSolution b = QpEngine(on, 0, hven::linear::DensePolicy::kNever).solve(qp, seed);
    EXPECT_EQ(b.counters.drop_band_repicks, 0);
    EXPECT_TRUE((a.x.array() == b.x.array()).all());
    EXPECT_EQ(a.counters.factorizations, b.counters.factorizations);
}

} // namespace
