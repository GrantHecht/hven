// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// qp-cert-contract: THE DRIVER'S ONE ACCEPTANCE RULE for a kInexact QP answer
// (detail/sqp/qp_inexact_acceptance.h; docs/notes/2026-12-qp-certificate-driver-contract.md
// section 4.2 as ruled). Its edges: a reading exactly at its bound is accepted and the next
// double above it is not; the bound is max(tau, 0.1 x the SQP tolerance) at the configured
// QP tolerances; a failed sign conjunct is never accepted, whichever condition was named
// first, nor a dual-sign reading past the SQP's optimality_tol (R2'); an unverified
// second order needs x'Hx >= 0; NaN never passes; and what the driver does with each verdict.
// End to end: an SQP solve whose rows carry raw kInexact QP answers hands each row's reason
// and disposition to the iteration callback unchanged.

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/model/problem_access.h>
#include <hven/detail/qp/walk/terminal_certificate.h>
#include <hven/detail/qp/walk/walk_engine.h>
#include <hven/detail/qp/working_set.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/solver/iteration_record.h>
#include <hven/solver/solve_result.h>
#include <hven/sqp/sqp_options.h>
#include <hven/trace/json_lines_trace_sink.h>

#include "qp/support/qp_as_nlp_model.h"
#include "qp/support/qp_dump.h"
#include "support/route_reference.h"
#include "support/sqp_walk.h"

