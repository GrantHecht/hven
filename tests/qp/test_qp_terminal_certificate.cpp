// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_qp_terminal_certificate.cpp -- THE TERMINAL CERTIFICATE (detail/qp/walk/
// terminal_certificate.h; docs/notes/2026-12-qp-terminal-certificate.md). Each check and each
// reason code on small hand-built QPs, one fixture per false-optimum mechanism the note's
// diagnosis found (zero-motion shortcut on a strongly curved face; gray row; complementarity;
// saddle under a suspect inertia verdict; bound multipliers priced at the wrong point), and the
// walk's own exits: the reading is taken at every kOptimal exit and changes nothing.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <random>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/low_rank_hessian.h>
#include <hven/detail/qp/qp_dump_writer.h>
#include <hven/detail/qp/walk/terminal_certificate.h>
#include <hven/detail/qp/walk/walk_engine.h>

using namespace hven;
using namespace hven::detail;
using hven::Index;
using hven::Vec;
using R = QpCertificateRefusal;

namespace {

SpMatRM upper_of(const Eigen::MatrixXd &H) {
    return Eigen::MatrixXd(H.triangularView<Eigen::Upper>()).sparseView();
}

QpProblem make_qp(const Eigen::MatrixXd &H, const Vec &g, const Eigen::MatrixXd &Ae, const Vec &be,
                  const Eigen::MatrixXd &Ai, const Vec &bi, const Vec &lo, const Vec &up) {
    QpProblem qp;
    qp.H = upper_of(H);
    qp.g = g;
    qp.Ae = Ae.sparseView();
    qp.Ae.resize(Ae.rows(), H.rows());
    qp.Ae = Ae.sparseView();
    qp.be = be;
    qp.Ai = Ai.sparseView();
    qp.bi = bi;
    qp.lower = lo;
    qp.upper = up;
    return qp;
}

Vec v(std::initializer_list<double> xs) {
    Vec out(static_cast<Index>(xs.size()));
    Index i = 0;
    for (double x : xs) {
        out(i++) = x;
    }
    return out;
}

Eigen::MatrixXd none(Index n) { return Eigen::MatrixXd(0, n); }

const double kInf = std::numeric_limits<double>::infinity();

TerminalCertificate read(const QpProblem &qp, const WorkingSet &ws, const Vec &x, const Vec &le,
                         const Vec &li, const Vec &z, bool trusted = true, double cap = kInf,
                         const QpOptions &opts = QpOptions{}, Vec *zr = nullptr) {
    return terminal_certificate(qp, ws, x, le, li, z, opts, cap, -1, trusted, zr);
}

// min 1/2 (x0^2 + x1^2) - x0 - x1  s.t.  x0 + x1 = 1, x0 <= 0.75, 0 <= x <= 10:
// x* = (0.5, 0.5), lambda_e = 0.5 (H x + g + Ae' le = 0), nothing else active.
QpProblem convex_qp() {
    Eigen::MatrixXd H = Eigen::MatrixXd::Identity(2, 2);
    Eigen::MatrixXd Ae(1, 2);
    Ae << 1.0, 1.0;
    Eigen::MatrixXd Ai(1, 2);
    Ai << 1.0, 0.0;
    return make_qp(H, v({-1.0, -1.0}), Ae, v({1.0}), Ai, v({0.75}), v({0.0, 0.0}), v({10.0, 10.0}));
}

} // namespace

TEST(QpTerminalCertificate, ExactKktPointHolds) {
    const QpProblem qp = convex_qp();
    const WorkingSet ws(2, 1);
    const auto c = read(qp, ws, v({0.5, 0.5}), v({0.5}), v({0.0}), v({0.0, 0.0}));
    EXPECT_TRUE(c.read);
    EXPECT_TRUE(c.holds);
    EXPECT_EQ(c.reason, R::kNone);
    EXPECT_EQ(c.row, 0.0);
    EXPECT_EQ(c.bound, 0.0);
    EXPECT_LE(c.stationarity, 1e-15);
    EXPECT_EQ(c.sign, 0.0);
    EXPECT_EQ(c.complementarity, 0.0);
    EXPECT_FALSE(c.nonconvex);
    EXPECT_EQ(c.weakly_active, 0);
    EXPECT_STREQ(certificate_refusal_name(c.reason), "none");
}

TEST(QpTerminalCertificate, StructuralRowNamesRowStructural) {
    const QpProblem qp = convex_qp();
    const WorkingSet ws(2, 1);
    // Off the equality row by 1e-3 (far past the structural margin); priced to stay stationary.
    const Vec x = v({0.5005, 0.5005});
    const auto c = read(qp, ws, x, v({0.4995}), v({0.0}), v({0.0, 0.0}));
    EXPECT_EQ(c.reason, R::kRowStructural);
    EXPECT_NEAR(c.row, 1e-3 / 1.001, 1e-9);
}

// MECHANISM 2 (LEWISPOL, ALLINITC, STEENBRG, MSS2): a row violated past tau_P but inside the
// structural margin, which a priced row's regularization footprint mu |lambda| widens to
// 1e-5 s_j. The walk certified these "gray"; the certificate reads them, with no allowance.
TEST(QpTerminalCertificate, GrayRowInsideFootprintNamesRowGray) {
    const QpProblem qp = convex_qp();
    const WorkingSet ws(2, 1);
    QpOptions opts;
    // row scale s = max(1, |b| = 1, ||a||_1 ||x||inf ~ 1) = 1.000...; violation 7.7e-6 s.
    const double d = 7.7e-6;
    const Vec x = v({0.5 + 0.5 * d, 0.5 + 0.5 * d});
    // lambda_e = 1e3: mu |lambda| = 1e-5 caps at 1e-6 s, margin 1e-5 s > 7.7e-6.
    // Stationarity: H x + g + lambda_e = (-0.5 + 0.5d + 1e3) -- so z/pricing do not matter here,
    // P comes first.
    const auto c = read(qp, ws, x, v({1e3}), v({0.0}), v({0.0, 0.0}), true, kInf, opts);
    EXPECT_EQ(c.reason, R::kRowGray);
    // With a small multiplier the same violation is past the margin: structural.
    const auto c2 = read(qp, ws, x, v({0.5}), v({0.0}), v({0.0, 0.0}), true, kInf, opts);
    EXPECT_EQ(c2.reason, R::kRowStructural);
    // Below tau_P = 10 feas_tol = 1e-8 relative: passes P.
    const double e = 5e-9;
    const auto c3 = read(qp, ws, v({0.5 + 0.5 * e, 0.5 + 0.5 * e}), v({0.5 - 0.5 * e}), v({0.0}),
                         v({0.0, 0.0}), true, kInf, opts);
    EXPECT_TRUE(c3.holds) << certificate_refusal_name(c3.reason);
}

TEST(QpTerminalCertificate, BoundViolationNamesBound) {
    const QpProblem qp = convex_qp();
    const WorkingSet ws(2, 1);
    // x0 below its lower bound 0 by 1e-6 (rows satisfied: x0 + x1 = 1, x0 <= 0.75).
    const auto c = read(qp, ws, v({-1e-6, 1.0 + 1e-6}), v({0.0}), v({0.0}), v({0.0, 0.0}));
    EXPECT_EQ(c.reason, R::kBound);
    EXPECT_NEAR(c.bound, 1e-6 / (1.0 + 1e-6), 1e-12);
}

TEST(QpTerminalCertificate, StructuralRowOutranksBoundOutranksGray) {
    const QpProblem qp = convex_qp();
    const WorkingSet ws(2, 1);
    // A bound off by 1e-6 and the equality row off by ~2e-6 with a large multiplier (gray):
    // the bound is named; with a small multiplier the row is structural and named first.
    const Vec x = v({-1e-6, 1.0 + 3e-6});
    EXPECT_EQ(read(qp, ws, x, v({1e3}), v({0.0}), v({0.0, 0.0})).reason, R::kBound);
    EXPECT_EQ(read(qp, ws, x, v({0.0}), v({0.0}), v({0.0, 0.0})).reason, R::kRowStructural);
}

