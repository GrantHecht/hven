// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_degeneracy_bands.cpp -- QPD, the walk engine's degeneracy mechanisms R1a-R1d
// (detail/qp/walk/degeneracy_band.h). One section per mechanism. Every test named in
// tests/qp/qpd_mutations.py is a killer of at least one registered mutation: the runner applies
// each mutation, rebuilds this executable and requires a named killer to fail.

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <limits>
#include <string>
#include <vector>

#include <Eigen/Dense>
#include <gtest/gtest.h>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

#include <hven/detail/qp/qp_dump_writer.h>
#include <hven/detail/qp/walk/degeneracy_band.h>
#include <hven/detail/qp/walk/walk_engine.h>

#include "qp/support/qp_dump.h"
#include "qp/support/qp_engine_ordinary_access.h"
#include "qp/support/qpd_scenarios.h"

using hven::detail::QpSolveOverrides;

using namespace hven;
using hven::Index;
using hven::Vec;
using hven::detail::QpEngine;
using hven::detail::QpProblem;
using hven::detail::QpSolution;
using hven::detail::WorkingSet;

namespace {

long test_pid() {
#ifdef _WIN32
    return static_cast<long>(_getpid());
#else
    return static_cast<long>(getpid());
#endif
}

using hven::test_support::qpd_closing_options;
using hven::test_support::qpd_closing_scenario;
using hven::test_support::qpd_exhaustion_scenario;
using hven::test_support::qpd_refused_closing_scenario;
using hven::test_support::qpd_upper_from;

SpMatRM upper_from(const Eigen::MatrixXd &full) { return qpd_upper_from(full); }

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
    const QpSolution s_off =
        QpEngine(off, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{})
            .solve(qp);
    EXPECT_EQ(s_off.counters.diagnostics.repair_order_snaps, 0);

    QpOptions on;
    on.degeneracy_repair_key = true;
    const QpSolution s_on =
        QpEngine(on, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{})
            .solve(qp);
    EXPECT_GE(s_on.counters.diagnostics.repair_order_snaps, 2);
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
    const QpSolution a =
        QpEngine(off, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{})
            .solve(qp);
    const QpSolution b =
        QpEngine(on, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{})
            .solve(qp);
    EXPECT_EQ(a.status, b.status);
    EXPECT_TRUE((a.x.array() == b.x.array()).all());
    EXPECT_EQ(a.counters.factorizations, b.counters.factorizations);
    EXPECT_EQ(b.counters.diagnostics.repair_order_snaps, 0);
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
    const QpSolution a =
        QpEngine(off, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{})
            .solve(qp, seed);
    EXPECT_EQ(a.counters.diagnostics.drop_band_repicks, 0);
    EXPECT_GE(a.counters.diagnostics.drop_ties, 1);

    QpOptions on;
    on.degeneracy_drop_band = true;
    const QpSolution b =
        QpEngine(on, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{})
            .solve(qp, seed);
    EXPECT_EQ(b.counters.diagnostics.drop_band_repicks, 1);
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
    const QpSolution a =
        QpEngine(off, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{})
            .solve(qp, seed);
    const QpSolution b =
        QpEngine(on, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{})
            .solve(qp, seed);
    EXPECT_EQ(b.counters.diagnostics.drop_band_repicks, 0);
    EXPECT_TRUE((a.x.array() == b.x.array()).all());
    EXPECT_EQ(a.counters.factorizations, b.counters.factorizations);
}

// ---------------------------------------------------------------------------------------------
// R1a: the two-pass largest-pivot ratio test, the closing flag and the lifetime budget
// ---------------------------------------------------------------------------------------------

using Access = detail::QpEngineTestAccess;

// A QP given by its inequality rows (a, b) with box [lo, up] on every variable and optionally one
// equality row, plus the R1a state a solve would build for it.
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
        st.enabled = true;
        st.pick_ratio = true; // R1a's second pass (R1c alone would leave it off)
        st.budget = detail::band_budget(n, m);
        st.colcap = detail::band_column_caps(qp);
        st.ai_row_norm1 = &ai_norm1;
        st.ftol = ftol;
    }
    detail::BandCtx ctx(const Vec &x, bool read_only = false) {
        st.ai_row_norm1 = &ai_norm1; // re-pointed: a copied fixture must not read the original's
        return detail::BandCtx{&st, x.lpNorm<Eigen::Infinity>(), read_only};
    }
};

Vec v2(double a, double b) {
    Vec v(2);
    v << a, b;
    return v;
}

// The shared two-row fixture: p = (1, 0.01); row 0 has a tiny pivot (a = (0.01, 1), rate 0.02), row
// 1 a pivot of 1 (a = (1, 0)); both blocks at ratio exactly 1 (b0 = 0.02, b1 = 1), so row 0 is the
// first pass's pick and row 1 the band's.
BandFixture tie_fixture() { return BandFixture(2, {{v2(0.01, 1.0), 0.02}, {v2(1.0, 0.0), 1.0}}); }

// M1a-1 killer. A near-tied blocker with the larger pivot wins the second pass over the first
// pass's pick; the step is unchanged.
TEST(RatioBand, LargestPivotWins) {
    BandFixture f = tie_fixture();
    const Vec x = Vec::Zero(2);
    const Vec Aix = Vec::Zero(2);
    const Vec p = v2(1.0, 0.01);
    const WorkingSet ws(2, 2);
    QpCounters c0;
    const auto base = Access::ratio(f.qp, ws, x, Aix, p, true, c0, nullptr);
    EXPECT_EQ(base.kind, 1);
    EXPECT_EQ(base.idx, 0); // production: the first strict minimum

    QpCounters c;
    const detail::BandCtx ctx = f.ctx(x);
    const auto r = Access::ratio(f.qp, ws, x, Aix, p, true, c, &ctx);
    EXPECT_EQ(r.kind, 1);
    EXPECT_EQ(r.idx, 1);
    EXPECT_EQ(r.alpha, base.alpha);
    EXPECT_EQ(c.diagnostics.ratio_band_ties, 1);
    EXPECT_EQ(c.diagnostics.ratio_band_repicks, 1);
    ASSERT_EQ(f.st.notes.size(), 1U);
    EXPECT_TRUE(f.st.notes.back().repicked);
    EXPECT_FALSE(f.st.notes.back().rho > f.st.notes.back().phi); // an exact tie: not closing
}

// M1a-2 killer. At equal pivots the minimum FIXED key wins (rows ascending), not the last scanned.
TEST(RatioBand, ExactTieLowestKey) {
    BandFixture f(2, {{v2(1.0, 0.0), 1.0}, {v2(1.0, 0.0), 1.0}, {v2(2.0, 0.0), 2.0}});
    const Vec x = Vec::Zero(2);
    const Vec Aix = Vec::Zero(3);
    const WorkingSet ws(2, 3);
    QpCounters c;
    const detail::BandCtx ctx = f.ctx(x);
    const auto r = Access::ratio(f.qp, ws, x, Aix, v2(1.0, 0.0), true, c, &ctx);
    EXPECT_EQ(r.kind, 1);
    EXPECT_EQ(r.idx, 0);
    EXPECT_EQ(c.diagnostics.ratio_band_ties, 1);
    EXPECT_EQ(c.diagnostics.ratio_band_repicks, 0); // the lowest key IS the first pass's pick
}

// M1a-3 killer (H-min). The band pick's own ratio is 1e-13 above the minimum, so a step taken to
// ITS ratio (H-max) differs from the minimum's in the last digits: the step must be bitwise the
// minimum's, and the residual the pick leaves is the difference.
TEST(RatioBand, HMinStepBitwise) {
    BandFixture f(2, {{v2(0.01, 1.0), 0.01}, {v2(1.0, 0.0), 0.5 + 1e-13}});
    const Vec x = Vec::Zero(2);
    const Vec Aix = Vec::Zero(2);
    const WorkingSet ws(2, 2);
    const Vec p = v2(1.0, 0.01);
    QpCounters c;
    const detail::BandCtx ctx = f.ctx(x);
    const auto r = Access::ratio(f.qp, ws, x, Aix, p, true, c, &ctx);
    EXPECT_EQ(r.idx, 1);
    EXPECT_EQ(r.alpha, 0.5); // bitwise the unrelaxed minimum
    ASSERT_EQ(f.st.notes.size(), 1U);
    EXPECT_NEAR(f.st.notes.back().rho, 1e-13, 1e-16);
    EXPECT_TRUE(f.st.notes.back().rho > f.st.notes.back().phi); // a closing re-pick
    // The same step on the uncapped (ride) path.
    QpCounters c2;
    const auto r2 = Access::ratio(f.qp, ws, x, Aix, p, false, c2, &ctx);
    EXPECT_EQ(r2.idx, 1);
    EXPECT_EQ(r2.alpha, 0.5);
}

