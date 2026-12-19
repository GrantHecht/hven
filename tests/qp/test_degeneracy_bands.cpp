// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_degeneracy_bands.cpp -- the degeneracy perturbation, the walk's lazy data perturbation
// (detail/qp/walk/ degeneracy_band.h), which THE CYCLE-PROOF MEMORY's first cycle event arms on the
// default path, and the near-tie set it reads. The degeneracy arms R1a-R1d and their tests were
// removed in 0.2.0; the perturbation's walk-level tests are in seam/test_qp_cycle_proof.cpp. Tests
// named in tests/qp/qpd_mutations.py are killers of its registered mutations.

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

#include <Eigen/Dense>
#include <gtest/gtest.h>

#include <hven/detail/qp/walk/degeneracy_band.h>
#include <hven/detail/qp/walk/walk_engine.h>

#include "qp/support/qp_engine_ordinary_access.h"

using namespace hven;
using hven::Index;
using hven::Vec;
using hven::detail::QpProblem;
using hven::detail::WorkingSet;

namespace {

using Access = hven::detail::QpEngineTestAccess;

SpMatRM upper_from(const Eigen::MatrixXd &full) {
    return Eigen::MatrixXd(full.triangularView<Eigen::Upper>()).sparseView();
}

struct BandFixture {
    QpProblem qp;
    Vec ai_norm1;
    detail::BandState st;