// B4: the row-accuracy cap is read over ALL rows, a non-working inequality included, and is
// a condition of the certificate (not only a polish trigger). Its floor is the rounding level.
TEST(QpTerminalCertificate, RowAccuracyCapReadsEveryRow) {
    const QpProblem qp = convex_qp();
    const WorkingSet ws(2, 1); // the inequality row x0 <= 0.75 is NOT working
    // x0 = 0.75 + 4e-9: the inequality is violated by 4e-9 (inside tau_P = 1e-8), x on the
    // equality row; priced exactly.
    const Vec x = v({0.75 + 4e-9, 0.25 - 4e-9});
    const Vec le = v({-(x(0) - 1.0)});
    const Vec zr = Vec::Zero(2);
    // stationarity: col0: x0 - 1 + le = 0; col1: x1 - 1 + le = x1 - x0 ~ -0.5: not stationary,
    // so price the row so col1 balances and read only P/H against a loose cap and a tight one.
    const auto loose = read(qp, ws, x, le, v({0.0}), zr, true, 1e-6);
    EXPECT_NEAR(loose.cap_residual, 4e-9, 1e-15);
    EXPECT_NE(loose.reason, R::kRowAccuracyCap);
    const auto tight = read(qp, ws, x, le, v({0.0}), zr, true, 1e-9);
    EXPECT_EQ(tight.reason, R::kRowAccuracyCap);
    // A cap of 0 at an exactly feasible point reads the rounding floor: not refused on H.
    const auto zero = read(qp, ws, v({0.5, 0.5}), v({0.5}), v({0.0}), zr, true, 0.0);
    EXPECT_TRUE(zero.holds);
    EXPECT_GE(zero.cap_floor, 0.0);
}

TEST(QpTerminalCertificate, WrongSignedMultiplierNamesSign) {
    // min 1/2 x^2 + x s.t. x >= 0 written as -x <= 0: x* = 0, lambda = 1.
    Eigen::MatrixXd H = Eigen::MatrixXd::Identity(1, 1);
    Eigen::MatrixXd Ai(1, 1);
    Ai << -1.0;
    const QpProblem qp = make_qp(H, v({1.0}), none(1), Vec(0), Ai, v({0.0}), v({-kInf}), v({kInf}));
    WorkingSet ws(1, 1);
    ws.add_ineq(0);
    EXPECT_TRUE(read(qp, ws, v({0.0}), Vec(0), v({1.0}), v({0.0})).holds);
    // The objective flipped (g = -1): the row's multiplier is -1 -- stationary but wrong-signed.
    QpProblem flip = qp;
    flip.g = v({-1.0});
    const auto c = read(flip, ws, v({0.0}), Vec(0), v({-1.0}), v({0.0}));
    EXPECT_EQ(c.reason, R::kSign);
    EXPECT_NEAR(c.sign, 1.0, 1e-15);
}

TEST(QpTerminalCertificate, BoundMultiplierSignIsReadAgainstItsSide) {
    // min 1/2 x^2 - x on [0, 0.5]: x* = 0.5 at the upper bound, z = (x - 1) = -0.5 (<= 0 ok).
    Eigen::MatrixXd H = Eigen::MatrixXd::Identity(1, 1);
    const QpProblem qp =
        make_qp(H, v({-1.0}), none(1), Vec(0), none(1), Vec(0), v({0.0}), v({0.5}));
    WorkingSet ws(1, 0);
    ws.bound_state()[0] = BoundState::kAtUpper;
    const auto ok = read(qp, ws, v({0.5}), Vec(0), Vec(0), v({0.0}));
    EXPECT_TRUE(ok.holds) << certificate_refusal_name(ok.reason);
    // Pinned at the LOWER bound instead (x = 0): z = -1 is wrong-signed there.
    ws.bound_state()[0] = BoundState::kAtLower;
    const auto bad = read(qp, ws, v({0.0}), Vec(0), Vec(0), v({0.0}));
    EXPECT_EQ(bad.reason, R::kSign);
    // A fixed column is unsigned.
    QpProblem fixed = qp;
    fixed.upper = v({0.0});
    ws.bound_state()[0] = BoundState::kFixed;
    EXPECT_TRUE(read(fixed, ws, v({0.0}), Vec(0), Vec(0), v({0.0})).holds);
}

// MECHANISM 1 (CRESC50): THE ZERO-MOTION SHORTCUT ON A STRONGLY CURVED FACE. The walk's
// zero-motion disjunct certifies when the EQP step is under step_tol, and never reads
// stationarity. With a reduced curvature of 1e4, a reduced gradient of 1e-5 moves x by 1e-9:
// "no motion", yet the exported multipliers do not price the gradient. The certificate reads
// stationarity on every column and refuses.
TEST(QpTerminalCertificate, ZeroMotionResidualPastTauIsRefused) {
    // CRESC50's shape: one degree of freedom with reduced curvature 1e4, the gradient scale of
    // order 1, a reduced gradient of 1e-5: the step is 1e-9 (no motion), stationarity 1e-5.
    Eigen::MatrixXd H(1, 1);
    H << 1e4;
    const QpProblem qp =
        make_qp(H, v({-1e-5}), none(1), Vec(0), none(1), Vec(0), v({-1.0}), v({1.0}));
    const WorkingSet ws(1, 0);
    const QpOptions opts;
    const Vec x = v({0.0});
    ASSERT_LE(1e-5 / 1e4, qp_no_motion_tol(opts.feasibility_tol, 0.0));
    const auto c = read(qp, ws, x, Vec(0), Vec(0), v({0.0}), true, kInf, opts);
    EXPECT_EQ(c.reason, R::kStationarity);
    EXPECT_NEAR(c.stationarity, 1e-5, 1e-15);
}

// The stationarity scale is the DATA scale: a huge multiplier term does not widen the test. An
// equality row x0 = 0.5 priced L and the inequality x0 >= 0.5 priced L cancel on column 0, so
// the walk's scale max(..., ||Ae'le||, ||Ai'li||) is L = 1e8 while the data's is 1; a residual
// of 1e-6 on column 1 is 1e-14 of the walk's scale and 1e-6 of the data's.
TEST(QpTerminalCertificate, StationarityScaleLeavesMultipliersOut) {
    const double big = 1e8;
    Eigen::MatrixXd Ae(1, 2);
    Ae << 1.0, 0.0;
    Eigen::MatrixXd Ai(1, 2);
    Ai << -1.0, 0.0;
    const QpProblem qp = make_qp(Eigen::MatrixXd::Identity(2, 2), v({-0.5, -0.5 + 1e-6}), Ae,
                                 v({0.5}), Ai, v({-0.5}), v({-10.0, -10.0}), v({10.0, 10.0}));
    WorkingSet ws(2, 1);
    ws.add_ineq(0);
    const auto c = read(qp, ws, v({0.5, 0.5}), v({big}), v({big}), v({0.0, 0.0}));
    EXPECT_EQ(c.reason, R::kStationarity);
    EXPECT_NEAR(c.stationarity, 1e-6, 1e-12);
}