// M1a-4 killer. A bound's near-tie width is capped by its column: an equality row with a large
// coefficient in the column makes any shift of the pin a large row residual, so the bound is not
// within the band at a residual that a column-blind width would admit.
TEST(RatioBand, ColumnAwareBoundBand) {
    const std::pair<Vec, double> eq{v2(1e6, 0.0), 0.0};
    const Vec x = Vec::Zero(2);
    const Vec Aix = Vec::Zero(1);
    const Vec p = v2(2.0, 1.0);
    const WorkingSet ws(2, 1);
    // Row 0 (a = (0, 1), b = 0.5) is the first pass's pick at 0.5; the upper bound of x0 sits at
    // 1 + 1e-13 (ratio 0.5 + 5e-14, a residual 1e-13) with the larger pivot |p0| = 2.
    {
        BandFixture f(2, {{v2(0.0, 1.0), 0.5}}, -10.0, 10.0, &eq);
        f.qp.upper(0) = 1.0 + 1e-13;
        ASSERT_LT(f.st.colcap[0], 1e-5);
        QpCounters c;
        const detail::BandCtx ctx = f.ctx(x);
        const auto r = Access::ratio(f.qp, ws, x, Aix, p, true, c, &ctx);
        EXPECT_EQ(r.kind, 1); // the column cap keeps the bound out of the band
        EXPECT_EQ(r.idx, 0);
    }
    // Without the equality the column is uncapped, the same bound is within the band, and its
    // larger pivot wins: the test above is about the cap, not about a band that never fires.
    {
        BandFixture f(2, {{v2(0.0, 1.0), 0.5}}, -10.0, 10.0, nullptr);
        f.qp.upper(0) = 1.0 + 1e-13;
        QpCounters c;
        const detail::BandCtx ctx = f.ctx(x);
        const auto r = Access::ratio(f.qp, ws, x, Aix, p, true, c, &ctx);
        EXPECT_EQ(r.kind, 2);
        EXPECT_EQ(r.idx, 0);
        EXPECT_EQ(r.state, BoundState::kAtUpper);
        EXPECT_EQ(c.diagnostics.ratio_band_repicks, 1);
    }
}

// M1a-5 killer. The pass-over scan decides by the same band: the first `next` is the band's pick,
// and once that is passed over the next is the first pass's.
TEST(RatioBand, PassOverUsesBand) {
    BandFixture f = tie_fixture();
    const Vec x = Vec::Zero(2);
    const Vec Aix = Vec::Zero(2);
    const Vec p = v2(1.0, 0.01);
    const WorkingSet ws(2, 2);
    QpCounters c;
    const detail::BandCtx ctx = f.ctx(x);
    Access::Scan scan(f.qp, ws, x, Aix, p, &ctx, &c);
    const auto a = Access::scan_next(scan, p, true);
    EXPECT_EQ(a.kind, 1);
    EXPECT_EQ(a.idx, 1);
    EXPECT_EQ(c.diagnostics.ratio_band_repicks, 1);
    scan.pass(true, 1);
    const auto b = Access::scan_next(scan, p, true);
    EXPECT_EQ(b.kind, 1);
    EXPECT_EQ(b.idx, 0);
    // Without a context the scan is production's: the first pick only.
    Access::Scan plain(f.qp, ws, x, Aix, p);
    EXPECT_EQ(Access::scan_next(plain, p, true).idx, 0);
}

// M1a-7 killer. With the lifetime budget spent (or the state exhausted) the second pass is off and
// the pick is the first pass's.
TEST(RatioBand, BudgetReverts) {
    const Vec x = Vec::Zero(2);
    const Vec Aix = Vec::Zero(2);
    const Vec p = v2(1.0, 0.01);
    const WorkingSet ws(2, 2);
    for (const bool by_flag : {false, true}) {
        BandFixture f = tie_fixture();
        if (by_flag) {
            f.st.exhausted = true;
        } else {
            f.st.budget = 0;
        }
        QpCounters c;
        const detail::BandCtx ctx = f.ctx(x);
        const auto r = Access::ratio(f.qp, ws, x, Aix, p, true, c, &ctx);
        EXPECT_EQ(r.idx, 0) << by_flag;
        EXPECT_EQ(c.diagnostics.ratio_band_repicks, 0);
        EXPECT_EQ(c.diagnostics.ratio_band_ties, 0);
        EXPECT_TRUE(f.st.notes.empty());
    }
}

// M1a-8 killer. A read-only probe never re-picks and never writes the state.
TEST(RatioBand, ReadOnlyNoBudget) {
    BandFixture f = tie_fixture();
    const Vec x = Vec::Zero(2);
    const Vec Aix = Vec::Zero(2);
    const Vec p = v2(1.0, 0.01);
    const WorkingSet ws(2, 2);
    QpCounters c;
    const detail::BandCtx ctx = f.ctx(x, /*read_only=*/true);
    const Index budget = f.st.budget;
    const auto r = Access::ratio(f.qp, ws, x, Aix, p, true, c, &ctx);
    EXPECT_EQ(r.idx, 0);
    EXPECT_TRUE(f.st.notes.empty());
    EXPECT_EQ(f.st.budget, budget);
    EXPECT_FALSE(f.st.active);
    EXPECT_EQ(c.diagnostics.ratio_band_ties, 0);
}

// N-1a. Whenever the band keeps the first pass's pick the answer is bitwise production's: the same
// (alpha, kind, index, side) at ratio level, and, at solve level, the same iterate and every
// counter on QPs whose ratio tests have no near-tie.
TEST(RatioBand, UnchangedPickIdentical) {
    const Vec x = Vec::Zero(2);
    const Vec p = v2(1.0, 0.01);
    // (a) an exact tie at equal pivots, (b) distant ratios, (c) the unit-step edge (best > 1).
    std::vector<BandFixture> cases;
    cases.emplace_back(2, std::vector<std::pair<Vec, double>>{
                              {v2(1.0, 0.0), 1.0}, {v2(1.0, 0.0), 1.0}, {v2(2.0, 0.0), 2.0}});
    cases.emplace_back(2,
                       std::vector<std::pair<Vec, double>>{
                           {v2(1.0, 0.0), 0.3}, {v2(0.01, 1.0), 5.0}, {v2(1.0, 1.0), 9.0}},
                       -10.0, 10.0);
    cases.emplace_back(2, std::vector<std::pair<Vec, double>>{
                              {v2(1.0, 0.0), 1.5}, {v2(0.01, 1.0), 0.03}, {v2(1.0, 1.0), 9.0}});
    for (BandFixture &f : cases) {
        const Vec Aix = Vec::Zero(f.qp.mi());
        const WorkingSet w(2, f.qp.mi());
        for (const bool cap : {true, false}) {
            QpCounters c0;
            QpCounters c1;
            const auto a = Access::ratio(f.qp, w, x, Aix, p, cap, c0, nullptr);
            const detail::BandCtx ctx = f.ctx(x);
            const auto b = Access::ratio(f.qp, w, x, Aix, p, cap, c1, &ctx);
            if (b.idx == a.idx && b.kind == a.kind) {
                EXPECT_EQ(b.alpha, a.alpha);
                EXPECT_EQ(b.state, a.state);
            }
            EXPECT_EQ(b.alpha, a.alpha); // the step is the minimum's whichever blocker joins
            EXPECT_EQ(c1.diagnostics.ratio_ties, c0.diagnostics.ratio_ties);
        }
    }

    // Solve level: nondegenerate QPs, every counter bitwise equal with the option on.
    for (int seed = 0; seed < 6; ++seed) {
        const Index n = 4;
        Eigen::MatrixXd M = Eigen::MatrixXd::Zero(n, n);
        for (Index i = 0; i < n; ++i) {
            for (Index j = 0; j < n; ++j) {
                M(i, j) = std::sin(1.0 + seed * 7.0 + 3.0 * i + 5.0 * j);
            }
        }
        const Eigen::MatrixXd Hd = M.transpose() * M + 0.5 * Eigen::MatrixXd::Identity(n, n);
        QpProblem qp = box_qp(Hd, Vec::Zero(n), -1.0, 1.0);
        for (Index i = 0; i < n; ++i) {
            qp.g(i) = 3.0 * std::cos(2.0 + seed + 1.7 * i);
        }
        Eigen::MatrixXd A(2, n);
        for (Index i = 0; i < n; ++i) {
            A(0, i) = std::sin(0.3 * seed + i);
            A(1, i) = std::cos(0.9 * seed + 2.0 * i);
        }
        qp.Ai = A.sparseView();
        qp.bi = Vec::Constant(2, 0.4);
        QpOptions off;
        QpOptions on;
        on.degeneracy_ratio_band = true;
        const QpSolution a =
            QpEngine(off, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{})
                .solve(qp);
        const QpSolution b =
            QpEngine(on, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{})
                .solve(qp);
        EXPECT_EQ(a.status, b.status) << seed;
        EXPECT_TRUE((a.x.array() == b.x.array()).all()) << seed;
        EXPECT_EQ(b.counters.diagnostics.ratio_band_repicks, 0) << seed;
        EXPECT_EQ(b.counters.diagnostics.band_closing_repicks, 0) << seed;
        EXPECT_EQ(a.counters.factorizations, b.counters.factorizations) << seed;
        EXPECT_EQ(a.counters.diagnostics.ws_adds, b.counters.diagnostics.ws_adds) << seed;
        EXPECT_EQ(a.counters.diagnostics.ws_drops, b.counters.diagnostics.ws_drops) << seed;
    }
}

// M1a-9 killer. A bound re-pick whose pin displaces a working row's variable is a closing re-pick:
// flagged and budgeted.
TEST(RatioBand, BoundRepickClosing) {
    const QpProblem qp = qpd_closing_scenario();
    const QpSolution off =
        QpEngine(qpd_closing_options(false), 0, hven::linear::DensePolicy::kNever,
                 hven::detail::QpExperimental{})
            .solve(qp);
    EXPECT_EQ(off.status, QpStatus::kOptimal);
    EXPECT_EQ(off.counters.diagnostics.ratio_band_repicks, 0);
    EXPECT_EQ(off.counters.diagnostics.band_closing_repicks, 0);

    const QpSolution on = QpEngine(qpd_closing_options(true), 0, hven::linear::DensePolicy::kNever,
                                   hven::detail::QpExperimental{})
                              .solve(qp);
    EXPECT_EQ(on.status, QpStatus::kOptimal);
    EXPECT_EQ(on.counters.diagnostics.ratio_band_repicks, 1);
    EXPECT_EQ(on.counters.diagnostics.band_pin_shift_admits, 1);
    EXPECT_EQ(on.counters.diagnostics.band_closing_repicks, 1);
    EXPECT_EQ(on.bound_state[0], BoundState::kAtLower); // the band's pick joined, not row 0
    EXPECT_FALSE(on.ineq_active[0]);
}

