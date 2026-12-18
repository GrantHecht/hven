// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_qp_terminal_enforce.cpp -- THE TERMINAL CERTIFICATE ENFORCED (stage B; detail/qp/walk/
// terminal_certificate.h, QpEngine::enforce_terminal_certificate;
// docs/notes/2026-12-qp-terminal-certificate.md section 9), with the outcome vocabulary of
// qp-cert-contract (docs/notes/2026-12-qp-certificate-driver-contract.md section 4.1). Each repair
// path (the unregularized face re-solve recovers; once the repairs are spent a gray row, a sign,
// stationarity, complementarity or an unverified second order exits kInexact, and a structural
// row, a bound or the cap refuses), the
// return-to-walk budgets, the second-order re-read, rulings 4 and 5 (the exported multipliers are
// the certificate's; no multiplier on a kFree column), one case per false-optimum mechanism, and
// QpEngine::refine_on_face's enforcement; the walk's own kInexact exit (QpEngine::solve) naming
// its public reason on the oracle-harness fixtures that end there.

#include <cmath>
#include <limits>
#include <string>

#include <gtest/gtest.h>

#include <hven/detail/qp/walk/terminal_certificate.h>
#include <hven/detail/qp/walk/walk_engine.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>

#include "qp/support/portable_status.h"
#include "qp/support/qp_dump.h"
#include "qp/support/qp_engine_ordinary_access.h"
#include "support/route_reference.h"

using namespace hven;
using namespace hven::detail;
using hven::Index;
using hven::Vec;
using R = QpCertificateRefusal;
using A = TerminalCertAction;