// v0.2.1 K1 (MSS1, quasi-Newton majors 16-30): the rounding floor is excused only up to the data
// scale. The rows x0 + x1 = 0 and (1 + 2^-52) x0 + x1 = 0 priced +L and -L nearly cancel: x = 0 is
// feasible, and the computed residual on column 0 is g0 - L 2^-52 = -2.2e9 at L = 1e25 -- far
// beyond the data scale 1 -- while the floor c u sum|terms| is 8.9e9. Before the cap that floor
// excused the residual and the certificate held.
TEST(QpTerminalCertificate, HugeMultipliersDoNotExcuseAResidual) {
    const double big = 1e25;
    Eigen::MatrixXd Ae(2, 2);
    Ae << 1.0, 1.0, 1.0 + std::ldexp(1.0, -52), 1.0;
    const QpProblem qp = make_qp(Eigen::MatrixXd::Identity(2, 2), v({1.0, -1.0}), Ae, v({0.0, 0.0}),
                                 none(2), Vec(0), v({-10.0, -10.0}), v({10.0, 10.0}));
    const WorkingSet ws(2, 0);
    const auto c = read(qp, ws, v({0.0, 0.0}), v({big, -big}), Vec(0), v({0.0, 0.0}));
    EXPECT_FALSE(c.holds);
    EXPECT_EQ(c.reason, R::kStationarity);
    // |r_0| = 2.2e9 less the capped floor (the data scale, 1), over the data scale.
    EXPECT_GT(c.stationarity, 1e9);
    // Cancelling multipliers whose floor stays below the data scale are still excused: the same
    // rows priced +-1e8 leave a rounding-level residual on column 0 and hold.
    Eigen::MatrixXd Ae1(2, 2);
    Ae1 << 1.0, 1.0, 1.0, 1.0;
    const QpProblem qp1 =
        make_qp(Eigen::MatrixXd::Identity(2, 2), v({-1.0, -1.0}), Ae1, v({1.0, 1.0}), none(2),
                Vec(0), v({-10.0, -10.0}), v({10.0, 10.0}));
    const auto c1 = read(qp1, ws, v({0.5, 0.5}), v({1e8 + 0.5, -1e8}), Vec(0), v({0.0, 0.0}));
    EXPECT_TRUE(c1.holds) << certificate_refusal_name(c1.reason) << " " << c1.stationarity;
}

// THE ROUNDING EXCUSE IS BOUNDED AT TOLERANCE LEVEL (v0.2.1). Multipliers of 2^56 on two
// identical rows cancel exactly and leave column 0 half the data scale off stationarity; their
// double floor (~80) exceeds the data scale, so the f31f55844 rule -- |r| <= tau_S s + min(fl, s)
// -- excused it and certified the point. The column is now read exactly (the floor exceeds the
// tolerance) and refused; least-squares multipliers on the same rows cannot remove the residual
// either (it is not in the rows' span), so the point stays refused with them.
TEST(QpTerminalCertificate, HugeMultipliersHideHalfTheDataScale) {
    const double big = std::ldexp(1.0, 56);
    Eigen::MatrixXd Ae(2, 2);
    Ae << 1.0, 1.0, 1.0, 1.0;
    const QpProblem qp = make_qp(Eigen::MatrixXd::Identity(2, 2), v({0.5, 0.0}), Ae, v({0.0, 0.0}),
                                 none(2), Vec(0), v({-10.0, -10.0}), v({10.0, 10.0}));
    const WorkingSet ws(2, 0);
    const auto c = read(qp, ws, v({0.0, 0.0}), v({big, -big}), Vec(0), v({0.0, 0.0}));
    EXPECT_FALSE(c.holds);
    EXPECT_EQ(c.reason, R::kStationarity);
    EXPECT_GT(c.floor_ratio, 1e6); // the double floor says nothing at tolerance level
    EXPECT_EQ(c.exact_columns, 2);
    EXPECT_NEAR(c.stationarity, 0.5, 1e-6); // |r_0| = 0.5 exactly, over s = 1
    // The least-squares fit: moderate multipliers, and still the residual.
    Vec le = v({big, -big});
    Vec li(0);
    Index facts = 0;
    QpCounters k;
    ASSERT_TRUE(certificate_multiplier_fit(qp, ws, v({0.0, 0.0}), 1,
                                           hven::linear::DensePolicy::kNever, QpOptions{}, le, li,
                                           facts, k));
    EXPECT_GE(facts, 1);
    EXPECT_EQ(k.diagnostics.terminal_certificate.resolves, facts);
    EXPECT_LT(le.lpNorm<Eigen::Infinity>(), 1.0);
    const auto c2 = read(qp, ws, v({0.0, 0.0}), le, li, v({0.0, 0.0}));
    EXPECT_FALSE(c2.holds);
    EXPECT_EQ(c2.reason, R::kStationarity);
    EXPECT_NEAR(c2.stationarity, 0.25, 1e-6); // the best any multipliers can do
}

// A FACE WITH NO FREE COLUMN HAS NOTHING TO FIT: every column sits on its bounds, so no row has an
// entry on the fit's columns and there is no system to factorize. The fit is refused, as a failed
// factorization is, with the multipliers as they came and no factorization counted.
TEST(QpTerminalCertificate, AFitWithoutAFreeColumnIsRefused) {
    const Eigen::MatrixXd one = Eigen::MatrixXd::Identity(1, 1);
    for (const auto dense :
         {hven::linear::DensePolicy::kNever, hven::linear::DensePolicy::kAlways}) {
        const QpProblem qp =
            make_qp(0.0 * one, v({1.0}), 1e9 * one, v({1.0}), one, v({5.0}), v({0.0}), v({0.0}));
        const WorkingSet ws(1, 1);
        Vec le = v({-7.0});
        Vec li = v({3.0});
        Index facts = 0;
        QpCounters k;
        EXPECT_FALSE(
            certificate_multiplier_fit(qp, ws, v({0.0}), 1, dense, QpOptions{}, le, li, facts, k));
        EXPECT_EQ(le, v({-7.0}));
        EXPECT_EQ(li, v({3.0}));
        EXPECT_EQ(facts, 0);
        EXPECT_EQ(k.diagnostics.terminal_certificate.resolves, 0);
    }
}

// A NECESSARY LARGE MULTIPLIER IS READ EXACTLY, NOT REFUSED (ALLINITC, exact Hessian, major 27,
// replayed). The only row touching the free column 0 has coefficient -1.26e-8 there, so
// lambda = 28 / 1.26e-8 = 2.2e9 is the unique multiplier, and column 1 (at its lower bound)
// carries z = 2 lambda = 4.4e9. Column 1's double floor (4e-6) exceeds the tolerance (4.3e-7) --
// the point used to pass on that floor -- and its exact residual is the last rounding of z alone
// (0.56 of the tolerance): certified, with the multipliers it came with.
TEST(QpTerminalCertificate, ANecessaryLargeMultiplierIsReadExactly) {
    Eigen::MatrixXd H(4, 4);
    H << 2707302431.8970032, 0.90099543675386085, -9.4920780516710437, 47.387390169242479,
        0.90099543675386085, 2707302388.7458334, 10.337558219051457, -0.68187561384685325,
        -9.4920780516710437, 10.337558219051457, 13.042569041381634, -4.1569367619090585,
        47.387390169242479, -0.68187561384685325, -4.1569367619090585, 60.737788825794752;
    Eigen::MatrixXd Ae(1, 4);
    Ae << -1.2586160061957213e-08, 2.0, 0.0, 0.0;
    // The effective box (trust region 1 about 0 folded in).
    const QpProblem qp = make_qp(
        H, v({27.90613193018271, 3.3439290512487791, -1.7763568394002505e-15, 43.063301736383998}),
        Ae, v({-0.0}), none(4), Vec(0), v({-1.0, 0.0, -1.0, 0.0}), v({1.0, 1.0, 1.0, 0.0}));
    WorkingSet ws(4, 0);
    ws.bound_state()[1] = BoundState::kAtLower;
    ws.bound_state()[3] = BoundState::kFixed;
    const Vec x = v({1.4024306712081204e-51, 0.0, 1.3619685153777619e-16, 0.0});
    QpOptions opts;
    opts.optimality_tol = 1e-9;
    opts.feasibility_tol = 1e-9;
    Vec zr;
    const auto c =
        read(qp, ws, x, v({2217207773.6824174}), Vec(0),
             v({0.0, 4434415550.7087641, 0.0, 43.063301736383998}), true, kInf, opts, &zr);
    EXPECT_TRUE(c.holds) << certificate_refusal_name(c.reason) << " " << c.stationarity;
    EXPECT_GT(c.floor_ratio, 1.0);
    EXPECT_GE(c.exact_columns, 1);
    EXPECT_LE(c.stationarity, 1e-8);
    EXPECT_GT(zr(1), 4.4e9); // the right side (lower bound), correctly rounded
}