// The closing scenario's accounting, hand-derived (qpd_scenarios.h): the re-pick is charged once at
// its commit, the one flagged pass after it once at its top, and the two passes that move while the
// flag holds (the re-pick pass's own step, flagged from its commit on, and the pass that closes the
// residual with alpha = 1) are the two closing passes. That the flag really suppresses the
// point-memory clear and clears on the full step is read off the walk's own records in the seam
// suite (QpdWalkSeam.ClosingFlagLifetime, the killer of M1a-6, M1a-9 and the band_pass_end site).
TEST(RatioBand, ClosingScenarioAccounting) {
    const QpSolution on = QpEngine(qpd_closing_options(true), 0, hven::linear::DensePolicy::kNever,
                                   hven::detail::QpExperimental{})
                              .solve(qpd_closing_scenario());
    EXPECT_EQ(on.status, QpStatus::kOptimal);
    EXPECT_EQ(on.counters.diagnostics.band_closing_repicks, 1);
    EXPECT_EQ(on.counters.diagnostics.band_flag_extra_passes, 1);
    EXPECT_EQ(on.counters.diagnostics.band_closing_passes, 2);
    // Budget consumed = closing units + flagged-pass units = 2 of 2(n + mi) = 8.
    EXPECT_EQ(on.counters.diagnostics.band_closing_repicks +
                  on.counters.diagnostics.band_flag_extra_passes,
              2);
    EXPECT_EQ(on.counters.diagnostics.band_budget_exhausted, 0);
}

// The closing-flag state machine, driven directly (its unit-level killers). A re-pick that leaves a
// residual past its rounding floor is noted by the ratio test; the commit turns it into a flag.
detail::BandState::Last closing_note(Index row) {
    detail::BandState::Last l;
    l.repicked = true;
    l.is_ineq = true;
    l.idx = row;
    l.rho = 1e-9;
    l.phi = 1e-15;
    return l;
}

BandFixture flag_fixture(Index budget) {
    BandFixture f(2, {{v2(1.0, 0.0), 1.0}});
    f.st.budget = budget;
    return f;
}

// M1a-10 killer. The flag clears on an EVENT: a pass that entered flagged and completed with alpha
// = 1 while the tracked rows are in W (or the tracked rows leaving W) -- not after one pass, not by
// a residual threshold. The pass that completes the step is itself still flagged.
TEST(RatioBand, FlagClearsOnFullStep) {
    BandFixture f = flag_fixture(10);
    WorkingSet ws(2, 1);
    QpCounters c;
    f.st.notes.push_back(closing_note(0));
    detail::band_commit(f.st, c, f.qp, ws, true, 0);
    EXPECT_TRUE(f.st.active);
    EXPECT_EQ(c.diagnostics.band_closing_repicks, 1);
    EXPECT_EQ(f.st.budget, 9);
    ws.add_ineq(0); // the re-picked row joins at the end of its own pass
    // The re-pick pass was not flagged on entry: even with alpha = 1 it does not clear.
    detail::band_pass_end(f.st, ws, /*was_flagged_in=*/false, /*full_step=*/true);
    EXPECT_TRUE(f.st.active);

    // A blocked closing pass (alpha < 1): flagged, kept.
    detail::band_pass_top(f.st, c, ws);
    EXPECT_EQ(c.diagnostics.band_flag_extra_passes, 1);
    detail::band_pass_end(f.st, ws, true, /*full_step=*/false);
    EXPECT_TRUE(f.st.active);

    // The pass completing with alpha = 1: still flagged during the pass, cleared after it.
    detail::band_pass_top(f.st, c, ws);
    EXPECT_TRUE(f.st.active);
    detail::band_pass_end(f.st, ws, true, /*full_step=*/true);
    EXPECT_FALSE(f.st.active);
    EXPECT_TRUE(f.st.tracked.empty());
    EXPECT_EQ(c.diagnostics.band_flag_extra_passes, 2);
    EXPECT_EQ(f.st.budget, 7);

    // The other event: every tracked row has left W.
    f.st.notes.push_back(closing_note(0));
    ws.drop_ineq(0);
    detail::band_commit(f.st, c, f.qp, ws, true, 0);
    EXPECT_TRUE(f.st.active);
    detail::band_pass_top(f.st, c, ws);
    EXPECT_FALSE(f.st.active); // cleared at the top, no unit charged for it
    EXPECT_EQ(c.diagnostics.band_flag_extra_passes, 2);
}

// M1a-11 killer. Every flagged pass after the first spends a lifetime unit; at 0 the flag clears
// and R1a reverts to the first pass's pick for the rest of the solve.
TEST(RatioBand, LifetimeCharged) {
    BandFixture f = tie_fixture();
    f.st.budget = 3;
    WorkingSet ws(2, 2);
    QpCounters c;
    f.st.notes.push_back(closing_note(1));
    detail::band_commit(f.st, c, f.qp, ws, true, 1);
    EXPECT_TRUE(f.st.active);
    EXPECT_EQ(f.st.budget, 2);
    ws.add_ineq(1);
    detail::band_pass_end(f.st, ws, false, false);
    // Three consecutive blocked flagged passes (the re-pick's own, then two more).
    detail::band_pass_top(f.st, c, ws);
    EXPECT_EQ(f.st.budget, 1);
    EXPECT_TRUE(f.st.active);
    detail::band_pass_end(f.st, ws, true, false);
    detail::band_pass_top(f.st, c, ws);
    EXPECT_EQ(c.diagnostics.band_flag_extra_passes, 2);
    EXPECT_EQ(f.st.budget, 0);
    EXPECT_FALSE(f.st.active);
    EXPECT_TRUE(f.st.exhausted);
    EXPECT_EQ(c.diagnostics.band_budget_exhausted, 1);

    // Reversion: the ratio test takes the first pass's pick.
    const Vec x = Vec::Zero(2);
    const Vec Aix = Vec::Zero(2);
    const WorkingSet ws0(2, 2);
    QpCounters c2;
    const detail::BandCtx ctx = f.ctx(x);
    EXPECT_EQ(Access::ratio(f.qp, ws0, x, Aix, v2(1.0, 0.01), true, c2, &ctx).idx, 0);
}

// M1a-13 killer (B1). A closing re-pick the ratio test made is still charged when it is COMMITTED
// after the pass-over scan has picked other blockers: the set-aside and refused-blocker restores
// commit the sequence's FIRST blocker, whose note a later decision of the pass must not displace.
// Driven through the real ratio test and scan, then the commit of the first blocker.
TEST(RatioBand, NoteSurvivesLaterDecisions) {
    BandFixture f(2, {{v2(0.01, 1.0), 0.01}, {v2(1.0, 0.0), 0.5 + 1e-13}});
    const Vec x = Vec::Zero(2);
    const Vec Aix = Vec::Zero(2);
    const Vec p = v2(1.0, 0.01);
    const WorkingSet ws(2, 2);
    QpCounters c;
    const detail::BandCtx ctx = f.ctx(x);
    const auto first = Access::ratio(f.qp, ws, x, Aix, p, true, c, &ctx);
    ASSERT_EQ(first.idx, 1); // the closing re-pick (row 1 over row 0 at the same step)
    Access::Scan scan(f.qp, ws, x, Aix, p, &ctx, &c);
    EXPECT_EQ(Access::scan_next(scan, p, true).idx, 1);
    scan.pass(true, 1);
    // The scan now decides row 0, whose own note says "not re-picked": the latest note is not row
    // 1's.
    EXPECT_EQ(Access::scan_next(scan, p, true).idx, 0);
    ASSERT_FALSE(f.st.notes.empty());
    EXPECT_FALSE(f.st.notes.back().repicked);
    // The restore commits row 1: its note is found by (kind, idx) and the unit is charged.
    detail::band_commit(f.st, c, f.qp, ws, /*is_ineq=*/true, 1);
    EXPECT_TRUE(f.st.active);
    EXPECT_EQ(c.diagnostics.band_closing_repicks, 1);
    EXPECT_EQ(f.st.budget, detail::band_budget(2, 2) - 1);
    // The note is consumed by the commit: committing the same blocker again charges nothing.
    detail::band_commit(f.st, c, f.qp, ws, true, 1);
    EXPECT_EQ(c.diagnostics.band_closing_repicks, 1);
}

