// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// QPD test scenarios shared by the ordinary suite (test_degeneracy_bands.cpp) and the seam suite
// (seam/test_qpd_walk_seam.cpp): one QP, built in one place, so both read the same solve.

#include <Eigen/Dense>

#include <hven/detail/qp/qp_problem.h>
#include <hven/qp/qp_types.h>

namespace hven::test_support {

inline SpMatRM qpd_upper_from(const Eigen::MatrixXd &full) {
    return Eigen::MatrixXd(full.triangularView<Eigen::Upper>()).sparseView();
}

/// The engine-level closing re-pick. n = 3; x1 and x2 are unbounded; the equality x0 + 1e-5 x1 = 0
/// is the working row of x0's column; x2 is in no row (g2 = -1 keeps the face after the pin from
/// being a vertex). The first pass steps along p = (-1e-5, 1, 1) / (1 + 1e-10) in (x0, x1) and 1 in
/// x2; row 0 (a = (-1, -1e-6, 0), pivot ~9e-6) is the first pass's blocker at alpha_min = 0.5 (1 +
/// 1e-10), and the lower bound of x0 -- 1e-13 deeper, pivot |p0| ~ 1e-5 -- is the band's (delta_0 =
/// kappa_H * ftol * colcap_0 = 1.58e-13 >= 1e-13). The pin displaces x0 by 1e-13 and leaves the
/// equality's residual -1e-13. Hand-derived: pass 1 re-picks and flags (the equality is tracked;
/// one budget unit), and its own moving step is the first closing pass; pass 2 is the first flagged
/// pass (one budget unit), its EQP closes the residual (x1 moves 1e-8) while x2 moves 0.5 to its
/// minimiser, no row blocks (row 0's rate is -1e-14), so it completes with alpha = 1 (the second
/// closing pass) and the full step clears the flag; pass 3 is the KKT point (zero motion; the pin's
/// multiplier ~5e4 > 0). Budget 2(n + mi) = 8: consumed 2.
///
/// The third variable is load-bearing. With x2 absent, the pin and the equality make pass 2's face
/// a vertex: its free block is empty, hence stationary, and the 1e-13 residual is not structural (a
/// band re-pick's residual is at most kappa_H * ftol * scale, I-1a.3, far inside row_tolerance), so
/// the walk's KKT-point test (its stationary-on-working-set disjunct) accepts the point without a
/// step: no closing pass runs and the flag is never cleared by an event.
inline hven::detail::QpProblem qpd_closing_scenario() {
    hven::detail::QpProblem qp;
    qp.H = qpd_upper_from(Eigen::MatrixXd::Identity(3, 3));
    qp.g = Vec(3);
    qp.g << 0.0, -1.0, -1.0;
    Eigen::MatrixXd E(1, 3);
    E << 1.0, 1e-5, 0.0;
    qp.Ae = E.sparseView();
    qp.be = Vec::Zero(1);
    Eigen::MatrixXd A(1, 3);
    A << -1.0, -1e-6, 0.0;
    qp.Ai = A.sparseView();
    qp.bi = Vec::Constant(1, 4.5e-6);
    qp.lower = Vec(3);
    qp.lower << -(5e-6 + 1e-13), -1e30, -1e30;
    qp.upper = Vec(3);
    qp.upper << 1.0, 1e30, 1e30;
    return qp;
}

inline QpOptions qpd_closing_options(bool band) {
    QpOptions o;
    o.primal_regularization = 0.0;
    o.dual_regularization = 0.0;
    o.degeneracy_ratio_band = band;
    return o;
}

/// Fills a QP with no equality rows from dense data (H upper triangle taken; +-1e30 bounds absent).
inline hven::detail::QpProblem qpd_dense_qp(const Eigen::MatrixXd &H, const Vec &g,
                                            const Eigen::MatrixXd &A, const Vec &b, const Vec &lo,
                                            const Vec &up) {
    hven::detail::QpProblem qp;
    qp.H = qpd_upper_from(H);
    qp.g = g;
    qp.Ae.resize(0, H.rows());
    qp.be = Vec(0);
    qp.Ai = A.sparseView();
    qp.bi = b;
    qp.lower = lo;
    qp.upper = up;
    return qp;
}

/// THE REFUSED-BLOCKER RESTORE'S CLOSING COMMIT (design v3.1 2.1.4 with C618's B1: the restore
/// commits the sequence's FIRST blocker, whose ratio-test note a later pass-over decision must not
/// displace). n = 6, mi = 5, cold start, R1a on. Found by a seeded random search over small
/// degenerate QPs (scratch, never committed: seed 161890 of 200k; 1 hit) and kept verbatim.
///
/// The closing re-pick, by hand. Row 0 is 2 x1 <= 3e-13 and x1 has the upper bound 0: the same
/// constraint twice, the row 1.5e-13 looser. At an iterate with x1 = 0 moving up (p1 > 0) the bound
/// has slack 0 and ratio 0 (the first pass's pick, j_min); the row has slack 3e-13 -> rho = 3e-13
/// <= delta_0 = kappa_H ftol max(1, |b|, ||a||_1 ||x||inf) (>= 3.16e-13), so it is in the near-tie
/// set. Both pivots are p1 (the row's rate 2 p1 over ||a||_2 = 2; the bound's |p1|): the pivot band
/// holds both and the fixed key (rows before bounds) picks the ROW, a re-pick whose residual 3e-13
/// exceeds its rounding floor phi(3e-13, 0) = 16 eps 3e-13 ~ 1e-27: a closing re-pick tracking row
/// 0.
///
/// The walk as the seam records show it (minor: action): 0-2 zero-motion bound adds; 3 add of
/// row 0 by that re-pick, ending FLAGGED (closing commit 1); 4 border retreat; 5 dead-end rank
/// repair (releases row 0, the only release that lets row 0 block again at this point); 6 add of
/// the bound x1 (zero motion), ending unflagged (row 0 left W: pruned); 7 a second rank repair; 8
/// add of row 0 at zero motion, ending FLAGGED; 9 a flagged blocked step; 10 the full step that
/// clears the flag; then drops and adds to kOptimal at 18 minors. The solve's counters say what the
/// records cannot: dep_known_dependent_refusals 3, rank_repair_misses 1, dep_refused_exchanges 1
/// (the only route by which a refused row joins W) and band_closing_repicks 2 (passes 3 and 8). So
/// pass 8's add of row 0 is THE REFUSED-BLOCKER EXCHANGE restoring row 0 at its own zero-motion
/// step, and its commit is closing because it finds the ratio test's note for row 0 although the
/// pass-over decided later blockers after it (B1). Which pass carries each of the 3 refusals is not
/// recorded; the refused exchange can only follow a refusal on its own pass.
inline hven::detail::QpProblem qpd_refused_closing_scenario() {
    Eigen::MatrixXd H(6, 6);
    H << 0.11, -0.10000000000000001, 0, 0, 0, -0.10000000000000001, //
        0, 0.10000100000000001, 0, 0, 0, 0.10000000000000001,       //
        0, 0, 0.01, 0, 0, 0,                                        //
        0, 0, 0, 0.01, 0, 0,                                        //
        0, 0, 0, 0, 1, 0,                                           //
        0, 0, 0, 0, 0, 0.10000100000000001;
    Vec g(6);
    g << -2.38685642290775, 2.3197424418934158, -0.12432260893166641, -0.015293261876462861,
        10.022424696477589, 2.3047074558520801;
    Eigen::MatrixXd A(5, 6);
    A << 0, 2, 0, 0, 0, 0,                  //
        0, 0, -2, -2, 0, 2,                 //
        -2, 2, 2, 0, 0, 0,                  //
        -4, 4.0000999999999998, 4, 0, 0, 0, //
        2, 1, 2, 2, 2, 0;
    Vec b(5);
    b << 2.9999999999999998e-13, 8.0000000000003002, -3.9999999999999001, -8, -6;
    Vec lo(6);
    lo << -1e30, -3, -3, -1e30, -2, 1;
    Vec up(6);
    up << 1e30, 0, -1, -2, 1, 2;
    return qpd_dense_qp(H, g, A, b, lo, up);
}

/// THE LIFETIME BUDGET EXHAUSTED IN THE ENGINE (design v3.1 2.1.4). n = 3, mi = 9: kBandBudget =
/// 2 (n + mi) = 24. Cold start, R1a on, border algebra. Found by the same scratch search (seed
/// 23513; 8 exhausting solves of 800k) and kept verbatim. Row 4 is -3e-6 x0 <= 1e-13: a tiny row
/// 1e-13 off the point. Each time it blocks it is re-picked over a zero-ratio candidate with that
/// residual (closing), and the dead-end rank repair releases it again at the same point -- a
/// zero-motion add / release cycle that only the lifetime bound ends.
///
/// The ledger under QPD-A2 (point memory per point), from the records: pass 3 is closing commit 1
/// (row 4; flag on) and its flagged step moves (dx 3e-9 > step_tol), as do passes 5 and 7 -- each
/// clears the point memory. Passes 4-10 enter flagged with a tracked member in W (7 units); the
/// zero-motion cycle then alternates a rank repair (passes 11, 13, ..., 23: each enters flagged, 7
/// units, and releases row 4) with the re-add of row 4 (passes 12, ..., 24: the top prune clears the
/// flag for free, the add is a new closing commit). Closing commits: row 4 at passes 3, 7, 12, 14,
/// 16, 18, 20, 22 and (inferred from the counter, the add that keeps the flag across pass 7's top)
/// row 0 at pass 5: 9 units. 14 + 9 = 23, so the 24th unit is pass 24's own commit of row 4 -- it
/// exhausts the budget instead of flagging: pass 24 ends UNFLAGGED with band_budget_exhausted = 1,
/// and every later pick is production's. (Under v3.1's suppression the cycle ran at 9-19: 16 + 7.)
/// The walk ends kNumericalError (as it does with R1a off).
inline hven::detail::QpProblem qpd_exhaustion_scenario() {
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
    return qpd_dense_qp(H, g, A, b, lo, up);
}

/// QPD-A2's exchange lock (killer of M-A2-2): a flagged pass that MOVES and meets a dependent
/// blocker reads the exchange lock as `moves` -- off -- so its exchange may release a member that
/// entered at the previous point. n = 4, me = 2, mi = 8. Found by the seeded random search of the
/// S-1 killers (generator seed 13578; data copied bit-exact): with the band on (ratio band, either
/// exchange band, either working-set algebra) the walk reaches kOptimal in 3 minors with one closing
/// re-pick; with the lock restored to `moves && !band.active` the same walk ends kNumericalError.
/// MEASURED (a snapshot characterization), not hand-derived.
inline hven::detail::QpProblem qpd_moving_lock_scenario() {
    hven::detail::QpProblem qp;
    Eigen::MatrixXd H = Eigen::MatrixXd::Zero(4, 4);
    H.diagonal() << 0x1p+0, 0x1.47ae147ae147bp-7, 0x1p+0, 0x1.a36e2eb1c432dp-14;
    qp.H = qpd_upper_from(H);
    qp.g = Vec(4);
    qp.g << 0x1.a80a7353990f2p+3, -0x1.7f3110129f313p-3, -0x1.4fe0b0c17f7aap+2, -0x1.5c39a491b0516p-5;
    Eigen::MatrixXd E(2, 4);
    E << -1, 1, 2, -1, //
        0, 0, 1, 2;
    qp.Ae = E.sparseView();
    qp.be = Vec(2);
    qp.be << 0x1.cp+2, 0x1p+2;
    Eigen::MatrixXd A(8, 4);
    A << 0, -2, 1, 2,                                                                       //
        0, 0, 0, -1,                                                                        //
        1, 0, 0, 2,                                                                         //
        0, 0, 0x1.00003254e6e22p+0, 1,                                                      //
        0, 2, -2, 0,                                                                        //
        -0x1.0624dd2f1a9fcp-10, 0x1.0624dd2f1a9fcp-10, 0x1.0624dd2f1a9fcp-9, -0x1.0624dd2f1a9fcp-10, //
        0, 0, 2, 0,                                                                         //
        -0x1.0624dd2f1a9fcp-10, 0x1.0624dd2f1a9fcp-10, 0x1.0624dd2f1a9fcp-9, -0x1.0624dd2f1a9fcp-10;
    qp.Ai = A.sparseView();
    qp.bi = Vec(8);
    qp.bi << 0x1.51c51ce3718e1p-42, -0x1p+0, 0x1.faa7ab552a552p-41, 0x1.80003254e6e22p+1,
        0x1.51c51ce3718e1p-40, 0x1.cac0831388113p-8, 0x1.00000000002a4p+2, 0x1.cac083126e979p-8;
    qp.lower = Vec(4);
    qp.lower << -0x1p+1, 0x0p+0, -0x1p+0, -1e30;
    qp.upper = Vec(4);
    qp.upper << -0x1.ffffffffffe3ep+0, 0x1p+2, 0x1p+1, 0x1p+2;
    return qp;
}

/// QPD-A2's per-point memory (killer of M-A2-1 on the solve's exit): a member released at one
/// point must not count as released at the next after a flagged pass moved. n = 4, me = 1, mi = 3.
/// Found by the same seeded search (seed 24816; data bit-exact): with the band on the walk reaches
/// kOptimal in 6 minors with one closing re-pick and no zero-motion exhaustion; with the point
/// memory kept through flagged moving steps (v3.1's suppression) it ends kNumericalError on a
/// zero-motion exhaustion in 4 minors -- the stale-lock failure of design section 2.1. MEASURED.
inline hven::detail::QpProblem qpd_stale_memory_scenario() {
    hven::detail::QpProblem qp;
    Eigen::MatrixXd H = Eigen::MatrixXd::Zero(4, 4);
    H.diagonal() << 0x1.47ae147ae147bp-7, 0x1p+0, 0x1.0c6f7a0b5ed8dp-20, 0x1p+0;
    qp.H = qpd_upper_from(H);
    qp.g = Vec(4);
    qp.g << 0x1.2f7236a7f3f61p-3, -0x1.2bb8b2e663a7ep+4, 0x1.b948406a50d0bp-6, -0x1.c79bcdf9a12b3p+0;
    Eigen::MatrixXd E(1, 4);
    E << 0, 2, 0, 1;
    qp.Ae = E.sparseView();
    qp.be = Vec::Constant(1, 0x1.4p+2);
    Eigen::MatrixXd A(3, 4);
    A << 0, -2, -2, 0, //
        -1, 0, 1, 0,   //
        -0x1.00068db8bac71p+0, -2, -1, 0;
    qp.Ai = A.sparseView();
    qp.bi = Vec(3);
    qp.bi << 0x0p+0, 0x0p+0, 0x1.a36e2edbf8e8dp-13;
    qp.lower = Vec(4);
    qp.lower << -0x1p+1, -1e30, -1e30, -0x1p+0;
    qp.upper = Vec(4);
    qp.upper << 0x1p+0, 0x1p+2, -0x1.ffffffffffe3ep+0, 0x1p+0;
    return qp;
}

/// KNOWN GAP (design rider N2, open risk 9): a free band re-pick of a BOUND released at this point
/// (a bound released at zero motion has slack 0 exactly, so its re-pick there is always an exact
/// tie and no data twin exists). n = 4, me = 0, mi = 6. Found by the seeded random search of the
/// S-1 generator (seed 77529; data copied bit-exact). With the band on (ratio band, either exchange
/// band, either working-set algebra) the walk spends the eight rank repairs and ends
/// kNumericalError; with the band off it reaches kOptimal. MEASURED (a snapshot characterization),
/// not hand-derived: the regression target for the band-level legs, not an accepted behaviour.
inline hven::detail::QpProblem qpd_known_gap_bound_repick_scenario() {
    hven::detail::QpProblem qp;
    Eigen::MatrixXd H = Eigen::MatrixXd::Zero(4, 4);
    H.diagonal() << 0x1p+0, 0x1.c28f5c28f5c29p-4, 0x1p+0, 0x1p+0;
    qp.H = qpd_upper_from(H);
    qp.g = Vec(4);
    qp.g << -0x1.933b81c2802b1p+0, -0x1.532c014556cf5p-1, -0x1.05869af69cd6fp+4, 0x1.270eb3bf85bf4p+4;
    qp.Ae.resize(0, 4);
    qp.be = Vec(0);
    Eigen::MatrixXd A(6, 4);
    A << 0, -2, 2, -2,                                 //
        0, 0, 0, 1,                                    //
        2, 1, -1, -1,                                  //
        0x1.000053e2d6239p+1, -1, 1, -0x1.8p+1,       //
        0, 0, 0, 1,                                    //
        0, 0, 0x1.4f8b588e368f1p-17, 2;
    qp.Ai = A.sparseView();
    qp.bi = Vec(6);
    qp.bi << 0x1.0000000000071p+2, -0x1.fffffffffee68p+0, 0x0p+0, 0x1.ffffac1d29dc7p+1,
        -0x1.ffffffffffe3ep+0, -0x1.000029f16b11cp+2;
    qp.lower = Vec(4);
    qp.lower << -0x1p+1, -0x1.8p+1, -0x1p+0, -1e30;
    qp.upper = Vec(4);
    qp.upper << 0x1p+0, -0x1.ffffffffffc7bp-1, 0x0p+0, 0x0p+0;
    return qp;
}

/// THE ZERO-MOTION CAP's sizing (design rider N4, section 2.5): at one point the dead-end rank repair
/// re-releases members already released (and re-entered) there, so the point's releases and
/// re-entries exceed v3.1's cap 2 (n + mi) by repair re-releases alone. n = 5, me = 2, mi = 5. Found by
/// the seeded random search of the S-1 generator (seed 4718; data copied bit-exact). With the band on
/// the point's events reach 21 = 2 (n + mi) + 1 with eight repair re-releases: under the old cap the
/// walk ended there (zero_motion_cap_hits 1); under the derived cap 2 (n + mi + re-releases) it runs to
/// the dead end after the eighth repair (kNumericalError, one dependent-blocker termination). MEASURED
/// (a snapshot characterization), not hand-derived.
inline hven::detail::QpProblem qpd_cap_repair_rerelease_scenario() {
    hven::detail::QpProblem qp;
    Eigen::MatrixXd H(5, 5);
    H << 0x1.c28f5c28f5c29p-4, -0x1.999999999999ap-4, 0, -0x1.999999999999ap-4, -0x1.999999999999ap-4, //
        0, 0x1.199999999999ap+0, 0, 0x1.999999999999ap-4, 0x1.999999999999ap-4,                        //
        0, 0, 0x1p+0, 0, 0,                                                                            //
        0, 0, 0, 0x1.c28f5c28f5c29p-4, 0x1.999999999999ap-4,                                           //
        0, 0, 0, 0, 0x1.c28f5c28f5c29p-4;
    qp.H = H.sparseView(); // upper triangle, as stored by the generator
    qp.g = Vec(5);
    qp.g << 0x1.76095e07abd7bp+1, -0x1.f6930b8461024p+2, -0x1.22e69425caeabp+4, -0x1.575bd5a5d7df9p+1,
        -0x1.79a9869a2f39ep+1;
    Eigen::MatrixXd E(2, 5);
    E << -2, 2, 0, 0, -2, //
        -2, 0, 0, 0, 2;
    qp.Ae = E.sparseView();
    qp.be = Vec(2);
    qp.be << 0x0p+0, -0x1.8p+2;
    Eigen::MatrixXd A(5, 5);
    A << 0, -2, 0, 0, -2,                       //
        -8, 2, 0, 0, 4,                         //
        0, -2, 0, -1, 0,                        //
        0, -4, 0x1.4f8b588e368f1p-17, 0, -4,    //
        0, 0, -2, 0, 0;
    qp.Ai = A.sparseView();
    qp.bi = Vec(5);
    qp.bi << 0x1.51c51ce3718e1p-42, -0x1.2p+4, -0x1.fffffffff9672p-1, 0x1.4f8b588e4p-16, -0x1p+2;
    qp.lower = Vec(5);
    qp.lower << 0x0p+0, 0x1p+0, 0x1p+1, -0x1.8p+1, -1e30;
    qp.upper = Vec(5);
    qp.upper << 0x1.00000000000e1p+1, 0x1p+1, 0x1.8p+1, 1e30, -0x1p+0;
    return qp;
}

/// The rank repair's budget is PER SOLVE (kRankRepairBudget = 8), not per point (design rider N5,
/// killer of M-R1-2): the walk repairs at more than one point and spends all eight. n = 3, me = 1,
/// mi = 7. Found by the seeded random search (seed 114121; data copied bit-exact): with the band on the
/// walk ends kNumericalError after eight repairs; a budget reset at each moving step's clear spends a
/// ninth. MEASURED (a snapshot characterization), not hand-derived.
inline hven::detail::QpProblem qpd_repair_budget_scenario() {
    hven::detail::QpProblem qp;
    Eigen::MatrixXd H = Eigen::MatrixXd::Zero(3, 3);
    H.diagonal() << 0x1p+0, 0x1.0c6f7a0b5ed8dp-20, 0x1.0c6f7a0b5ed8dp-20;
    qp.H = H.sparseView();
    qp.g = Vec(3);
    qp.g << -0x1.382fd7b0ae6c4p+4, -0x1.918d0988f8038p-7, 0x1.df12205731fabp-6;
    Eigen::MatrixXd E(1, 3);
    E << -1, 0, -1;
    qp.Ae = E.sparseView();
    qp.be = Vec::Constant(1, -0x1p+1);
    Eigen::MatrixXd A(7, 3);
    A << 0, 2, 2,                                     //
        -2, 0, 0,                                     //
        -2, 0, -0x1.fff972474538fp+0,                 //
        1, 0, 0,                                      //
        -0x1.0624dd2f1a9fcp-9, 0, 0,                  //
        -0x1.0624dd2f1a9fcp-9, 0, 0,                  //
        0, 0x1.0624dd2f1a9fcp-9, 0x1.0624dd2f1a9fcp-9;
    qp.Ai = A.sparseView();
    qp.bi = Vec(7);
    qp.bi << 0x1p+3, 0x1.c25c268497682p-44, -0x1.fff972474538fp+1, 0x1.51c51ce3718e1p-42, 0x0p+0,
        0x1.51c51ce3718e1p-42, 0x1.0624dd2f44d86p-7;
    qp.lower = Vec(3);
    qp.lower << -0x1p+0, -1e30, 0x1p+0;
    qp.upper = Vec(3);
    qp.upper << 0x1p+0, 1e30, 0x1.8p+1;
    return qp;
}

} // namespace hven::test_support