// A CORRECT OPTIMUM ON DEPENDENT ROWS KEEPS ITS CERTIFICATE THROUGH LEAST-SQUARES MULTIPLIERS (the
// SAWPATH-like case). min 1/2 ||x - c||^2 on x0 + x1 = 1, x1 + x2 = 1 and their sum
// x0 + 2 x1 + x2 = 2: every multiplier vector lambda* + t (1, 1, -1) is valid. Multipliers inflated
// by t = 2^60 -- what an unregularized solve of a singular face returns -- lose the low digits of
// lambda* to rounding (their exact residual is ~1e2), so the certificate refuses them; the fit
// returns multipliers of the size of lambda* on which it holds.
TEST(QpTerminalCertificate, LeastSquaresMultipliersCertifyAnOptimumOnDependentRows) {
    Eigen::MatrixXd Ae(3, 3);
    Ae << 1.0, 1.0, 0.0, 0.0, 1.0, 1.0, 1.0, 2.0, 1.0;
    const Vec c = v({1.0, 2.0, 3.0});
    const QpProblem qp = make_qp(Eigen::MatrixXd::Identity(3, 3), -c, Ae, v({1.0, 1.0, 2.0}),
                                 none(3), Vec(0), v({-10.0, -10.0, -10.0}), v({10.0, 10.0, 10.0}));
    // x* and lambda* from the two independent rows: [I, A2'; A2, 0] [x; mu] = [c; b2].
    Eigen::MatrixXd K = Eigen::MatrixXd::Zero(5, 5);
    K.topLeftCorner(3, 3) = Eigen::MatrixXd::Identity(3, 3);
    K.block(0, 3, 3, 2) = Ae.topRows(2).transpose();
    K.block(3, 0, 2, 3) = Ae.topRows(2);
    Vec rhs(5);
    rhs << c, 1.0, 1.0;
    const Vec sol = K.fullPivLu().solve(rhs);
    const Vec x = sol.head(3);
    const double t = std::ldexp(1.0, 60);
    const Vec inflated = v({sol(3) + t, sol(4) + t, -t});
    const WorkingSet ws(3, 0);
    const auto c0 = read(qp, ws, x, inflated, Vec(0), v({0.0, 0.0, 0.0}));
    EXPECT_FALSE(c0.holds);
    EXPECT_EQ(c0.reason, R::kStationarity);
    EXPECT_GT(c0.floor_ratio, 1.0);
    Vec le = inflated;
    Vec li(0);
    Index facts = 0;
    QpCounters k;
    ASSERT_TRUE(certificate_multiplier_fit(qp, ws, x, 1, hven::linear::DensePolicy::kNever,
                                           QpOptions{}, le, li, facts, k));
    EXPECT_LT(le.lpNorm<Eigen::Infinity>(), 10.0);
    const auto c1 = read(qp, ws, x, le, li, v({0.0, 0.0, 0.0}));
    EXPECT_TRUE(c1.holds) << certificate_refusal_name(c1.reason) << " " << c1.stationarity;
    EXPECT_EQ(c1.exact_columns, 0);
    // End to end: the walk on the same QP returns a certified optimum with moderate multipliers.
    const QpEngine engine(QpOptions{}, 1, hven::linear::DensePolicy::kNever,
                          hven::detail::QpExperimental{});
    const QpSolution s = engine.solve(qp);
    ASSERT_EQ(s.status, QpStatus::kOptimal);
    EXPECT_TRUE(s.certificate.holds);
    EXPECT_LT(s.lambda_e.lpNorm<Eigen::Infinity>(), 1e3);
    EXPECT_LT((s.x - x).lpNorm<Eigen::Infinity>(), 1e-8);
}

// MECHANISM 3 (HS84 bands): a positive multiplier on a working inequality the point sits
// strictly inside. The row reads one-sided (primal feasible) and stationarity is exact; only the
// complementarity gap sees it.
TEST(QpTerminalCertificate, PricedSlackRowNamesComplementarity) {
    // min 1/2 x^2 + 19 x ... with the working row x >= -1 written -x <= 1, priced 19 while x
    // sits 1.3e-5 inside it; g chosen so the priced row balances: r = x + g - lambda = 0.
    Eigen::MatrixXd H = Eigen::MatrixXd::Identity(1, 1);
    Eigen::MatrixXd Ai(1, 1);
    Ai << -1.0;
    const double x0 = -1.0 + 1.3e-5;
    const double lam = 19.0;
    const QpProblem qp =
        make_qp(H, v({lam - x0}), none(1), Vec(0), Ai, v({1.0}), v({-kInf}), v({kInf}));
    WorkingSet ws(1, 1);
    ws.add_ineq(0);
    const auto c = read(qp, ws, v({x0}), Vec(0), v({lam}), v({0.0}));
    EXPECT_EQ(c.row, 0.0);
    EXPECT_LE(c.stationarity, 1e-15);
    EXPECT_EQ(c.reason, R::kComplementarity);
    const double f = (lam - x0) * x0 + 0.5 * x0 * x0;
    EXPECT_NEAR(c.complementarity, lam * 1.3e-5 / std::max(1.0, std::abs(f)), 1e-12);
}

// MECHANISM 4 (HS88/HS92 restoration QPs, STEENBRB): a first-order exact saddle certified on a
// suspect inertia verdict. For a nonconvex H the certificate requires a trusted verdict.
TEST(QpTerminalCertificate, SaddleUnderSuspectInertiaNamesSecondOrder) {
    Eigen::MatrixXd H(2, 2);
    H << -1.0, 0.0, 0.0, 1.0;
    const QpProblem qp =
        make_qp(H, v({0.0, 0.0}), none(2), Vec(0), none(2), Vec(0), v({-1.0, -1.0}), v({1.0, 1.0}));
    const WorkingSet ws(2, 0);
    const auto suspect = read(qp, ws, v({0.0, 0.0}), Vec(0), Vec(0), v({0.0, 0.0}), false);
    EXPECT_TRUE(suspect.nonconvex);
    EXPECT_EQ(suspect.reason, R::kSecondOrderUnverified);
    // A trusted verdict certifies (the claim is first order plus the working-face inertia).
    EXPECT_TRUE(read(qp, ws, v({0.0, 0.0}), Vec(0), Vec(0), v({0.0, 0.0}), true).holds);
    // Declared convex, or structurally convex, reads no second order.
    QpOptions convex;
    convex.hessian_known_convex = true;
    EXPECT_TRUE(
        read(qp, ws, v({0.0, 0.0}), Vec(0), Vec(0), v({0.0, 0.0}), false, kInf, convex).holds);
    const QpProblem diag = convex_qp();
    EXPECT_TRUE(
        read(diag, WorkingSet(2, 1), v({0.5, 0.5}), v({0.5}), v({0.0}), v({0.0, 0.0}), false)
            .holds);
}