// S-1 (C620) site B1, in the engine: a closing commit after THE REFUSED-BLOCKER EXCHANGE. Killer
// of M1a-18 (the restore drops the pass's notes) and, at engine level, of M1a-13 (band_commit reads
// only the pass's latest note): either way the restored row's commit finds no re-pick note and the
// second closing commit disappears. The walk and the hand-derived re-pick: qpd_scenarios.h.
TEST(RatioBand, RefusedRestoreClosingCommit) {
    const QpProblem qp = qpd_refused_closing_scenario();
    const QpSolution off =
        QpEngine(QpOptions{}, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{})
            .solve(qp);
    EXPECT_EQ(off.status, QpStatus::kOptimal);
    EXPECT_EQ(off.counters.diagnostics.ratio_band_repicks, 0);
    EXPECT_EQ(off.counters.diagnostics.band_closing_repicks, 0);
    QpOptions o;
    o.degeneracy_ratio_band = true;
    const QpSolution on =
        QpEngine(o, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{}).solve(qp);
    EXPECT_EQ(on.status, QpStatus::kOptimal);
    // The route to the site (each counter is a precondition the walk must meet on the way).
    EXPECT_EQ(on.counters.diagnostics.dep_known_dependent_refusals, 3);
    EXPECT_EQ(on.counters.diagnostics.rank_repair_misses, 1);
    ASSERT_EQ(on.counters.diagnostics.dep_refused_exchanges, 1);
    // The site: the restored row's commit is the second closing commit.
    EXPECT_EQ(on.counters.diagnostics.band_closing_repicks, 2);
    EXPECT_EQ(on.counters.diagnostics.band_budget_exhausted, 0);
}

// S-1 (C620): the lifetime budget exhausted in the engine (until now reached once on the corpus,
// STEENBRE). Killer of M1a-19 (the engine does not start the budget at kBandBudget = 2 (n + mi))
// and M1a-20 (kBandBudget off by one unit): the hand ledger in qpd_scenarios.h puts the 24th unit
// on pass 24's commit -- 14 flagged-pass units + 9 closing units + the exhausting one (re-derived
// under QPD-A2 from the walk's records; under v3.1's memory suppression it was 16 + 7 at pass 19).
TEST(RatioBand, EngineBudgetExhaustion) {
    const QpProblem qp = qpd_exhaustion_scenario();
    QpOptions o;
    o.degeneracy_ratio_band = true;
    const QpSolution on =
        QpEngine(o, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{}).solve(qp);
    EXPECT_EQ(on.counters.diagnostics.band_budget_exhausted, 1);
    EXPECT_EQ(on.counters.diagnostics.band_flag_extra_passes, 14);
    EXPECT_EQ(on.counters.diagnostics.band_closing_repicks, 9);
    EXPECT_EQ(on.counters.diagnostics.band_flag_extra_passes +
                  on.counters.diagnostics.band_closing_repicks + 1,
              detail::band_budget(qp.n(), qp.mi()));
    EXPECT_EQ(detail::band_budget(qp.n(), qp.mi()), 24);
    const QpSolution off =
        QpEngine(QpOptions{}, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{})
            .solve(qp);
    EXPECT_EQ(off.status, on.status); // kNumericalError either way: the fixture is about the budget
    EXPECT_EQ(off.counters.diagnostics.band_budget_exhausted, 0);
}

// M1a-15 killer (B2, amendment to design v3.1 section 2.1). Tracked members that left W are pruned
// at the top of a pass (an equality row never leaves), so a set partly out of W is read on its
// survivors: the flag stays while a member remains and then clears on the full step -- before the
// amendment a set with one member out and one in satisfied neither clearing test.
TEST(RatioBand, PrunesMembersThatLeftW) {
    const std::pair<Vec, double> eq{v2(1.0, 0.0), 0.0};
    BandFixture f(2, {{v2(1.0, 0.0), 1.0}, {v2(1.0, 1.0), 2.0}, {v2(0.0, 1.0), 1.0}}, -1e30, 1e30,
                  &eq);
    f.st.budget = 20;
    WorkingSet ws(2, 3);
    ws.add_ineq(0);
    ws.add_ineq(1);
    QpCounters c;
    detail::BandState::Last pin = closing_note(0);
    pin.is_ineq = false; // a bound pin on column 0: tracks the working rows and the equality there
    f.st.notes.push_back(pin);
    detail::band_commit(f.st, c, f.qp, ws, /*is_ineq=*/false, 0);
    ASSERT_TRUE(f.st.active);
    ASSERT_EQ(f.st.tracked.size(), 3U); // rows 0 and 1 and equality 0
    ws.drop_ineq(0);                    // a tracked row leaves W
    detail::band_pass_top(f.st, c, ws);
    EXPECT_TRUE(f.st.active);
    ASSERT_EQ(f.st.tracked.size(), 2U);
    EXPECT_EQ(f.st.tracked[0].kind, detail::BandMember::Kind::kIneq);
    EXPECT_EQ(f.st.tracked[0].idx, 1);
    EXPECT_EQ(f.st.tracked[1].kind, detail::BandMember::Kind::kEq);
    EXPECT_EQ(c.diagnostics.band_flag_extra_passes, 1);
    // A blocked pass keeps the flag; the full step clears it (the equality alone never would).
    detail::band_pass_end(f.st, ws, true, /*full_step=*/false);
    EXPECT_TRUE(f.st.active);
    detail::band_pass_top(f.st, c, ws);
    ws.drop_ineq(1); // the other row leaves too: only the equality survives
    detail::band_pass_end(f.st, ws, true, /*full_step=*/false);
    EXPECT_TRUE(f.st.active);
    ASSERT_EQ(f.st.tracked.size(), 1U);
    detail::band_pass_top(f.st, c, ws);
    detail::band_pass_end(f.st, ws, true, /*full_step=*/true);
    EXPECT_FALSE(f.st.active);
}

// M1a-14 killer (B3b). The event at a pass's end clears the members tracked at the pass's ENTRY: a
// closing commit this very pass made (its member joined the list during the pass) stays flagged,
// its face not yet solved, even when the step was full.
TEST(RatioBand, EventClearsOnlyEntryMembers) {
    BandFixture f(2, {{v2(1.0, 0.0), 1.0}, {v2(0.0, 1.0), 1.0}});
    f.st.budget = 20;
    WorkingSet ws(2, 2);
    QpCounters c;
    f.st.notes.push_back(closing_note(0));
    detail::band_commit(f.st, c, f.qp, ws, true, 0);
    ws.add_ineq(0);
    detail::band_pass_end(f.st, ws, false, false);
    detail::band_pass_top(f.st, c, ws); // a flagged pass: row 0 is its entry member
    f.st.notes.push_back(closing_note(1));
    detail::band_commit(f.st, c, f.qp, ws, true, 1); // the pass's own closing commit
    ws.add_ineq(1);
    ASSERT_EQ(f.st.tracked.size(), 2U);
    detail::band_pass_end(f.st, ws, /*was_flagged_in=*/true, /*full_step=*/true);
    EXPECT_TRUE(f.st.active);
    ASSERT_EQ(f.st.tracked.size(), 1U);
    EXPECT_EQ(f.st.tracked[0].idx, 1);
    // The next flagged full step clears the remaining member.
    detail::band_pass_top(f.st, c, ws);
    detail::band_pass_end(f.st, ws, true, true);
    EXPECT_FALSE(f.st.active);
}

// M1a-16 killer. The pass-over scan honours the lifetime budget like the ratio test: with it spent
// the scan's pick is the first pass's.
TEST(RatioBand, PassOverScanBudgetGuard) {
    BandFixture f = tie_fixture();
    f.st.budget = 0;
    const Vec x = Vec::Zero(2);
    const Vec Aix = Vec::Zero(2);
    const Vec p = v2(1.0, 0.01);
    const WorkingSet ws(2, 2);
    QpCounters c;
    const detail::BandCtx ctx = f.ctx(x);
    Access::Scan scan(f.qp, ws, x, Aix, p, &ctx, &c);
    EXPECT_EQ(Access::scan_next(scan, p, true).idx, 0);
    EXPECT_EQ(c.diagnostics.ratio_band_repicks, 0);
    EXPECT_TRUE(f.st.notes.empty());
}

// The column cap and the pick helper on their own.
TEST(RatioBand, ColumnCapsAndPick) {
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

    const double eta = detail::kBandEta;
    EXPECT_EQ(detail::band_pick_ties({{false, 0, 0.5}, {false, 1, 1.0}}, eta), 1U);
    EXPECT_EQ(detail::band_pick_ties({{false, 0, 1.0 - 1e-7}, {true, 0, 1.0}}, eta), 0U);
    EXPECT_EQ(detail::band_pick_ties({{false, 3, 1.0}, {true, 0, 1.0}}, eta), 0U);
}

// ---------------------------------------------------------------------------------------------
// QPD-A1: the closing floor rho > phi + the residual's evaluation error
// ---------------------------------------------------------------------------------------------

Vec v3(double a, double b, double c) {
    Vec v(3);
    v << a, b, c;
    return v;
}

// One row a = (1, 0, 1) whose terms cancel at x = (-1e6, 0, 1e6) (a x = 0 exactly, sum |a||x| =
// 2e6), b = 4 + rho; p = (4, 1, 0) gives the row rate 4 and pivot 4 / sqrt(2). The upper bound 1 of
// x1 (p1 = 1) is the first pass's pick at alpha = 1 exactly; the row (ratio 1 + rho / 4, residual
// rho, delta = kappa_H ftol 2e6 = 6.3e-7) is the band's. Its floor: phi = 16 eps (4 + rho + 4) =
// 2.8e-14, eval = gamma_{nnz+2 = 4} (2e6 + 1 * 4) = 8.9e-10.
// `up1` moves the bound (and alpha = up1 with p1 = 1); `b0` = b - rho is the row's alpha * rate.
struct FloorRow {
    BandFixture f;
    Vec x;
    FloorRow(double rho, const Vec &xx, double ftol, double up1, double b0)
        : f(3, {{v3(1.0, 0.0, 1.0), b0 + rho}}, -1e30, 1e30, nullptr, ftol), x(xx) {
        f.qp.upper(1) = up1;
    }
};