    BandFixture(Index n, const std::vector<std::pair<Vec, double>> &rows, double lo = -1e30,
                double up = 1e30, const std::pair<Vec, double> *eq = nullptr, double ftol = 1e-9) {
        qp.H = upper_from(Eigen::MatrixXd::Identity(n, n));
        qp.g = Vec::Zero(n);
        const auto m = static_cast<Index>(rows.size());
        Eigen::MatrixXd A(m, n);
        qp.bi = Vec(m);
        for (Index k = 0; k < m; ++k) {
            A.row(k) = rows[static_cast<std::size_t>(k)].first.transpose();
            qp.bi(k) = rows[static_cast<std::size_t>(k)].second;
        }
        qp.Ai = A.sparseView();
        if (eq != nullptr) {
            Eigen::MatrixXd E(1, n);
            E.row(0) = eq->first.transpose();
            qp.Ae = E.sparseView();
            qp.be = Vec::Constant(1, eq->second);
        } else {
            qp.Ae.resize(0, n);
            qp.be = Vec(0);
        }
        qp.lower = Vec::Constant(n, lo);
        qp.upper = Vec::Constant(n, up);
        ai_norm1 = Vec::Zero(m);
        for (Index k = 0; k < m; ++k) {
            ai_norm1(k) = qp.Ai.row(k).cwiseAbs().sum();
        }
        st.colcap = detail::band_column_caps(qp);
        st.ai_row_norm1 = &ai_norm1;
        st.ftol = ftol;
    }
};

Vec v2(double a, double b) {
    Vec v(2);
    v << a, b;
    return v;
}

// ---------------------------------------------------------------------------------------------
// The near-tie set's column caps
// ---------------------------------------------------------------------------------------------

TEST(NearTieBand, ColumnCaps) {
    BandFixture f(3, {{(Vec(3) << 4.0, 0.0, -2.0).finished(), 8.0},
                      {(Vec(3) << 0.0, 1.0, 1.0).finished(), 0.1}});
    const std::pair<Vec, double> eq{(Vec(3) << 0.0, 5.0, 0.0).finished(), 20.0};
    BandFixture g(
        3,
        {{(Vec(3) << 4.0, 0.0, -2.0).finished(), 8.0}, {(Vec(3) << 0.0, 1.0, 1.0).finished(), 0.1}},
        -1e30, 1e30, &eq);
    // Column 0: row 0 only: max(1, 8) / (4 * 2) = 1. Column 1: row 1: 1 / (1 * 2) = 0.5.
    // Column 2: rows 0 and 1: min(8/(2*2), 1/(1*2)) = 0.5.
    EXPECT_DOUBLE_EQ(f.st.colcap[0], 1.0);
    EXPECT_DOUBLE_EQ(f.st.colcap[1], 0.5);
    EXPECT_DOUBLE_EQ(f.st.colcap[2], 0.5);
    // The equality row 5 x1 = 20: max(1, 20) / (5 * 1) = 4 does not tighten column 1.
    EXPECT_DOUBLE_EQ(g.st.colcap[1], 0.5);
    // An empty column is uncapped.
    BandFixture h(2, {{v2(1.0, 0.0), 1.0}});
    EXPECT_TRUE(std::isinf(h.st.colcap[1]));
}

// The near-tie set the degeneracy perturbation relaxes: the ratio test's minimum's own constraint
// always, and every other candidate whose residual at the minimum's step is within the bound-band
// width kBandKappaH * ftol * scale; a row farther away is not in it. Rows ascending, then bounds.
TEST(NearTieBand, NearTieSet) {
    // Rows a = (1, 0) with b = 1, 1 + 1e-14 and 1 + 1e-6; p = (1, 0) from x = 0: the ratios are 1,
    // 1 + 1e-14, 1 + 1e-6. Row 0 is the minimum; row 1's residual 1e-14 is inside the width
    // 3.16e-4 * 1e-9 * max(1, |b|, ||a||_1 ||x||) = 3.16e-13; row 2's 1e-6 is not. The upper bound
    // of x0 at 1 ties exactly (residual 0).
    BandFixture f(2, {{v2(1.0, 0.0), 1.0}, {v2(1.0, 0.0), 1.0 + 1e-14}, {v2(1.0, 0.0), 1.0 + 1e-6}},
                  -1e30, 1.0);
    const Vec x = Vec::Zero(2);
    const Vec Aix = Vec::Zero(3);
    const Vec p = v2(1.0, 0.0);
    const Vec Aip = f.qp.Ai * p;
    const WorkingSet ws(2, 3);
    std::vector<detail::PerturbMember> tied;
    Access::near_ties(f.qp, ws, x, Aix, p, Aip, 1.0, 0.0, f.st, true, 0, tied);
    ASSERT_EQ(tied.size(), 3U);
    EXPECT_TRUE(tied[0].is_ineq);
    EXPECT_EQ(tied[0].idx, 0);
    EXPECT_TRUE(tied[1].is_ineq);
    EXPECT_EQ(tied[1].idx, 1);
    EXPECT_FALSE(tied[2].is_ineq);
    EXPECT_EQ(tied[2].idx, 0);
    EXPECT_TRUE(tied[2].upper);
    // The minimum's own constraint is in the set however far the others are: row 2 as the minimum
    // (at its own ratio, rows 0 and 1 are behind the step, residual 0, so they are in too).
    tied.clear();
    Access::near_ties(f.qp, ws, x, Aix, p, Aip, 1.0, 0.0, f.st, true, 2, tied);
    ASSERT_EQ(tied.size(), 4U);
    EXPECT_EQ(tied[2].idx, 2);
}

// ---------------------------------------------------------------------------------------------
// Degeneracy perturbation: lazy, index-keyed perturbation of the data
// ---------------------------------------------------------------------------------------------

TEST(Perturb, WeylShifts) {
    // The Weyl sequence itself: frac(phi_g * k), phi_g = (sqrt(5) - 1) / 2.
    EXPECT_NEAR(detail::perturb_weyl(1), 0.6180339887498949, 1e-15);
    EXPECT_NEAR(detail::perturb_weyl(2), 0.2360679774997898, 1e-15);
    EXPECT_NEAR(detail::perturb_weyl(3), 0.8541019662496847, 1e-15);

    BandFixture f(2, {{v2(1.0, 0.0), 1.0}, {v2(1.0, 1.0), 2.0}}, 0.0, 1.0);
    QpProblem work = f.qp;
    detail::PerturbState st;
    detail::perturb_init(st, work, f.qp, Vec::Zero(2), f.st.colcap, 1e-9);
    // Rows: ftol * s0 * (1e-3 + 9e-3 frac(phi_g (j + 1))), s0 = max(1, |b|, ||a||_1 ||x0||).
    EXPECT_NEAR(st.eps_row[0], 1e-9 * 1.0 * (1e-3 + 9e-3 * 0.6180339887498949), 1e-24);
    EXPECT_NEAR(st.eps_row[1], 1e-9 * 2.0 * (1e-3 + 9e-3 * 0.2360679774997898), 1e-24);
    // Bounds (index mi + i + 1): the same law, capped at 1e-2 ftol colcap_i.
    const double cap0 = 1e-2 * 1e-9 * f.st.colcap[0];
    const double raw0 = 1e-9 * 1.0 * (1e-3 + 9e-3 * detail::perturb_weyl(3));
    EXPECT_NEAR(st.eps_bound[0], std::min(raw0, cap0), 1e-24);
    EXPECT_LE(st.eps_bound[1], 1e-2 * 1e-9 * f.st.colcap[1] * (1.0 + 1e-12));
    // Deterministic: a second init gives the same shifts.
    detail::PerturbState st2;
    detail::perturb_init(st2, work, f.qp, Vec::Zero(2), f.st.colcap, 1e-9);
    EXPECT_EQ(st.eps_row, st2.eps_row);
    EXPECT_EQ(st.eps_bound, st2.eps_bound);
}

// Rows tied at the ratio 1 are relaxed OUTWARD by index-keyed shifts, each at most once, and
// production's exact rule on the perturbed data then has a unique minimum: row 1 (the smaller
// shift), where production's exact tie takes row 0.
TEST(Perturb, ActivationBreaksTie) {
    BandFixture f(2, {{v2(1.0, 0.0), 1.0}, {v2(1.0, 0.0), 1.0}});
    const Vec x = Vec::Zero(2);
    const Vec Aix = Vec::Zero(2);
    const Vec p = v2(1.0, 0.0);
    const WorkingSet ws(2, 2);
    QpCounters c;
    EXPECT_EQ(Access::ratio(f.qp, ws, x, Aix, p, false, c).idx, 0);

    QpProblem work = f.qp;
    detail::PerturbState st;
    detail::perturb_init(st, work, f.qp, x, f.st.colcap, 1e-9);
    const std::vector<detail::PerturbMember> tied{{true, 0, false}, {true, 1, false}};
    EXPECT_EQ(detail::perturb_activate(st, tied), 2);
    EXPECT_EQ(st.active, 2);
    EXPECT_EQ(detail::perturb_activate(st, tied), 0); // each constraint activates at most once
    EXPECT_EQ(work.bi(0), 1.0 + st.eps_row[0]);
    EXPECT_EQ(work.bi(1), 1.0 + st.eps_row[1]);
    ASSERT_GT(st.eps_row[0], st.eps_row[1]);
    const auto r = Access::ratio(work, ws, x, Aix, p, false, c);
    EXPECT_EQ(r.idx, 1);
    EXPECT_GT(r.alpha, 1.0);
}

// Restoration: the exact data and the exact pins come back bitwise, the shifts clear, activation is
// off for the rest of the solve.
TEST(Perturb, RestoreIsExact) {
    BandFixture f(2, {{v2(1.0, 0.0), 1.0}}, -1.0, 1.0);
    QpProblem work = f.qp;
    detail::PerturbState st;
    Vec x(2);
    x << 1.0, -1.0;
    detail::perturb_init(st, work, f.qp, x, f.st.colcap, 1e-9);
    detail::perturb_activate(st, {{true, 0, false}, {false, 0, true}, {false, 1, false}});
    EXPECT_EQ(st.active, 3);
    EXPECT_GT(work.upper(0), 1.0);
    EXPECT_LT(work.lower(1), -1.0);

    WorkingSet ws(2, 1);
    ws.bound_state()[0] = BoundState::kAtUpper;
    ws.bound_state()[1] = BoundState::kAtLower;
    x << work.upper(0), work.lower(1); // the walk pinned them at the perturbed bounds
    detail::perturb_restore(st, ws, x);
    EXPECT_EQ(x(0), 1.0);
    EXPECT_EQ(x(1), -1.0);
    EXPECT_TRUE((work.bi.array() == f.qp.bi.array()).all());
    EXPECT_TRUE((work.lower.array() == f.qp.lower.array()).all());
    EXPECT_TRUE((work.upper.array() == f.qp.upper.array()).all());
    EXPECT_EQ(st.active, 0);
    EXPECT_TRUE(st.disabled);
}

// M-P4 killer. A coordinate the walk left FREE inside the relaxed margin (outside its exact
// box by at most the shift) is clamped into the exact box on restoration, before the shifts are
// refreshed against the exact data; the exact pins and the data come back as before.
TEST(Perturb, RestoreClampsFreeCoordinates) {
    BandFixture f(2, {{v2(1.0, 0.0), 1.0}}, -1.0, 1.0);
    QpProblem work = f.qp;
    detail::PerturbState st;
    Vec x(2);
    x << 1.0, -1.0;
    detail::perturb_init(st, work, f.qp, x, f.st.colcap, 1e-9);
    detail::perturb_activate(st, {{false, 0, true}, {false, 1, false}});
    ASSERT_GT(work.upper(0), 1.0);
    ASSERT_LT(work.lower(1), -1.0);
    const WorkingSet ws(2, 1); // both coordinates free
    x << work.upper(0), work.lower(1);
    detail::perturb_restore(st, ws, x);
    EXPECT_EQ(x(0), 1.0);
    EXPECT_EQ(x(1), -1.0);
    // A free coordinate strictly inside the box is untouched.
    Vec y(2);
    y << 0.25, -0.5;
    detail::PerturbState st2;
    detail::perturb_init(st2, work, f.qp, y, f.st.colcap, 1e-9);
    detail::perturb_restore(st2, ws, y);
    EXPECT_EQ(y(0), 0.25);
    EXPECT_EQ(y(1), -0.5);
}

} // namespace