// MECHANISM 5 (BRITGAS, SPANHYD, MESH): the walk prices z at its pass's EQP answer while the
// stationary disjunct exports the un-moved iterate, so the exported z disagree with the
// exported x by (H p)_i. Step 0 re-prices z at x; nothing else moves.
TEST(QpTerminalCertificate, BoundMultiplierRepricedAtExportedPoint) {
    // min 1/2 x'Hx + g'x on x0 >= 0 (pinned), x1 free; H couples them. On the face x0 = 0 the
    // minimizer is x1 = 1e-3 (g1 = -2e-3), where (Hx + g)_0 = 1 + 1e-3.
    Eigen::MatrixXd H(2, 2);
    H << 2.0, 1.0, 1.0, 2.0;
    const QpProblem qp = make_qp(H, v({1.0, -2e-3}), none(2), Vec(0), none(2), Vec(0),
                                 v({0.0, -10.0}), v({10.0, 10.0}));
    WorkingSet ws(2, 0);
    ws.bound_state()[0] = BoundState::kAtLower;
    // Exported: the face minimizer x, with z0 priced at an EQP answer x1 = 0 (z0 = 1): column 0
    // then carries (H p)_0 = 1e-3 that the walk never reads. Step 0 re-prices z0 at x.
    const Vec x = v({0.0, 1e-3});
    const Vec z_eqp = v({1.0, 0.0});
    Vec zr;
    const auto c = read(qp, ws, x, Vec(0), Vec(0), z_eqp, true, kInf, QpOptions{}, &zr);
    EXPECT_TRUE(c.holds) << certificate_refusal_name(c.reason);
    EXPECT_EQ(c.repriced, 1);
    EXPECT_DOUBLE_EQ(zr(0), 1.0 + 1e-3);
    EXPECT_EQ(zr(1), 0.0);
    EXPECT_LE(c.stationarity, 1e-15);
    // The input is never modified (the function is pure).
    EXPECT_EQ(z_eqp(0), 1.0);
}

TEST(QpTerminalCertificate, WeaklyActiveMembersAreCountedNotRefused) {
    // min 1/2 x^2 with the working row -x <= 0 (x >= 0) at x = 0: the multiplier is 0.
    Eigen::MatrixXd H = Eigen::MatrixXd::Identity(1, 1);
    Eigen::MatrixXd Ai(1, 1);
    Ai << -1.0;
    const QpProblem qp = make_qp(H, v({0.0}), none(1), Vec(0), Ai, v({0.0}), v({-kInf}), v({kInf}));
    WorkingSet ws(1, 1);
    ws.add_ineq(0);
    const auto c = read(qp, ws, v({0.0}), Vec(0), v({0.0}), v({0.0}));
    EXPECT_TRUE(c.holds);
    EXPECT_EQ(c.weakly_active, 1);
}

TEST(QpTerminalCertificate, NanFailsTheReading) {
    const QpProblem qp = convex_qp();
    const WorkingSet ws(2, 1);
    const double nan = std::numeric_limits<double>::quiet_NaN();
    EXPECT_FALSE(read(qp, ws, v({nan, 0.5}), v({0.5}), v({0.0}), v({0.0, 0.0})).holds);
    EXPECT_FALSE(read(qp, ws, v({0.5, 0.5}), v({nan}), v({0.0}), v({0.0, 0.0})).holds);
    EXPECT_FALSE(read(qp, ws, v({0.5, 0.5}), v({0.5}), v({nan}), v({0.0, 0.0})).holds);
}

// A row or a column whose size overflows is judged by its relative error all the same: an infinite
// scale would make 0 of an error of any size.
TEST(QpTerminalCertificate, ARowWhoseSizeOverflowsIsReadByItsRelativeViolation) {
    const Eigen::MatrixXd H = Eigen::MatrixXd::Identity(2, 2);
    for (const double a : {1e300, 1e308, std::numeric_limits<double>::max()}) {
        SCOPED_TRACE(a);
        Eigen::MatrixXd A(1, 2);
        A << a, a;
        // Every product a x_i is finite, the size of the row is not. At (0.9, -0.6) the row misses
        // by a sixth of its size, at (0.9, -0.9) by nothing.
        const double size = a == 1e300 ? 1.5e8 : a == 1e308 ? 1.5 : 1.0;
        const auto reading = [&](double x1, bool equality) {
            const Vec x = size * v({0.9, x1});
            const Vec free = v({-kInf, -kInf}), up = v({kInf, kInf});
            const QpProblem qp = equality ? make_qp(H, -x, A, v({0.0}), none(2), Vec(0), free, up)
                                          : make_qp(H, -x, none(2), Vec(0), A, v({0.0}), free, up);
            const Vec le = Vec::Zero(equality ? 1 : 0), li = Vec::Zero(equality ? 0 : 1);
            const WorkingSet empty(2, equality ? 0 : 1);
            return read(qp, empty, x, le, li, v({0.0, 0.0}), true, 1e-6);
        };
        for (const bool equality : {false, true}) {
            SCOPED_TRACE(equality);
            const TerminalCertificate off = reading(-0.6, equality);
            EXPECT_FALSE(off.holds);
            EXPECT_TRUE(off.fails(R::kRowGray) || off.fails(R::kRowStructural));
            EXPECT_TRUE(off.fails(R::kRowAccuracyCap));
            EXPECT_GE(off.row, 0.1);
            const TerminalCertificate on = reading(-0.9, equality);
            EXPECT_TRUE(on.holds) << certificate_refusal_name(on.reason);
            EXPECT_EQ(on.row, 0.0);
        }
    }
}

TEST(QpTerminalCertificate, AColumnWhoseTermsOverflowFailsTheStationarity) {
    for (int n = 1; n <= 9; ++n) {
        for (int k = 0; k < n; ++k) {
            SCOPED_TRACE(testing::Message() << n << " " << k);
            Eigen::MatrixXd H = Eigen::MatrixXd::Identity(n, n);
            H(k, k) = 1e200;
            Vec x = Vec::Ones(n);
            x(k) = 1e200; // (H x)_k = 1e400
            const Vec free = Vec::Constant(n, kInf);
            const QpProblem qp =
                make_qp(H, Vec::Constant(n, -1.0), none(n), Vec(0), none(n), Vec(0), -free, free);
            const TerminalCertificate c =
                read(qp, WorkingSet(n, 0), x, Vec(0), Vec(0), Vec::Zero(n));
            EXPECT_TRUE(c.fails(R::kStationarity));
            EXPECT_FALSE(c.holds);
        }
    }
}

// A partial sum that overflows says nothing of the row: whatever the order of the terms, a row that
// is met passes and one that is missed by a sixth of its size does not.
TEST(QpTerminalCertificate, ARowIsReadAlikeInEveryOrderOfItsTerms) {
    const double h = 1.5e308;
    std::vector<double> a = {-h, -h, h, h};
    do {
        SCOPED_TRACE(testing::Message() << a[0] << " " << a[1] << " " << a[2] << " " << a[3]);
        const Eigen::MatrixXd A = Eigen::Map<const Eigen::RowVector4d>(a.data());
        const Vec x = Vec::Ones(4);
        const Vec free = Vec::Constant(4, kInf);
        const auto reading = [&](double b, bool equality) {
            const Eigen::MatrixXd H = Eigen::MatrixXd::Identity(4, 4);
            const QpProblem qp = equality ? make_qp(H, -x, A, v({b}), none(4), Vec(0), -free, free)
                                          : make_qp(H, -x, none(4), Vec(0), A, v({b}), -free, free);
            return read(qp, WorkingSet(4, equality ? 0 : 1), x, Vec::Zero(equality ? 1 : 0),
                        Vec::Zero(equality ? 0 : 1), Vec::Zero(4), true, 1e-6);
        };
        for (const bool equality : {false, true}) {
            SCOPED_TRACE(equality);
            const TerminalCertificate met = reading(0.0, equality);
            EXPECT_TRUE(met.holds) << certificate_refusal_name(met.reason);
            EXPECT_EQ(met.cap_residual, 0.0);
            const TerminalCertificate missed = reading(-1e308, equality);
            EXPECT_TRUE(missed.fails(R::kRowGray) || missed.fails(R::kRowStructural));
            EXPECT_TRUE(missed.fails(R::kRowAccuracyCap));
            EXPECT_NEAR(missed.row, 1.0 / 6.0, 1e-12);
            EXPECT_EQ(missed.cap_residual, 1e308);
        }
        // Far from active, and its slack overflows: no price, no gap.
        const TerminalCertificate slack = reading(h, false);
        EXPECT_TRUE(slack.holds) << certificate_refusal_name(slack.reason);
        EXPECT_EQ(slack.complementarity, 0.0);
    } while (std::next_permutation(a.begin(), a.end()));
}