// Returns the committed closing count of the band's re-pick of row 0 (ratio test or pass-over).
Index floor_row_commit(double rho, const Vec &p, bool scan, const Vec &x = v3(-1e6, 0.0, 1e6),
                       double ftol = 1e-9, double up1 = 1.0, double b0 = 4.0) {
    FloorRow r(rho, x, ftol, up1, b0);
    const Vec Aix = Vec::Zero(1); // a x = 0 exactly at both iterates used
    const WorkingSet ws(3, 1);
    QpCounters c;
    const detail::BandCtx ctx = r.f.ctx(r.x);
    if (scan) {
        Access::Scan sc(r.f.qp, ws, r.x, Aix, p, &ctx, &c);
        const auto a = Access::scan_next(sc, p, true);
        EXPECT_EQ(a.kind, 1);
        EXPECT_EQ(a.idx, 0);
    } else {
        const auto a = Access::ratio(r.f.qp, ws, r.x, Aix, p, true, c, &ctx);
        EXPECT_EQ(a.kind, 1);
        EXPECT_EQ(a.idx, 0);
        EXPECT_EQ(a.alpha, up1); // H-min: the bound's ratio, bitwise
    }
    EXPECT_EQ(c.diagnostics.ratio_band_repicks, 1);
    const Index budget0 = r.f.st.budget;
    detail::band_commit(r.f.st, c, r.f.qp, ws, true, 0);
    EXPECT_EQ(budget0 - r.f.st.budget, c.diagnostics.band_closing_repicks); // a unit iff closing
    EXPECT_EQ(r.f.st.active, c.diagnostics.band_closing_repicks == 1);
    return c.diagnostics.band_closing_repicks;
}

// M-A1-1 / M-A1-2 / M-A1-5 killer. rho = 2^-33 and 2^-31 exceed phi but sit under phi + eval: a
// re-pick at the residual's own evaluation noise is not closing (no unit, no flag). 2^-31 = 4.7e-10
// also separates gamma_{nnz+2} from a floor that drops the row's term count (gamma_2: 4.4e-10).
// rho = 2^-28 = 3.7e-9 is past the floor: closing (a floor 16x too wide would miss it).
TEST(ClosingFloor, RowNoiseIsNotClosing) {
    const Vec p = v3(4.0, 1.0, 0.0);
    EXPECT_EQ(floor_row_commit(std::ldexp(1.0, -33), p, false), 0);
    EXPECT_EQ(floor_row_commit(std::ldexp(1.0, -31), p, false), 0);
    EXPECT_EQ(floor_row_commit(std::ldexp(1.0, -28), p, false), 1);
}

// M-A1-3 killer. The step term: at x = 0 the row's |a||x| is 0, but p = (1e6 + 4, 1, -1e6) gives
// the rate 4 exactly with sum |a||p| = 2e6 + 4, so eval = gamma_4 (2e6 + 4) again: rho = 2^-33 is
// noise. A floor without alpha * sum |a||p| would call it closing. At x = 0 the band scale is
// max(1, |b|) ~ 4, so ftol = 1e-3 keeps the row inside the band (delta = 1.3e-6); phi and eval do
// not depend on ftol.
TEST(ClosingFloor, StepTermCounts) {
    const Vec p = v3(1e6 + 4.0, 1.0, -1e6);
    EXPECT_EQ(floor_row_commit(std::ldexp(1.0, -33), p, false, Vec::Zero(3), 1e-3), 0);
    EXPECT_EQ(floor_row_commit(std::ldexp(1.0, -28), p, false, Vec::Zero(3), 1e-3), 1);
}

// M-A1-4 / M-A1-9 killer. The pass-over scan's note carries the same floor, with the row's own
// term count: 2^-31 sits under gamma_4 (2e6 + 4) = 8.9e-10 but over gamma_2 (2e6 + 4) = 4.4e-10.
TEST(ClosingFloor, PassOverScanFloor) {
    const Vec p = v3(4.0, 1.0, 0.0);
    EXPECT_EQ(floor_row_commit(std::ldexp(1.0, -33), p, true), 0);
    EXPECT_EQ(floor_row_commit(std::ldexp(1.0, -31), p, true), 0);
    EXPECT_EQ(floor_row_commit(std::ldexp(1.0, -28), p, true), 1);
}

// M-A1-10 killer. StepTermCounts through the pass-over scan: its candidate's sum |a||p| is the step
// term (at x = 0 it is the whole floor).
TEST(ClosingFloor, PassOverScanStepTerm) {
    const Vec p = v3(1e6 + 4.0, 1.0, -1e6);
    EXPECT_EQ(floor_row_commit(std::ldexp(1.0, -33), p, true, Vec::Zero(3), 1e-3), 0);
    EXPECT_EQ(floor_row_commit(std::ldexp(1.0, -28), p, true, Vec::Zero(3), 1e-3), 1);
}

// M-A1-7 killer. phi and the evaluation error bound disjoint sources, so the floor is their SUM.
// x = (-30, 0, 30) (a x = 0 exactly, sum |a||x| = 60), p = (4, 1, 0): phi = 16 eps (4 + rho + 4) =
// 2.842e-14 and eval = gamma_4 (60 + 4) (1 + gamma_14) = 2.842e-14 (the DBL_MIN term is below
// any ulp here). rho = 45 * 2^-50 = 3.997e-14 lies in (max, sum] = (2.84e-14, 5.68e-14]: not
// closing; a max(phi, eval) floor would call it closing. rho = 80 * 2^-50 = 7.1e-14: closing.
TEST(ClosingFloor, FloorIsTheSumNotTheMax) {
    const Vec p = v3(4.0, 1.0, 0.0);
    const Vec x = v3(-30.0, 0.0, 30.0);
    EXPECT_EQ(floor_row_commit(45.0 * std::ldexp(1.0, -50), p, false, x), 0);
    EXPECT_EQ(floor_row_commit(80.0 * std::ldexp(1.0, -50), p, false, x), 1);
}

// M-A1-8 killer. The step term is alpha * sum |a||p|, not sum |a||p|: x = 0, p = (1e6 + 4, 1,
// -1e6), the bound x1 <= 0.5 makes alpha = 0.5 (the row's alpha * rate = 2, so b = 2 + rho). eval =
// gamma_4 * 0.5 (2e6 + 4) = 4.4e-10; rho = 5 * 2^-33 = 5.8e-10 is closing. Without alpha the floor
// is gamma_4 (2e6 + 4) = 8.9e-10 and the same rho is not.
TEST(ClosingFloor, StepTermScalesWithAlpha) {
    const Vec p = v3(1e6 + 4.0, 1.0, -1e6);
    EXPECT_EQ(floor_row_commit(5.0 * std::ldexp(1.0, -33), p, false, Vec::Zero(3), 1e-3, 0.5, 2.0),
              1);
    EXPECT_EQ(floor_row_commit(std::ldexp(1.0, -33), p, false, Vec::Zero(3), 1e-3, 0.5, 2.0), 0);
}

// M-A1-6 killer. A bound pick: slack = upper - x1 is one exact subtraction, but the step's update
// of x1 = 1e6 rounds at gamma_2 (|bound| + slack) = 2.2e-10. Row 0 (a = (1, 0), b = 0.01, rate
// 0.01) is the first pass's pick at alpha = 1; the upper bound 1e6 + 1 + rho of x1 (p1 = 1, pivot
// 1) is the band's. Working row 1 (a = (0, 1)) is in x1's column, so a closing pin tracks it.
Index floor_bound_commit(double rho, bool scan = false) {
    BandFixture f(2, {{v2(1.0, 0.0), 0.01}, {v2(0.0, 1.0), 2e6}});
    f.qp.upper(1) = 1e6 + 1.0 + rho;
    const Vec x = v2(0.0, 1e6);
    const Vec Aix = v2(0.0, 1e6);
    const Vec p = v2(0.01, 1.0);
    WorkingSet ws(2, 2);
    ws.add_ineq(1);
    QpCounters c;
    const detail::BandCtx ctx = f.ctx(x);
    if (scan) {
        Access::Scan sc(f.qp, ws, x, Aix, p, &ctx, &c);
        const auto a = Access::scan_next(sc, p, true);
        EXPECT_EQ(a.kind, 2);
        EXPECT_EQ(a.idx, 1);
    } else {
        const auto a = Access::ratio(f.qp, ws, x, Aix, p, true, c, &ctx);
        EXPECT_EQ(a.kind, 2);
        EXPECT_EQ(a.idx, 1);
        EXPECT_EQ(a.alpha, 1.0);
    }
    EXPECT_EQ(c.diagnostics.ratio_band_repicks, 1);
    detail::band_commit(f.st, c, f.qp, ws, false, 1);
    EXPECT_EQ(c.diagnostics.band_pin_shift_admits, c.diagnostics.band_closing_repicks);
    return c.diagnostics.band_closing_repicks;
}

TEST(ClosingFloor, BoundUsesItsMagnitude) {
    EXPECT_EQ(floor_bound_commit(std::ldexp(1.0, -33)), 0); // 1.2e-10 <= phi + 2.2e-10
    EXPECT_EQ(floor_bound_commit(std::ldexp(1.0, -30)), 1); // 9.3e-10: closing
}

// M-A1-11 killer. The same bound decisions through the pass-over scan (its bound branch).
TEST(ClosingFloor, PassOverScanBoundFloor) {
    EXPECT_EQ(floor_bound_commit(std::ldexp(1.0, -33), true), 0);
    EXPECT_EQ(floor_bound_commit(std::ldexp(1.0, -30), true), 1);
}