namespace {

const double kInf = std::numeric_limits<double>::infinity();

SpMatRM upper_of(const Eigen::MatrixXd &H) {
    return Eigen::MatrixXd(H.triangularView<Eigen::Upper>()).sparseView();
}

QpProblem make_qp(const Eigen::MatrixXd &H, const Vec &g, const Eigen::MatrixXd &Ae, const Vec &be,
                  const Eigen::MatrixXd &Ai, const Vec &bi, const Vec &lo, const Vec &up) {
    QpProblem qp;
    qp.H = upper_of(H);
    qp.g = g;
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

// min 1/2 (x0^2 + x1^2) - x0 - x1  s.t.  x0 + x1 = 1, x0 <= 0.75, 0 <= x <= 10:
// x* = (0.5, 0.5), lambda_e = 0.5.
QpProblem convex_qp() {
    Eigen::MatrixXd Ae(1, 2);
    Ae << 1.0, 1.0;
    Eigen::MatrixXd Ai(1, 2);
    Ai << 1.0, 0.0;
    return make_qp(Eigen::MatrixXd::Identity(2, 2), v({-1.0, -1.0}), Ae, v({1.0}), Ai, v({0.75}),
                   v({0.0, 0.0}), v({10.0, 10.0}));
}

// min 1/2 x^2 + s x with the WORKING row x <= 0.5, -10 <= x <= 10, at x = 0.5: the row's
// multiplier is -(0.5 + s): wrong-signed for s > -0.5.
QpProblem one_row_qp(double s) {
    Eigen::MatrixXd Ai(1, 1);
    Ai << 1.0;
    return make_qp(Eigen::MatrixXd::Identity(1, 1), v({s}), none(1), Vec(0), Ai, v({0.5}),
                   v({-10.0}), v({10.0}));
}

struct Fixture {
    QpEngine engine{QpOptions{}, 1, hven::linear::DensePolicy::kNever,
                    hven::detail::QpExperimental{}};
    QpOptions opts{};
    TerminalCertBudget budget{};
    QpCounters counters{};
    TerminalCertOutcome run(const QpProblem &qp, const WorkingSet &ws, Vec &x, Vec &le, Vec &li,
                            Vec &z, bool trusted = true, bool gray_ok = false,
                            bool release_ok = false, double cap = kInf) {
        return QpEngineTestAccess::enforce_cert(engine, qp, ws, x, le, li, z, opts, cap, trusted,
                                                gray_ok, release_ok, budget, counters);
    }
};

} // namespace

// THE REPAIR RECOVERS (mechanism 2's shape when the face is right): a gray row (inside the
// footprint margin, past tau_P) on a face whose unregularized solve meets it. The candidate holds
// and is adopted; the exported x and multipliers are the candidate's.
TEST(QpTerminalEnforce, FaceResolveRecoversAGrayRow) {
    Fixture f;
    const QpProblem qp = convex_qp();
    const WorkingSet ws(2, 1);
    const double d = 7.7e-6;
    Vec x = v({0.5 + 0.5 * d, 0.5 + 0.5 * d});
    Vec le = v({1e3});
    Vec li = v({0.0});
    Vec z = v({0.0, 0.0});
    ASSERT_EQ(terminal_certificate(qp, ws, x, le, li, z, f.opts, kInf, -1, true).reason,
              R::kRowGray);
    const auto o = f.run(qp, ws, x, le, li, z);
    EXPECT_EQ(o.action, A::kCertified);
    EXPECT_TRUE(o.cert.holds);
    EXPECT_NEAR(x(0), 0.5, 1e-12);
    EXPECT_NEAR(x(1), 0.5, 1e-12);
    EXPECT_NEAR(le(0), 0.5, 1e-10);
    EXPECT_EQ(f.counters.diagnostics.terminal_certificate.resolves, 1);
    EXPECT_EQ(f.counters.diagnostics.terminal_certificate.resolve_adoptions, 1);
    EXPECT_EQ(f.budget.resolves_left, kCertificateResolveBudget - 1);
    EXPECT_EQ(f.counters.factorizations, 0); // charged to resolves only
}

// Gray with the re-solves spent: a return when the walk allows one, else the walk's own answer,
// kInexact (qp-cert-contract; stage B refused it).
TEST(QpTerminalEnforce, GrayRowReturnsOrExitsInexactOnceTheResolvesAreSpent) {
    const QpProblem qp = convex_qp();
    const WorkingSet ws(2, 1);
    const double d = 7.7e-6;
    for (const bool allowed : {true, false}) {
        Fixture f;
        f.budget.resolves_left = 0;
        Vec x = v({0.5 + 0.5 * d, 0.5 + 0.5 * d});
        Vec le = v({1e3});
        Vec li = v({0.0});
        Vec z = v({0.0, 0.0});
        const Vec x_in = x;
        const auto o = f.run(qp, ws, x, le, li, z, true, allowed);
        EXPECT_EQ(o.action, allowed ? A::kReturnGray : A::kInexact);
        EXPECT_EQ(o.cert.reason, R::kRowGray);
        EXPECT_EQ(x, x_in); // nothing adopted
        EXPECT_EQ(f.counters.diagnostics.terminal_certificate.resolves, 0);
    }
}

// MECHANISM 1 (CRESC50): the zero-motion shortcut on a strongly curved face. The exported x is
// not stationary; the face re-solve reaches the face's exact minimizer, which holds. With the
// re-solves spent the exit is kInexact on kStationarity -- S names no member, so no return.
TEST(QpTerminalEnforce, ZeroMotionStationarityIsResolvedOrInexact) {
    Eigen::MatrixXd H(1, 1);
    H << 1e4;
    const QpProblem qp =
        make_qp(H, v({-1e-5}), none(1), Vec(0), none(1), Vec(0), v({-1.0}), v({1.0}));
    const WorkingSet ws(1, 0);
    {
        Fixture f;
        Vec x = v({0.0});
        Vec le(0), li(0);
        Vec z = v({0.0});
        const auto o = f.run(qp, ws, x, le, li, z);
        EXPECT_EQ(o.action, A::kCertified);
        EXPECT_NEAR(x(0), 1e-9, 1e-18);
    }
    {
        Fixture f;
        f.budget.resolves_left = 0;
        Vec x = v({0.0});
        Vec le(0), li(0);
        Vec z = v({0.0});
        const auto o = f.run(qp, ws, x, le, li, z, true, true, true);
        EXPECT_EQ(o.action, A::kInexact);
        EXPECT_EQ(o.cert.reason, R::kStationarity);
    }
}

// A SIGN failure the face re-solve cannot repair (the same face gives the same multiplier):
// released when allowed (the member named, its wrong-signed magnitude carried), at most
// kCertificateReturnBudget times per solve, then kInexact (the driver never takes it: sign).
TEST(QpTerminalEnforce, WrongSignReleasesTheMemberWithinItsBudget) {
    const QpProblem qp = one_row_qp(1.0); // lambda = -1.5
    WorkingSet ws(1, 1);
    ws.add_ineq(0);
    Fixture f;
    for (Index k = 0; k < kCertificateReturnBudget + 1; ++k) {
        Vec x = v({0.5});
        Vec le(0);
        Vec li = v({-1.5});
        Vec z = v({0.0});
        const auto o = f.run(qp, ws, x, le, li, z, true, false, true);
        EXPECT_EQ(o.cert.reason, R::kSign);
        if (k < kCertificateReturnBudget) {
            EXPECT_EQ(o.action, A::kRelease);
            EXPECT_TRUE(o.release_is_ineq);
            EXPECT_EQ(o.release_idx, 0);
            EXPECT_NEAR(o.release_violation, 1.5, 1e-12);
        } else {
            EXPECT_EQ(o.action, A::kInexact);
        }
    }
    EXPECT_EQ(f.budget.releases_left, 0);
    EXPECT_EQ(f.budget.resolves_left, 0); // both re-solves spent and refused by the certificate
    EXPECT_EQ(f.counters.diagnostics.terminal_certificate.resolve_adoptions, 0);
    // The walk not allowing a return (its minor cap): kInexact at once.
    Fixture g;
    Vec x = v({0.5});
    Vec le(0);
    Vec li = v({-1.5});
    Vec z = v({0.0});
    EXPECT_EQ(g.run(qp, ws, x, le, li, z, true, false, false).action, A::kInexact);
}

// MECHANISM 3 (HS84): a working inequality priced while the point sits inside it. The face
// re-solve puts x on the row (recovers); with the re-solves spent the row is released.
TEST(QpTerminalEnforce, PricedSlackRowIsResolvedOrReleased) {
    Eigen::MatrixXd Ai(1, 1);
    Ai << -1.0;
    const double x0 = -1.0 + 1.3e-5;
    const double lam = 19.0;
    const QpProblem qp = make_qp(Eigen::MatrixXd::Identity(1, 1), v({lam - x0}), none(1), Vec(0),
                                 Ai, v({1.0}), v({-10.0}), v({10.0}));
    WorkingSet ws(1, 1);
    ws.add_ineq(0);
    {
        Fixture f;
        Vec x = v({x0});
        Vec le(0);
        Vec li = v({lam});
        Vec z = v({0.0});
        const auto o = f.run(qp, ws, x, le, li, z);
        EXPECT_EQ(o.action, A::kCertified);
        EXPECT_NEAR(x(0), -1.0, 1e-14);
        EXPECT_GT(li(0), 0.0);
    }
    {
        Fixture f;
        f.budget.resolves_left = 0;
        Vec x = v({x0});
        Vec le(0);
        Vec li = v({lam});
        Vec z = v({0.0});
        const auto o = f.run(qp, ws, x, le, li, z, true, false, true);
        EXPECT_EQ(o.cert.reason, R::kComplementarity);
        EXPECT_EQ(o.action, A::kRelease);
        EXPECT_TRUE(o.release_is_ineq);
        EXPECT_EQ(o.release_idx, 0);
    }
}

// MECHANISM 4 (HS88/HS92, STEENBRB): a first-order exact point on an untrusted verdict gets ONE
// fresh inertia read of the terminal face. A saddle reads kWrong and exits kInexact
// (second_order_unverified, its curvature along the answer recorded); a local minimizer (x0
// pinned, the reduced face convex) reads kOk and is certified. One per solve.
TEST(QpTerminalEnforce, SecondOrderGetsOneInertiaReread) {
    Eigen::MatrixXd H(2, 2);
    H << -1.0, 0.0, 0.0, 1.0;
    {
        const QpProblem saddle = make_qp(H, v({0.0, 0.0}), none(2), Vec(0), none(2), Vec(0),
                                         v({-1.0, -1.0}), v({1.0, 1.0}));
        Fixture f;
        Vec x = v({0.0, 0.0});
        Vec le(0), li(0);
        Vec z = v({0.0, 0.0});
        const auto o = f.run(saddle, WorkingSet(2, 0), x, le, li, z, /*trusted=*/false, true, true);
        EXPECT_EQ(o.action, A::kInexact);
        EXPECT_EQ(o.cert.reason, R::kSecondOrderUnverified);
        EXPECT_EQ(o.cert.curvature, 0.0); // x = 0
        EXPECT_EQ(f.counters.diagnostics.terminal_certificate.inertia_rereads, 1);
        EXPECT_EQ(f.counters.diagnostics.terminal_certificate.inertia_reread_flips, 0);
        EXPECT_EQ(f.counters.diagnostics.terminal_certificate.resolves, 0); // nothing else is taken
    }
    {
        // min -1/2 x0^2 + 0.1 x0 + 1/2 x1^2 on the box: x* = (-1, 0), z0 = 1.1 at the lower bound.
        const QpProblem qp = make_qp(H, v({0.1, 0.0}), none(2), Vec(0), none(2), Vec(0),
                                     v({-1.0, -1.0}), v({1.0, 1.0}));
        WorkingSet ws(2, 0);
        ws.bound_state()[0] = BoundState::kAtLower;
        Fixture f;
        Vec x = v({-1.0, 0.0});
        Vec le(0), li(0);
        Vec z = v({1.1, 0.0});
        const auto o = f.run(qp, ws, x, le, li, z, false);
        EXPECT_EQ(o.action, A::kCertified);
        EXPECT_TRUE(o.cert.inertia_trusted);
        EXPECT_EQ(f.counters.diagnostics.terminal_certificate.inertia_reread_flips, 1);
        EXPECT_TRUE(f.budget.reread_spent);
        // A second untrusted exit in the same solve: the re-read is spent.
        Vec x2 = v({-1.0, 0.0});
        Vec z2 = v({1.1, 0.0});
        EXPECT_EQ(f.run(qp, ws, x2, le, li, z2, false).action, A::kInexact);
        EXPECT_EQ(f.counters.diagnostics.terminal_certificate.inertia_rereads, 1);
    }
}

// The three reasons whose point is not an answer of the subproblem -- a structural row, a bound,
// the row-accuracy cap -- refuse once the re-solves are spent (kNumericalError; no return names
// them). They are never kInexact.
TEST(QpTerminalEnforce, StructuralReasonsRefuseWhenTheRepairsAreSpent) {
    const QpProblem qp = convex_qp();
    const WorkingSet ws(2, 1);
    const auto refuse = [&](Vec x, Vec le, Vec li, Vec z, double cap) {
        Fixture f;
        f.budget.resolves_left = 0;
        const auto o = f.run(qp, ws, x, le, li, z, true, true, true, cap);
        EXPECT_EQ(o.action, A::kRefuse);
        return o.cert.reason;
    };
    EXPECT_EQ(refuse(v({0.5005, 0.5005}), v({0.4995}), v({0.0}), v({0.0, 0.0}), kInf),
              R::kRowStructural);
    EXPECT_EQ(refuse(v({-1e-6, 1.0 + 1e-6}), v({0.0}), v({0.0}), v({0.0, 0.0}), kInf), R::kBound);
    const Vec xc = v({0.75 + 4e-9, 0.25 - 4e-9});
    EXPECT_EQ(refuse(xc, v({-(xc(0) - 1.0)}), v({0.0}), v({0.0, 0.0}), 1e-9), R::kRowAccuracyCap);
}

// MECHANISM 5 and RULING 4: on a certified exit z is the re-priced z the certificate read (the
// walk's z was priced at its pass's EQP answer).
TEST(QpTerminalEnforce, CertifiedExitExportsTheRepricedMultipliers) {
    Eigen::MatrixXd H(2, 2);
    H << 2.0, 1.0, 1.0, 2.0;
    const QpProblem qp = make_qp(H, v({1.0, -2e-3}), none(2), Vec(0), none(2), Vec(0),
                                 v({0.0, -10.0}), v({10.0, 10.0}));
    WorkingSet ws(2, 0);
    ws.bound_state()[0] = BoundState::kAtLower;
    Fixture f;
    Vec x = v({0.0, 1e-3});
    Vec le(0), li(0);
    Vec z = v({1.0, 0.0});
    const auto o = f.run(qp, ws, x, le, li, z);
    EXPECT_EQ(o.action, A::kCertified);
    EXPECT_DOUBLE_EQ(z(0), 1.0 + 1e-3);
    EXPECT_EQ(z(1), 0.0);
    EXPECT_EQ(f.counters.diagnostics.terminal_certificate.resolves, 0);
}

// RULING 5, the certificate's half: a column the working set leaves free, exactly on a bound,
// is priced only when its residual is not negligible (above tau_D x the data scale); a
// negligible one keeps z = 0 and S reads it.
TEST(QpTerminalEnforce, FreeColumnOnABoundIsPricedOnlyPastNegligible) {
    // min 1/2 x^2 + s x on [0, 10] with x free at 0: the residual at x = 0 is s.
    for (const double s : {1e-3, 1e-12}) {
        const QpProblem qp = make_qp(Eigen::MatrixXd::Identity(1, 1), v({s}), none(1), Vec(0),
                                     none(1), Vec(0), v({0.0}), v({10.0}));
        const WorkingSet ws(1, 0);
        Vec zr;
        const auto c = terminal_certificate(qp, ws, v({0.0}), Vec(0), Vec(0), v({0.0}), QpOptions{},
                                            kInf, -1, true, &zr);
        EXPECT_TRUE(c.holds) << certificate_refusal_name(c.reason);
        EXPECT_EQ(zr(0), s > 1e-8 ? s : 0.0);
    }
}

// RULING 5, the export: on a certified point a free column carrying a (non-negligible,
// admissible) multiplier is reported at its bound; any other free column carries no multiplier.
TEST(QpTerminalEnforce, CertifiedBoundExportKeepsTheInvariant) {
    const QpProblem qp =
        make_qp(Eigen::MatrixXd::Identity(4, 4), v({0.0, 0.0, 0.0, 0.0}), none(4), Vec(0), none(4),
                Vec(0), v({0.0, 0.0, 1.0, -5.0}), v({10.0, 10.0, 1.0, 5.0}));
    // col 0 on its lower bound, z > 0: exported kAtLower. col 1 on its upper bound with z > 0
    // (wrong side, as a negligible boundary case would be): zeroed, stays free. col 2 on its
    // fixed bound: kFixed. col 3 pinned already: untouched.
    std::vector<BoundState> bs = {BoundState::kFree, BoundState::kFree, BoundState::kFree,
                                  BoundState::kAtUpper};
    const Vec x = v({0.0, 10.0, 1.0, 5.0});
    Vec z = v({0.3, 0.2, -0.4, -0.7});
    EXPECT_EQ(certified_bound_export(qp, x, z, bs), 2);
    EXPECT_EQ(bs[0], BoundState::kAtLower);
    EXPECT_EQ(bs[1], BoundState::kFree);
    EXPECT_EQ(bs[2], BoundState::kFixed);
    EXPECT_EQ(bs[3], BoundState::kAtUpper);
    EXPECT_EQ(z(0), 0.3);
    EXPECT_EQ(z(1), 0.0);
    EXPECT_EQ(z(2), -0.4);
    for (std::size_t i = 0; i < bs.size(); ++i) {
        if (bs[i] == BoundState::kFree) {
            EXPECT_EQ(z(static_cast<Index>(i)), 0.0);
        }
    }
}

// THE WALK: every kOptimal it returns holds the certificate, and its exported multipliers are
// the certificate's (no kFree column carries one).
TEST(QpTerminalEnforce, WalkKOptimalAlwaysHoldsTheCertificate) {
    Eigen::MatrixXd H(2, 2);
    H << -1.0, 0.0, 0.0, 1.0;
    const QpProblem nonconvex =
        make_qp(H, v({0.1, 0.0}), none(2), Vec(0), none(2), Vec(0), v({-1.0, -1.0}), v({1.0, 1.0}));
    for (const QpProblem &qp : {convex_qp(), nonconvex}) {
        for (const auto alg :
             {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
            QpOptions opts;
            opts.working_set_algebra = alg;
            const QpEngine engine(opts, 1, hven::linear::DensePolicy::kNever,
                                  hven::detail::QpExperimental{});
            const QpSolution s = engine.solve(qp);
            ASSERT_EQ(s.status, QpStatus::kOptimal);
            EXPECT_TRUE(s.certificate.holds) << certificate_refusal_name(s.certificate.reason);
            for (Index i = 0; i < qp.n(); ++i) {
                if (s.bound_state[static_cast<std::size_t>(i)] == BoundState::kFree) {
                    EXPECT_EQ(s.z(i), 0.0);
                }
            }
        }
    }
}

// refine_on_face: its answer is returned kOptimal only if it holds the certificate. A face whose
// exact solve prices its working row with the wrong sign (the face's own gates read no sign) is
// returned kInexact (qp-cert-contract; stage B returned false): the face's answer with its
// multipliers and the reading attached, counted inexact, not a refusal. A correct
// face is returned kOptimal with the certificate's z.
TEST(QpTerminalEnforce, RefineOnFaceIsEnforced) {
    const QpEngine engine(QpOptions{}, 1, hven::linear::DensePolicy::kNever,
                          hven::detail::QpExperimental{});
    QpSolution face;
    face.status = QpStatus::kOptimal;
    face.x = v({0.5});
    face.lambda_e = Vec(0);
    face.lambda_i = v({0.0});
    face.z = v({0.0});
    face.bound_state = {BoundState::kFree};
    face.ineq_active = {true};
    face.tr_active = {false};
    {
        QpSolution out;
        EXPECT_EQ(engine.refine_on_face(one_row_qp(1.0), face, QpSolveOverrides{}, out),
                  QpStatus::kInexact);
        EXPECT_EQ(out.status, QpStatus::kInexact);
        EXPECT_TRUE(out.certificate.read);
        EXPECT_FALSE(out.certificate.holds);
        EXPECT_EQ(out.certificate.reason, R::kSign);
        // O1: the raw kInexact exit names its public reason (a constructed kMultiplierSign).
        EXPECT_EQ(out.inexact_reason, hven::QpInexactReason::kMultiplierSign);
        EXPECT_FALSE(out.inexact_disposition.has_value()); // no SQP driver has decided it
        EXPECT_NEAR(out.x(0), 0.5, 1e-14);
        EXPECT_NEAR(out.lambda_i(0), -1.5, 1e-12); // kept, wrong-signed
        EXPECT_EQ(out.counters.diagnostics.terminal_certificate.refusals, 0);
        EXPECT_EQ(out.counters.diagnostics.terminal_certificate.inexact, 1);
    }
    {
        QpSolution out;
        ASSERT_EQ(engine.refine_on_face(one_row_qp(-1.0), face, QpSolveOverrides{}, out),
                  QpStatus::kOptimal);
        EXPECT_TRUE(out.certificate.holds);
        EXPECT_NEAR(out.x(0), 0.5, 1e-14);
        EXPECT_NEAR(out.lambda_i(0), 0.5, 1e-12);
        EXPECT_EQ(out.counters.diagnostics.terminal_certificate.refusals, 0);
        EXPECT_EQ(out.counters.diagnostics.terminal_certificate.inexact, 0);
    }
}

// refine_on_face reads a TRUST-REGION-PINNED column on the QP AS POSED. The solve holds such a
// column fixed at the caller's value; the certificate reads it at the effective bound it sits
// near (box intersected with the window), so the sign of its price and its price times its
// distance from that bound are read. Before this reading the column was a fixed column of the
// face problem -- unsigned, distance zero -- and all three faces below returned kOptimal.
//
// ANALYTIC. min 1/2 (x0^2 + x1^2) - 0.25 x0 + g1 x1 over [-10, 10]^2, radius 1 (window [-1, 1]^2),
// x0 free (x0 = 0.25), x1 pinned by the caller at 1 - off, near the window's upper bound. Its
// price is r1 = x1 + g1; at an upper bound the admissible sign is r1 <= 0.
//  * g1 = -0.5, off = 1e-12: r1 = +0.5, wrong-signed -> kInexact on kSign, and the SQP driver's
//    acceptance rule refuses it (a wrong sign is never accepted).
//  * g1 = -2, off = 1e-12: r1 = -1, admissible, price x distance 1e-12 inside the complementarity
//    budget -> kOptimal, the pin's price cleared from z as before.
//  * g1 = -2, off = 1e-3: admissible, but price x distance 1e-3 is past the budget -> kInexact on
//    kComplementarity, refused by the driver's rule (past its complementarity bound).
// The pin on the LOWER side (x1 = -1 + off, the window's lower bound -1, where the admissible
// sign is r1 >= 0; r1 = x1 + g1 again):
//  * g1 = +0.5, off = 1e-12: r1 = -1 + 1e-12 + 0.5 = -0.5 + 1e-12 <= 0 is wrong-signed at a lower
//    bound -> kInexact on kSign, sign measure |r1| = 0.5 (to 1e-9).
//  * g1 = +2, off = 1e-12: r1 = +1 + 1e-12 admissible, price x distance ~1e-12 -> kOptimal.
// A pin where the REAL box clamps the window (upper bound of column 1 = 0.5, window upper = 1, so
// the effective upper bound is 0.5): pin x1 = 0.5 - 1e-12, g1 = -2: r1 = x1 + g1 = -1.5 + ... =
// -1.5 (admissible at an upper bound), distance to the effective bound 1e-12, price x distance
// ~1.5e-12 within the budget -> kOptimal. Read against the window's upper bound 1 instead, the
// pin would sit 0.5 from its nearest bound with price 1.5, product 0.75, far past the budget ->
// kInexact; so kOptimal here proves the real bound is the one read.
// On every refused exit the exports are the documented convention for a walk answer
// (qp_problem.h): z(1) = 0 exactly and bound_state(1) is what the caller passed (kFree here).
namespace {
QpProblem tr_pinned_qp(double g1, double upper1 = 10.0) {
    return make_qp(Eigen::MatrixXd::Identity(2, 2), v({-0.25, g1}), none(2), Vec(0), none(2),
                   Vec(0), v({-10.0, -10.0}), v({10.0, upper1}));
}
QpSolution tr_pinned_face(double x1) {
    QpSolution face;
    face.status = QpStatus::kOptimal;
    face.x = v({0.25, x1});
    face.lambda_e = Vec(0);
    face.lambda_i = Vec(0);
    face.z = v({0.0, 0.0});
    face.bound_state = {BoundState::kFree, BoundState::kFree};
    face.ineq_active = {};
    face.tr_active = {false, true};
    return face;
}
bool driver_takes(QpStatus outcome, QpSolution &refined) {
    SqpCounters total;
    const QpInexactBounds b = qp_inexact_bounds(QpOptions{}, 1e-6, 1e-6);
    return face_refinement_taken(outcome, refined, b, total);
}
} // namespace

TEST(QpTerminalEnforce, RefineOnFaceReadsATrustRegionPinOnThePosedProblem) {
    const QpEngine engine(QpOptions{}, 1, hven::linear::DensePolicy::kNever,
                          hven::detail::QpExperimental{});
    QpSolveOverrides ov;
    ov.trust_region_radius = 1.0;
    {
        SCOPED_TRACE("wrong-signed price at the pinned column");
        QpSolution out;
        const QpStatus st =
            engine.refine_on_face(tr_pinned_qp(-0.5), tr_pinned_face(1.0 - 1e-12), ov, out);
        ASSERT_EQ(st, QpStatus::kInexact);
        EXPECT_FALSE(out.certificate.holds);
        EXPECT_EQ(out.certificate.reason, R::kSign);
        EXPECT_TRUE(out.certificate.fails(R::kSign));
        EXPECT_NEAR(out.certificate.sign, 0.5, 1e-9); // |r1| over the data scale max(1, ...) = 1
        EXPECT_EQ(out.x(1), 1.0 - 1e-12);             // the pin held
        EXPECT_EQ(out.z(1), 0.0);
        EXPECT_EQ(out.bound_state[1], BoundState::kFree);
        EXPECT_FALSE(driver_takes(st, out));
    }
    {
        SCOPED_TRACE("lower-side pin, wrong-signed price");
        QpSolution out;
        const QpStatus st =
            engine.refine_on_face(tr_pinned_qp(0.5), tr_pinned_face(-1.0 + 1e-12), ov, out);
        ASSERT_EQ(st, QpStatus::kInexact);
        EXPECT_EQ(out.certificate.reason, R::kSign);
        EXPECT_NEAR(out.certificate.sign, 0.5, 1e-9);
        EXPECT_EQ(out.z(1), 0.0);
        EXPECT_EQ(out.bound_state[1], BoundState::kFree);
        EXPECT_FALSE(driver_takes(st, out));
    }
    {
        SCOPED_TRACE("lower-side pin, admissible price");
        QpSolution out;
        const QpStatus st =
            engine.refine_on_face(tr_pinned_qp(2.0), tr_pinned_face(-1.0 + 1e-12), ov, out);
        ASSERT_EQ(st, QpStatus::kOptimal);
        EXPECT_TRUE(out.certificate.holds);
        EXPECT_EQ(out.z(1), 0.0);
        EXPECT_LE(out.certificate.complementarity, 1e-11);
        EXPECT_TRUE(driver_takes(st, out));
    }
    {
        SCOPED_TRACE("real box clamps the window: the effective upper bound is the real 0.5");
        QpSolution out;
        const QpStatus st =
            engine.refine_on_face(tr_pinned_qp(-2.0, 0.5), tr_pinned_face(0.5 - 1e-12), ov, out);
        ASSERT_EQ(st, QpStatus::kOptimal);
        EXPECT_TRUE(out.certificate.holds);
        EXPECT_EQ(out.z(1), 0.0);
        EXPECT_LE(out.certificate.complementarity, 1e-11);
        EXPECT_TRUE(driver_takes(st, out));
    }
    {
        SCOPED_TRACE("admissible price inside the complementarity budget");
        QpSolution out;
        const QpStatus st =
            engine.refine_on_face(tr_pinned_qp(-2.0), tr_pinned_face(1.0 - 1e-12), ov, out);
        ASSERT_EQ(st, QpStatus::kOptimal);
        EXPECT_TRUE(out.certificate.holds);
        EXPECT_NEAR(out.x(0), 0.25, 1e-14);
        EXPECT_EQ(out.x(1), 1.0 - 1e-12);
        EXPECT_EQ(out.z(1), 0.0) << "a trust-region pin leaves no price behind";
        EXPECT_LE(out.certificate.complementarity, 1e-11);
        EXPECT_TRUE(driver_takes(st, out));
    }
    {
        SCOPED_TRACE("admissible price, distance past the complementarity budget");
        QpSolution out;
        const QpStatus st =
            engine.refine_on_face(tr_pinned_qp(-2.0), tr_pinned_face(1.0 - 1e-3), ov, out);
        ASSERT_EQ(st, QpStatus::kInexact);
        EXPECT_EQ(out.certificate.reason, R::kComplementarity);
        EXPECT_FALSE(out.certificate.fails(R::kSign));
        EXPECT_GT(out.certificate.complementarity, 1e-4);
        EXPECT_EQ(out.z(1), 0.0);
        EXPECT_EQ(out.bound_state[1], BoundState::kFree);
        EXPECT_FALSE(driver_takes(st, out));
    }
}

// O1 THROUGH QpEngine::solve (the walk's run() exit; RefineOnFaceIsEnforced covers the face
// exit): a solve that ends kInexact names its public reason -- the certificate's failed conjunct
// (public_inexact_reason) -- and carries no disposition, which only an SQP driver stamps. The
// cells are the oracle-harness fixtures whose base-arm replay (hven_qp_oracle_replay, the walk as
// dumped) ends kInexact, one per reason they reach: LEWISPOL's elastic rung (row_feasibility; the
// oracle's optimum is 7.618682952675449, see QpWalkDegen.TheStrictRowCertificateRefuses...),
// CRESC50's second-order correction (stationarity; nonconvex, IPOPT local optimum -15.0953) and
// STEENBRB's restoration QP 5 (second_order_unverified; an untrusted nonconvex face). Which exit a
// delicate solve reaches is path-dependent (support/route_reference.h): the status and reason are
// pinned on the reference build; elsewhere the portable contract is asserted, which includes the
// reason's identity on any kInexact answer.
TEST(QpTerminalEnforce, TheWalksKInexactExitNamesItsReason) {
    struct Cell {
        const char *dir;
        const char *file;
        hven::QpInexactReason reason;
        R refusal;
    };
    const Cell cells[] = {
        {HVEN_QP_WALK_DEGEN_FIXTURES, "Ad_LEWISPOL_m0_rung3.txt",
         hven::QpInexactReason::kRowFeasibility, R::kRowGray},
        {HVEN_QP_DEGEN_FIXTURES, "Ad_CRESC50_m207_soc.txt", hven::QpInexactReason::kStationarity,
         R::kStationarity},
        {HVEN_QP_E2D4_FIXTURES, "Cs_STEENBRB_qp5.txt",
         hven::QpInexactReason::kSecondOrderUnverified, R::kSecondOrderUnverified},
    };
    for (const Cell &c : cells) {
        SCOPED_TRACE(c.file);
        const hven::test_support::QpDump d =
            hven::test_support::load_qp_dump(std::string(c.dir) + "/" + c.file);
        // The replay's base arm: the dumped options (an external dump: the defaults) and the
        // dump's own experimental configuration.
        const QpSolution s =
            hven::test_support::solve_qp_dump(d, d.external ? QpOptions{} : d.opts);
        EXPECT_FALSE(s.inexact_disposition.has_value()) << "no SQP driver has decided it";
#if HVEN_TEST_ROUTE_REFERENCE
        ASSERT_EQ(s.status, QpStatus::kInexact) << hven::test_support::qp_status_route_string(s);
        EXPECT_EQ(s.certificate.reason, c.refusal);
        ASSERT_TRUE(s.inexact_reason.has_value()) << "the run() exit left the reason unstamped";
        EXPECT_EQ(*s.inexact_reason, c.reason);
#else
        (void)c.reason;
        (void)c.refusal;
        (void)hven::test_support::expect_portable_feasible_status(
            s, std::string("QpTerminalEnforce.TheWalksKInexactExitNamesItsReason.") + c.file);
#endif
    }
}