// The size of a row overflows while the row itself is small: the cap is in absolute units and reads
// the small term, whose product with a scaled-down x would vanish.
TEST(QpTerminalCertificate, ASmallTermBesideAnOverflowingSizeCountsForTheCap) {
    Eigen::MatrixXd A(1, 2);
    A << 1e308, 1e-300;
    const Vec free = v({kInf, kInf});
    const auto reading = [&](double x1) {
        const QpProblem qp = make_qp(Eigen::MatrixXd::Zero(2, 2), v({0.0, 0.0}), A, v({0.0}),
                                     none(2), Vec(0), -free, free);
        return read(qp, WorkingSet(2, 0), v({0.0, x1}), v({0.0}), Vec(0), v({0.0, 0.0}), true,
                    1e-6);
    };
    const TerminalCertificate off = reading(1e307);
    EXPECT_DOUBLE_EQ(off.cap_residual, 1e7);
    EXPECT_EQ(off.reason, R::kRowAccuracyCap);
    // Denormal: the smallest entry times the largest x.
    A(0, 1) = std::numeric_limits<double>::denorm_min();
    const TerminalCertificate on = reading(1e307);
    EXPECT_DOUBLE_EQ(on.cap_residual, A(0, 1) * 1e307);
    EXPECT_TRUE(on.holds) << certificate_refusal_name(on.reason);
    // The violation and its rounding floor both lie past the largest double: no excuse.
    A << 1e308, -1e308;
    const QpProblem qp = make_qp(Eigen::MatrixXd::Zero(2, 2), v({0.0, 0.0}), A, v({0.0}), none(2),
                                 Vec(0), -free, free);
    const TerminalCertificate past = read(qp, WorkingSet(2, 0), 1e300 * v({1.0, 1.0 + 1e-10}),
                                          v({0.0}), Vec(0), v({0.0, 0.0}), true, 1e-6);
    EXPECT_NEAR(past.row, 5e-11, 1e-13);
    EXPECT_EQ(past.reason, R::kRowAccuracyCap);
}

// The value that the complementarity is divided by can overflow: -0.6 s^2 here. The price s / 10 on
// a row that is s away from active is a sixth of it, for every s.
TEST(QpTerminalCertificate, TheComplementarityOfAnOverflowingValueIsRead) {
    for (const double s : {10.0, 1e100, 1.3e150, 1.3e154, 1e200, 1e300}) {
        SCOPED_TRACE(s);
        const Eigen::MatrixXd one = Eigen::MatrixXd::Identity(1, 1);
        const QpProblem qp =
            make_qp(one, v({-1.1 * s}), none(1), Vec(0), one, v({2.0 * s}), v({-kInf}), v({kInf}));
        const WorkingSet ws(1, 1);
        const TerminalCertificate off = read(qp, ws, v({s}), Vec(0), v({0.1 * s}), v({0.0}));
        EXPECT_EQ(off.reason, R::kComplementarity) << certificate_refusal_name(off.reason);
        EXPECT_NEAR(off.complementarity, 1.0 / 6.0, 1e-9);
        const TerminalCertificate on = read(qp, ws, v({1.1 * s}), Vec(0), v({0.0}), v({0.0}));
        EXPECT_TRUE(on.holds) << certificate_refusal_name(on.reason);
        // Inside one tolerance of active: the gap is small beside the value and passes.
        const double near = 1.1 * s * (1.0 - 1e-9);
        QpProblem tight = qp;
        tight.g(0) = -1.2 * s;
        tight.bi(0) = 1.1 * s;
        const TerminalCertificate almost =
            read(tight, ws, v({near}), Vec(0), v({1.2 * s - near}), v({0.0}));
        EXPECT_TRUE(almost.holds) << certificate_refusal_name(almost.reason);
        EXPECT_GT(almost.complementarity, 0.0);
    }
}

// The distance to a bound can overflow: a price on a bound that is 2e308 away is a gap, on the side
// of that bound and not of an absent one.
TEST(QpTerminalCertificate, APriceOnABoundFartherThanTheLargestDoubleIsAGap) {
    for (const bool lower : {true, false}) {
        SCOPED_TRACE(lower);
        const double x = lower ? 1e308 : -1e308;
        const double z = lower ? 1.0 : -1.0;
        QpProblem qp = make_qp(Eigen::MatrixXd::Zero(1, 1), v({z}), none(1), Vec(0), none(1),
                               Vec(0), v({lower ? -x : -kInf}), v({lower ? kInf : -x}));
        qp.infinite_bound = kInf;
        WorkingSet ws(1, 0);
        ws.bound_state()[0] = lower ? BoundState::kAtLower : BoundState::kAtUpper;
        const TerminalCertificate c = read(qp, ws, v({x}), Vec(0), Vec(0), v({z}));
        EXPECT_EQ(c.sign, 0.0);
        EXPECT_EQ(c.dual_sign, 0.0);
        EXPECT_NEAR(c.complementarity, 2.0, 1e-12);
        EXPECT_EQ(c.reason, R::kComplementarity);
    }
}

// H x and the curvature are sums too: the value counts, not a partial sum.
TEST(QpTerminalCertificate, AProductWithHWhosePartialSumsOverflowIsRead) {
    const double h = 1.5e308;
    std::vector<double> a = {-h, -h, h, h};
    const Vec free = Vec::Constant(5, kInf);
    const Vec x = Vec::Ones(5);
    do {
        SCOPED_TRACE(testing::Message() << a[0] << " " << a[1] << " " << a[2] << " " << a[3]);
        // (H x)_0 = 0 and (H x)_i = a_i.
        Eigen::MatrixXd H = Eigen::MatrixXd::Zero(5, 5);
        Vec g = Vec::Zero(5);
        for (int i = 0; i < 4; ++i) {
            H(0, i + 1) = H(i + 1, 0) = a[static_cast<std::size_t>(i)];
            g(i + 1) = -a[static_cast<std::size_t>(i)];
        }
        QpProblem qp = make_qp(H, g, none(5), Vec(0), none(5), Vec(0), -free, free);
        const WorkingSet ws(5, 0);
        const TerminalCertificate on = read(qp, ws, x, Vec(0), Vec(0), Vec::Zero(5));
        EXPECT_TRUE(on.holds) << certificate_refusal_name(on.reason);
        EXPECT_EQ(on.curvature, 0.0);
        EXPECT_EQ(on.data_scale, h);
        qp.g(0) = 1e305;
        const TerminalCertificate off = read(qp, ws, x, Vec(0), Vec(0), Vec::Zero(5));
        EXPECT_TRUE(off.fails(R::kStationarity));
        EXPECT_NEAR(off.stationarity, 1e305 / h, 1e-7);

        // x'Hx = h + h - h - h - h: negative, though some partial sums are +inf.
        Eigen::MatrixXd D = Eigen::MatrixXd::Zero(5, 5);
        D(4, 4) = -h;
        for (int i = 0; i < 4; ++i) {
            D(i, i) = a[static_cast<std::size_t>(i)];
        }
        const QpProblem saddle =
            make_qp(D, -D.diagonal(), none(5), Vec(0), none(5), Vec(0), -free, free);
        EXPECT_EQ(read(saddle, ws, x, Vec(0), Vec(0), Vec::Zero(5), false).curvature, -h);
    } while (std::next_permutation(a.begin(), a.end()));
}