// The helpers against hand literals, not against their own formula (kills an off-by-one in a term
// count). gamma_2 = 2u / (1 - 2u) = 0x1.0000000000001p-52, gamma_4 = 0x1.0000000000002p-51, gamma_6
// = 0x1.8000000000005p-51 (binary64 roundings, checked offline). Everything with a relative part is
// compared to relative 1e-14 (fast-math may move the last bit); a wrong term count moves it by
// 1/3+.
TEST(ClosingFloor, HelperValues) {
    constexpr double kMin = std::numeric_limits<double>::min();
    EXPECT_NEAR(detail::band_gamma(2.0), 0x1.0000000000001p-52, 1e-14 * 0x1p-52);
    EXPECT_NEAR(detail::band_gamma(4.0), 0x1.0000000000002p-51, 1e-14 * 0x1p-51);
    EXPECT_NEAR(detail::band_gamma(6.0), 0x1.8000000000005p-51, 1e-14 * 0x1p-51);
    // nnz = 2: gamma_4 (2e6 + 1 * 4) (1 + gamma_14); absolute 2 (1 + 1) (4 + 4 * 2 + 3) DBL_MIN.
    const double row = detail::band_row_eval_error(2, 2e6, 1.0, 4.0, 2.0);
    const double row_hand =
        0x1.0000000000002p-51 * 2000004.0 * (1.0 + 14.0 * 0x1p-53) + 60.0 * kMin;
    EXPECT_NEAR(row, row_hand, 1e-14 * row_hand);
    // nnz = 4: gamma_6 (both magnitudes); a different term count moves it by a third or more.
    const double row4 = detail::band_row_eval_error(4, 1.0, 0.5, 2.0, 4.0);
    const double row4_hand = 0x1.8000000000005p-51 * 2.0;
    EXPECT_NEAR(row4, row4_hand, 1e-14 * row4_hand);
    // gamma_2 (|-3| + 1) (1 + gamma_8); absolute 4 (4 + 1) DBL_MIN.
    const double bnd = detail::band_bound_eval_error(-3.0, 1.0, 1.0);
    const double bnd_hand = 0x1.0000000000001p-52 * 4.0;
    EXPECT_NEAR(bnd, bnd_hand, 1e-14 * bnd_hand);
    // The absolute (flush-to-zero) parts alone, at zero magnitudes: exact multiples of DBL_MIN.
    EXPECT_EQ(detail::band_row_eval_error(3, 0.0, 0.5, 0.0, 2.5),
              2.0 * 1.5 * (6.0 + 10.0 + 3.0) * kMin);
    EXPECT_EQ(detail::band_bound_eval_error(0.0, 0.0, 0.5), 4.0 * 4.5 * kMin);
}

// M-A1-12 / M-A1-13 killer (rider N5): the factors that cover computing the magnitude in floating
// point. Exact rational values rounded once to binary64 (computed offline):
//   row, nnz = 2^40, abs_ax = 1, alpha = 0: gamma_{2^40+2} (1 + gamma_{2^41+10}) =
//   0x1.001801c020028p-13;
//     without the factor it is gamma_{2^40+2} = 0x1.0008004004003p-13, a relative 2.4e-4 lower (the
//     absolute part, 2 (2^41 + 3) DBL_MIN = 2e-296, is below any ulp here);
//   bound, |bound| + slack = 1, alpha = 0: gamma_2 (1 + gamma_8) = 0x1.0000000000005p-52; without
//   the
//     factor gamma_2 = 0x1.0000000000001p-52, FOUR ulps lower (1 + gamma_8 rounds to 1 + 4 *
//     2^-52).
// The row is compared to a relative 1e-14; the bound to 2 ulps (2^-103), which fast-math's
// reassociation or reciprocal of gamma's division (at most an ulp each) stays inside and the
// factor's 4 ulps do not.
TEST(ClosingFloor, HelperMagnitudeFactors) {
    const double row = detail::band_row_eval_error(Index{1} << 40, 1.0, 0.0, 0.0, 0.0);
    EXPECT_NEAR(row, 0x1.001801c020028p-13, 1e-14 * 0x1p-13);
    const double bnd = detail::band_bound_eval_error(1.0, 0.0, 0.0);
    EXPECT_NEAR(bnd, 0x1.0000000000005p-52, 0x1p-103);
}

// M-A1-20 / M-A1-21 killer (rider N5): the row's term count is exact, not one short or one over.
// FloorRow's row a = (1, 0, 1) has nnz = 2, so eval = gamma_4 (2e6 + 4) (1 + gamma_14) = 8.882e-10
// (phi = 2.8e-14). rho = 3 * 2^-32 = 6.98e-10 lies above gamma_3 (2e6 + 4) = 6.66e-10: not closing,
// but a count one short calls it closing; rho = 2^-30 = 9.31e-10 lies below gamma_5 (2e6 + 4) =
// 1.11e-9: closing, but a count one over does not. Through the ratio test and the pass-over scan.
TEST(ClosingFloor, TermCountIsExact) {
    const Vec p = v3(4.0, 1.0, 0.0);
    for (const bool scan : {false, true}) {
        SCOPED_TRACE(scan ? "pass-over scan" : "ratio test");
        EXPECT_EQ(floor_row_commit(3.0 * std::ldexp(1.0, -32), p, scan), 0);
        EXPECT_EQ(floor_row_commit(std::ldexp(1.0, -30), p, scan), 1);
    }
}

// M-A1-14 killer (rider N5): StepTermScalesWithAlpha through the pass-over scan, whose note is
// formed at the scan's own step `best` = 0.5, not at 1.
TEST(ClosingFloor, PassOverScanStepTermScalesWithAlpha) {
    const Vec p = v3(1e6 + 4.0, 1.0, -1e6);
    EXPECT_EQ(floor_row_commit(5.0 * std::ldexp(1.0, -33), p, true, Vec::Zero(3), 1e-3, 0.5, 2.0),
              1);
    EXPECT_EQ(floor_row_commit(std::ldexp(1.0, -33), p, true, Vec::Zero(3), 1e-3, 0.5, 2.0), 0);
}

// M-A1-16..19 killer (rider N5): the absolute part of the row floor reads the row's stored l1 norm,
// 2 (1 + alpha) (2 nnz + 4 |a|_1 + 3) DBL_MIN. Its only engine-visible effect is at DBL_MIN scale,
// so the data are multiples of m = DBL_MIN, every one a NORMAL double (flush-to-zero and
// denormals-are-zero leave them alone): x = 0, p = (2, 1, 0); the upper bound m * 30 of x1 is the
// first pass's pick at alpha = 30 m exactly (pivot 1); row 0, a = (1, 0, 1), b = 60 m + rho, has
// rate 2 (pivot 2 / sqrt 2 > 1) and residual rho = b - alpha 2. eval = gamma_4 alpha 2 (~ 1e-321,
// below m) + 2 (1 + alpha) (4 + 4 * 2 + 3) m = 30 m (1 + alpha rounds to 1); phi = 16 eps (b + 60
// m) is below m. rho = 20 m: not closing; with |a|_1 read as 0 (or as sum |a||x| = 0) the absolute
// part is 2 (4 + 3) m = 14 m and it would be. rho = 40 m: closing either way.
TEST(ClosingFloor, RowAbsoluteTermReadsTheRowNorm) {
    constexpr double m = std::numeric_limits<double>::min();
    const Vec p = v3(2.0, 1.0, 0.0);
    for (const bool scan : {false, true}) {
        SCOPED_TRACE(scan ? "pass-over scan" : "ratio test");
        EXPECT_EQ(floor_row_commit(20.0 * m, p, scan, Vec::Zero(3), 1e-9, 30.0 * m, 60.0 * m), 0);
        EXPECT_EQ(floor_row_commit(40.0 * m, p, scan, Vec::Zero(3), 1e-9, 30.0 * m, 60.0 * m), 1);
    }
}

// M-A1-15 / M-A1-22 killer (rider N5): a bound's floor is formed at the step actually taken. Its
// alpha enters only the absolute part 4 (4 + alpha) DBL_MIN, so again the data are normal multiples
// of m = DBL_MIN: x = 0, p = (1, 2, 0); the upper bound 30 m of x0 is the first pass's pick at
// alpha = 30 m (pivot 1); the upper bound 60 m + rho of x1 (pivot 2) is the band's, residual rho;
// working row 0, a = (0, 1, 0), sits in x1's column so a closing pin tracks it. eval = gamma_2
// (|bound| + slack) (1 + gamma_8) (~ 1e-321) + 4 (4 + 30 m) m = 16 m; phi is below m. rho = 18 m:
// closing; a floor formed at alpha = 1 is 20 m and would not call it closing. rho = 14 m: not
// closing either way. Through the ratio test and the pass-over scan.
Index floor_bound_alpha_commit(double rho, bool scan) {
    constexpr double m = std::numeric_limits<double>::min();
    BandFixture f(3, {{v3(0.0, 1.0, 0.0), 1.0}});
    f.qp.upper(0) = 30.0 * m;
    f.qp.upper(1) = 60.0 * m + rho;
    const Vec x = Vec::Zero(3);
    const Vec Aix = Vec::Zero(1);
    const Vec p = v3(1.0, 2.0, 0.0);
    WorkingSet ws(3, 1);
    ws.add_ineq(0);
    QpCounters c;
    const detail::BandCtx ctx = f.ctx(x);
    if (scan) {
        Access::Scan sc(f.qp, ws, x, Aix, p, &ctx, &c);
        const auto a = Access::scan_next(sc, p, true);
        EXPECT_EQ(a.kind, 2);
        EXPECT_EQ(a.idx, 1);
    } else {
        const auto a = Access::ratio(f.qp, ws, x, Aix, p, true, c, &ctx);
        EXPECT_EQ(a.kind, 2);
        EXPECT_EQ(a.idx, 1);
        EXPECT_EQ(a.alpha, 30.0 * m); // H-min: x0's ratio, bitwise
    }
    EXPECT_EQ(c.diagnostics.ratio_band_repicks, 1);
    detail::band_commit(f.st, c, f.qp, ws, false, 1);
    EXPECT_EQ(c.diagnostics.band_pin_shift_admits, c.diagnostics.band_closing_repicks);
    return c.diagnostics.band_closing_repicks;
}