namespace hven {
namespace {

using detail::QpCertificateRefusal;
using detail::QpInexactBounds;
using detail::QpInexactSite;
using detail::QpInexactVerdict;
using detail::QpProblem;
using detail::QpSolution;
using detail::TerminalCertificate;
using hven::test_support::with_sqp_walk;
using R = QpCertificateRefusal;

const double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf() { return std::numeric_limits<double>::infinity(); }

QpInexactBounds default_bounds() {
    const SqpOptions o; // qp tolerances 1e-9, SQP tolerances 1e-6
    return detail::qp_inexact_bounds(o.qp, o.common.feasibility_tol, o.common.optimality_tol);
}

// A failed reading with every first-order reading at zero and a convex H.
TerminalCertificate failing(R reason) {
    TerminalCertificate c;
    c.read = true;
    c.holds = false;
    c.reason = reason;
    if (reason != R::kNone) {
        c.failed = 1u << static_cast<unsigned>(reason);
    }
    return c;
}

double above(double x) { return std::nextafter(x, std::numeric_limits<double>::infinity()); }

TEST(QpInexactAcceptance, BoundsAreTheLargerOfTheCertificateToleranceAndADecadeUnderTheSqps) {
    // Defaults: tau_P = tau_S = 10 x 1e-9 = 1e-8, tau_C = 100 x 1e-9 = 1e-7; 0.1 x 1e-6 = 1e-7.
    const QpInexactBounds d = default_bounds();
    EXPECT_DOUBLE_EQ(d.row, 1e-7);
    EXPECT_DOUBLE_EQ(d.stationarity, 1e-7);
    EXPECT_DOUBLE_EQ(d.complementarity, 1e-7);
    EXPECT_DOUBLE_EQ(d.sign, 1e-8);      // tau_D alone: never widened toward the SQP tolerance
    EXPECT_DOUBLE_EQ(d.dual_sign, 1e-6); // R2': the SQP's optimality_tol, absolute
    // A tight SQP tolerance: the certificate's own tolerance is the floor -- the rule never asks
    // for more than the certificate does.
    QpOptions qp;
    const QpInexactBounds t = detail::qp_inexact_bounds(qp, 1e-9, 1e-9);
    EXPECT_DOUBLE_EQ(t.row, detail::kCertificateRowFactor * qp.feasibility_tol);
    EXPECT_DOUBLE_EQ(t.stationarity, detail::kCertificateStationarityFactor * qp.optimality_tol);
    EXPECT_DOUBLE_EQ(t.complementarity,
                     detail::kCertificateComplementarityFactor * qp.feasibility_tol);
    // Rows read the SQP's feasibility tolerance; stationarity, signs and complementarity its
    // optimality tolerance.
    const QpInexactBounds m = detail::qp_inexact_bounds(qp, 1e-4, 1e-2);
    EXPECT_DOUBLE_EQ(m.row, 1e-5);
    EXPECT_DOUBLE_EQ(m.stationarity, 1e-3);
    EXPECT_DOUBLE_EQ(m.complementarity, 1e-3);
}

TEST(QpInexactAcceptance, ExactlyAtTheBoundIsAcceptedAndTheNextDoubleIsNot) {
    const QpInexactBounds b = default_bounds();
    const auto verdict_with = [&](R reason, double TerminalCertificate::*field, double value) {
        TerminalCertificate c = failing(reason);
        c.*field = value;
        return detail::qp_inexact_verdict(c, b);
    };
    struct Case {
        R reason;
        double TerminalCertificate::*field;
        double bound;
    };
    for (const Case &k :
         {Case{R::kRowGray, &TerminalCertificate::row, b.row},
          Case{R::kRowGray, &TerminalCertificate::bound, b.row},
          Case{R::kStationarity, &TerminalCertificate::stationarity, b.stationarity},
          Case{R::kComplementarity, &TerminalCertificate::complementarity, b.complementarity}}) {
        EXPECT_EQ(verdict_with(k.reason, k.field, k.bound), QpInexactVerdict::kAccepted);
        EXPECT_EQ(verdict_with(k.reason, k.field, above(k.bound)),
                  QpInexactVerdict::kRefusedReading);
        EXPECT_EQ(verdict_with(k.reason, k.field, kNaN), QpInexactVerdict::kRefusedReading);
    }
    // The sign reading against tau_D (b.sign), refused as a SIGN past it.
    EXPECT_EQ(verdict_with(R::kStationarity, &TerminalCertificate::sign, b.sign),
              QpInexactVerdict::kAccepted);
    EXPECT_EQ(verdict_with(R::kStationarity, &TerminalCertificate::sign, above(b.sign)),
              QpInexactVerdict::kRefusedSign);
    EXPECT_EQ(verdict_with(R::kStationarity, &TerminalCertificate::sign, kNaN),
              QpInexactVerdict::kRefusedSign);
}

// THE BLOCKER, AT THE RULE: the reading orders P before D, so an answer whose FIRST
// failure is a gray row inside its bound may carry a sign failure behind it. It is refused, on the
// sign conjunct's own bit and on the sign reading, each alone.
TEST(QpInexactAcceptance, AGrayRowFirstWithASignFailureBehindItIsRefused) {
    const QpInexactBounds b = default_bounds();
    TerminalCertificate c = failing(R::kRowGray);
    c.row = 5e-8; // inside its bound: the gray row alone is accepted
    ASSERT_EQ(detail::qp_inexact_verdict(c, b), QpInexactVerdict::kAccepted);
    // The sign conjunct failed behind it (bit set), whatever its reading says.
    TerminalCertificate bit = c;
    bit.failed |= 1u << static_cast<unsigned>(R::kSign);
    EXPECT_TRUE(bit.fails(R::kSign));
    EXPECT_EQ(bit.reason, R::kRowGray);
    EXPECT_EQ(detail::qp_inexact_verdict(bit, b), QpInexactVerdict::kRefusedSign);
    // A sign reading past tau_D refuses on its own, even below the 0.1 x 1e-6 = 1e-7 that
    // bounded it before the review.
    TerminalCertificate reading = c;
    reading.sign = 5e-8;
    EXPECT_EQ(detail::qp_inexact_verdict(reading, b), QpInexactVerdict::kRefusedSign);
    // Behind a stationarity or complementarity first reason, and with the second order also
    // unverified: refused all the same, counted as a sign.
    for (const R first : {R::kStationarity, R::kComplementarity, R::kSecondOrderUnverified}) {
        TerminalCertificate k = failing(first);
        k.failed |= 1u << static_cast<unsigned>(R::kSign);
        EXPECT_EQ(detail::qp_inexact_verdict(k, b), QpInexactVerdict::kRefusedSign)
            << detail::certificate_refusal_name(first);
    }
    SqpCounters counters;
    QpSolution s;
    s.status = QpStatus::kInexact;
    s.x = Vec::Zero(1);
    s.lambda_i = Vec::Constant(1, -5e4);
    s.certificate = bit;
    EXPECT_FALSE(detail::resolve_qp_inexact(s, b, QpInexactSite::kMain, counters));
    EXPECT_EQ(s.status, QpStatus::kNumericalError);
    EXPECT_EQ(s.lambda_i(0), 0.0); // the wrong-signed multiplier is never adopted
    EXPECT_EQ(counters.diagnostics.qp_inexact_refused_multiplier_sign, 1);
    EXPECT_EQ(counters.diagnostics.qp_inexact_accepted_row_feasibility, 0);
}

// REVIEW R2': the answer's own multipliers in the NLP's absolute stationarity units
// (TerminalCertificate::dual_sign) against the SQP's optimality_tol, however the certificate's
// global-scale sign conjunct read them.
TEST(QpInexactAcceptance, TheDualSignReadingIsBoundedByTheSqpOptimalityTolerance) {
    const QpInexactBounds b = default_bounds();
    TerminalCertificate c = failing(R::kRowGray);
    c.row = 5e-8;
    // HS101's shape (harness, restoration major 15): lambda = -3.5e-12 on a row with
    // ||a||inf = 1.4e5 reads 4.8e-7 -- under 1e-6: a rounding-level price, accepted.
    c.dual_sign = 3.5e-12 * 1.376e5;
    EXPECT_EQ(detail::qp_inexact_verdict(c, b), QpInexactVerdict::kAccepted);
    c.dual_sign = b.dual_sign; // exactly at the bound
    EXPECT_EQ(detail::qp_inexact_verdict(c, b), QpInexactVerdict::kAccepted);
    c.dual_sign = above(b.dual_sign);
    EXPECT_EQ(detail::qp_inexact_verdict(c, b), QpInexactVerdict::kRefusedSign);
    c.dual_sign = 5e4; // the review's masked multiplier, whatever the global sign reading says
    c.sign = 5e4 / 1e12;
    EXPECT_FALSE(c.fails(R::kSign));
    EXPECT_EQ(detail::qp_inexact_verdict(c, b), QpInexactVerdict::kRefusedSign);
    c.dual_sign = kNaN;
    EXPECT_EQ(detail::qp_inexact_verdict(c, b), QpInexactVerdict::kRefusedSign);
}

TEST(QpInexactAcceptance, NegativeCurvatureIsRefusedWhenTheSecondOrderIsUnverified) {
    const QpInexactBounds b = default_bounds();
    TerminalCertificate c = failing(R::kSecondOrderUnverified);
    c.nonconvex = true;
    c.inertia_trusted = false;
    c.curvature = -1e-12;
    EXPECT_EQ(detail::qp_inexact_verdict(c, b), QpInexactVerdict::kRefusedCurvature);
    c.curvature = kNaN;
    EXPECT_EQ(detail::qp_inexact_verdict(c, b), QpInexactVerdict::kRefusedCurvature);
    c.curvature = 0.0; // exactly at the bound
    EXPECT_EQ(detail::qp_inexact_verdict(c, b), QpInexactVerdict::kAccepted);
    c.curvature = 0.068;
    EXPECT_EQ(detail::qp_inexact_verdict(c, b), QpInexactVerdict::kAccepted);
    // A first-order failure whose second order is ALSO unverified needs the curvature too.
    TerminalCertificate g = failing(R::kRowGray);
    g.row = 5e-8;
    g.nonconvex = true;
    g.inertia_trusted = false;
    g.curvature = -1.0;
    EXPECT_EQ(detail::qp_inexact_verdict(g, b), QpInexactVerdict::kRefusedCurvature);
    // A trusted verdict, or a convex H, reads no curvature.
    g.inertia_trusted = true;
    EXPECT_EQ(detail::qp_inexact_verdict(g, b), QpInexactVerdict::kAccepted);
    g.inertia_trusted = false;
    g.nonconvex = false;
    EXPECT_EQ(detail::qp_inexact_verdict(g, b), QpInexactVerdict::kAccepted);
}

TEST(QpInexactAcceptance, TheReasonsThatAreNotInexactAreNeverAccepted) {
    for (const R r : {R::kNone, R::kRowStructural, R::kBound, R::kRowAccuracyCap}) {
        EXPECT_EQ(detail::qp_inexact_verdict(failing(r), default_bounds()),
                  QpInexactVerdict::kRefusedReading)
            << detail::certificate_refusal_name(r);
    }
}

QpSolution inexact_answer(R reason, double row) {
    QpSolution s;
    s.status = QpStatus::kInexact;
    s.x = Vec::Constant(2, 0.5);
    s.lambda_e = Vec::Constant(1, 2.0);
    s.lambda_i = Vec::Constant(1, 3.0);
    s.z = Vec::Constant(2, 4.0);
    s.certificate = failing(reason);
    s.certificate.row = row;
    return s;
}

TEST(QpInexactAcceptance, AnAcceptedAnswerIsAnOrdinaryStepAndARefusedOneAFailedSubproblem) {
    const QpInexactBounds b = default_bounds();
    SqpCounters c;
    QpSolution ok = inexact_answer(R::kRowGray, 5e-8);
    EXPECT_TRUE(detail::resolve_qp_inexact(ok, b, QpInexactSite::kElastic, c));
    EXPECT_EQ(ok.status, QpStatus::kOptimal);
    EXPECT_EQ(ok.lambda_i(0), 3.0);     // multipliers adopted
    EXPECT_FALSE(ok.certificate.holds); // the reading still says what it was
    EXPECT_EQ(c.diagnostics.qp_inexact_accepted_row_feasibility, 1);
    EXPECT_EQ(c.diagnostics.qp_inexact_accepted_elastic, 1);

    QpSolution bad = inexact_answer(R::kRowGray, 5e-7);
    bad.bound_state = {BoundState::kAtLower, BoundState::kAtUpper};
    bad.bound_exports = {1}; // column 1 was exported at its bound; column 0 was the walk's own pin
    EXPECT_FALSE(detail::resolve_qp_inexact(bad, b, QpInexactSite::kMain, c));
    EXPECT_EQ(bad.status, QpStatus::kNumericalError);
    EXPECT_EQ(bad.lambda_e.lpNorm<Eigen::Infinity>(), 0.0);
    EXPECT_EQ(bad.lambda_i.lpNorm<Eigen::Infinity>(), 0.0);
    EXPECT_EQ(bad.z.lpNorm<Eigen::Infinity>(), 0.0);
    EXPECT_EQ(bad.x(0), 0.5); // the point stays: the failure step may still judge it
    EXPECT_EQ(bad.bound_state[0], BoundState::kAtLower);
    EXPECT_EQ(bad.bound_state[1], BoundState::kFree); // the export is taken back
    EXPECT_EQ(c.diagnostics.qp_inexact_refused_residual, 1);
    EXPECT_EQ(c.diagnostics.qp_inexact_accepted_main, 0);

    QpSolution sign = inexact_answer(R::kSign, 0.0);
    EXPECT_FALSE(detail::resolve_qp_inexact(sign, b, QpInexactSite::kSoc, c));
    EXPECT_EQ(c.diagnostics.qp_inexact_refused_multiplier_sign, 1);

    // Any other status passes through untouched and uncounted.
    for (const QpStatus st : {QpStatus::kOptimal, QpStatus::kNumericalError,
                              QpStatus::kIterationLimit, QpStatus::kInfeasible}) {
        QpSolution s = inexact_answer(R::kRowGray, 5e-7);
        s.status = st;
        EXPECT_FALSE(detail::resolve_qp_inexact(s, b, QpInexactSite::kMain, c));
        EXPECT_EQ(s.status, st);
        EXPECT_EQ(s.lambda_i(0), 3.0);
    }
    EXPECT_EQ(c.diagnostics.qp_inexact_refused_residual, 1);
    // The two partitions of the accepted count agree.
    EXPECT_EQ(c.diagnostics.qp_inexact_accepted_row_feasibility +
                  c.diagnostics.qp_inexact_accepted_stationarity +
                  c.diagnostics.qp_inexact_accepted_complementarity +
                  c.diagnostics.qp_inexact_accepted_second_order_unverified,
              c.diagnostics.qp_inexact_accepted_main + c.diagnostics.qp_inexact_accepted_soc +
                  c.diagnostics.qp_inexact_accepted_elastic +
                  c.diagnostics.qp_inexact_accepted_face);
}

// THE ANSWER GUARD'S TAKE-BACK, FIELD BY FIELD (v0.2.1 repair round 2): a solved walk answer
// whose bound prices are one entry too long is refused into the walk's own failed exit -- status,
// multipliers at the subproblem's sizes, no exports, no inexact reason, a failed exit's
// second-order report, the iterate and the cost kept -- and the walk that produced it is left as
// its own failure leaves it: no hot handle, and the next solve on it is the solve a walk with no
// trusted cache runs (no factorization reused), not a reuse of the refused answer's K0.
TEST(QpAnswerGuard, ARefusedWalkAnswerIsTheWalksFailedExitInTheAnswerAndTheEngine) {
    QpProblem qp; // min 1/2|x|^2 - x0 - 2 x1  s.t.  x0 + x1 <= 1,  0 <= x <= 10: row + bound active
    qp.H = Eigen::MatrixXd::Identity(2, 2).sparseView();
    qp.g = Vec(2);
    qp.g << -1.0, -2.0;
    qp.Ae.resize(0, 2);
    qp.be = Vec(0);
    Eigen::MatrixXd ai(1, 2);
    ai << 1.0, 1.0;
    qp.Ai = ai.sparseView();
    qp.bi = Vec::Constant(1, 1.0);
    qp.lower = Vec::Zero(2);
    qp.upper = Vec::Constant(2, 10.0);
    QpOptions opts;
    opts.working_set_algebra = QpWorkingSetAlgebra::kSchurBorder;
    const auto engine = [&] {
        return std::make_unique<detail::QpEngine>(opts, 0, hven::linear::DensePolicy::kNever,
                                                  detail::QpExperimental{});
    };
    const auto refused_engine = engine();
    QpSolution qs = refused_engine->solve(qp);
    ASSERT_EQ(qs.status, QpStatus::kOptimal);
    ASSERT_NE(refused_engine->hot_state(), nullptr) << "premise: a solved walk's cache is trusted";
    ASSERT_NE(qs.second_order.value, QpSecondOrder::kUnverified) << "premise: a report to clear";
    const Vec x = qs.x;
    const Index minors = qs.counters.minor_iters;
    // The working set's activity is KEPT by a refusal (take_back_qp_answer): the active row, and a
    // trust-region pin marked by hand (the solve ran without a radius) to give the check a pattern.
    ASSERT_EQ(qs.ineq_active, std::vector<bool>({true})) << "premise: the row is active";
    qs.tr_active = {true, false};
    const std::vector<bool> ineq_active = qs.ineq_active;
    const std::vector<bool> tr_active = qs.tr_active;
    qs.z.conservativeResize(3);
    qs.z(2) = 0.0;
    ASSERT_TRUE(detail::admit_qp_answer(*refused_engine, qp, qs));
    EXPECT_EQ(qs.status, QpStatus::kNumericalError);
    EXPECT_EQ(qs.lambda_e.size(), 0);
    ASSERT_EQ(qs.lambda_i.size(), 1);
    EXPECT_EQ(qs.lambda_i(0), 0.0);
    ASSERT_EQ(qs.z.size(), 2);
    EXPECT_EQ(qs.z.lpNorm<Eigen::Infinity>(), 0.0);
    EXPECT_EQ(qs.x, x);
    EXPECT_EQ(qs.counters.minor_iters, minors);
    EXPECT_EQ(qs.bound_state.size(), 2u);
    EXPECT_TRUE(qs.bound_exports.empty());
    EXPECT_EQ(qs.ineq_active, ineq_active);
    EXPECT_EQ(qs.tr_active, tr_active);
    EXPECT_FALSE(qs.inexact_reason.has_value());
    EXPECT_FALSE(qs.inexact_disposition.has_value());
    EXPECT_EQ(qs.second_order.value, QpSecondOrder::kUnverified);
    EXPECT_FALSE(qs.second_order.diagnostics.convexity_basis.has_value());
    EXPECT_FALSE(qs.second_order.diagnostics.indication.has_value());
    EXPECT_EQ(refused_engine->hot_state(), nullptr);
    // The next subproblem, seeded from the refused answer: the same solve on the refused walk as
    // on a walk whose cache no solve ever trusted.
    const auto untrusted_engine = engine();
    QpSolution seed = qs;
    seed.x.setZero();
    const QpSolution next = refused_engine->solve(qp, seed, QpSolveOverrides{});
    const QpSolution native = untrusted_engine->solve(qp, seed, QpSolveOverrides{});
    EXPECT_FALSE(next.counters.diagnostics.k0_reused);
    EXPECT_EQ(next.counters.diagnostics.k0_reused, native.counters.diagnostics.k0_reused);
    EXPECT_EQ(next.counters.factorizations, native.counters.factorizations);
    EXPECT_EQ(next.counters.minor_iters, native.counters.minor_iters);
    EXPECT_EQ(next.x, native.x);
}

TEST(QpInexactAcceptance, AFaceRefinementIsTakenWhenOptimalOrAcceptedInexact) {
    const QpInexactBounds b = default_bounds();
    SqpCounters c;
    QpSolution r = inexact_answer(R::kComplementarity, 0.0);
    EXPECT_TRUE(detail::face_refinement_taken(QpStatus::kOptimal, r, b, c));
    EXPECT_FALSE(detail::face_refinement_taken(QpStatus::kNumericalError, r, b, c));
    EXPECT_EQ(c.diagnostics.qp_inexact_accepted_face, 0);
    EXPECT_TRUE(detail::face_refinement_taken(QpStatus::kInexact, r, b, c));
    EXPECT_EQ(r.status, QpStatus::kOptimal);
    EXPECT_EQ(c.diagnostics.qp_inexact_accepted_face, 1);
    EXPECT_EQ(c.diagnostics.qp_inexact_accepted_complementarity, 1);
    QpSolution far = inexact_answer(R::kRowGray, 3.9e-6); // a far-off face answer: 39x the bound
    EXPECT_FALSE(detail::face_refinement_taken(QpStatus::kInexact, far, b, c));
    EXPECT_EQ(c.diagnostics.qp_inexact_refused_residual, 1);
}

// =====================================================================
// THE BLOCKER, END TO END THROUGH THE CERTIFICATE AND THE RULE (review R5; R2' as ruled).
//
// The step subproblem of `min x0 + S x1  s.t.  x0 <= 0,  x0 in [-1, 1], x1 in [0, 1]` at the
// non-KKT point x = (0, 0), with a third free column carrying an equality row the answer misses by
// 5e-8 relative (a GRAY row, inside the structural margin and inside the driver's row bound 1e-7):
//     min d0 + S d1 - 1e3 d2   s.t.  d0 <= 0,  d2 = 0,  d0 in [-1, 1], d1 in [0, 1], d2 in [-10,
//     10]
// read at d = (0, 0, 5e-8) with lambda_i = -1 (the row's price cancels g0 = 1: stationary, and
// WRONG-SIGNED -- the true answer is d0 = -1 with lambda_i = 0), lambda_e = 1e3 (prices column 2),
// and column 1 pinned at its lower bound with z1 = S >= 0. S = 1e12 is the LARGE UNRELATED COLUMN:
// it enters no row and is the global data scale the certificate's sign conjunct divides by, so the
// -1 reads 1e-12 there -- masked -- and the gray row is named first; the old rule (refuse only on
// reason kSign; accept every first-order reading <= 1e-7) ACCEPTED the answer and adopted
// lambda_i = -1. The rule now reads the answer's multipliers in the NLP's absolute units
// (dual_sign, |lambda^-| max(1, ||a||inf) >= 1 in every mode) against optimality_tol 1e-6.
// Each mode is the same subproblem as a scaled driver poses it: rows scaled (the inequality and
// equality rows by 1e-3, their prices by 1e3), or columns scaled (column 0 by 1e-3: g0, a_00 and
// its box carry the factor, its price unchanged).
// =====================================================================
struct MaskedSignMode {
    const char *name;
    double a_i0;     // the inequality row's coefficient on column 0
    double g0;       // the objective on column 0
    double lambda_i; // the row's (wrong-signed) price
    double a_e2;     // the equality row's coefficient on column 2
    double x2;       // the gray miss
    double lambda_e; // the equality row's price
    double box0;     // column 0's box half-width
};

QpProblem masked_sign_qp(const MaskedSignMode &m, double big) {
    QpProblem qp;
    const Index n = 3;
    qp.H = SpMatRM(n, n); // the exact Hessian of a linear model: zero
    qp.g = Vec(n);
    qp.g << m.g0, big, -1e3;
    qp.Ai = SpMatRM(1, n);
    qp.Ai.insert(0, 0) = m.a_i0;
    qp.Ai.makeCompressed();
    qp.bi = Vec::Zero(1);
    qp.Ae = SpMatRM(1, n);
    qp.Ae.insert(0, 2) = m.a_e2;
    qp.Ae.makeCompressed();
    qp.be = Vec::Zero(1);
    qp.lower = Vec(n);
    qp.lower << -m.box0, 0.0, -10.0;
    qp.upper = Vec(n);
    qp.upper << m.box0, 1.0, 10.0;
    return qp;
}

TEST(QpInexactAcceptance, AMaskedWrongSignIsReadAndRefusedInEveryScalingMode) {
    constexpr double kBig = 1e12;
    const MaskedSignMode modes[] = {
        {"unscaled", 1.0, 1.0, -1.0, 1.0, 5e-8, 1e3, 1.0},
        {"row-scaled", 1e-3, 1.0, -1e3, 1e-3, 5e-5, 1e6, 1.0},
        {"column-scaled", 1e-3, 1e-3, -1.0, 1.0, 5e-8, 1e3, 1e3},
    };
    const SqpOptions sqp; // the driver's defaults: SQP tolerances 1e-6, QP 1e-9
    const QpInexactBounds b =
        detail::qp_inexact_bounds(sqp.qp, sqp.common.feasibility_tol, sqp.common.optimality_tol);
    for (const MaskedSignMode &m : modes) {
        SCOPED_TRACE(m.name);
        const QpProblem qp = masked_sign_qp(m, kBig);
        detail::WorkingSet ws(3, 1);
        ws.add_ineq(0);
        ws.bound_state()[1] = BoundState::kAtLower;
        Vec x(3);
        x << 0.0, 0.0, m.x2;
        const Vec le = Vec::Constant(1, m.lambda_e);
        const Vec li = Vec::Constant(1, m.lambda_i);
        const TerminalCertificate c =
            detail::terminal_certificate(qp, ws, x, le, li, Vec::Zero(3), sqp.qp, kInf(), -1, true);
        // The point is stationary and feasible but for the gray row: only the sign is wrong.
        EXPECT_LE(c.stationarity, 1e-15);
        EXPECT_GE(c.data_scale, kBig) << "the unrelated column is the global data scale";
        // The certificate's global-scale sign conjunct is masked (it passes), the NLP-unit
        // reading is not.
        EXPECT_LE(c.sign, 1e-8) << "premise: divided by the global scale the sign passes D";
        EXPECT_FALSE(c.fails(R::kSign));
        EXPECT_GE(c.dual_sign, 1.0) << "in the NLP's units the wrong sign reads at full size";
        EXPECT_EQ(c.reason, R::kRowGray) << detail::certificate_refusal_name(c.reason);
        EXPECT_TRUE(c.fails(R::kRowGray));
        EXPECT_LE(c.row, b.row) << "premise: the gray row alone is inside the driver's bound";
        // The rule refuses it; the driver's consumer turns it into a failed subproblem and never
        // adopts the wrong-signed price.
        EXPECT_EQ(detail::qp_inexact_verdict(c, b), QpInexactVerdict::kRefusedSign);
        QpSolution s;
        s.status = QpStatus::kInexact;
        s.x = x;
        s.lambda_e = le;
        s.lambda_i = li;
        s.z = Vec::Zero(3);
        s.certificate = c;
        SqpCounters counters;
        EXPECT_FALSE(detail::resolve_qp_inexact(s, b, QpInexactSite::kMain, counters));
        EXPECT_EQ(s.status, QpStatus::kNumericalError);
        EXPECT_EQ(s.lambda_i(0), 0.0);
        EXPECT_EQ(counters.diagnostics.qp_inexact_refused_multiplier_sign, 1);
        EXPECT_EQ(counters.diagnostics.qp_inexact_accepted_row_feasibility, 0);
        // The certificate fails on the gray row; without it the walk COULD certify this point
        // (the sign is masked at QP level): the NLP's dual-sign conjunct is the backstop there
        // (NlpDualSignConjunct, test_warm_ingest_complementarity.cpp).
        EXPECT_FALSE(c.holds);
    }
}

// THE CALLER'S UNITS AT ACCEPTANCE (qp-cert-contract scoped re-review), the reviewer's
// counterexample in column-scaled form: the engine row is 128 x~0 (2^14 x0 with d0 = 2^-7) and
// lambda = -3.90625e-9 reads 5e-7 in engine units, under the bound; in the caller's units
// (|lambda| ||J~ / d||) it reads 6.4e-5 and the answer is refused.
TEST(QpInexactAcceptance, AColumnScaledSolveReadsTheDualSignInTheCallersUnits) {
    SpMatRM ji(1, 2);
    ji.insert(0, 0) = 128.0;
    ji.makeCompressed();
    Vec d(2);
    d << 0x1p-7, 1.0;
    const auto answer = [] {
        QpSolution s;
        s.status = QpStatus::kInexact;
        s.x = Vec::Zero(2);
        s.lambda_e = Vec::Zero(1);
        s.lambda_i = Vec::Constant(1, -3.90625e-9);
        s.z = Vec::Zero(2);
        s.bound_state = {BoundState::kFree, BoundState::kFree};
        s.certificate = failing(R::kRowGray);
        s.certificate.row = 5e-8;
        s.certificate.dual_sign = 3.90625e-9 * 128.0; // the walk's (engine) reading: 5e-7
        return s;
    };
    QpInexactBounds b = default_bounds();
    SqpCounters c;
    QpSolution engine_units = answer();
    EXPECT_TRUE(detail::resolve_qp_inexact(engine_units, b, QpInexactSite::kMain, c))
        << "premise: in engine units it is under the bound";
    b.caller_units = true;
    b.units.ji = &ji;
    b.units.cols = &d;
    QpSolution caller = answer();
    EXPECT_FALSE(detail::resolve_qp_inexact(caller, b, QpInexactSite::kMain, c));
    EXPECT_DOUBLE_EQ(caller.certificate.dual_sign, 6.4e-5);
    EXPECT_EQ(c.diagnostics.qp_inexact_refused_multiplier_sign, 1);
    // A wrong-signed bound price is read in the caller's units too: z~ / d.
    QpSolution bound = answer();
    bound.lambda_i.setZero();
    bound.bound_state[0] = BoundState::kAtLower;
    bound.z(0) = -5e-7 * 0x1p-7; // engine price 3.9e-9; caller's 5e-7: accepted
    EXPECT_TRUE(detail::resolve_qp_inexact(bound, b, QpInexactSite::kMain, c));
    QpSolution bound2 = answer();
    bound2.lambda_i.setZero();
    bound2.bound_state[0] = BoundState::kAtLower;
    bound2.z(0) = -2e-6 * 0x1p-7; // caller's 2e-6: refused
    EXPECT_FALSE(detail::resolve_qp_inexact(bound2, b, QpInexactSite::kMain, c));
}

// O1: THE PUBLIC REASON is the certificate's failed conjunct, one to one over the five inexact
// refusals; the four that are not inexact (none, a structural row, a bound, the cap) have none.
TEST(QpInexactReason, IsTheCertificatesFailedConjunctOneToOne) {
    using Q = QpInexactReason;
    const std::pair<R, std::optional<Q>> table[] = {
        {R::kNone, std::nullopt},
        {R::kRowStructural, std::nullopt},
        {R::kRowGray, Q::kRowFeasibility},
        {R::kBound, std::nullopt},
        {R::kRowAccuracyCap, std::nullopt},
        {R::kSign, Q::kMultiplierSign},
        {R::kStationarity, Q::kStationarity},
        {R::kComplementarity, Q::kComplementarity},
        {R::kSecondOrderUnverified, Q::kSecondOrderUnverified},
    };
    for (const auto &[r, q] : table) {
        EXPECT_EQ(detail::public_inexact_reason(r), q) << detail::certificate_refusal_name(r);
        EXPECT_EQ(detail::public_inexact_reason(r).has_value(),
                  detail::certificate_reason_is_inexact(r))
            << detail::certificate_refusal_name(r);
    }
    static_assert(detail::public_inexact_reason(R::kSign) == Q::kMultiplierSign);
}

TEST(QpInexactReason, SpellsItsValuesAndRefusesAnUnknownOne) {
    EXPECT_STREQ(to_string(QpInexactReason::kRowFeasibility), "row_feasibility");
    EXPECT_STREQ(to_string(QpInexactReason::kMultiplierSign), "multiplier_sign");
    EXPECT_STREQ(to_string(QpInexactReason::kStationarity), "stationarity");
    EXPECT_STREQ(to_string(QpInexactReason::kComplementarity), "complementarity");
    EXPECT_STREQ(to_string(QpInexactReason::kSecondOrderUnverified), "second_order_unverified");
    EXPECT_THROW(static_cast<void>(to_string(static_cast<QpInexactReason>(5))),
                 std::invalid_argument);
}

TEST(QpInexactDisposition, IsTheVerdictOneToOneAndSpellsItsValues) {
    using D = QpInexactDisposition;
    EXPECT_EQ(detail::public_inexact_disposition(QpInexactVerdict::kAccepted), D::kAccepted);
    EXPECT_EQ(detail::public_inexact_disposition(QpInexactVerdict::kRefusedSign),
              D::kRefusedMultiplierSign);
    EXPECT_EQ(detail::public_inexact_disposition(QpInexactVerdict::kRefusedReading),
              D::kRefusedResidual);
    EXPECT_EQ(detail::public_inexact_disposition(QpInexactVerdict::kRefusedCurvature),
              D::kRefusedCurvature);
    EXPECT_STREQ(to_string(D::kAccepted), "accepted");
    EXPECT_STREQ(to_string(D::kRefusedMultiplierSign), "refused_multiplier_sign");
    EXPECT_STREQ(to_string(D::kRefusedResidual), "refused_residual");
    EXPECT_STREQ(to_string(D::kRefusedCurvature), "refused_curvature");
    EXPECT_THROW(static_cast<void>(to_string(static_cast<D>(4))), std::invalid_argument);
}

// The driver stamps its decision beside the raw reason, per reason, and the resolved answer
// satisfies the row identities: one case per reason accepted (or, for a wrong sign, refused),
// one residual refusal and one curvature refusal.
TEST(QpInexactDisposition, TheDriverStampsItsDecisionBesideTheReason) {
    using D = QpInexactDisposition;
    const QpInexactBounds b = default_bounds();
    const auto decide = [&](QpSolution s, bool face) {
        s.inexact_reason = detail::public_inexact_reason(s.certificate.reason);
        SqpCounters c;
        if (face) {
            static_cast<void>(detail::face_refinement_taken(QpStatus::kInexact, s, b, c));
        } else {
            static_cast<void>(detail::resolve_qp_inexact(s, b, QpInexactSite::kMain, c));
        }
        if (!face || s.inexact_disposition == D::kAccepted) {
            EXPECT_TRUE(detail::qp_inexact_row_identities_hold(s.status, s.inexact_reason,
                                                               s.inexact_disposition));
        }
        return s;
    };
    for (const bool face : {false, true}) {
        EXPECT_EQ(decide(inexact_answer(R::kRowGray, 0.0), face).inexact_disposition, D::kAccepted);
        EXPECT_EQ(decide(inexact_answer(R::kStationarity, 0.0), face).inexact_disposition,
                  D::kAccepted);
        EXPECT_EQ(decide(inexact_answer(R::kComplementarity, 0.0), face).inexact_disposition,
                  D::kAccepted);
        EXPECT_EQ(decide(inexact_answer(R::kSecondOrderUnverified, 0.0), face).inexact_disposition,
                  D::kAccepted);
        EXPECT_EQ(decide(inexact_answer(R::kSign, 0.0), face).inexact_disposition,
                  D::kRefusedMultiplierSign);
        EXPECT_EQ(decide(inexact_answer(R::kRowGray, 5e-7), face).inexact_disposition,
                  D::kRefusedResidual);
        QpSolution saddle = inexact_answer(R::kSecondOrderUnverified, 0.0);
        saddle.certificate.nonconvex = true;
        saddle.certificate.inertia_trusted = false;
        saddle.certificate.curvature = -1.0;
        EXPECT_EQ(decide(saddle, face).inexact_disposition, D::kRefusedCurvature);
    }
    // An answer that is not kInexact is never stamped.
    QpSolution optimal = inexact_answer(R::kNone, 0.0);
    optimal.status = QpStatus::kOptimal;
    SqpCounters c;
    EXPECT_FALSE(detail::resolve_qp_inexact(optimal, b, QpInexactSite::kMain, c));
    EXPECT_FALSE(optimal.inexact_disposition.has_value());
}

// The four identities of an SQP row (docs/trace-schema-v1.md section 4), checked over every
// combination of effective status, reason and disposition against their plain statement.
TEST(QpInexactDisposition, TheRowIdentitiesOverEveryCombination) {
    using D = QpInexactDisposition;
    using Q = QpInexactReason;
    const QpStatus statuses[] = {QpStatus::kOptimal, QpStatus::kIterationLimit,
                                 QpStatus::kInfeasible, QpStatus::kNumericalError,
                                 QpStatus::kInexact};
    const std::optional<Q> reasons[] = {std::nullopt,        Q::kRowFeasibility,
                                        Q::kMultiplierSign,  Q::kStationarity,
                                        Q::kComplementarity, Q::kSecondOrderUnverified};
    const std::optional<D> dispositions[] = {std::nullopt, D::kAccepted, D::kRefusedMultiplierSign,
                                             D::kRefusedResidual, D::kRefusedCurvature};
    int holding = 0;
    for (const QpStatus st : statuses) {
        for (const auto &q : reasons) {
            for (const auto &d : dispositions) {
                bool want = q.has_value() == d.has_value();
                if (want && d == D::kAccepted) {
                    want = st == QpStatus::kOptimal;
                } else if (want && d.has_value()) {
                    want = st == QpStatus::kNumericalError;
                }
                if (want && q == Q::kMultiplierSign) {
                    want = d == D::kRefusedMultiplierSign;
                }
                EXPECT_EQ(detail::qp_inexact_row_identities_hold(st, q, d), want);
                holding += want ? 1 : 0;
            }
        }
    }
    // 5 statuses with neither; kOptimal x the 4 reasons other than a sign, accepted;
    // kNumericalError x (the sign reason x its own refusal + the 4 other reasons x 3 refusals).
    EXPECT_EQ(holding, 5 + 4 + 1 + 12);
}

// A small QP whose answer the walk returns kInexact, second_order_unverified, whatever the
// arithmetic of the build: three variables, two equality rows, H positive definite, and one
// variable and one row scaled by s = 1e10, which leaves a pivot of the sparse factor perturbed. The
// answer is exact (the platform-solve response retakes the factorization on a scaled matrix;
// QpPlatformRetake.TheCoupledScaledFixtureIsSolvedAtEveryScale checks it at six scales), but the
// inertia read on a perturbed factor is not trusted. H is positive definite, so the curvature along
// the step is positive and the driver's rule accepts the answer.
QpProblem scaled_coupled_qp() {
    constexpr double s = 1e10;
    Eigen::MatrixXd h(3, 3);
    h << 2.0, 0.5, 0.3 * s, 0.5, 1.0, 0.2 * s, 0.3 * s, 0.2 * s, s * s;
    Eigen::MatrixXd ae(2, 3);
    ae << s, s, s * s, 1.0, -1.0, 0.5 * s;
    QpProblem qp;
    qp.H = h.triangularView<Eigen::Upper>().toDenseMatrix().sparseView();
    qp.g = Vec(3);
    qp.g << -1.0, 0.3, 0.7 * s;
    qp.Ae = ae.sparseView();
    qp.be = Vec(2);
    qp.be << 0.4 * s, 0.2;
    qp.Ai.resize(0, 3);
    qp.bi = Vec(0);
    qp.lower = Vec::Constant(3, -1e30);
    qp.upper = Vec::Constant(3, 1e30);
    return qp;
}

// O1 END TO END: the iteration callback's SqpIterationInfo carries the row's own reason and
// disposition. Every event must equal its row on both fields, and every row satisfies the row
// identities. Two solves:
//   scaled_coupled_qp  the first subproblem's answer is kInexact and accepted, by construction:
//                      the sparse factor with no regularization, neither the QP options' nor the
//                      one the driver sets by itself (which would settle the pivot that the
//                      reading turns on), so the comparison is not vacuous;
//   STEENBRB qp5       a restoration QP of 468 columns (tests/qp/fixtures/e2-d4), presented as an
//                      NLP (test_support::QpAsNlpModel) from the dump's seed. Which majors meet a
//                      kInexact answer there, and whether any does, depends on the arithmetic of
//                      the build, so the counts are recorded and none is asked for.
// No end-to-end solve is known that REFUSES a kInexact answer on every build; the refused route is
// covered by the row-identity tests above.
TEST(QpInexactDisposition, TheIterationCallbackCarriesTheRowsReasonAndDisposition) {
    const auto check = [](const test_support::QpAsNlpModel &model, const SqpOptions &opts,
                          int *accepted, int *refused) {
        SqpSolver driver(opts);
        std::vector<std::optional<SqpIterationInfo>> seen;
        driver.set_iteration_callback([&](const IterationEvent &e) {
            seen.push_back(e.sqp);
            return CallbackAction::kContinue;
        });
        SqpResult sol = driver.solve(detail::problem_ref(model), model.start_point());

        EXPECT_EQ(seen.size(), sol.history.size()) << "one event per row";
        for (std::size_t k = 0; k < std::min(seen.size(), sol.history.size()); ++k) {
            SCOPED_TRACE("row " + std::to_string(k));
            if (!seen[k].has_value() || !sol.history[k].sqp.has_value()) {
                ADD_FAILURE() << "an event or a row without its SQP block";
                continue;
            }
            const auto &row = *sol.history[k].sqp;
            EXPECT_EQ(seen[k]->qp_inexact_reason, row.qp_inexact_reason);
            EXPECT_EQ(seen[k]->qp_inexact_disposition, row.qp_inexact_disposition);
            EXPECT_TRUE(detail::qp_inexact_row_identities_hold(
                row.qp_status.value_or(QpStatus::kOptimal), row.qp_inexact_reason,
                row.qp_inexact_disposition));
            // 12b-2: the reason and disposition sit on the record AFTER the point the QP was solved
            // at -- the record of the point that attempt ended at. So the first record never
            // carries one, and an accepted answer's record was reached by its step (verdict and
            // qp_solved are that same attempt's). A refused answer is a routed subproblem failure:
            // its record is at the unchanged point (step_norm 0) when the attempt was rejected, and
            // moved only when a failure rung's step was judged and accepted or a restoration phase
            // it entered moved it.
            if (!row.qp_inexact_disposition.has_value()) {
                continue;
            }
            EXPECT_GT(k, 0U) << "a first record carries no attempt";
            EXPECT_TRUE(row.qp_solved.value_or(false));
            EXPECT_TRUE(sol.history[k].step_norm.has_value());
            if (row.qp_inexact_disposition == QpInexactDisposition::kAccepted) {
                ++*accepted;
            } else {
                ++*refused;
                if (row.verdict == hven::StepVerdict::kReject) {
                    EXPECT_EQ(sol.history[k].step_norm.value_or(-1.0), 0.0)
                        << "a rejected attempt moves nothing";
                }
            }
        }
        return sol;
    };
    {
        SCOPED_TRACE("scaled_coupled_qp");
        const test_support::QpAsNlpModel model(scaled_coupled_qp(), Vec::Zero(3));
        SqpOptions opts;
        opts.common.verbosity = Verbosity::kSilent;
        opts.linear.dense_policy = hven::linear::DensePolicy::kNever;
        opts.qp.primal_regularization = 0.0;
        opts.qp.dual_regularization = 0.0;
        opts.advanced.adaptive_dual_regularization = false;
        int accepted = 0;
        int refused = 0;
        const SqpResult sol = check(model, opts, &accepted, &refused);
        EXPECT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
#ifndef __APPLE__
        EXPECT_GE(accepted, 1) << "non-vacuous: an accepted kInexact row";
        EXPECT_EQ(sol.counters.diagnostics.qp_inexact_accepted_second_order_unverified, accepted);
#else
        // Accelerate reports no perturbed pivot: its inertia is trusted and the answer certified.
        test_support::record_off_reference_route("QpInexactDisposition.scaled_coupled_qp",
                                                 "accepted_rows=" + std::to_string(accepted) +
                                                     " refused_rows=" + std::to_string(refused));
#endif
    }
    {
        SCOPED_TRACE("STEENBRB qp5");
        const test_support::QpDump d =
            test_support::load_qp_dump(std::string(HVEN_QP_E2D4_FIXTURES) + "/Cs_STEENBRB_qp5.txt");
        ASSERT_TRUE(d.has_seed) << "fixture premise: the dump carries its seed";
        Vec x0 = d.seed.x;
        for (Index i = 0; i < x0.size(); ++i) {
            x0(i) = std::clamp(x0(i), d.qp.lower(i), d.qp.upper(i));
        }
        const test_support::QpAsNlpModel model(d.qp, x0);
        SqpOptions opts = with_sqp_walk(); // the dump and the accepted rows are the walk's
        opts.common.verbosity = Verbosity::kSilent;
        int accepted = 0;
        int refused = 0;
        static_cast<void>(check(model, opts, &accepted, &refused));
        test_support::record_off_reference_route("QpInexactDisposition.STEENBRB_qp5",
                                                 "accepted_rows=" + std::to_string(accepted) +
                                                     " refused_rows=" + std::to_string(refused));
    }
}

// The second-order report (spec r6 6.7) on the same fixture: the callback event, the
// history row and the trace line carry the same label and provenance; identity 7 holds on every
// row; a kInexact second_order_unverified row reads kUnverified.
TEST(QpSecondOrderRecords, EventRowAndTraceLineCarryTheSameReport) {
    const test_support::QpDump d =
        test_support::load_qp_dump(std::string(HVEN_QP_E2D4_FIXTURES) + "/Cs_STEENBRB_qp5.txt");
    Vec x0 = d.seed.x;
    for (Index i = 0; i < x0.size(); ++i) {
        x0(i) = std::clamp(x0(i), d.qp.lower(i), d.qp.upper(i));
    }
    const test_support::QpAsNlpModel model(d.qp, x0);
    SqpOptions opts;
    opts.common.verbosity = Verbosity::kSilent;
    SqpSolver driver(opts);
    std::vector<IterationEvent> seen;
    driver.set_iteration_callback([&](const IterationEvent &e) {
        seen.push_back(e);
        return CallbackAction::kContinue;
    });
    std::ostringstream os;
    JsonLinesTraceSink sink(os);
    driver.attach_trace(&sink);
    const SqpResult sol = driver.solve(detail::problem_ref(model), model.start_point());
    ASSERT_EQ(seen.size(), sol.history.size());
    std::vector<std::string> iter_lines;
    {
        std::istringstream in(os.str());
        std::string line;
        while (std::getline(in, line)) {
            if (line.find("\"ev\":\"iter\"") != std::string::npos &&
                line.find("\"depth\":0") != std::string::npos) {
                iter_lines.push_back(line);
            }
        }
    }
    Index reported = 0;
    std::array<Index, 4> by_label{};
    for (std::size_t k = 0; k < sol.history.size(); ++k) {
        SCOPED_TRACE("row " + std::to_string(k));
        const IterationRecord &r = sol.history[k];
        ASSERT_TRUE(seen[k].sqp.has_value());
        EXPECT_EQ(seen[k].sqp->qp_second_order, r.sqp->qp_second_order);
        EXPECT_TRUE(detail::qp_second_order_row_identities_hold(
            r.sqp->qp_solved, r.sqp->qp_inexact_reason, r.sqp->qp_second_order,
            r.diagnostics.sqp->qp_second_order_diagnostics));
        if (r.sqp->qp_inexact_reason == QpInexactReason::kSecondOrderUnverified) {
            EXPECT_EQ(r.sqp->qp_second_order, std::optional(QpSecondOrder::kUnverified));
        }
        if (r.sqp->qp_second_order) {
            ++reported;
            ++by_label[static_cast<std::size_t>(*r.sqp->qp_second_order)];
        }
    }
    EXPECT_FALSE(sol.history.front().sqp->qp_second_order.has_value());
    EXPECT_GT(reported, 0);
    if (sol.counters.restoration_entries == 0) {
        ASSERT_EQ(iter_lines.size(), sol.history.size());
        for (std::size_t k = 0; k < sol.history.size(); ++k) {
            const auto &l = sol.history[k].sqp->qp_second_order;
            EXPECT_NE(
                iter_lines[k].find(l ? std::string("\"qp_second_order\":\"") + to_string(*l) + "\""
                                     : std::string("\"qp_second_order\":null")),
                std::string::npos)
                << iter_lines[k];
            EXPECT_EQ(iter_lines[k].find("\"qp_second_order_diagnostics\":null") ==
                          std::string::npos,
                      sol.history[k].diagnostics.sqp->qp_second_order_diagnostics.has_value());
        }
        EXPECT_EQ(sol.counters.diagnostics.qp_second_order_certified, by_label[0]);
        EXPECT_EQ(sol.counters.diagnostics.qp_second_order_convex, by_label[1]);
        EXPECT_EQ(sol.counters.diagnostics.qp_second_order_indicated, by_label[2]);
        EXPECT_EQ(sol.counters.diagnostics.qp_second_order_unverified, by_label[3]);
    }
}

// THE POST-PUSH STOP (P26; mutation M7): a solve stopped by its callback counts exactly the
// labels its history shows, at every stop point -- an attempt solved after the last record is
// never counted.
TEST(QpSecondOrderRecords, AStoppedSolveCountsOnlyTheRecordsItExposed) {
    const test_support::QpDump d =
        test_support::load_qp_dump(std::string(HVEN_QP_E2D4_FIXTURES) + "/Cs_STEENBRB_qp5.txt");
    Vec x0 = d.seed.x;
    for (Index i = 0; i < x0.size(); ++i) {
        x0(i) = std::clamp(x0(i), d.qp.lower(i), d.qp.upper(i));
    }
    const test_support::QpAsNlpModel model(d.qp, x0);
    for (int stop_at = 1; stop_at <= 4; ++stop_at) {
        SCOPED_TRACE(stop_at);
        SqpOptions opts;
        opts.common.verbosity = Verbosity::kSilent;
        SqpSolver driver(opts);
        int events = 0;
        driver.set_iteration_callback([&](const IterationEvent &) {
            return ++events >= stop_at ? CallbackAction::kStop : CallbackAction::kContinue;
        });
        const SqpResult sol = driver.solve(detail::problem_ref(model), model.start_point());
        std::array<Index, 4> n{};
        for (const IterationRecord &r : sol.history) {
            if (r.sqp->qp_second_order) {
                ++n[static_cast<std::size_t>(*r.sqp->qp_second_order)];
            }
        }
        EXPECT_EQ(sol.counters.diagnostics.qp_second_order_convex, n[1]);
        EXPECT_EQ(sol.counters.diagnostics.qp_second_order_indicated, n[2]);
        EXPECT_EQ(sol.counters.diagnostics.qp_second_order_unverified, n[3]);
        EXPECT_EQ(sol.counters.diagnostics.qp_second_order_certified, 0);
    }
}

// REPORT-BLIND ACCEPTANCE (mutation M2): the driver's two acceptance functions return the
// same verdicts, statuses and counters on answers that differ only in their report.
TEST(QpSecondOrderRecords, AcceptanceIsBlindToTheReport) {
    TerminalCertificate cert;
    cert.read = true;
    cert.holds = false;
    cert.reason = R::kSecondOrderUnverified;
    cert.nonconvex = true;
    cert.inertia_trusted = false;
    cert.curvature = 1.0;
    QpSolution base;
    base.status = QpStatus::kInexact;
    base.inexact_reason = QpInexactReason::kSecondOrderUnverified;
    base.certificate = cert;
    QpIndication ind;
    ind.regularization_primal = 1e-8;
    ind.regularization_dual = 1e-8;
    const detail::QpSecondOrderReport reports[] = {
        detail::QpSecondOrderReport{},
        detail::make_second_order_report(std::nullopt, ind, 1, false),
        detail::make_second_order_report(QpConvexityBasis::kStructural, std::nullopt, 0, true)};
    for (const double curvature : {1.0, -1.0}) {
        std::optional<QpStatus> status0;
        std::optional<bool> taken0;
        std::optional<SqpCounters> counters0;
        for (const detail::QpSecondOrderReport &rep : reports) {
            QpSolution qs = base;
            qs.certificate.curvature = curvature;
            qs.second_order = rep;
            SqpCounters total;
            const bool taken =
                detail::resolve_qp_inexact(qs, default_bounds(), QpInexactSite::kMain, total);
            QpSolution face = base;
            face.certificate.curvature = curvature;
            face.second_order = rep;
            const bool face_taken =
                detail::face_refinement_taken(QpStatus::kInexact, face, default_bounds(), total);
            EXPECT_EQ(taken, face_taken);
            if (!status0) {
                status0 = qs.status;
                taken0 = taken;
                counters0 = total;
            } else {
                EXPECT_EQ(qs.status, *status0);
                EXPECT_EQ(taken, *taken0);
                EXPECT_EQ(total.diagnostics.qp_inexact_accepted_main,
                          counters0->diagnostics.qp_inexact_accepted_main);
                EXPECT_EQ(total.diagnostics.qp_inexact_accepted_face,
                          counters0->diagnostics.qp_inexact_accepted_face);
                EXPECT_EQ(total.diagnostics.qp_inexact_refused_curvature,
                          counters0->diagnostics.qp_inexact_refused_curvature);
                EXPECT_EQ(total.diagnostics.qp_inexact_accepted_second_order_unverified,
                          counters0->diagnostics.qp_inexact_accepted_second_order_unverified);
            }
        }
    }
}

// THE REFUSED INTERIOR-POINT ANSWER'S CARRY IS DROPPED (v0.2.1; deliberate and conservative). After
// a clean interior-point solve the tier holds a warm carry; `admit_ipqp_answer` refusing the answer
// (here: bound prices one entry too long) clears it, so the refused answer's iterate never seeds a
// later solve -- the same state the main route leaves after any escape. A native escape of the
// elastic rungs would keep the carry; a refused answer drops it there too, because the guard cannot
// tell a refused answer's iterate from a sound one. A sound answer leaves the carry untouched.
TEST(QpAnswerGuard, ARefusedInteriorPointAnswerDropsTheWarmCarry) {
    QpProblem qp; // min 1/2 x^2 - x on [-5, 5]: the minimiser x = 1 is interior
    qp.H = Eigen::MatrixXd::Identity(1, 1).sparseView();
    qp.g = Vec::Constant(1, -1.0);
    qp.Ae = SpMatRM(0, 1);
    qp.Ai = SpMatRM(0, 1);
    qp.be = Vec(0);
    qp.bi = Vec(0);
    qp.lower = Vec::Constant(1, -5.0);
    qp.upper = Vec::Constant(1, 5.0);
    QpOptions o;
    o.trust_region_radius = kInf();
    const auto solved = [&](detail::IpqpEngine &tier) {
        detail::IpqpResult r = tier.solve(qp, nullptr, IpqpOptions{}, detail::QpSolveOverrides{});
        EXPECT_EQ(r.status, QpStatus::kOptimal);
        EXPECT_NE(tier.warm_carry(), nullptr) << "premise: a converged solve arms the carry";
        return r;
    };
    {
        detail::IpqpEngine tier(o);
        detail::IpqpResult r = solved(tier);
        EXPECT_FALSE(detail::admit_ipqp_answer(tier, 1, 0, 0, r));
        EXPECT_NE(tier.warm_carry(), nullptr) << "a sound answer keeps its carry";
    }
    detail::IpqpEngine tier(o);
    detail::IpqpResult r = solved(tier);
    r.z = Vec::Zero(2); // one entry too long
    EXPECT_TRUE(detail::admit_ipqp_answer(tier, 1, 0, 0, r));
    EXPECT_TRUE(r.answer_refused);
    EXPECT_EQ(tier.warm_carry(), nullptr) << "a refused answer's carry must not be reused";
}

} // namespace
} // namespace hven
