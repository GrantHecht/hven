// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_qp_zero_motion_cap.cpp -- THE ZERO-MOTION CAP and the dead-end rank repair's per-solve
// budget (walk_engine.h, design amendment QPD-A2 and riders R1, N4, N5) as the walk lives them on
// the default path, on the walk seam (docs/testing.md). These tests ran under the QPD arms until
// 0.2.0 removed the arms (tests/qp/seam/test_qpd_walk_seam.cpp, deleted with them); the cap and the
// budget are default-path code, so their killers stay, re-taken on the default walk.

#include <algorithm>
#include <cmath>
#include <vector>

#include <Eigen/Dense>
#include <gtest/gtest.h>

#include <hven/detail/qp/walk/walk_engine.h>

using namespace hven;
using Obs = hven::detail::testing::QpWalkObserver;
using Record = hven::detail::testing::QpWalkMinorRecord;

namespace {

SpMatRM upper_from(const Eigen::MatrixXd &full) {
    return Eigen::MatrixXd(full.triangularView<Eigen::Upper>()).sparseView();
}

/// Fills a QP with no equality rows from dense data (H upper triangle taken; +-1e30 bounds absent).
hven::detail::QpProblem dense_qp(const Eigen::MatrixXd &H, const Vec &g, const Eigen::MatrixXd &A,
                                 const Vec &b, const Vec &lo, const Vec &up) {
    hven::detail::QpProblem qp;
    qp.H = upper_from(H);
    qp.g = g;
    qp.Ae.resize(0, H.rows());
    qp.be = Vec(0);
    qp.Ai = A.sparseView();
    qp.bi = b;
    qp.lower = lo;
    qp.upper = up;
    return qp;
}

/// A small degenerate QP (found by a seeded search, seed 23513; data copied bit-exact; n = 3,
/// mi = 9) whose default walk releases and re-enters a constraint more than once at one point.
hven::detail::QpProblem repair_loop_scenario() {
    Eigen::MatrixXd H(3, 3);
    H << 9.9999999999999995e-07, 0, 0,               //
        0, 1.1000000000000001, -0.10000000000000001, //
        0, 0, 0.11;
    Vec g(3);
    g << 0.027915947653748118, -13.526559981685628, 0.8558415035385607;
    Eigen::MatrixXd A(9, 3);
    A << 1, 1, 0,                      //
        0, 0, 2,                       //
        0, 0, -2,                      //
        0, -1, 0,                      //
        -3.0000000000000001e-06, 0, 0, //
        1.000003, 1, 2,                //
        1, 1, 6,                       //
        0.001, 0.001, 0,               //
        -0.0001, 0, 0;
    Vec b(9);
    b << 1.0000000000010001, -3.9999999999996998, 4, -0.99999999999970002, 1e-13,
        -2.9999999999960001, -10.9999999999976, 0.001, 2.9999999999999998e-13;
    Vec lo(3);
    lo << -1e30, 0, -2;
    Vec up(3);
    up << 2, 1e30, 1e30;
    return dense_qp(H, g, A, b, lo, up);
}

struct Walk {
    detail::QpSolution solution;
    std::vector<Record> records;
};

Walk observed(const QpOptions &o, const detail::QpProblem &qp) {
    Obs::reset();
    Obs::active = true;
    Walk w;
    w.solution =
        detail::QpEngine(o, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{})
            .solve(qp);
    w.records = Obs::records;
    Obs::active = false;
    Obs::reset();
    return w;
}

} // namespace

// Killer of M-N4-4 (no cap): the cap ENDS the solve. The cap is reached only by rare walks, so its
// SIZE is overridden through QpZeroMotionCapSeam (docs/testing.md) and the test that ends the walk
// is the production one: repair_loop_scenario's walk makes more than one release and re-entry at
// one point, so with the cap at 1 the walk ends there, kNumericalError, one cap hit, on a terminal
// record; uncapped, the same walk never caps.
TEST(QpZeroMotionCap, EndsTheSolve) {
    const QpOptions o;
    const Walk unarmed = observed(o, repair_loop_scenario());
    EXPECT_EQ(unarmed.solution.counters.diagnostics.zero_motion_cap_hits, 0);
    struct Arm {
        Arm() { detail::testing::QpZeroMotionCapSeam::cap = 1; }
        ~Arm() { detail::testing::QpZeroMotionCapSeam::cap = -1; }
    };
    Walk w;
    {
        const Arm arm;
        w = observed(o, repair_loop_scenario());
    }
    EXPECT_EQ(w.solution.status, QpStatus::kNumericalError);
    EXPECT_EQ(w.solution.counters.diagnostics.zero_motion_cap_hits, 1);
    EXPECT_LT(w.solution.counters.minor_iters, unarmed.solution.counters.minor_iters);
    ASSERT_FALSE(w.records.empty());
    EXPECT_EQ(w.records.back().action, detail::testing::QpWalkAction::kTerminal);
}