TEST(ClosingFloor, BoundFloorUsesTheStepTaken) {
    constexpr double m = std::numeric_limits<double>::min();
    for (const bool scan : {false, true}) {
        SCOPED_TRACE(scan ? "pass-over scan" : "ratio test");
        EXPECT_EQ(floor_bound_alpha_commit(18.0 * m, scan), 1);
        EXPECT_EQ(floor_bound_alpha_commit(14.0 * m, scan), 0);
    }
}

// ---------------------------------------------------------------------------------------------
// R1c: the exchange band
// ---------------------------------------------------------------------------------------------

// delta_m at the default optimality tolerance.
constexpr double kDeltaM = detail::kBandDeltaM * 1e-9;

detail::ExchangeCand xc(bool row, Index member, double v, double scaled, double m) {
    detail::ExchangeCand c;
    c.row = row;
    c.member = member;
    c.v = v;
    c.scaled = scaled;
    c.m = m;
    return c;
}

// M1c-1 killer. The step is sigma_min whichever member leaves: every member that stays keeps a
// nonnegative multiplier m - sigma v. Row 1 leaves (its multiplier is 1e-13 above the step's,
// inside the band, with the larger pivot); a step to ITS ratio would take row 0's multiplier to
// -1e-13.
TEST(ExchangeBand, SigmaMinKeepsSigns) {
    const std::vector<detail::ExchangeCand> c{xc(true, 0, 1.0, 1.0, 0.0),
                                              xc(true, 1, 1.0, 5.0, 1e-13)};
    const detail::ExchangeBandPick b = detail::exchange_band_pick(c, kDeltaM, detail::kBandEta);
    EXPECT_EQ(b.pick, 1U);
    EXPECT_EQ(b.sigma, 0.0);
    for (std::size_t k = 0; k < c.size(); ++k) {
        if (k != b.pick) {
            EXPECT_GE(c[k].m - b.sigma * c[k].v, 0.0) << k;
        }
    }
    EXPECT_DOUBLE_EQ(b.e, 1e-13);
    EXPECT_GT(b.e, b.phi); // dropped with a residual past rounding: a closing exchange
}

// M1c-2 killer. Exact ties at equal pivots go to the minimum fixed key (rows before pins, each
// ascending); a member whose residual multiplier is inside the band (1e-13 <= delta_m) with the
// larger pivot leaves instead of the exact minimum, and one outside it (1e-9) does not.
TEST(ExchangeBand, ExactSigmaTieKey) {
    const std::vector<detail::ExchangeCand> tie{
        xc(true, 0, 1.0, 2.0, 0.5), xc(true, 3, 1.0, 2.0, 0.5), xc(false, 0, 1.0, 2.0, 0.5)};
    EXPECT_EQ(detail::exchange_band_pick(tie, kDeltaM, detail::kBandEta).pick, 0U);
    const std::vector<detail::ExchangeCand> pins_only{xc(false, 2, 1.0, 2.0, 0.5),
                                                      xc(false, 5, 1.0, 2.0, 0.5)};
    EXPECT_EQ(detail::exchange_band_pick(pins_only, kDeltaM, detail::kBandEta).pick, 0U);

    const std::vector<detail::ExchangeCand> near{xc(true, 0, 1.0, 1.0, 0.0),
                                                 xc(true, 1, 1.0, 5.0, 1e-13)};
    EXPECT_EQ(detail::exchange_band_pick(near, kDeltaM, detail::kBandEta).pick, 1U);
    const std::vector<detail::ExchangeCand> far{xc(true, 0, 1.0, 1.0, 0.0),
                                                xc(true, 1, 1.0, 5.0, 1e-9)};
    EXPECT_EQ(detail::exchange_band_pick(far, kDeltaM, detail::kBandEta).pick, 0U);
}

// M1c-3 killer (the unit form of the DEMBO7 zero-tie pair). Two members at an exact zero ratio, the
// later with the more negative multiplier: production leaves the more negative m; the band decides
// by key alone, so the leaver does not depend on the sign of a rounding-level multiplier.
TEST(ExchangeBand, TieBreakDeleted) {
    const std::vector<detail::ExchangeCand> c{xc(true, 0, 1.0, 1.0, 0.0),
                                              xc(true, 1, 1.0, 1.0, -1e-12)};
    EXPECT_EQ(detail::exchange_band_pick(c, kDeltaM, detail::kBandEta).pick, 0U);
    const std::vector<detail::ExchangeCand> swapped{xc(true, 0, 1.0, 1.0, -1e-12),
                                                    xc(true, 1, 1.0, 1.0, 0.0)};
    EXPECT_EQ(detail::exchange_band_pick(swapped, kDeltaM, detail::kBandEta).pick, 0U);
}

// M1a-12 killer. A closing exchange tracks the ENTERING member: the flag persists while it is in W
// and clears on the alpha = 1 event after it. (Tracking the leaver, which is out of W, would clear
// at the top of the next pass.)
TEST(ExchangeBand, TracksEntering) {
    BandFixture f(2, {{v2(1.0, 0.0), 1.0}, {v2(0.0, 1.0), 1.0}});
    f.st.budget = 10;
    WorkingSet ws(2, 2);
    QpCounters c;
    // Below the rounding floor: not closing.
    detail::band_exchange_commit(f.st, c, 1e-30, 1e-20, true, 1);
    EXPECT_FALSE(f.st.active);
    EXPECT_EQ(f.st.budget, 10);

    detail::band_exchange_commit(f.st, c, 1e-9, 1e-20, /*entering_is_ineq=*/true, 1);
    EXPECT_TRUE(f.st.active);
    EXPECT_EQ(c.diagnostics.band_closing_repicks, 1);
    EXPECT_EQ(c.diagnostics.exchange_leaver_residual_drops, 1);
    EXPECT_EQ(f.st.budget, 9);
    // ASSERT, not EXPECT: the tracked index is used below (band_pass_top reads W at it), so a wrong
    // member must end the test here rather than index W out of range (undefined in Release).
    ASSERT_EQ(f.st.tracked.size(), 1U);
    ASSERT_EQ(f.st.tracked[0].kind, detail::BandMember::Kind::kIneq);
    ASSERT_EQ(f.st.tracked[0].idx, 1);
    ws.add_ineq(1); // the entering row is in W after the exchange; the leaver (row 0) is not
    detail::band_pass_end(f.st, ws, false, false);
    detail::band_pass_top(f.st, c, ws);
    EXPECT_TRUE(f.st.active); // the entering member is in W: the flag stands
    detail::band_pass_end(f.st, ws, true, /*full_step=*/false);
    EXPECT_TRUE(f.st.active);
    detail::band_pass_top(f.st, c, ws);
    detail::band_pass_end(f.st, ws, true, /*full_step=*/true);
    EXPECT_FALSE(f.st.active);

    // An entering pin is tracked as a pin.
    detail::band_exchange_commit(f.st, c, 1e-9, 1e-20, /*entering_is_ineq=*/false, 0);
    ASSERT_EQ(f.st.tracked.size(), 1U);
    ASSERT_EQ(f.st.tracked[0].kind, detail::BandMember::Kind::kPin);
    ASSERT_EQ(f.st.tracked[0].idx, 0);
    ws.bound_state()[0] = BoundState::kAtLower;
    EXPECT_TRUE(detail::band_member_in_w(f.st.tracked[0], ws));
}

// M1c-4 killer. The band's leaver is the one the exchange RELEASES: select_exchange on hand-built
// dependency coefficients (v_w = (1, 1)) over two working rows whose multipliers are 0 and 1e-13.
// Production takes the exact minimum ratio (row 0); the band, row 1 (inside delta_m, the larger
// pivot ||a|| = 3), with sigma still the minimum (0) and the residual reported.
TEST(ExchangeBand, SelectExchangeWritesTheBandPick) {
    BandFixture f(2, {{v2(1.0, 0.0), 0.0}, {v2(0.0, 3.0), 0.0}, {v2(1.0, 1.0), 0.0}});
    WorkingSet ws(2, 3);
    ws.add_ineq(0);
    ws.add_ineq(1);
    detail::DepTest t;
    t.verdict = detail::DepVerdict::kDependent;
    t.rho = 0.0;
    t.v_e = Vec(0);
    t.v_w = v2(1.0, 1.0);
    t.v_pin = Vec::Zero(2);
    Vec lambda_i = Vec::Zero(3);
    lambda_i(1) = 1e-13;
    const Vec shift = Vec::Zero(3);
    const Vec lambda_e(0);
    const Vec z = Vec::Zero(2);

    const auto prod = Access::select_exchange(f.qp, ws, shift, t, true, 2, BoundState::kFree,
                                              lambda_e, lambda_i, z, true, false, nullptr);
    ASSERT_TRUE(prod.found);
    EXPECT_TRUE(prod.j_is_ineq);
    EXPECT_EQ(prod.j, 0);

    const detail::ExchangeBand xb{kDeltaM};
    const auto band = Access::select_exchange(f.qp, ws, shift, t, true, 2, BoundState::kFree,
                                              lambda_e, lambda_i, z, true, false, &xb);
    ASSERT_TRUE(band.found);
    EXPECT_TRUE(band.j_is_ineq);
    EXPECT_EQ(band.j, 1);
    EXPECT_TRUE(band.band_repicked);
    EXPECT_EQ(band.sigma, prod.sigma); // bitwise the minimum's
    EXPECT_EQ(band.sigma, 0.0);
    EXPECT_NEAR(band.leaver_e, 1e-13, 1e-26);
    EXPECT_GT(band.leaver_e, band.leaver_phi);
}