// The same in the low-rank part of H: u'x = 0 whatever the order of its terms.
TEST(QpTerminalCertificate, ALowRankProductWhosePartialSumsOverflowIsRead) {
    std::vector<double> a = {-1.5e308, -1.5e308, 1.5e308, 1.5e308};
    const Vec free = Vec::Constant(4, kInf);
    const Vec theta = v({1.0});
    const Mat no_v(4, 0);
    do {
        SCOPED_TRACE(testing::Message() << a[0] << " " << a[1] << " " << a[2] << " " << a[3]);
        const Mat u = Eigen::Map<const Vec>(a.data(), 4);
        const LowRankHessian low(4, u, theta, no_v);
        for (const double g0 : {0.0, 1.0}) {
            const QpProblem qp = make_qp(Eigen::MatrixXd::Zero(4, 4), v({g0, 0.0, 0.0, 0.0}),
                                         none(4), Vec(0), none(4), Vec(0), -free, free);
            const TerminalCertificate c =
                terminal_certificate(qp, WorkingSet(4, 0), Vec::Ones(4), Vec(0), Vec(0),
                                     Vec::Zero(4), QpOptions{}, kInf, -1, true, nullptr, &low);
            EXPECT_EQ(c.holds, g0 == 0.0) << certificate_refusal_name(c.reason);
            EXPECT_NEAR(c.stationarity, g0, 1e-7);
            EXPECT_EQ(c.curvature, 0.0);
        }
    } while (std::next_permutation(a.begin(), a.end()));
}

// A point with an infinite entry is no answer, also where no row and no derivative reads the entry:
// its size would hide the other bounds.
TEST(QpTerminalCertificate, AnInfinitePointFails) {
    for (const double far : {kInf, -kInf}) {
        const QpProblem qp = make_qp(Eigen::MatrixXd::Zero(2, 2), v({0.0, 0.0}), none(2), Vec(0),
                                     none(2), Vec(0), v({-kInf, -kInf}), v({kInf, 1.0}));
        const TerminalCertificate c =
            read(qp, WorkingSet(2, 0), v({far, 5.0}), Vec(0), Vec(0), v({0.0, 0.0}));
        EXPECT_FALSE(c.holds);
        EXPECT_EQ(c.reason, R::kBound);
    }
}

// The walk's word and its certificate fit the point: here it stops at one that misses such a row by
// a sixth of its size.
TEST(QpTerminalCertificate, TheWalkDoesNotEndOptimalOffARowWhoseSizeOverflows) {
    Eigen::MatrixXd A(1, 2);
    A << 1e308, 1e308;
    const QpProblem qp = make_qp(Eigen::MatrixXd::Identity(2, 2), v({-1.5, 1.0}), none(2), Vec(0),
                                 A, v({1.0}), v({-kInf, -kInf}), v({kInf, kInf}));
    const QpSolution s =
        QpEngine(QpOptions{}, 1, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{})
            .solve(qp);
    ASSERT_EQ(s.x.size(), 2);
    ASSERT_TRUE(s.certificate.read);
    const double missed = std::max(s.x(0) + s.x(1), 0.0) / (2.0 * s.x.lpNorm<Eigen::Infinity>());
    EXPECT_NEAR(s.certificate.row, missed, 1e-12);
    EXPECT_EQ(s.status == QpStatus::kOptimal, missed <= 1e-8);
}

TEST(QpTerminalCertificate, CountersFoldOneReading) {
    QpCounters k;
    TerminalCertificate c;
    count_terminal_certificate(k, c); // not read: nothing
    EXPECT_EQ(k.diagnostics.terminal_certificate.reads, 0);
    c.read = true;
    c.reason = R::kComplementarity;
    c.weakly_active = 2;
    c.repriced = 1;
    count_terminal_certificate(k, c);
    EXPECT_EQ(k.diagnostics.terminal_certificate.reads, 1);
    EXPECT_EQ(k.diagnostics.terminal_certificate.complementarity, 1);
    EXPECT_EQ(k.diagnostics.terminal_certificate.weakly_active, 1);
    EXPECT_EQ(k.diagnostics.terminal_certificate.reprices, 1);
    for (const R r : {R::kRowStructural, R::kRowGray, R::kBound, R::kRowAccuracyCap, R::kSign,
                      R::kStationarity, R::kSecondOrderUnverified}) {
        c.reason = r;
        count_terminal_certificate(k, c);
    }
    EXPECT_EQ(k.diagnostics.terminal_certificate.reads, 8);
    EXPECT_EQ(k.diagnostics.terminal_certificate.row_structural, 1);
    EXPECT_EQ(k.diagnostics.terminal_certificate.row_feasibility, 1);
    EXPECT_EQ(k.diagnostics.terminal_certificate.bound, 1);
    EXPECT_EQ(k.diagnostics.terminal_certificate.cap, 1);
    EXPECT_EQ(k.diagnostics.terminal_certificate.sign, 1);
    EXPECT_EQ(k.diagnostics.terminal_certificate.stationarity, 1);
    EXPECT_EQ(k.diagnostics.terminal_certificate.second_order, 1);
}

