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

} // namespace