// M1a-12 killer (the engine's commit). A closing exchange tracks the ENTERING blocker, which the
// engine hands the commit as (kind, block_idx); the leaver (pick.j) is out of W after the
// exchange. Driven through the engine's own commit function with a pick whose leaver is row 0 and
// whose blocker is row 1.
TEST(ExchangeBand, CommitTracksTheEnteringBlocker) {
    detail::BandState st;
    st.enabled = true;
    st.budget = 10;
    QpCounters c;
    Access::Pick pick;
    pick.found = true;
    pick.j_is_ineq = true;
    pick.j = 0;
    pick.leaver_e = 1e-9;
    pick.leaver_phi = 1e-20;
    Access::commit_exchange_band(st, c, pick, /*entering_is_ineq=*/true, 1);
    EXPECT_TRUE(st.active);
    ASSERT_EQ(st.tracked.size(), 1U);
    EXPECT_EQ(st.tracked[0].kind, detail::BandMember::Kind::kIneq);
    EXPECT_EQ(st.tracked[0].idx, 1);
    EXPECT_EQ(c.diagnostics.band_closing_repicks, 1);
    // An entering bound pin is tracked as a pin; a pick with no leaver or a disabled state commits
    // nothing.
    detail::BandState st2;
    st2.enabled = true;
    st2.budget = 10;
    Access::commit_exchange_band(st2, c, pick, false, 3);
    ASSERT_EQ(st2.tracked.size(), 1U);
    EXPECT_EQ(st2.tracked[0].kind, detail::BandMember::Kind::kPin);
    EXPECT_EQ(st2.tracked[0].idx, 3);
    detail::BandState off;
    off.budget = 10;
    Access::commit_exchange_band(off, c, pick, true, 1);
    EXPECT_FALSE(off.active);
    pick.found = false;
    detail::BandState st3;
    st3.enabled = true;
    st3.budget = 10;
    Access::commit_exchange_band(st3, c, pick, true, 1);
    EXPECT_FALSE(st3.active);
}

// Neutrality: where every exchange has one admissible member (or no near-tie) the band changes no
// leaver, so a solve is identical with the option on. (Nondegenerate QPs; ws_exchanges may be 0.)
TEST(ExchangeBand, NondegenerateNeutral) {
    for (int seed = 0; seed < 6; ++seed) {
        const Index n = 4;
        Eigen::MatrixXd M = Eigen::MatrixXd::Zero(n, n);
        for (Index i = 0; i < n; ++i) {
            for (Index j = 0; j < n; ++j) {
                M(i, j) = std::cos(2.0 + seed * 5.0 + 3.0 * i + 7.0 * j);
            }
        }
        const Eigen::MatrixXd Hd = M.transpose() * M + 0.4 * Eigen::MatrixXd::Identity(n, n);
        QpProblem qp = box_qp(Hd, Vec::Zero(n), -1.0, 1.0);
        for (Index i = 0; i < n; ++i) {
            qp.g(i) = 2.5 * std::sin(1.0 + seed + 2.3 * i);
        }
        QpOptions off;
        QpOptions on;
        on.degeneracy_exchange_band = true;
        const QpSolution a =
            QpEngine(off, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{})
                .solve(qp);
        const QpSolution b =
            QpEngine(on, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{})
                .solve(qp);
        EXPECT_EQ(a.status, b.status) << seed;
        EXPECT_TRUE((a.x.array() == b.x.array()).all()) << seed;
        EXPECT_EQ(b.counters.diagnostics.exchange_band_repicks, 0) << seed;
        EXPECT_EQ(a.counters.diagnostics.ws_exchanges, b.counters.diagnostics.ws_exchanges) << seed;
        EXPECT_EQ(a.counters.factorizations, b.counters.factorizations) << seed;
    }
}

// ---------------------------------------------------------------------------------------------
// QPD-P: lazy, index-keyed perturbation of the data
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
    EXPECT_EQ(Access::ratio(f.qp, ws, x, Aix, p, false, c, nullptr).idx, 0);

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
    const auto r = Access::ratio(work, ws, x, Aix, p, false, c, nullptr);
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

// M-P1 killer. A KKT point reached on perturbed data is not classified there: the walk restores and
// resumes first. (The add-site verdicts -- a Farkas certificate or a refusal reached with a shift
// active -- restore through a second site, QpEngine's `add_exit != kNone` arm, which needs an
// infeasible instance whose ratio tests tie; no such hand-derivable instance is in this suite, so
// that site and its stale-certificate reset are reached by the corpus runs only.) min 1/2|x|^2 - x0
// - x1 over the box [0,1]^2 and x0 + x1 <= 2 has the degenerate vertex (1,1) where both upper
// bounds and the row tie at the ratio 1. The bound of x0 has the smallest shift and joins at 1 +
// eps; the answer is the exact vertex, reached after a resume.
TEST(Perturb, TerminalRestores) {
    QpProblem qp;
    qp.H = upper_from(Eigen::MatrixXd::Identity(2, 2));
    qp.g = Vec::Constant(2, -1.0);
    qp.Ae.resize(0, 2);
    qp.be = Vec(0);
    Eigen::MatrixXd A(1, 2);
    A << 1.0, 1.0;
    qp.Ai = A.sparseView();
    qp.bi = Vec::Constant(1, 2.0);
    qp.lower = Vec::Zero(2);
    qp.upper = Vec::Ones(2);

    QpOptions off;
    QpOptions on;
    on.degeneracy_perturbation = true;
    const QpSolution a =
        QpEngine(off, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{})
            .solve(qp);
    const QpSolution b =
        QpEngine(on, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{})
            .solve(qp);
    EXPECT_EQ(a.status, QpStatus::kOptimal);
    EXPECT_EQ(a.counters.diagnostics.perturb_activations, 0);
    EXPECT_EQ(b.status, QpStatus::kOptimal);
    EXPECT_GE(b.counters.diagnostics.perturb_activations, 2);
    EXPECT_GE(b.counters.diagnostics.perturb_resets, 1);
    EXPECT_GE(b.counters.diagnostics.perturb_resumes,
              1); // restored and resumed BEFORE the status was decided
    EXPECT_NEAR(b.x(0), 1.0, 1e-9);
    EXPECT_NEAR(b.x(1), 1.0, 1e-9);
    for (Index i = 0; i < 2; ++i) {
        if (b.bound_state[static_cast<std::size_t>(i)] == BoundState::kAtUpper) {
            EXPECT_EQ(b.x(i), 1.0) << i; // exact pins in the report
        }
    }
}

// M-P4 killer (S5). A coordinate the walk left FREE inside the relaxed margin (outside its exact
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

// ---------------------------------------------------------------------------------------------
// The dump format carries the QPD switches
// ---------------------------------------------------------------------------------------------

// S6. Each of the five QPD options survives write_qp_dump -> load_qp_dump, none leaks into another,
// and a dump of default options carries no QPD token at all (byte-identical to the format before
// they existed: an absent token reads as false).
TEST(QpdDump, OptionsRoundTrip) {
    namespace fs = std::filesystem;
    const fs::path dir =
        fs::temp_directory_path() / ("hven_qpd_dump_rt_" + std::to_string(test_pid()));
    fs::remove_all(dir);
    const QpProblem qp = qpd_closing_scenario();
    const QpSolveOverrides ov;
    const QpCounters counters;
    const Vec x = Vec::Zero(qp.n());
    detail::QpDumpConfig cfg;
    cfg.dir = dir.string();
    cfg.policy = QpDumpPolicy::kAll;
    cfg.solver_id = 4242;
    const detail::QpDumpTag tag;
    const auto write = [&](const QpOptions &o) {
        detail::QpDumpSolve ds;
        ds.qp = &qp;
        ds.opts = &o;
        ds.overrides = &ov;
        ds.counters = &counters;
        ds.x_final = &x;
        return detail::write_qp_dump(cfg, tag, ds);
    };
    const auto flags = [](const QpOptions &o) {
        return std::array<bool, 5>{o.degeneracy_repair_key, o.degeneracy_drop_band,
                                   o.degeneracy_ratio_band, o.degeneracy_exchange_band,
                                   o.degeneracy_perturbation};
    };
    // Every single switch, then all five, then none.
    for (int mask = 0; mask < 32; ++mask) {
        QpOptions o;
        o.degeneracy_repair_key = (mask & 1) != 0;
        o.degeneracy_drop_band = (mask & 2) != 0;
        o.degeneracy_ratio_band = (mask & 4) != 0;
        o.degeneracy_exchange_band = (mask & 8) != 0;
        o.degeneracy_perturbation = (mask & 16) != 0;
        const std::string path = write(o);
        const hven::test_support::QpDump d = hven::test_support::load_qp_dump(path);
        EXPECT_EQ(flags(d.opts), flags(o)) << mask;
        if (mask == 0) {
            for (const char *tok : {"rk=", "db=", "rb=", "eb=", "pt="}) {
                EXPECT_EQ(d.result.find(tok), std::string::npos) << tok << " in " << d.result;
            }
        }
    }
    fs::remove_all(dir);
}

} // namespace