// THE WALK: every kOptimal exit is read, the reading is recorded, and nothing else changes.
TEST(QpTerminalCertificate, WalkReadsEveryKOptimalExit) {
    const QpProblem qp = convex_qp();
    for (const auto alg : {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        QpOptions opts;
        opts.working_set_algebra = alg;
        const QpEngine engine(opts, 1, hven::linear::DensePolicy::kNever,
                              hven::detail::QpExperimental{});
        const QpSolution s = engine.solve(qp);
        ASSERT_EQ(s.status, QpStatus::kOptimal);
        EXPECT_TRUE(s.certificate.read);
        EXPECT_TRUE(s.certificate.holds) << certificate_refusal_name(s.certificate.reason);
        EXPECT_EQ(s.counters.diagnostics.terminal_certificate.reads, 1);
        EXPECT_NEAR(s.x(0), 0.5, 1e-12);
    }
}

TEST(QpTerminalCertificate, WalkRecordsAFailedReadingWithoutActingOnIt) {
    // The HS84 shape end to end is not reproducible on a tiny QP, so this pins the READING
    // contract instead: a nonconvex QP solved to a trusted local minimizer is read and holds,
    // and an infeasible solve is never read.
    Eigen::MatrixXd H(2, 2);
    H << -1.0, 0.0, 0.0, 1.0;
    const QpProblem qp =
        make_qp(H, v({0.1, 0.0}), none(2), Vec(0), none(2), Vec(0), v({-1.0, -1.0}), v({1.0, 1.0}));
    const QpEngine engine(QpOptions{}, 1, hven::linear::DensePolicy::kNever,
                          hven::detail::QpExperimental{});
    const QpSolution s = engine.solve(qp);
    ASSERT_EQ(s.status, QpStatus::kOptimal);
    EXPECT_TRUE(s.certificate.read);
    EXPECT_TRUE(s.certificate.nonconvex);
    EXPECT_EQ(s.counters.diagnostics.terminal_certificate.reads, 1);
    // The second-order report: a clean agreeing read, not a proof.
    EXPECT_EQ(s.second_order.value, hven::QpSecondOrder::kIndicated);

    Eigen::MatrixXd Ae(2, 1);
    Ae << 1.0, 1.0;
    const QpProblem infeasible = make_qp(Eigen::MatrixXd::Identity(1, 1), v({0.0}), Ae,
                                         v({0.0, 1.0}), none(1), Vec(0), v({-1.0}), v({1.0}));
    const QpSolution si = engine.solve(infeasible);
    EXPECT_NE(si.status, QpStatus::kOptimal);
    EXPECT_FALSE(si.certificate.read);
    EXPECT_EQ(si.counters.diagnostics.terminal_certificate.reads, 0);
}

// THE QP DUMP: a FAILED reading adds `tcr=<reason>` to the result line; no reading, or one that
// held, adds nothing (so such a dump is byte-identical to the format before the token).
TEST(QpTerminalCertificate, DumpCarriesTheReasonOfAFailedReadingOnly) {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("hven_terminal_certificate_dump_" +
                                                      std::to_string(std::random_device{}()));
    fs::remove_all(dir);
    const QpProblem qp = convex_qp();
    const QpOptions opts;
    const QpSolveOverrides ov;
    const QpCounters counters;
    const Vec x = v({0.5, 0.5});
    detail::QpDumpConfig cfg;
    cfg.dir = dir.string();
    cfg.policy = QpDumpPolicy::kAll;
    cfg.solver_id = 7171;
    const detail::QpDumpTag tag;
    const detail::QpExperimental xo;
    const auto result_line = [&](const TerminalCertificate *c) {
        detail::QpDumpSolve ds;
        ds.qp = &qp;
        ds.opts = &opts;
        ds.overrides = &ov;
        ds.counters = &counters;
        ds.x_final = &x;
        ds.certificate = c;
        ds.experimental = &xo; // required since version 2 (the default configuration)
        std::ifstream f(detail::write_qp_dump(cfg, tag, ds));
        std::string line;
        while (std::getline(f, line)) {
            if (line.rfind("result ", 0) == 0) {
                return line;
            }
        }
        return std::string();
    };
    const std::string none = result_line(nullptr);
    TerminalCertificate held;
    held.read = true;
    held.holds = true;
    EXPECT_EQ(result_line(&held), none);
    EXPECT_EQ(none.find("tcr="), std::string::npos);
    TerminalCertificate failed;
    failed.read = true;
    failed.reason = R::kComplementarity;
    EXPECT_EQ(result_line(&failed), none + " tcr=7");
    fs::remove_all(dir);
}

// UNDERFLOW IN THE ROUNDING FLOOR (v0.2.1 review). Column 0 of 1000 equality rows
// 2^-537 x0 + x_j = 0 at x = 0, lambda_j = 2^-538: every product 2^-537 * 2^-538 = 2^-1075 is half
// of denorm_min and rounds to zero (ties to even), so the double residual, the term magnitudes and
// the floor c u m all read 0 while the true residual is 1000 * 2^-1075 = 500 denorm_min. With the
// tolerance at denorm_min (tau_S = 10 denorm_min) that is 50 tau_S. The floor carries the standard
// model's underflow term (c + 4) denorm_min, which exceeds tau_S s, so the column is read exactly
// and refused; without the term the certificate held.
TEST(QpTerminalCertificate, UnderflowingProductsDoNotHideAResidual) {
    constexpr Index kRows = 1000;
    const Index n = kRows + 1;
    const double d = std::numeric_limits<double>::denorm_min();
    Eigen::MatrixXd Ae = Eigen::MatrixXd::Zero(kRows, n);
    Vec g = Vec::Zero(n);
    Vec le(kRows);
    for (Index j = 0; j < kRows; ++j) {
        Ae(j, 0) = std::ldexp(1.0, -537);
        Ae(j, j + 1) = 1.0;
        g(j + 1) = -std::ldexp(1.0, -538);
        le(j) = std::ldexp(1.0, -538);
    }
    const Eigen::MatrixXd H = Eigen::MatrixXd::Zero(n, n);
    const QpProblem qp = make_qp(H, g, Ae, Vec::Zero(kRows), none(n), Vec(0),
                                 Vec::Constant(n, -10.0), Vec::Constant(n, 10.0));
    const WorkingSet ws(n, 0);
    QpOptions opts;
    opts.optimality_tol = d;
    const auto c = read(qp, ws, Vec::Zero(n), le, Vec(0), Vec::Zero(n), true, kInf, opts);
    EXPECT_FALSE(c.holds);
    EXPECT_EQ(c.reason, R::kStationarity);
    EXPECT_GE(c.exact_columns, 1);
    // Nothing underflows for ordinary data: the same rows at ordinary magnitudes hold as before.
    Vec g2 = Vec::Zero(n);
    Vec le2(kRows);
    for (Index j = 0; j < kRows; ++j) {
        g2(j + 1) = -std::ldexp(1.0, -30);
        le2(j) = std::ldexp(1.0, -30);
    }
    Eigen::MatrixXd Ae2 = Ae;
    for (Index j = 0; j < kRows; ++j) {
        Ae2(j, 0) = 0.0;
    }
    const QpProblem qp2 = make_qp(H, g2, Ae2, Vec::Zero(kRows), none(n), Vec(0),
                                  Vec::Constant(n, -10.0), Vec::Constant(n, 10.0));
    const auto c2 = read(qp2, ws, Vec::Zero(n), le2, Vec(0), Vec::Zero(n));
    EXPECT_TRUE(c2.holds) << certificate_refusal_name(c2.reason) << " " << c2.stationarity;
    EXPECT_EQ(c2.exact_columns, 0);
}

// WHAT IS CERTIFIED ABOUT z ON A TRUST-REGION-HELD COLUMN (v0.2.1 review; QpSolution::tr_active).
// min -x0 + 1/2 (x1 - 0.5)^2 with the box unbounded and the trust radius 1 about the start 0: the
// answer is x0 = 1, held by the upper trust-region bound. The walk certifies the effective problem
// (the bound priced) and exports without that price, by design: z(0) = 0, bound_state kFree,
// tr_active(0). So the RETURNED residual at column 0 is the bound's multiplier, -1 -- right-signed
// for an upper bound (z <= 0) -- and stationarity holds on column 1, which no trust-region bound
// holds. The returned multipliers do NOT satisfy stationarity at column 0, and nothing claims they
// do.
TEST(QpTerminalCertificate, ATrustRegionHeldColumnReturnsItsBoundMultiplierAsTheResidual) {
    Eigen::MatrixXd H = Eigen::MatrixXd::Zero(2, 2);
    H(1, 1) = 1.0;
    const QpProblem qp = make_qp(H, v({-1.0, -0.5}), none(2), Vec(0), none(2), Vec(0),
                                 v({-kInf, -kInf}), v({kInf, kInf}));
    QpOptions opts;
    opts.trust_region_radius = 1.0;
    const QpEngine engine(opts, 1, hven::linear::DensePolicy::kNever,
                          hven::detail::QpExperimental{});
    const QpSolution s = engine.solve(qp);
    ASSERT_EQ(s.status, QpStatus::kOptimal);
    EXPECT_TRUE(s.certificate.holds);
    ASSERT_EQ(s.tr_active.size(), 2u);
    EXPECT_TRUE(s.tr_active[0]);
    EXPECT_FALSE(s.tr_active[1]);
    EXPECT_EQ(s.x(0), 1.0);
    EXPECT_EQ(s.z(0), 0.0);
    EXPECT_EQ(s.bound_state[0], BoundState::kFree);
    const Vec res = Vec(qp.H.selfadjointView<Eigen::Upper>() * s.x) + qp.g;
    EXPECT_NEAR(res(0), -1.0, 1e-12); // the trust-region bound's multiplier, SIGN certified (<= 0)
    EXPECT_LE(res(0), 0.0);
    EXPECT_NEAR(res(1) - s.z(1), 0.0, 1e-9); // stationarity off the trust-region-held column
}
