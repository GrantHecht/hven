// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The QP second-order report: reporting only.
//
// QpSecondOrderTypes -- the enums' spellings, the structural convexity basis, the
// precedence rule and invariant W.
//
// QpSecondOrderPins -- facts that hold BEFORE and AFTER the report exists:
// the legacy decision inputs keep their defaults, an unread certificate is refused, and no
// inertia query is added. A change to any of these is a behaviour change, not a report.

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/ledger.h>
#include <hven/core/qp_second_order.h>
#include <hven/detail/qp/ipqp/ipqp_engine.h>
#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/qp/second_order_report.h>
#include <hven/detail/qp/ssn/ssn_engine.h>
#include <hven/detail/qp/terminal_certificate_types.h>
#include <hven/detail/qp/walk/walk_engine.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>
#include <hven/qp/qp_options.h>
#include <hven/qp/qp_types.h>

#include "qp/support/qp_dump.h"
#include "support/route_reference.h"
#include "support/sqp_driver_sources.h"

#ifndef HVEN_SRC_ROOT
#error "HVEN_SRC_ROOT must be defined (tests/qp/CMakeLists.txt)"
#endif

namespace {

using hven::Index;
using hven::QpConvexityBasis;
using hven::QpFormulation;
using hven::QpIndication;
using hven::QpIndicationDiagonal;
using hven::QpIndicationMatrix;
using hven::QpInertiaCounts;
using hven::QpSecondOrder;
using hven::detail::make_second_order_report;
using hven::detail::qp_convexity_basis;
using hven::detail::QpInexactVerdict;
using hven::detail::QpProblem;
using hven::detail::QpSecondOrderReport;
using hven::detail::second_order_report_well_formed;
using hven::detail::TerminalCertificate;

// The source text of one TU with every `//` comment removed, so a call named in a comment is not
// counted as a call.
std::string code_of(const std::string &rel) {
    const std::filesystem::path p = std::filesystem::path(HVEN_SRC_ROOT) / rel;
    std::ifstream in(p);
    EXPECT_TRUE(in.good()) << p;
    std::string out, line;
    while (std::getline(in, line)) {
        const std::size_t c = line.find("//");
        out += (c == std::string::npos ? line : line.substr(0, c)) + '\n';
    }
    return out;
}

std::size_t occurrences(const std::string &text, const std::string &token) {
    std::size_t n = 0;
    for (std::size_t at = text.find(token); at != std::string::npos;
         at = text.find(token, at + token.size())) {
        ++n;
    }
    return n;
}

TEST(QpSecondOrderPins, TheDefaultTerminalCertificateIsUnchanged) {
    const TerminalCertificate c;
    EXPECT_TRUE(c.inertia_trusted);
    EXPECT_FALSE(c.nonconvex);
    EXPECT_FALSE(c.read);
}

TEST(QpSecondOrderPins, AnUnreadCertificateIsRefusedAsAReading) {
    const hven::detail::QpInexactBounds b =
        hven::detail::qp_inexact_bounds(hven::QpOptions{}, 1e-6, 1e-6);
    EXPECT_EQ(hven::detail::qp_inexact_verdict(TerminalCertificate{}, b),
              QpInexactVerdict::kRefusedReading);
}

// No inertia query is added by the report (each is a real, fallible backend query on Apple
// Accelerate). The counts are of the call token in code, comments excluded; `evidence_for_read(`
// counts its definition and its one call.
TEST(QpSecondOrderPins, TheInertiaQueryCallSitesAreUnchanged) {
    EXPECT_EQ(occurrences(code_of("qp/walk/walk_engine.cpp"), "kkt_inertia("), 7U);
    EXPECT_EQ(occurrences(code_of("qp/ssn/ssn_engine.cpp"), "kkt_inertia("), 2U);
    EXPECT_EQ(occurrences(code_of("qp/ipqp/ipqp_engine.cpp"), "kkt_inertia("), 0U);
    EXPECT_EQ(occurrences(code_of("qp/ipqp/ipqp_engine.cpp"), "evidence_for_read("), 2U);
}

// ---- the spellings, and an out-of-range value throws -----------------------------------

TEST(QpSecondOrderTypes, EveryEnumeratorHasItsSpellingAndAnUndeclaredValueThrows) {
    using hven::to_string;
    EXPECT_STREQ(to_string(QpSecondOrder::kCertified), "certified");
    EXPECT_STREQ(to_string(QpSecondOrder::kConvex), "convex");
    EXPECT_STREQ(to_string(QpSecondOrder::kIndicated), "indicated");
    EXPECT_STREQ(to_string(QpSecondOrder::kUnverified), "unverified");
    EXPECT_STREQ(to_string(QpConvexityBasis::kStructural), "structural");
    EXPECT_STREQ(to_string(QpFormulation::kAsPosed), "as_posed");
    EXPECT_STREQ(to_string(QpFormulation::kQuasiNewtonMixedLift), "quasi_newton_mixed_lift");
    EXPECT_STREQ(to_string(QpIndicationMatrix::kWorkingFaceKkt), "working_face_kkt");
    EXPECT_STREQ(to_string(QpIndicationMatrix::kRefinedFaceKkt), "refined_face_kkt");
    EXPECT_STREQ(to_string(QpIndicationMatrix::kSsnGeneralizedJacobian),
                 "ssn_generalized_jacobian");
    EXPECT_STREQ(to_string(QpIndicationMatrix::kIpqpProximalKkt), "ipqp_proximal_kkt");
    EXPECT_STREQ(to_string(QpIndicationDiagonal::kScalarShifts), "scalar_shifts");
    EXPECT_STREQ(to_string(QpIndicationDiagonal::kSsnActivityWeights), "ssn_activity_weights");
    EXPECT_STREQ(to_string(QpIndicationDiagonal::kIpqpBarrierWeights), "ipqp_barrier_weights");
    EXPECT_THROW((void)to_string(static_cast<QpSecondOrder>(4)), std::invalid_argument);
    EXPECT_THROW((void)to_string(static_cast<QpConvexityBasis>(1)), std::invalid_argument);
    EXPECT_THROW((void)to_string(static_cast<QpFormulation>(2)), std::invalid_argument);
    EXPECT_THROW((void)to_string(static_cast<QpIndicationMatrix>(4)), std::invalid_argument);
    EXPECT_THROW((void)to_string(static_cast<QpIndicationDiagonal>(3)), std::invalid_argument);
}

// ---- the structural basis never reads the declaration -----------------------------------

QpProblem box_qp(const Eigen::Matrix2d &H) {
    QpProblem qp;
    const Eigen::MatrixXd Hu = H.triangularView<Eigen::Upper>();
    qp.H = Hu.sparseView();
    qp.g = Eigen::Vector2d(0.1, -0.2);
    qp.Ae.resize(0, 2);
    qp.Ai.resize(0, 2);
    qp.be.resize(0);
    qp.bi.resize(0);
    qp.lower = Eigen::Vector2d(-1.0, -1.0);
    qp.upper = Eigen::Vector2d(1.0, 1.0);
    return qp;
}

TEST(QpSecondOrderTypes, TheStructuralBasisIsTheNonnegativeDiagonalAndNothingElse) {
    Eigen::Matrix2d diag, pd, indef, zero;
    diag << 2.0, 0.0, 0.0, 0.0;
    pd << 2.0, 0.5, 0.5, 1.0;
    indef << -1.0, 0.0, 0.0, 1.0;
    zero.setZero();
    EXPECT_EQ(qp_convexity_basis(box_qp(diag)), QpConvexityBasis::kStructural);
    EXPECT_EQ(qp_convexity_basis(box_qp(zero)), QpConvexityBasis::kStructural);
    EXPECT_EQ(qp_convexity_basis(box_qp(pd)), std::nullopt);
    EXPECT_EQ(qp_convexity_basis(box_qp(indef)), std::nullopt);
    QpProblem nan_qp = box_qp(diag);
    nan_qp.H.coeffRef(0, 0) = std::numeric_limits<double>::quiet_NaN();
    EXPECT_EQ(qp_convexity_basis(nan_qp), std::nullopt);
    // kStructural's ground is FINITE, exactly diagonal, nonnegative: a +inf diagonal entry passes
    // hessian_is_nonneg_diagonal (the engines' predicate, unchanged) but never the report's basis.
    QpProblem inf_qp = box_qp(diag);
    inf_qp.H.coeffRef(0, 0) = std::numeric_limits<double>::infinity();
    EXPECT_TRUE(hven::detail::hessian_is_nonneg_diagonal(inf_qp.H));
    EXPECT_EQ(qp_convexity_basis(inf_qp), std::nullopt);
    QpProblem inf_off = box_qp(diag);
    inf_off.H.coeffRef(0, 1) = std::numeric_limits<double>::infinity();
    EXPECT_EQ(qp_convexity_basis(inf_off), std::nullopt);

    // The identity with the legacy flag (spec 3.2): on the same (qp, opts) the walk's read
    // certificate says nonconvex exactly when neither the basis nor the declaration holds.
    for (const Eigen::Matrix2d &H : {diag, pd, indef, zero}) {
        for (const bool declared : {false, true}) {
            hven::QpOptions opts;
            opts.hessian_known_convex = declared;
            const QpProblem qp = box_qp(H);
            const hven::detail::QpEngine engine(opts, 1, hven::linear::DensePolicy::kNever,
                                                hven::detail::QpExperimental{});
            const hven::detail::QpSolution s = engine.solve(qp);
            ASSERT_TRUE(s.certificate.read) << H << " declared=" << declared;
            EXPECT_EQ(qp_convexity_basis(qp).has_value() || declared, !s.certificate.nonconvex)
                << H << " declared=" << declared;
        }
    }
}

// ---- the precedence rule and invariant W -------------------------------------------------

QpIndication face_indication() {
    QpIndication i;
    i.matrix = QpIndicationMatrix::kWorkingFaceKkt;
    i.diagonal = QpIndicationDiagonal::kScalarShifts;
    i.regularization_primal = 1e-8;
    i.regularization_dual = 1e-8;
    return i;
}

QpInertiaCounts agreeing_counts() {
    QpInertiaCounts c;
    c.expected_positive = c.observed_positive = 3;
    c.expected_negative = c.observed_negative = 1;
    c.perturbed_pivots = 0;
    return c;
}

QpIndication refined_indication() {
    QpIndication i = face_indication();
    i.matrix = QpIndicationMatrix::kRefinedFaceKkt;
    i.inertia = agreeing_counts();
    return i;
}

QpIndication ssn_indication() {
    QpIndication i = face_indication();
    i.matrix = QpIndicationMatrix::kSsnGeneralizedJacobian;
    i.diagonal = QpIndicationDiagonal::kSsnActivityWeights;
    i.inertia = agreeing_counts();
    return i;
}

QpIndication ipqp_indication() {
    QpIndication i = face_indication();
    i.matrix = QpIndicationMatrix::kIpqpProximalKkt;
    i.diagonal = QpIndicationDiagonal::kIpqpBarrierWeights;
    i.barrier_mu = 1e-9;
    i.kept_tight_sides = 0;
    i.kept_tight = false;
    i.inertia = agreeing_counts();
    return i;
}

TEST(QpSecondOrderTypes, ThePrecedenceRuleNeverCertifiesAndDropsTheIndicationUnderABasis) {
    const QpSecondOrderReport convex =
        make_second_order_report(QpConvexityBasis::kStructural, face_indication(), 2, true);
    EXPECT_EQ(convex.value, QpSecondOrder::kConvex);
    EXPECT_EQ(convex.diagnostics.convexity_basis, QpConvexityBasis::kStructural);
    EXPECT_FALSE(convex.diagnostics.indication.has_value());
    EXPECT_TRUE(convex.diagnostics.hessian_declared_convex);
    EXPECT_EQ(convex.diagnostics.weak_working_members, std::optional<Index>(2));
    EXPECT_EQ(convex.diagnostics.formulation, QpFormulation::kAsPosed);

    const QpSecondOrderReport indicated =
        make_second_order_report(std::nullopt, face_indication(), 0, false);
    EXPECT_EQ(indicated.value, QpSecondOrder::kIndicated);
    EXPECT_EQ(indicated.diagnostics.indication, std::optional<QpIndication>(face_indication()));
    EXPECT_FALSE(indicated.diagnostics.convexity_basis.has_value());
    EXPECT_FALSE(indicated.diagnostics.hessian_declared_convex);

    // A declaration alone is carried, never credited.
    const QpSecondOrderReport declared =
        make_second_order_report(std::nullopt, std::nullopt, std::nullopt, true);
    EXPECT_EQ(declared.value, QpSecondOrder::kUnverified);
    EXPECT_TRUE(declared.diagnostics.hessian_declared_convex);
    EXPECT_FALSE(declared.diagnostics.weak_working_members.has_value());

    for (const QpSecondOrderReport &r : {convex, indicated, declared}) {
        EXPECT_NE(r.value, QpSecondOrder::kCertified);
        EXPECT_TRUE(second_order_report_well_formed(r));
    }
}

TEST(QpSecondOrderTypes, InvariantWAcceptsEveryProducerShape) {
    EXPECT_TRUE(second_order_report_well_formed(QpSecondOrderReport{}));
    for (const QpIndication &i :
         {face_indication(), refined_indication(), ssn_indication(), ipqp_indication()}) {
        const bool discrete = i.matrix == QpIndicationMatrix::kWorkingFaceKkt ||
                              i.matrix == QpIndicationMatrix::kRefinedFaceKkt;
        QpSecondOrderReport r = make_second_order_report(
            std::nullopt, i, discrete ? std::optional<Index>(1) : std::nullopt, false);
        r.diagnostics.formulation = QpFormulation::kQuasiNewtonMixedLift;
        EXPECT_TRUE(second_order_report_well_formed(r)) << static_cast<int>(i.matrix);
    }
    QpSecondOrderReport ipqp_zero_mu =
        make_second_order_report(std::nullopt, ipqp_indication(), std::nullopt, false);
    ipqp_zero_mu.diagnostics.indication->barrier_mu = 0.0; // an equality-only QP reads exactly 0
    EXPECT_TRUE(second_order_report_well_formed(ipqp_zero_mu));
    QpSecondOrderReport no_pivot_count =
        make_second_order_report(std::nullopt, ssn_indication(), std::nullopt, false);
    no_pivot_count.diagnostics.indication->inertia->perturbed_pivots.reset(); // Accelerate
    EXPECT_TRUE(second_order_report_well_formed(no_pivot_count));
}

TEST(QpSecondOrderTypes, InvariantWRejectsEveryMalformedReport) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    const QpSecondOrderReport ind_face =
        make_second_order_report(std::nullopt, face_indication(), 1, false);
    const QpSecondOrderReport ind_ipqp =
        make_second_order_report(std::nullopt, ipqp_indication(), std::nullopt, false);
    const QpSecondOrderReport ind_ssn =
        make_second_order_report(std::nullopt, ssn_indication(), std::nullopt, false);
    const QpSecondOrderReport ind_refined =
        make_second_order_report(std::nullopt, refined_indication(), 0, false);
    const QpSecondOrderReport convex =
        make_second_order_report(QpConvexityBasis::kStructural, std::nullopt, 0, false);

    std::vector<std::pair<const char *, std::function<void(QpSecondOrderReport &)>>> cases = {
        {"value out of range", [](auto &r) { r.value = static_cast<QpSecondOrder>(7); }},
        {"formulation out of range",
         [](auto &r) { r.diagnostics.formulation = static_cast<QpFormulation>(9); }},
        {"certified", [](auto &r) { r.value = QpSecondOrder::kCertified; }},
        {"indicated without indication", [](auto &r) { r.diagnostics.indication.reset(); }},
        {"indication on convex", [](auto &r) { r.value = QpSecondOrder::kConvex; }},
        {"negative weak count", [](auto &r) { r.diagnostics.weak_working_members = -1; }},
        {"face with SSN weights",
         [](auto &r) {
             r.diagnostics.indication->diagonal = QpIndicationDiagonal::kSsnActivityWeights;
         }},
        {"face with barrier weights",
         [](auto &r) {
             r.diagnostics.indication->diagonal = QpIndicationDiagonal::kIpqpBarrierWeights;
         }},
        {"matrix out of range",
         [](auto &r) { r.diagnostics.indication->matrix = static_cast<QpIndicationMatrix>(5); }},
        {"diagonal out of range",
         [](auto &r) {
             r.diagnostics.indication->diagonal = static_cast<QpIndicationDiagonal>(5);
         }},
        {"negative primal",
         [](auto &r) { r.diagnostics.indication->regularization_primal = -1e-8; }},
        {"NaN primal", [nan](auto &r) { r.diagnostics.indication->regularization_primal = nan; }},
        {"inf primal", [inf](auto &r) { r.diagnostics.indication->regularization_primal = inf; }},
        {"negative dual", [](auto &r) { r.diagnostics.indication->regularization_dual = -1e-8; }},
        {"NaN dual", [nan](auto &r) { r.diagnostics.indication->regularization_dual = nan; }},
        {"inf dual", [inf](auto &r) { r.diagnostics.indication->regularization_dual = inf; }},
        {"barrier_mu on a face", [](auto &r) { r.diagnostics.indication->barrier_mu = 0.0; }},
        {"kept_tight_sides on a face",
         [](auto &r) { r.diagnostics.indication->kept_tight_sides = 0; }},
        {"kept_tight on a face", [](auto &r) { r.diagnostics.indication->kept_tight = false; }},
    };
    for (auto &[name, mutate] : cases) {
        QpSecondOrderReport r = ind_face;
        mutate(r);
        EXPECT_FALSE(second_order_report_well_formed(r)) << name;
    }

    std::vector<std::pair<const char *, std::function<void(QpSecondOrderReport &)>>> ipqp_cases = {
        {"IPQP without barrier_mu", [](auto &r) { r.diagnostics.indication->barrier_mu.reset(); }},
        {"IPQP without kept_tight_sides",
         [](auto &r) { r.diagnostics.indication->kept_tight_sides.reset(); }},
        {"IPQP without kept_tight", [](auto &r) { r.diagnostics.indication->kept_tight.reset(); }},
        {"negative barrier_mu", [](auto &r) { r.diagnostics.indication->barrier_mu = -1e-9; }},
        {"NaN barrier_mu", [nan](auto &r) { r.diagnostics.indication->barrier_mu = nan; }},
        {"inf barrier_mu", [inf](auto &r) { r.diagnostics.indication->barrier_mu = inf; }},
        {"negative kept_tight_sides",
         [](auto &r) { r.diagnostics.indication->kept_tight_sides = -1; }},
        {"IPQP without inertia", [](auto &r) { r.diagnostics.indication->inertia.reset(); }},
        {"IPQP with a weak count", [](auto &r) { r.diagnostics.weak_working_members = 0; }},
        {"IPQP with scalar shifts",
         [](auto &r) { r.diagnostics.indication->diagonal = QpIndicationDiagonal::kScalarShifts; }},
        {"negative expected_positive",
         [](auto &r) {
             r.diagnostics.indication->inertia->expected_positive = -1;
             r.diagnostics.indication->inertia->observed_positive = -1;
         }},
        {"negative expected_negative",
         [](auto &r) {
             r.diagnostics.indication->inertia->expected_negative = -1;
             r.diagnostics.indication->inertia->observed_negative = -1;
         }},
        {"observed_positive above expected",
         [](auto &r) { ++r.diagnostics.indication->inertia->observed_positive; }},
        {"observed_positive below expected",
         [](auto &r) { --r.diagnostics.indication->inertia->observed_positive; }},
        {"observed_negative above expected",
         [](auto &r) { ++r.diagnostics.indication->inertia->observed_negative; }},
        {"observed_negative below expected",
         [](auto &r) { --r.diagnostics.indication->inertia->observed_negative; }},
        {"one perturbed pivot",
         [](auto &r) { r.diagnostics.indication->inertia->perturbed_pivots = 1; }},
    };
    for (auto &[name, mutate] : ipqp_cases) {
        QpSecondOrderReport r = ind_ipqp;
        mutate(r);
        EXPECT_FALSE(second_order_report_well_formed(r)) << name;
    }

    QpSecondOrderReport r = ind_ssn;
    r.diagnostics.weak_working_members = 0;
    EXPECT_FALSE(second_order_report_well_formed(r)) << "SSN with a weak count";
    r = ind_ssn;
    r.diagnostics.indication->inertia.reset();
    EXPECT_FALSE(second_order_report_well_formed(r)) << "SSN without inertia";
    r = ind_ssn;
    r.diagnostics.indication->diagonal = QpIndicationDiagonal::kScalarShifts;
    EXPECT_FALSE(second_order_report_well_formed(r)) << "SSN with scalar shifts";
    r = ind_refined;
    r.diagnostics.indication->inertia.reset();
    EXPECT_FALSE(second_order_report_well_formed(r)) << "refined face without inertia";
    r = ind_refined;
    r.diagnostics.indication->diagonal = QpIndicationDiagonal::kIpqpBarrierWeights;
    EXPECT_FALSE(second_order_report_well_formed(r)) << "refined face with barrier weights";

    r = convex;
    r.diagnostics.convexity_basis.reset();
    EXPECT_FALSE(second_order_report_well_formed(r)) << "convex without a basis";
    r = convex;
    r.diagnostics.convexity_basis = static_cast<QpConvexityBasis>(3);
    EXPECT_FALSE(second_order_report_well_formed(r)) << "basis out of range";
    r = QpSecondOrderReport{};
    r.diagnostics.convexity_basis = QpConvexityBasis::kStructural;
    EXPECT_FALSE(second_order_report_well_formed(r)) << "a basis on kUnverified";
    r = QpSecondOrderReport{};
    r.diagnostics.indication = face_indication();
    EXPECT_FALSE(second_order_report_well_formed(r)) << "an indication on kUnverified";
}

// ---- C3 producers: the walk, face refinement, SSN, IPQP and the ledger (T4-T8) ------------

hven::detail::QpProblem dense_qp(const Eigen::MatrixXd &H, const Eigen::VectorXd &g,
                                 const Eigen::MatrixXd &Ae, const Eigen::VectorXd &be,
                                 const Eigen::MatrixXd &Ai, const Eigen::VectorXd &bi,
                                 const Eigen::VectorXd &lo, const Eigen::VectorXd &up) {
    QpProblem qp;
    const Eigen::MatrixXd Hu = H.triangularView<Eigen::Upper>();
    qp.H = Hu.sparseView();
    qp.g = g;
    qp.Ae = Ae.sparseView();
    qp.Ae.resize(Ae.rows(), H.rows());
    qp.Ae = Ae.sparseView();
    qp.be = be;
    qp.Ai = Ai.sparseView();
    qp.Ai.resize(Ai.rows(), H.rows());
    qp.Ai = Ai.sparseView();
    qp.bi = bi;
    qp.lower = lo;
    qp.upper = up;
    return qp;
}

Eigen::MatrixXd no_rows() { return Eigen::MatrixXd(0, 2); }

// H = diag(-1, 1), g = (0.1, 0), box [-1, 1]^2: test_qp_terminal_certificate.cpp's reading fixture.
QpProblem indefinite_box() {
    Eigen::Matrix2d H;
    H << -1.0, 0.0, 0.0, 1.0;
    return dense_qp(H, Eigen::Vector2d(0.1, 0.0), no_rows(), Eigen::VectorXd(0), no_rows(),
                    Eigen::VectorXd(0), Eigen::Vector2d(-1, -1), Eigen::Vector2d(1, 1));
}

// A PD, NON-diagonal H with one inequality row x0 + x1 <= 1 that is active at the answer.
QpProblem pd_row_qp() {
    Eigen::Matrix2d H;
    H << 2.0, 0.5, 0.5, 1.0;
    Eigen::MatrixXd Ai(1, 2);
    Ai << 1.0, 1.0;
    return dense_qp(H, Eigen::Vector2d(-2.0, -2.0), no_rows(), Eigen::VectorXd(0), Ai,
                    Eigen::VectorXd::Constant(1, 1.0), Eigen::Vector2d(-5, -5),
                    Eigen::Vector2d(5, 5));
}

hven::detail::QpEngine walk_engine(const hven::QpOptions &opts = hven::QpOptions{}) {
    return hven::detail::QpEngine(opts, 1, hven::linear::DensePolicy::kNever,
                                  hven::detail::QpExperimental{});
}

QpSecondOrderReport some_indicated_report() {
    return make_second_order_report(std::nullopt, refined_indication(), 3, true);
}

TEST(QpSecondOrderWalk, AConvexQpReadsConvexStructuralWithTheWeakCount) {
    Eigen::Matrix2d H;
    H << 2.0, 0.0, 0.0, 1.0;
    Eigen::MatrixXd Ai(1, 2);
    Ai << 1.0, 1.0;
    const QpProblem qp = dense_qp(H, Eigen::Vector2d(-4.0, -1.0), no_rows(), Eigen::VectorXd(0), Ai,
                                  Eigen::VectorXd::Constant(1, 1.5), Eigen::Vector2d(0, 0),
                                  Eigen::Vector2d(5, 0.25));
    const hven::detail::QpSolution s = walk_engine().solve(qp);
    ASSERT_EQ(s.status, hven::QpStatus::kOptimal);
    EXPECT_EQ(s.second_order.value, QpSecondOrder::kConvex);
    EXPECT_EQ(s.second_order.diagnostics.convexity_basis, QpConvexityBasis::kStructural);
    EXPECT_FALSE(s.second_order.diagnostics.indication.has_value());
    EXPECT_EQ(s.second_order.diagnostics.weak_working_members,
              std::optional<Index>(s.certificate.weakly_active));
    EXPECT_FALSE(s.second_order.diagnostics.hessian_declared_convex);
    EXPECT_TRUE(second_order_report_well_formed(s.second_order));
}

TEST(QpSecondOrderWalk, AnIndefiniteQpWithACleanReadIsIndicatedAtTheExactDefaultShifts) {
    const hven::QpOptions opts;
    const hven::detail::QpSolution s = walk_engine(opts).solve(indefinite_box());
    ASSERT_EQ(s.status, hven::QpStatus::kOptimal);
    ASSERT_TRUE(s.certificate.read);
    ASSERT_TRUE(s.certificate.nonconvex);
    EXPECT_EQ(s.counters.diagnostics.suspect_escalations, 0);
    EXPECT_EQ(s.counters.diagnostics.ascent_footprint_rungs, 0);
    EXPECT_EQ(s.counters.diagnostics.dep_inertia_reread_flips, 0);
    EXPECT_EQ(s.second_order.value, QpSecondOrder::kIndicated);
    ASSERT_TRUE(s.second_order.diagnostics.indication.has_value());
    const QpIndication &i = *s.second_order.diagnostics.indication;
    EXPECT_EQ(i.matrix, QpIndicationMatrix::kWorkingFaceKkt);
    EXPECT_EQ(i.diagonal, QpIndicationDiagonal::kScalarShifts);
    EXPECT_EQ(i.regularization_primal, opts.primal_regularization);
    EXPECT_EQ(i.regularization_dual, opts.dual_regularization);
    EXPECT_EQ(i.regularization_primal, 1e-8);
    EXPECT_EQ(i.regularization_dual, 1e-8);
    EXPECT_FALSE(i.inertia.has_value()) << "the walk's main exit does not retain the counts";
    EXPECT_FALSE(i.barrier_mu.has_value());
    EXPECT_EQ(s.second_order.diagnostics.weak_working_members,
              std::optional<Index>(s.certificate.weakly_active));
    EXPECT_EQ(s.second_order.diagnostics.formulation, QpFormulation::kAsPosed);
}

TEST(QpSecondOrderWalk, ADeclarationIsCarriedAndNeverCredited) {
    for (const QpProblem &qp : {pd_row_qp(), indefinite_box()}) {
        hven::QpOptions opts;
        opts.hessian_known_convex = true;
        const hven::detail::QpSolution s = walk_engine(opts).solve(qp);
        ASSERT_TRUE(s.status == hven::QpStatus::kOptimal || s.status == hven::QpStatus::kInexact);
        EXPECT_NE(s.second_order.value, QpSecondOrder::kConvex);
        EXPECT_NE(s.second_order.value, QpSecondOrder::kCertified);
        EXPECT_FALSE(s.second_order.diagnostics.convexity_basis.has_value());
        EXPECT_TRUE(s.second_order.diagnostics.hessian_declared_convex);
        EXPECT_TRUE(second_order_report_well_formed(s.second_order));
    }
}

TEST(QpSecondOrderWalk, ANonAnswerStatusCarriesTheDefaultReport) {
    // x0 + x1 <= -3 on the box [-1, 1]^2: infeasible.
    Eigen::MatrixXd Ai(1, 2);
    Ai << 1.0, 1.0;
    const QpProblem qp = dense_qp(Eigen::Matrix2d::Identity(), Eigen::Vector2d(0, 0), no_rows(),
                                  Eigen::VectorXd(0), Ai, Eigen::VectorXd::Constant(1, -3.0),
                                  Eigen::Vector2d(-1, -1), Eigen::Vector2d(1, 1));
    const hven::detail::QpSolution s = walk_engine().solve(qp);
    ASSERT_NE(s.status, hven::QpStatus::kOptimal);
    ASSERT_NE(s.status, hven::QpStatus::kInexact);
    EXPECT_EQ(s.second_order, QpSecondOrderReport{});
}

// ---- refine_on_face ------------------------------------------------------------------

hven::detail::QpSolution face_of(const Eigen::Vector2d &x, std::vector<hven::BoundState> bounds,
                                 std::vector<bool> rows) {
    hven::detail::QpSolution s;
    s.x = x;
    s.lambda_e = Eigen::VectorXd(0);
    s.lambda_i = Eigen::VectorXd::Zero(static_cast<Index>(rows.size()));
    s.z = Eigen::VectorXd::Zero(2);
    s.bound_state = std::move(bounds);
    s.ineq_active = std::move(rows);
    s.tr_active.assign(2, false);
    s.second_order = some_indicated_report(); // an input report that must never survive
    return s;
}

TEST(QpSecondOrderRefine, ATakenRefinementIsIndicatedOnTheRefinedFaceWithItsCounts) {
    const hven::QpOptions opts;
    const auto face = face_of(Eigen::Vector2d(0.2, 0.8),
                              {hven::BoundState::kFree, hven::BoundState::kFree}, {true});
    hven::detail::QpSolution out;
    ASSERT_EQ(
        walk_engine(opts).refine_on_face(pd_row_qp(), face, hven::detail::QpSolveOverrides{}, out),
        hven::QpStatus::kOptimal);
    EXPECT_EQ(out.second_order.value, QpSecondOrder::kIndicated);
    ASSERT_TRUE(out.second_order.diagnostics.indication.has_value());
    const QpIndication &i = *out.second_order.diagnostics.indication;
    EXPECT_EQ(i.matrix, QpIndicationMatrix::kRefinedFaceKkt);
    EXPECT_EQ(i.diagonal, QpIndicationDiagonal::kScalarShifts);
    EXPECT_EQ(i.regularization_primal, opts.primal_regularization) << "never 0, 0";
    EXPECT_EQ(i.regularization_dual, opts.dual_regularization) << "never 0, 0";
    EXPECT_GT(i.regularization_primal, 0.0);
    ASSERT_TRUE(i.inertia.has_value());
    EXPECT_EQ(i.inertia->expected_positive, 2);
    EXPECT_EQ(i.inertia->expected_negative, 1);
    EXPECT_EQ(i.inertia->observed_positive, i.inertia->expected_positive);
    EXPECT_EQ(i.inertia->observed_negative, i.inertia->expected_negative);
    EXPECT_EQ(out.second_order.diagnostics.weak_working_members,
              std::optional<Index>(out.certificate.weakly_active));
    EXPECT_FALSE(out.second_order.diagnostics.hessian_declared_convex);
}

TEST(QpSecondOrderRefine, EveryEarlyFailureReturnsTheDefaultReportNotTheInputFaces) {
    const auto engine = walk_engine();
    const QpProblem qp = pd_row_qp();
    // (i) the rank pre-screen: one working row, no free variable.
    {
        const auto face = face_of(Eigen::Vector2d(-5, -5),
                                  {hven::BoundState::kAtLower, hven::BoundState::kAtLower}, {true});
        hven::detail::QpSolution out;
        ASSERT_EQ(engine.refine_on_face(qp, face, hven::detail::QpSolveOverrides{}, out),
                  hven::QpStatus::kNumericalError);
        EXPECT_EQ(out.second_order, QpSecondOrderReport{});
    }
    // (ii) nothing to solve: every variable pinned, no row working.
    {
        const auto face =
            face_of(Eigen::Vector2d(-5, -5),
                    {hven::BoundState::kAtLower, hven::BoundState::kAtLower}, {false});
        hven::detail::QpSolution out;
        ASSERT_EQ(engine.refine_on_face(qp, face, hven::detail::QpSolveOverrides{}, out),
                  hven::QpStatus::kNumericalError);
        EXPECT_EQ(out.second_order, QpSecondOrderReport{});
    }
    // (iii) an unreadable face: a non-finite point.
    {
        auto face = face_of(Eigen::Vector2d(0.2, 0.8),
                            {hven::BoundState::kFree, hven::BoundState::kFree}, {true});
        face.x(0) = std::numeric_limits<double>::quiet_NaN();
        hven::detail::QpSolution out;
        ASSERT_EQ(engine.refine_on_face(qp, face, hven::detail::QpSolveOverrides{}, out),
                  hven::QpStatus::kNumericalError);
        EXPECT_EQ(out.second_order, QpSecondOrderReport{});
    }
    // (iv) the inertia is not kOk: the indefinite box's free face (H = diag(-1, 1)).
    {
        const auto face = face_of(Eigen::Vector2d(0.1, 0.0),
                                  {hven::BoundState::kFree, hven::BoundState::kFree}, {});
        hven::detail::QpSolution out;
        ASSERT_EQ(
            engine.refine_on_face(indefinite_box(), face, hven::detail::QpSolveOverrides{}, out),
            hven::QpStatus::kNumericalError);
        EXPECT_EQ(out.second_order, QpSecondOrderReport{});
    }
    // (v) the row gate: with no row working, the face's minimizer (0.571, 1.714) violates
    // x0 + x1 <= 1.
    {
        const auto face = face_of(Eigen::Vector2d(0.0, 0.0),
                                  {hven::BoundState::kFree, hven::BoundState::kFree}, {false});
        hven::detail::QpSolution out;
        ASSERT_EQ(engine.refine_on_face(qp, face, hven::detail::QpSolveOverrides{}, out),
                  hven::QpStatus::kNumericalError);
        EXPECT_EQ(out.second_order, QpSecondOrderReport{});
    }
    // An answer is a REBUILT report, never the input face's: x1 pinned at its upper bound with the
    // row working returns kInexact (observed) with the refined face's own counts.
    {
        const auto face = face_of(Eigen::Vector2d(-4, 5),
                                  {hven::BoundState::kFree, hven::BoundState::kAtUpper}, {true});
        hven::detail::QpSolution out;
        ASSERT_EQ(engine.refine_on_face(qp, face, hven::detail::QpSolveOverrides{}, out),
                  hven::QpStatus::kInexact);
        EXPECT_NE(out.second_order, face.second_order);
        EXPECT_TRUE(second_order_report_well_formed(out.second_order));
    }
}

// ---- SSN ------------------------------------------------------------------------------

struct SsnRun {
    hven::detail::SsnResult r;
    std::optional<bool> finished;
};

SsnRun run_ssn(const QpProblem &qp, hven::detail::SsnSafeguards guard, int deferred) {
    hven::detail::SsnEngine engine(hven::QpOptions{}, 0, hven::linear::DensePolicy::kNever);
    hven::detail::SsnOptions sopts;
    sopts.safeguards = guard;
    sopts.defer_certification = deferred != 0;
    SsnRun run;
    engine.solve(qp, hven::detail::SsnStart{}, sopts, &run.r);
    if (run.r.certification_deferred) {
        if (deferred == 1) {
            run.finished = engine.finish_deferred_certification(&run.r);
        } else {
            engine.discard_deferred_certification();
        }
    }
    return run;
}

TEST(QpSecondOrderSsn, BareModeStandsOnTheStructuralBasisAlone) {
    const SsnRun nonconvex = run_ssn(pd_row_qp(), hven::detail::SsnSafeguards::kBare, 0);
    ASSERT_EQ(nonconvex.r.status, hven::QpStatus::kOptimal);
    EXPECT_EQ(nonconvex.r.second_order.value, QpSecondOrder::kUnverified);
    EXPECT_FALSE(nonconvex.r.second_order.diagnostics.weak_working_members.has_value());
    Eigen::Matrix2d H;
    H << 2.0, 0.0, 0.0, 1.0;
    QpProblem convex = pd_row_qp();
    const Eigen::MatrixXd Hu = H.triangularView<Eigen::Upper>();
    convex.H = Hu.sparseView();
    const SsnRun c = run_ssn(convex, hven::detail::SsnSafeguards::kBare, 0);
    ASSERT_EQ(c.r.status, hven::QpStatus::kOptimal);
    EXPECT_EQ(c.r.second_order.value, QpSecondOrder::kConvex);
}

TEST(QpSecondOrderSsn, AGuardedCleanReadIsIndicatedWithItsCountsAndTheBaseShifts) {
    const hven::QpOptions opts;
    const SsnRun run = run_ssn(pd_row_qp(), hven::detail::SsnSafeguards::kFull, 0);
    ASSERT_EQ(run.r.status, hven::QpStatus::kOptimal);
    ASSERT_EQ(run.r.second_order.value, QpSecondOrder::kIndicated);
    const QpIndication &i = *run.r.second_order.diagnostics.indication;
    EXPECT_EQ(i.matrix, QpIndicationMatrix::kSsnGeneralizedJacobian);
    EXPECT_EQ(i.diagonal, QpIndicationDiagonal::kSsnActivityWeights);
    EXPECT_EQ(i.regularization_primal, opts.primal_regularization) << "sigma dropped to 0";
    EXPECT_EQ(i.regularization_dual, opts.dual_regularization);
    ASSERT_TRUE(i.inertia.has_value());
    EXPECT_EQ(i.inertia->observed_positive, i.inertia->expected_positive);
    EXPECT_EQ(i.inertia->observed_negative, i.inertia->expected_negative);
    EXPECT_FALSE(run.r.second_order.diagnostics.weak_working_members.has_value());
}

TEST(QpSecondOrderSsn, DeferredFinishIndicatesDiscardKeepsTheDeferralAndAFailedFinishIsDefault) {
    const SsnRun finished = run_ssn(pd_row_qp(), hven::detail::SsnSafeguards::kFull, 1);
    ASSERT_EQ(finished.finished, std::optional<bool>(true));
    EXPECT_EQ(finished.r.second_order.value, QpSecondOrder::kIndicated);
    EXPECT_TRUE(second_order_report_well_formed(finished.r.second_order));

    const SsnRun discarded = run_ssn(pd_row_qp(), hven::detail::SsnSafeguards::kFull, 2);
    ASSERT_TRUE(discarded.r.certification_deferred);
    EXPECT_EQ(discarded.r.second_order.value, QpSecondOrder::kUnverified) << "nothing read";

    // The L1 fixture (min -x0 x1 on [0,1]^2) from a cold start: deferred, then finish reads
    // kSuspect (MEASURED on MKL, Release): kOptimal stands, the report on the basis alone --
    // none here, so kUnverified.
    Eigen::Matrix2d H;
    H << 0.0, -1.0, -1.0, 0.0;
    const QpProblem l1 =
        dense_qp(H, Eigen::Vector2d(0, 0), no_rows(), Eigen::VectorXd(0), no_rows(),
                 Eigen::VectorXd(0), Eigen::Vector2d(0, 0), Eigen::Vector2d(1, 1));
    const SsnRun l1run = run_ssn(l1, hven::detail::SsnSafeguards::kFull, 1);
    EXPECT_TRUE(second_order_report_well_formed(l1run.r.second_order));
    EXPECT_NE(l1run.r.second_order.value, QpSecondOrder::kConvex) << "no structural basis";
#ifndef USE_ACCELERATE_SPARSE
    ASSERT_EQ(l1run.finished, std::optional<bool>(true));
    EXPECT_EQ(l1run.r.status, hven::QpStatus::kOptimal);
    EXPECT_EQ(l1run.r.second_order.value, QpSecondOrder::kUnverified);
#endif
}

// The guarded verification's kSuspect verdict issues kOptimal with no indication. A
// singular PSD, non-diagonal H (rank one) with both shifts 0: at sigma = 0 the generalized
// Jacobian is singular, so the read cannot agree. MEASURED on MKL (Release): kOptimal, not
// deferred, kUnverified; the same QP at the default shifts reads kOk (the control).
TEST(QpSecondOrderSsn, AGuardedSuspectVerdictIssuesOptimalWithoutAnIndication) {
    Eigen::Matrix2d H;
    H << 1.0, 1.0, 1.0, 1.0;
    const QpProblem qp =
        dense_qp(H, Eigen::Vector2d(-1.0, -1.0), no_rows(), Eigen::VectorXd(0), no_rows(),
                 Eigen::VectorXd(0), Eigen::Vector2d(-5, -5), Eigen::Vector2d(5, 5));
    for (const double reg : {0.0, 1e-8}) {
        SCOPED_TRACE(reg);
        hven::QpOptions o;
        o.primal_regularization = reg;
        o.dual_regularization = reg;
        hven::detail::SsnEngine e(o, 0, hven::linear::DensePolicy::kNever);
        hven::detail::SsnResult r;
        e.solve(qp, hven::detail::SsnStart{}, hven::detail::SsnOptions{}, &r);
        EXPECT_TRUE(second_order_report_well_formed(r.second_order));
        EXPECT_NE(r.second_order.value, QpSecondOrder::kConvex) << "no structural basis";
        EXPECT_FALSE(r.certification_deferred);
#ifndef USE_ACCELERATE_SPARSE
        ASSERT_EQ(r.status, hven::QpStatus::kOptimal);
        EXPECT_EQ(r.second_order.value,
                  reg == 0.0 ? QpSecondOrder::kUnverified : QpSecondOrder::kIndicated);
#endif
    }
}

// The kWrong arm: a deferred certification whose finish reads an indefinite
// generalized Jacobian. H = diag(1, -1), g = 0 on [-1, 1]^2: the origin passes the residual test
// at once (the solve factorizes nothing), and the finish's read is a saddle's. The finish returns
// false, the answer is not kOptimal, and the report is the default with the formulation the
// caller marked kept (the quasi-Newton bridge marks it before the finish). MEASURED on MKL
// (Release and Debug): finish false, kNumericalError, escape kIndefinite, one factorization.
TEST(QpSecondOrderSsn, AFinishThatReadsAnIndefiniteMatrixFailsWithTheDefaultReport) {
    Eigen::Matrix2d H;
    H << 1.0, 0.0, 0.0, -1.0;
    const QpProblem qp =
        dense_qp(H, Eigen::Vector2d(0, 0), no_rows(), Eigen::VectorXd(0), no_rows(),
                 Eigen::VectorXd(0), Eigen::Vector2d(-1, -1), Eigen::Vector2d(1, 1));
    hven::detail::SsnEngine engine(hven::QpOptions{}, 0, hven::linear::DensePolicy::kNever);
    hven::detail::SsnOptions sopts;
    sopts.defer_certification = true;
    hven::detail::SsnResult r;
    engine.solve(qp, hven::detail::SsnStart{}, sopts, &r);
    ASSERT_TRUE(r.certification_deferred);
    EXPECT_EQ(r.second_order.value, QpSecondOrder::kUnverified) << "nothing read at deferral";
    r.second_order.diagnostics.formulation = QpFormulation::kQuasiNewtonMixedLift;
    const bool finished = engine.finish_deferred_certification(&r);
    QpSecondOrderReport expected;
    expected.diagnostics.formulation = QpFormulation::kQuasiNewtonMixedLift;
    if (!finished) {
        EXPECT_NE(r.status, hven::QpStatus::kOptimal);
        EXPECT_EQ(r.second_order, expected);
    }
    EXPECT_TRUE(second_order_report_well_formed(r.second_order));
#if HVEN_TEST_ROUTE_REFERENCE
    ASSERT_FALSE(finished);
    EXPECT_EQ(r.status, hven::QpStatus::kNumericalError);
    EXPECT_EQ(r.escape_reason, hven::detail::SsnEscape::kIndefinite);
    EXPECT_EQ(r.factorizations, 1) << "only the finish factorized";
#endif
}

// The misuse refusal leaves the caller's result untouched: a solve called while a deferred
// certification is still pending throws before it writes anything, the report included.
TEST(QpSecondOrderSsn, ASolveRefusedForAPendingCertificationLeavesTheResultUntouched) {
    hven::detail::SsnEngine engine(hven::QpOptions{}, 0, hven::linear::DensePolicy::kNever);
    hven::detail::SsnOptions sopts;
    sopts.defer_certification = true;
    hven::detail::SsnResult first;
    engine.solve(pd_row_qp(), hven::detail::SsnStart{}, sopts, &first);
    ASSERT_TRUE(first.certification_deferred);
    hven::detail::SsnResult r;
    r.second_order = some_indicated_report();
    const QpSecondOrderReport before = r.second_order;
    EXPECT_THROW(engine.solve(pd_row_qp(), hven::detail::SsnStart{}, sopts, &r),
                 std::invalid_argument);
    EXPECT_EQ(r.second_order, before);
    engine.discard_deferred_certification();
}

// The suspect ladder: a walk answer decided after the primal shift was escalated reports
// the escalated shift, compared == against the product the engine forms (repeated
// `*= kSuspectDeltaFactor`). Two dumped QPs whose escalations are natural; MEASURED on the
// reference build: C10_STEENBRE_qp1 one escalation, A0_YORKNET_qp3 three, each kOptimal labelled
// kIndicated, both algebras.
TEST(QpSecondOrderWalk, AnAnswerAfterASuspectEscalationReportsTheEscalatedPrimalShift) {
    struct Cell {
        const char *file;
        Index escalations;
    };
    for (const Cell c : {Cell{"C10_STEENBRE_qp1.txt", 1}, Cell{"A0_YORKNET_qp3.txt", 3}}) {
        const hven::test_support::QpDump d =
            hven::test_support::load_qp_dump(std::string(HVEN_QP_E2D4_FIXTURES) + "/" + c.file);
        for (const auto alg :
             {hven::QpWorkingSetAlgebra::kSchurBorder, hven::QpWorkingSetAlgebra::kRefactorize}) {
            SCOPED_TRACE(std::string(c.file) + (alg == hven::QpWorkingSetAlgebra::kSchurBorder
                                                    ? " border"
                                                    : " refactorize"));
            hven::QpOptions o = d.external ? hven::QpOptions{} : d.opts;
            o.working_set_algebra = alg;
            const hven::detail::QpSolution s = hven::test_support::solve_qp_dump(d, o);
            const QpSecondOrderReport &so = s.second_order;
            EXPECT_TRUE(second_order_report_well_formed(so));
            const Index n = s.counters.diagnostics.suspect_escalations;
            double escalated = o.primal_regularization;
            for (Index k = 0; k < n; ++k) {
                escalated *= hven::detail::kSuspectDeltaFactor;
            }
#if HVEN_TEST_ROUTE_REFERENCE
            ASSERT_EQ(s.status, hven::QpStatus::kOptimal);
            ASSERT_EQ(n, c.escalations);
            ASSERT_EQ(so.value, QpSecondOrder::kIndicated);
            EXPECT_EQ(so.diagnostics.indication->regularization_primal, escalated);
            EXPECT_EQ(so.diagnostics.indication->regularization_dual, o.dual_regularization);
#else
            hven::test_support::record_off_reference_route(
                std::string("QpSecondOrderEscalation_") + c.file,
                "escalations=" + std::to_string(n) + " label=" + hven::to_string(so.value));
            (void)escalated;
#endif
        }
    }
}

// The mu-free re-read: a walk answer whose deciding verdict is a mu-free re-read
// (QpEngine::reread_wrong_inertia overturning the pass's kWrong) reports dual shift 0 -- the matrix
// that read clean carried none. H = diag(h, 1), one equality row a x0 = a, g = (0, -1), no bounds:
// the answer is (1, 1), a strict minimizer (reduced Hessian 1). The face KKT's (x0, row) block is
// [[h + delta, a], [a, -mu]]. Its determinant (h + delta)(-mu) - a^2 is positive when
// |h + delta| mu > a^2 (h < 0, trace negative): two negative eigenvalues, so the shifted factor's
// inertia is (1, 2) against the expected (2, 1) -- kWrong in exact arithmetic, not by rounding. At
// mu = 0 the determinant is -a^2 < 0: (2, 1), kOk. The fixture takes h = -1e3, a = 1e-3 at the
// default shifts (|h| mu / a^2 = 10); the control a = 1 (ratio 1e-5) reads kOk shifted and reports
// the configured dual shift. A flip in an EARLIER pass than the deciding one is not this route
// (that pass reads at mu and reports mu), so the portable contract is a relation, not "flips => 0".
// MEASURED on the reference build, both algebras: kOptimal at (1, 1), two re-reads, two flips (the
// start pass and the terminal dead end), no fresh certificate re-read, kIndicated with dual 0.
TEST(QpSecondOrderWalk, AnAnswerDecidedByAMuFreeRereadReportsADualShiftOfZero) {
    const double inf = std::numeric_limits<double>::infinity();
    const hven::QpOptions defaults;
    const double delta = defaults.primal_regularization;
    const double mu = defaults.dual_regularization;
    struct Cell {
        double a;
        bool flips; // whether the shifted block is wrong-inertia in exact arithmetic
    };
    const double h = -1e3;
    for (const Cell c : {Cell{1e-3, true}, Cell{1.0, false}}) {
        // The premise, in the fixture's own numbers: the shifted block's determinant sign decides
        // whether the pass reads kWrong; the unshifted one is always an indefinite 2x2 (kOk).
        ASSERT_EQ((h + delta) * (-mu) - c.a * c.a > 0.0, c.flips);
        ASSERT_LT((h + delta) * 0.0 - c.a * c.a, 0.0);
        Eigen::Matrix2d H;
        H << h, 0.0, 0.0, 1.0;
        Eigen::MatrixXd Ae(1, 2);
        Ae << c.a, 0.0;
        const QpProblem qp = dense_qp(
            H, Eigen::Vector2d(0.0, -1.0), Ae, Eigen::VectorXd::Constant(1, c.a), no_rows(),
            Eigen::VectorXd(0), Eigen::Vector2d(-inf, -inf), Eigen::Vector2d(inf, inf));
        for (const auto alg :
             {hven::QpWorkingSetAlgebra::kSchurBorder, hven::QpWorkingSetAlgebra::kRefactorize}) {
            const bool border = alg == hven::QpWorkingSetAlgebra::kSchurBorder;
            SCOPED_TRACE(std::string(c.flips ? "fixture" : "control") +
                         (border ? " border" : " refactorize"));
            hven::QpOptions o = defaults;
            o.working_set_algebra = alg;
            const hven::detail::QpSolution s = walk_engine(o).solve(qp);
            const auto &d = s.counters.diagnostics;
            const QpSecondOrderReport &so = s.second_order;
            ASSERT_TRUE(s.status == hven::QpStatus::kOptimal ||
                        s.status == hven::QpStatus::kInexact);
            EXPECT_TRUE(second_order_report_well_formed(so));
            ASSERT_TRUE(s.certificate.read);
            EXPECT_TRUE(s.certificate.nonconvex);
            if (so.diagnostics.indication.has_value()) {
                const QpIndication &i = *so.diagnostics.indication;
                // The deciding read was the pass's own (dual mu) or a mu-free re-read (dual 0).
                EXPECT_TRUE(i.regularization_dual == mu || i.regularization_dual == 0.0)
                    << i.regularization_dual;
                if (d.dep_inertia_reread_flips == 0) {
                    EXPECT_EQ(i.regularization_dual, mu)
                        << "no mu-free read ever replaced a verdict";
                }
            }
#if HVEN_TEST_ROUTE_REFERENCE
            ASSERT_EQ(s.status, hven::QpStatus::kOptimal);
            EXPECT_NEAR(s.x(0), 1.0, 1e-9);
            EXPECT_NEAR(s.x(1), 1.0, 1e-9);
            EXPECT_EQ(d.suspect_escalations, 0);
            EXPECT_EQ(d.ascent_footprint_rungs, 0);
            EXPECT_EQ(d.convex_certificates, 0);
            // The certificate's fresh re-read did not run, so it cannot have decided.
            EXPECT_EQ(d.terminal_certificate.inertia_rereads, 0);
            EXPECT_TRUE(s.certificate.inertia_trusted);
            ASSERT_EQ(so.value, QpSecondOrder::kIndicated);
            const QpIndication &i = *so.diagnostics.indication;
            EXPECT_EQ(i.matrix, QpIndicationMatrix::kWorkingFaceKkt);
            EXPECT_EQ(i.diagonal, QpIndicationDiagonal::kScalarShifts);
            EXPECT_EQ(i.regularization_primal, delta);
            if (c.flips) {
                EXPECT_EQ(d.dep_inertia_rereads, 2);
                EXPECT_EQ(d.dep_inertia_reread_flips, 2);
                EXPECT_EQ(i.regularization_dual, 0.0)
                    << "the deciding read was the mu-free re-read; the report must carry its shift";
            } else {
                EXPECT_EQ(d.dep_inertia_rereads, 0);
                EXPECT_EQ(d.dep_inertia_reread_flips, 0);
                EXPECT_EQ(i.regularization_dual, mu);
            }
#else
            std::ostringstream dual;
            dual.precision(17);
            if (so.diagnostics.indication) {
                dual << so.diagnostics.indication->regularization_dual;
            } else {
                dual << "none";
            }
            hven::test_support::record_off_reference_route(
                std::string("QpSecondOrderMuFree_") + (c.flips ? "fixture_" : "control_") +
                    (border ? "border" : "refactorize"),
                "rereads=" + std::to_string(d.dep_inertia_rereads) +
                    " flips=" + std::to_string(d.dep_inertia_reread_flips) +
                    " label=" + hven::to_string(so.value) + " dual=" + dual.str());
#endif
        }
    }
}

// Enforcement's fresh re-read: when the pass's own verdict was not a clean kOk and the
// terminal certificate's one fresh re-read reads it clean, that read decides, and the report
// carries the shifts IT was taken at (the effective options at the certificate) -- even when a
// mu-free re-read replaced a kWrong earlier in the same pass (it replaced it with kSuspect, which
// decides nothing). Two dumped QPs reach this on the border algebra; MEASURED on the reference
// build: ACOPP57_def-qp0 two mu-free replacements, BPS_ACOPR118_qp26 one, each with one fresh
// re-read flip, kOptimal, kIndicated at (1e-8, 1e-8). The refactorize algebra is the control: no
// re-read of either kind, the same shifts from the pass's own read.
TEST(QpSecondOrderWalk, AnAnswerDecidedByTheCertificatesFreshRereadReportsItsShifts) {
    struct Cell {
        const char *file;
        Index mu_free_replacements;
    };
    for (const Cell c : {Cell{"ACOPP57_def-qp0.txt", 2}, Cell{"BPS_ACOPR118_qp26.txt", 1}}) {
        const hven::test_support::QpDump d =
            hven::test_support::load_qp_dump(std::string(HVEN_QP_E2D4_FIXTURES) + "/" + c.file);
        for (const auto alg :
             {hven::QpWorkingSetAlgebra::kSchurBorder, hven::QpWorkingSetAlgebra::kRefactorize}) {
            const bool border = alg == hven::QpWorkingSetAlgebra::kSchurBorder;
            SCOPED_TRACE(std::string(c.file) + (border ? " border" : " refactorize"));
            hven::QpOptions o = d.external ? hven::QpOptions{} : d.opts;
            o.working_set_algebra = alg;
            const hven::detail::QpSolution s = hven::test_support::solve_qp_dump(d, o);
            const QpSecondOrderReport &so = s.second_order;
            const auto &dg = s.counters.diagnostics;
            EXPECT_TRUE(second_order_report_well_formed(so));
            if (so.diagnostics.indication.has_value() && dg.suspect_escalations == 0 &&
                dg.ascent_footprint_rungs == 0) {
                // No ladder moved the shifts: the deciding read carried the configured primal
                // shift, and the configured dual shift or none.
                const QpIndication &i = *so.diagnostics.indication;
                EXPECT_EQ(i.regularization_primal, o.primal_regularization);
                EXPECT_TRUE(i.regularization_dual == o.dual_regularization ||
                            i.regularization_dual == 0.0);
            }
#if HVEN_TEST_ROUTE_REFERENCE
            ASSERT_EQ(s.status, hven::QpStatus::kOptimal);
            ASSERT_TRUE(s.certificate.read);
            EXPECT_TRUE(s.certificate.nonconvex);
            EXPECT_TRUE(s.certificate.inertia_trusted);
            EXPECT_EQ(dg.suspect_escalations, 0);
            EXPECT_EQ(dg.ascent_footprint_rungs, 0);
            ASSERT_EQ(so.value, QpSecondOrder::kIndicated);
            const QpIndication &i = *so.diagnostics.indication;
            EXPECT_EQ(i.matrix, QpIndicationMatrix::kWorkingFaceKkt);
            EXPECT_EQ(i.regularization_primal, o.primal_regularization);
            EXPECT_EQ(i.regularization_primal, 1e-8);
            if (border) {
                EXPECT_EQ(dg.dep_inertia_reread_flips, c.mu_free_replacements);
                EXPECT_EQ(dg.terminal_certificate.inertia_reread_flips, 1);
                EXPECT_EQ(i.regularization_dual, o.dual_regularization)
                    << "the fresh re-read decided at the effective dual shift, not the mu-free one";
            } else {
                EXPECT_EQ(dg.dep_inertia_reread_flips, 0);
                EXPECT_EQ(dg.terminal_certificate.inertia_reread_flips, 0);
            }
            EXPECT_EQ(i.regularization_dual, 1e-8);
#else
            hven::test_support::record_off_reference_route(
                std::string("QpSecondOrderFreshReread_") + c.file + (border ? "_border" : "_ref"),
                "mu_free=" + std::to_string(dg.dep_inertia_reread_flips) +
                    " fresh=" + std::to_string(dg.terminal_certificate.inertia_reread_flips) +
                    " label=" + hven::to_string(so.value));
#endif
        }
    }
}

// ---- IPQP -----------------------------------------------------------------------------

TEST(QpSecondOrderIpqp, ACleanFinalReadIsIndicatedWithTheBarrierFieldsAndTheLedgerCarriesIt) {
    hven::detail::IpqpEngine engine{hven::QpOptions{}};
    hven::Ledger ledger;
    engine.attach_ledger(&ledger, "t7");
    const hven::detail::IpqpResult r =
        engine.solve(pd_row_qp(), nullptr, hven::IpqpOptions{}, hven::detail::QpSolveOverrides{});
    ASSERT_EQ(r.status, hven::QpStatus::kOptimal);
    ASSERT_FALSE(r.certificate_downgraded);
    ASSERT_EQ(r.second_order.value, QpSecondOrder::kIndicated);
    const QpIndication &i = *r.second_order.diagnostics.indication;
    EXPECT_EQ(i.matrix, QpIndicationMatrix::kIpqpProximalKkt);
    EXPECT_EQ(i.diagonal, QpIndicationDiagonal::kIpqpBarrierWeights);
    ASSERT_TRUE(i.barrier_mu.has_value());
    EXPECT_GT(*i.barrier_mu, 0.0) << "a QP with bounds has complementarity pairs";
    EXPECT_TRUE(i.kept_tight_sides.has_value());
    EXPECT_EQ(i.kept_tight, std::optional<bool>(r.read_kept_tight));
    ASSERT_TRUE(i.inertia.has_value());
    EXPECT_FALSE(r.second_order.diagnostics.weak_working_members.has_value());
    ASSERT_EQ(ledger.records().size(), 1U);
    EXPECT_EQ(ledger.records()[0].second_order, std::optional<QpSecondOrder>(r.second_order.value));
    EXPECT_EQ(ledger.records()[0].second_order_diagnostics,
              std::optional<hven::QpSecondOrderDiagnostics>(r.second_order.diagnostics));
}

TEST(QpSecondOrderIpqp, AnEqualityOnlyQpReadsAZeroBarrierParameterAndIsWellFormed) {
    Eigen::Matrix2d H;
    H << 2.0, 0.5, 0.5, 1.0;
    Eigen::MatrixXd Ae(1, 2);
    Ae << 1.0, -1.0;
    const double inf = std::numeric_limits<double>::infinity();
    const QpProblem qp =
        dense_qp(H, Eigen::Vector2d(-1.0, 1.0), Ae, Eigen::VectorXd::Constant(1, 0.2), no_rows(),
                 Eigen::VectorXd(0), Eigen::Vector2d(-inf, -inf), Eigen::Vector2d(inf, inf));
    hven::detail::IpqpEngine engine{hven::QpOptions{}};
    const hven::detail::IpqpResult r =
        engine.solve(qp, nullptr, hven::IpqpOptions{}, hven::detail::QpSolveOverrides{});
    ASSERT_EQ(r.status, hven::QpStatus::kOptimal);
    EXPECT_TRUE(second_order_report_well_formed(r.second_order));
    // MEASURED (MKL, Release): a clean read; no complementarity pair, so mu_meas is exactly 0.
    ASSERT_EQ(r.second_order.value, QpSecondOrder::kIndicated);
    EXPECT_EQ(r.second_order.diagnostics.indication->barrier_mu, std::optional<double>(0.0));
}

// P18: the pre-solve decline (a declaration-pinned variable) carries the default report, and its
// ledger record none.
TEST(QpSecondOrderIpqp, APreSolveDeclineCarriesTheDefaultReportAndItsLedgerRecordNone) {
    QpProblem qp = pd_row_qp();
    qp.lower(1) = 0.25;
    qp.upper(1) = 0.25;
    hven::detail::IpqpEngine engine{hven::QpOptions{}};
    hven::Ledger ledger;
    engine.attach_ledger(&ledger, "p18");
    const hven::detail::IpqpResult r =
        engine.solve(qp, nullptr, hven::IpqpOptions{}, hven::detail::QpSolveOverrides{});
    ASSERT_TRUE(r.declined_pinned);
    EXPECT_EQ(r.second_order, QpSecondOrderReport{});
    ASSERT_EQ(ledger.records().size(), 1U);
    EXPECT_FALSE(ledger.records()[0].second_order.has_value());
    EXPECT_FALSE(ledger.records()[0].second_order_diagnostics.has_value());
}

// ---- the walk's ledger ------------------------------------------------------------------

TEST(QpSecondOrderLedger, BothMembersArePresentExactlyOnAnAnswer) {
    auto engine = walk_engine();
    hven::Ledger ledger;
    engine.attach_ledger(&ledger, "t8");
    const hven::detail::QpSolution answer = engine.solve(indefinite_box());
    Eigen::MatrixXd Ai(1, 2);
    Ai << 1.0, 1.0;
    const hven::detail::QpSolution refused = engine.solve(dense_qp(
        Eigen::Matrix2d::Identity(), Eigen::Vector2d(0, 0), no_rows(), Eigen::VectorXd(0), Ai,
        Eigen::VectorXd::Constant(1, -3.0), Eigen::Vector2d(-1, -1), Eigen::Vector2d(1, 1)));
    ASSERT_EQ(ledger.records().size(), 2U);
    ASSERT_EQ(answer.status, hven::QpStatus::kOptimal);
    EXPECT_EQ(ledger.records()[0].second_order,
              std::optional<QpSecondOrder>(answer.second_order.value));
    EXPECT_EQ(ledger.records()[0].second_order_diagnostics,
              std::optional<hven::QpSecondOrderDiagnostics>(answer.second_order.diagnostics));
    EXPECT_FALSE(ledger.records()[1].second_order.has_value());
    EXPECT_FALSE(ledger.records()[1].second_order_diagnostics.has_value());
}

// ---- The source audit -- no numerical predicate reads the report ----------
//
// Over src/ and include/hven/detail/, every code line (comments removed) that names the report
// must lie in an allow-listed file and -- outside second_order_report.cpp, enum_names.cpp and the
// trace writer -- be one of the LITERAL sanctioned lines below. Each sanctioned line is a write
// shape: a declaration, an assignment to a report / row / record / ledger member or to a report
// local, the right side of a report construction, a `++` of one of the four counters (and the
// switch that selects it), an `assert(`, the `report_of` body, or the identity-7 function. The
// list is literal, so a new reader of the report cannot be added without editing this test --
// and every edit is a review point. (`terminal_certificate.second_order` is the pre-existing
// certificate counter of the same name, a `++`.)
const std::vector<std::pair<std::string, std::string>> &sanctioned_report_lines() {
    static const std::vector<std::pair<std::string, std::string>> k = {
        {"src/qp/ipqp/ipqp_engine.cpp", "rec.second_order = out.second_order.value;"},
        {"src/qp/ipqp/ipqp_engine.cpp",
         "rec.second_order_diagnostics = out.second_order.diagnostics;"},
        {"src/qp/ipqp/ipqp_engine.cpp", "std::optional<QpInertiaCounts> final_counts;"},
        {"src/qp/ipqp/ipqp_engine.cpp", "out.second_order = detail::make_second_order_report("},
        {"src/qp/ipqp/ipqp_engine.cpp", "detail::qp_convexity_basis(qp),"},
        {"src/qp/ipqp/ipqp_engine.cpp", "? std::optional<QpIndication>(QpIndication{"},
        {"src/qp/ipqp/ipqp_engine.cpp",
         "QpIndicationMatrix::kIpqpProximalKkt, QpIndicationDiagonal::kIpqpBarrierWeights,"},
        {"src/qp/ipqp/ipqp_engine.cpp",
         "assert(detail::second_order_report_well_formed(out.second_order));"},
        {"src/qp/ssn/ssn_engine.cpp", "out->second_order = {};"},
        // THE ANSWER GUARD (v0.2.1): a refused answer's report is a failed exit's. A walk answer
        // and an SSN exit are cleared (the formulation mark kept), as the engines' own failed exits
        // leave theirs; an interior-point exit keeps its structural basis and loses the indication
        // (the tier builds it only on a converged, undowngraded solve). The one read is the
        // report's own value, to rewrite it: no decision reads it.
        {"src/sqp/qp_inexact_acceptance.cpp", "void clear_second_order(QpSecondOrderReport &r) {"},
        {"src/sqp/qp_inexact_acceptance.cpp",
         "const QpFormulation formulation = r.diagnostics.formulation;"},
        {"src/sqp/qp_inexact_acceptance.cpp", "clear_second_order(qs.second_order);"},
        {"src/sqp/qp_inexact_acceptance.cpp", "clear_second_order(res.second_order);"},
        {"src/sqp/qp_inexact_acceptance.cpp",
         "if (res.second_order.value == QpSecondOrder::kIndicated) {"},
        {"src/sqp/qp_inexact_acceptance.cpp",
         "res.second_order.value = QpSecondOrder::kUnverified;"},
        {"src/sqp/qp_inexact_acceptance.cpp", "res.second_order.diagnostics.indication.reset();"},
        {"src/qp/ssn/ssn_engine.cpp", "convexity_ = detail::qp_convexity_basis(qp);"},
        {"src/qp/ssn/ssn_engine.cpp", "out->second_order = detail::make_second_order_report("},
        {"src/qp/ssn/ssn_engine.cpp", "double so_delta = 0.0;"},
        {"src/qp/ssn/ssn_engine.cpp", "double so_mu = 0.0;"},
        {"src/qp/ssn/ssn_engine.cpp", "so_delta = eff_delta_;"},
        {"src/qp/ssn/ssn_engine.cpp", "so_mu = eff_mu_;"},
        {"src/qp/ssn/ssn_engine.cpp", "? std::optional<QpIndication>("},
        {"src/qp/ssn/ssn_engine.cpp", "QpIndication{QpIndicationMatrix::kSsnGeneralizedJacobian,"},
        {"src/qp/ssn/ssn_engine.cpp",
         "QpIndicationDiagonal::kSsnActivityWeights, so_delta, so_mu,"},
        {"src/qp/ssn/ssn_engine.cpp",
         "assert(detail::second_order_report_well_formed(out->second_order));"},
        {"src/qp/ssn/ssn_engine.cpp",
         "const QpFormulation so_formulation = out->second_order.diagnostics.formulation;"},
        {"src/qp/ssn/ssn_engine.cpp",
         "out->second_order.diagnostics.formulation = so_formulation;"},
        {"src/qp/ssn/ssn_engine.cpp",
         "QpIndicationDiagonal::kSsnActivityWeights, deferred_delta_,"},
        {"src/qp/walk/terminal_certificate.cpp",
         "++counters.diagnostics.terminal_certificate.second_order;"},
        {"src/qp/walk/walk_engine.cpp", "out.second_order = {};"},
        {"src/qp/walk/walk_engine.cpp", "out.second_order = detail::make_second_order_report("},
        {"src/qp/walk/walk_engine.cpp", "detail::qp_convexity_basis(qp_in),"},
        {"src/qp/walk/walk_engine.cpp",
         "QpIndication{QpIndicationMatrix::kRefinedFaceKkt, QpIndicationDiagonal::kScalarShifts,"},
        {"src/qp/walk/walk_engine.cpp",
         "assert(detail::second_order_report_well_formed(out.second_order));"},
        {"src/qp/walk/walk_engine.cpp", "bool so_clean_read = false;"},
        {"src/qp/walk/walk_engine.cpp", "double so_delta = 0.0;"},
        {"src/qp/walk/walk_engine.cpp", "double so_mu = 0.0;"},
        {"src/qp/walk/walk_engine.cpp", "so_clean_read ="},
        {"src/qp/walk/walk_engine.cpp", "so_delta = eff_opts.primal_regularization;"},
        {"src/qp/walk/walk_engine.cpp", "so_mu = eff_opts.dual_regularization;"},
        {"src/qp/walk/walk_engine.cpp", "so_delta = pass_delta;"},
        {"src/qp/walk/walk_engine.cpp", "so_mu = 0.0;"},
        {"src/qp/walk/walk_engine.cpp", "so_mu = pass_mu;"},
        {"src/qp/walk/walk_engine.cpp",
         "const std::optional<QpConvexityBasis> basis = detail::qp_convexity_basis(qp_in);"},
        {"src/qp/walk/walk_engine.cpp", "so_clean_read"},
        {"src/qp/walk/walk_engine.cpp", "? std::optional<QpIndication>(QpIndication{"},
        {"src/qp/walk/walk_engine.cpp",
         "QpIndicationMatrix::kWorkingFaceKkt, QpIndicationDiagonal::kScalarShifts,"},
        {"src/qp/walk/walk_engine.cpp",
         "so_delta, so_mu, std::nullopt, std::nullopt, std::nullopt, std::nullopt})"},
        {"src/qp/walk/walk_engine.cpp",
         "assert(!answered || !c.nonconvex || (c.inertia_trusted == so_clean_read));"},
        {"src/qp/walk/walk_engine.cpp",
         "((out.second_order.value == QpSecondOrder::kUnverified) == !c.inertia_trusted));"},
        {"src/qp/walk/walk_engine.cpp",
         "out.second_order.value != QpSecondOrder::kUnverified || !c.nonconvex);"},
        {"src/qp/walk/walk_engine.cpp", "rec.second_order = out.second_order.value;"},
        {"src/qp/walk/walk_engine.cpp",
         "rec.second_order_diagnostics = out.second_order.diagnostics;"},
        // The report's bookkeeping locals (review MINOR-2): every line naming one is listed, so a
        // decision that starts branching on one fails here. The walk's per-pass shifts and the
        // mu-free flag, and the certificate block that turns them into the deciding shifts.
        {"src/qp/walk/walk_engine.cpp",
         "const double pass_delta = eff_opts.primal_regularization;"},
        {"src/qp/walk/walk_engine.cpp", "const double pass_mu = eff_opts.dual_regularization;"},
        {"src/qp/walk/walk_engine.cpp", "bool mu_free_replaced = false;"},
        {"src/qp/walk/walk_engine.cpp", "[[maybe_unused]] const Index pass_flips = "
                                        "counters.diagnostics.dep_inertia_reread_flips;"},
        {"src/qp/walk/walk_engine.cpp", "const auto reread_mu_free = [&] {"},
        {"src/qp/walk/walk_engine.cpp", "const bool mu_free_reread_replaced ="},
        {"src/qp/walk/walk_engine.cpp",
         "mu_free_replaced = mu_free_replaced || mu_free_reread_replaced;"},
        {"src/qp/walk/walk_engine.cpp", "return mu_free_reread_replaced;"},
        // The two decisions that call the wrapper. Both were direct calls to
        // `reread_wrong_inertia` before commit 90f0e5ff4 (pre-existing behaviour; the wrapper's
        // return value is unchanged), so these lines are sanctioned as calls, not as readers of
        // the report.
        {"src/qp/walk/walk_engine.cpp",
         "if (first_pass && verdict == detail::InertiaVerdict::kWrong && !reread_mu_free()) {"},
        {"src/qp/walk/walk_engine.cpp", "!reread_mu_free()) {"},
        {"src/qp/walk/walk_engine.cpp", "const bool fresh_decided ="},
        {"src/qp/walk/walk_engine.cpp", "const bool mu_free_decided = mu_free_replaced;"},
        {"src/qp/walk/walk_engine.cpp", "mu_free_decided =="},
        {"src/qp/walk/walk_engine.cpp",
         "(counters.diagnostics.dep_inertia_reread_flips != pass_flips));"},
        {"src/qp/walk/walk_engine.cpp", "verdict == detail::InertiaVerdict::kOk || fresh_decided;"},
        {"src/qp/walk/walk_engine.cpp", "if (fresh_decided) {"},
        {"src/qp/walk/walk_engine.cpp", "} else if (mu_free_decided) {"},
        {"src/qp/walk/walk_engine.cpp", "assert(pass_delta == eff_opts.primal_regularization);"},
        {"src/qp/walk/walk_engine.cpp",
         "assert(mu_free_decided || pass_mu == eff_opts.dual_regularization);"},
        // refine_on_face's evidence, read once: its verdict (the refinement's own decision since
        // before the report, which only hoisted the read into this local) and the report's counts.
        {"src/qp/walk/walk_engine.cpp",
         "const hven::linear::InertiaEvidence face_inertia = detail::kkt_inertia(kkt);"},
        {"src/qp/walk/walk_engine.cpp",
         "if (detail::inertia_verdict(face_inertia, ws.num_free(), me + n_working) !="},
        {"src/qp/walk/walk_engine.cpp",
         "detail::make_inertia_counts(face_inertia, ws.num_free(), me + n_working)},"},
        // SSN: the deferred read's shifts and the structural basis, carried to the report only.
        {"include/hven/detail/qp/ssn/ssn_engine.h", "double deferred_delta_ = 0.0;"},
        {"include/hven/detail/qp/ssn/ssn_engine.h", "double deferred_mu_ = 0.0;"},
        {"src/qp/ssn/ssn_engine.cpp", "deferred_delta_ = eff_delta_;"},
        {"src/qp/ssn/ssn_engine.cpp", "deferred_mu_ = eff_mu_;"},
        {"src/qp/ssn/ssn_engine.cpp",
         "convexity_, std::nullopt, std::nullopt, opts_.hessian_known_convex);"},
        {"src/qp/ssn/ssn_engine.cpp", "convexity_,"},
        {"src/qp/ssn/ssn_engine.cpp", "deferred_mu_, std::nullopt, std::nullopt, std::nullopt,"},
        {"src/sqp/driver/sqp_qp_engines.cpp", "qs.second_order = res.second_order;"},
        {"src/sqp/driver/sqp_elastic_ladder.cpp", "qs.second_order = ires.second_order;"},
        {"src/sqp/driver/sqp_record.cpp",
         "std::optional<detail::QpSecondOrderReport> report_of(const QpSolution &qs) {"},
        {"src/sqp/driver/sqp_record.h",
         "std::optional<detail::QpSecondOrderReport> report_of(const QpSolution &qs);"},
        {"src/sqp/driver/sqp_record.cpp", "return qs.second_order;"},
        {"src/sqp/driver/sqp_record.cpp", "info.qp_second_order ="},
        {"src/sqp/driver/sqp_record.cpp",
         "p.qp_second_order ? std::optional(p.qp_second_order->value) : std::nullopt;"},
        {"src/sqp/driver/sqp_record.cpp", "assert(detail::qp_second_order_row_identities_hold("},
        {"src/sqp/driver/sqp_record.cpp",
         "info.qp_solved, info.qp_inexact_reason, info.qp_second_order,"},
        {"src/sqp/driver/sqp_record.cpp",
         "p.qp_solved && p.qp_second_order ? std::optional(p.qp_second_order->diagnostics)"},
        {"src/sqp/driver/sqp_record.cpp", "row.qp_second_order_diagnostics ="},
        {"src/sqp/driver/sqp_record.cpp",
         "p.qp_second_order ? std::optional(p.qp_second_order->diagnostics) : std::nullopt;"},
        {"src/sqp/driver/sqp_record.cpp",
         "rec.sqp->qp_solved, rec.sqp->qp_inexact_reason, rec.sqp->qp_second_order,"},
        {"src/sqp/driver/sqp_record.cpp", "row.qp_second_order_diagnostics));"},
        {"src/sqp/driver/sqp_restoration.cpp",
         "detail::fold_qp_second_order_counters(st.record.out.counters, phase.counters);"},
        {"src/sqp/driver/sqp_record.cpp", "if (record.sqp && record.sqp->qp_second_order) {"},
        {"src/sqp/driver/sqp_record.cpp", "switch (*record.sqp->qp_second_order) {"},
        {"src/sqp/driver/sqp_record.cpp", "case QpSecondOrder::kCertified:"},
        {"src/sqp/driver/sqp_record.cpp",
         "++st.record.out.counters.diagnostics.qp_second_order_certified;"},
        {"src/sqp/driver/sqp_record.cpp", "case QpSecondOrder::kConvex:"},
        {"src/sqp/driver/sqp_record.cpp",
         "++st.record.out.counters.diagnostics.qp_second_order_convex;"},
        {"src/sqp/driver/sqp_record.cpp", "case QpSecondOrder::kIndicated:"},
        {"src/sqp/driver/sqp_record.cpp",
         "++st.record.out.counters.diagnostics.qp_second_order_indicated;"},
        {"src/sqp/driver/sqp_record.cpp", "case QpSecondOrder::kUnverified:"},
        {"src/sqp/driver/sqp_record.cpp",
         "++st.record.out.counters.diagnostics.qp_second_order_unverified;"},
        {"src/sqp/driver/sqp_major.cpp",
         "mj.row.qp_second_order = mj.fallback_report ? std::nullopt : report_of(mj.qs);"},
        {"src/sqp/driver/sqp_major.cpp", "mj.row.qp_second_order = report_of(mj.qs);"},
        {"src/sqp/globalization/soc_elastic_restoration.cpp",
         "out.second_order = aug.second_order;"},
        {"src/sqp/quasi_newton/mixed_lift.cpp", "out.second_order = l.second_order;"},
        {"src/sqp/quasi_newton/qn_lift_bridge.cpp",
         "out.second_order.diagnostics.formulation = QpFormulation::kQuasiNewtonMixedLift;"},
        {"src/sqp/quasi_newton/qn_lift_bridge.cpp",
         "out->second_order.diagnostics.formulation = QpFormulation::kQuasiNewtonMixedLift;"},
        {"src/sqp/quasi_newton/qn_lift_bridge.cpp",
         "res.second_order.diagnostics.formulation = QpFormulation::kQuasiNewtonMixedLift;"},
        {"src/sqp/driver/sqp_qp_engines.h",
         "a.solution.second_order.diagnostics.formulation = QpFormulation::kQuasiNewtonMixedLift;"},
        {"src/sqp/driver/sqp_subproblem.cpp",
         "a.solution.second_order.diagnostics.formulation = QpFormulation::kQuasiNewtonMixedLift;"},
        {"include/hven/detail/qp/qp_problem.h", "QpSecondOrderReport second_order;"},
        {"include/hven/detail/qp/second_order_report.h", "#include <hven/core/qp_second_order.h>"},
        {"include/hven/detail/qp/second_order_report.h", "struct QpSecondOrderReport {"},
        {"include/hven/detail/qp/second_order_report.h",
         "QpSecondOrder value = QpSecondOrder::kUnverified;"},
        {"include/hven/detail/qp/second_order_report.h", "QpSecondOrderDiagnostics diagnostics;"},
        {"include/hven/detail/qp/second_order_report.h",
         "bool operator==(const QpSecondOrderReport &) const = default;"},
        {"include/hven/detail/qp/second_order_report.h",
         "std::optional<QpConvexityBasis> qp_convexity_basis(const QpProblem &qp);"},
        {"include/hven/detail/qp/second_order_report.h",
         "QpSecondOrderReport make_second_order_report(std::optional<QpConvexityBasis> basis,"},
        {"include/hven/detail/qp/second_order_report.h", "std::optional<QpIndication> indication,"},
        {"include/hven/detail/qp/second_order_report.h",
         "QpInertiaCounts make_inertia_counts(const hven::linear::InertiaEvidence &e, Index "
         "expected_positive,"},
        {"include/hven/detail/qp/second_order_report.h",
         "bool second_order_report_well_formed(const QpSecondOrderReport &r) noexcept;"},
        {"include/hven/detail/qp/second_order_report.h",
         "void fold_qp_second_order_counters(SqpCounters &total, const SqpCounters &phase) "
         "noexcept;"},
        {"include/hven/detail/qp/ipqp/ipqp_engine.h", "QpSecondOrderReport second_order;"},
        {"include/hven/detail/qp/ssn/ssn_engine.h", "QpSecondOrderReport second_order;"},
        {"include/hven/detail/qp/ssn/ssn_engine.h", "std::optional<QpConvexityBasis> convexity_;"},
        {"include/hven/detail/sqp/qp_inexact_acceptance.h",
         "#include <hven/core/qp_second_order.h>"},
        {"include/hven/detail/sqp/qp_inexact_acceptance.h",
         "inline bool qp_second_order_row_identities_hold("},
        {"include/hven/detail/sqp/qp_inexact_acceptance.h",
         "const std::optional<QpSecondOrder> &label,"},
        {"include/hven/detail/sqp/qp_inexact_acceptance.h",
         "const std::optional<QpSecondOrderDiagnostics> &diagnostics) noexcept {"},
        // The active-set kernel's answers: the convexity basis or nothing. What the kernel itself
        // has certified is in KernelQpAnswer::report. With a low-rank part the sparse one shows
        // nothing about the whole Hessian, so there is no basis.
        {"src/sqp/kernel_qp_adapter.cpp", "s.second_order = make_second_order_report("},
        {"src/sqp/kernel_qp_adapter.cpp",
         "whole ? qp_convexity_basis(c.request.qp) : std::nullopt, std::nullopt,"},
        {"include/hven/detail/sqp/qp_inexact_acceptance.h",
         "label != std::optional<QpSecondOrder>(QpSecondOrder::kUnverified)) {"},
        {"include/hven/detail/sqp/qp_inexact_acceptance.h",
         "return diagnostics->convexity_basis.has_value() == (*label == QpSecondOrder::kConvex) "
         "&&"},
        {"include/hven/detail/sqp/qp_inexact_acceptance.h",
         "diagnostics->indication.has_value() == (*label == QpSecondOrder::kIndicated) &&"},
        {"include/hven/detail/sqp/qp_inexact_acceptance.h", "*label != QpSecondOrder::kCertified;"},
        {"include/hven/detail/sqp/sqp_major_row.h",
         "std::optional<detail::QpSecondOrderReport> qp_second_order;"},
    };
    return k;
}

// The repository root (HVEN_SRC_ROOT is its src/), and a file's code relative to it.
std::filesystem::path repo_root() { return std::filesystem::path(HVEN_SRC_ROOT).parent_path(); }

std::string repo_code_of(const std::string &rel) {
    return code_of(std::filesystem::relative(repo_root() / rel, HVEN_SRC_ROOT).generic_string());
}

std::vector<std::string> audited_sources() {
    std::vector<std::string> out;
    for (const char *root : {"src", "include/hven/detail"}) {
        const std::filesystem::path base = repo_root() / root;
        for (const auto &e : std::filesystem::recursive_directory_iterator(base)) {
            const std::string ext = e.path().extension().string();
            if (e.is_regular_file() && (ext == ".h" || ext == ".cpp")) {
                out.push_back(std::filesystem::relative(e.path(), repo_root()).generic_string());
            }
        }
    }
    return out;
}

std::string trimmed(const std::string &s) {
    const std::size_t b = s.find_first_not_of(" \t\r");
    if (b == std::string::npos) {
        return {};
    }
    const std::size_t e = s.find_last_not_of(" \t\r");
    return s.substr(b, e - b + 1);
}

TEST(QpSecondOrderAudit, NoSolverDecisionReadsTheReport) {
    const std::regex token(
        R"(\.second_order\b|->second_order\b|qp_second_order|second_order_diagnostics|QpSecondOrder|QpIndication|QpInertiaCounts|QpFormulation|QpConvexityBasis|make_second_order_report|qp_convexity_basis|so_clean_read|so_delta|so_mu|\bpass_delta\b|\bpass_mu\b|\bpass_flips\b|\bfresh_decided\b|\bmu_free_decided\b|\bmu_free_replaced\b|\breread_mu_free\b|\bmu_free_reread_replaced\b|\bface_inertia\b|\bdeferred_delta_\b|\bdeferred_mu_\b|\bconvexity_\b)");
    const std::set<std::string> allowed_files = {
        "src/qp/walk/walk_engine.cpp",
        "src/qp/ssn/ssn_engine.cpp",
        "src/qp/ipqp/ipqp_engine.cpp",
        "src/qp/second_order_report.cpp",
        "include/hven/detail/qp/second_order_report.h",
        "src/core/enum_names.cpp",
        "src/trace/json_lines_trace_sink.cpp",
        "src/sqp/globalization/soc_elastic_restoration.cpp",
        "src/sqp/quasi_newton/qn_lift_bridge.cpp",
        "src/sqp/quasi_newton/mixed_lift.cpp",
        "src/sqp/driver/sqp_elastic_ladder.cpp",
        "src/sqp/driver/sqp_major.cpp",
        "src/sqp/driver/sqp_qp_engines.cpp",
        "src/sqp/driver/sqp_qp_engines.h",
        "src/sqp/driver/sqp_record.cpp",
        "src/sqp/driver/sqp_record.h",
        "src/sqp/driver/sqp_restoration.cpp",
        "src/sqp/driver/sqp_subproblem.cpp",
        "include/hven/detail/sqp/qp_inexact_acceptance.h",
        "src/sqp/qp_inexact_acceptance.cpp",
        "src/sqp/kernel_qp_adapter.cpp",
        "include/hven/detail/qp/qp_problem.h",
        "include/hven/detail/qp/ssn/ssn_engine.h",
        "include/hven/detail/qp/ipqp/ipqp_engine.h",
        "include/hven/detail/sqp/sqp_major_row.h",
        "src/qp/walk/terminal_certificate.cpp"}; // the certificate's own `second_order` counter
    const std::set<std::string> exempt = {"src/qp/second_order_report.cpp",
                                          "src/core/enum_names.cpp",
                                          "src/trace/json_lines_trace_sink.cpp"};
    std::set<std::pair<std::string, std::string>> sanctioned(sanctioned_report_lines().begin(),
                                                             sanctioned_report_lines().end());
    std::set<std::pair<std::string, std::string>> used;
    Index matched = 0;
    for (const std::string &rel : audited_sources()) {
        std::istringstream in(repo_code_of(rel));
        std::string line;
        int no = 0;
        while (std::getline(in, line)) {
            ++no;
            const std::string c = trimmed(line);
            if (c.empty() || !std::regex_search(c, token)) {
                continue;
            }
            ++matched;
            if (allowed_files.count(rel) == 0) {
                ADD_FAILURE() << rel << ":" << no
                              << " names the report outside the allow-list: " << c;
                continue;
            }
            if (exempt.count(rel) != 0) {
                continue;
            }
            if (sanctioned.count({rel, c}) == 0) {
                ADD_FAILURE() << rel << ":" << no << " is not a sanctioned write shape: " << c;
            } else {
                used.insert({rel, c});
            }
        }
    }
    EXPECT_GT(matched, 0);
    for (const auto &[rel, c] : sanctioned) {
        EXPECT_EQ(used.count({rel, c}), 1U) << "stale sanctioned line (" << rel << "): " << c;
    }
    // operator== of the report types has no caller in src/.
    const std::regex compare(
        R"(((\.|->)(second_order|second_order_diagnostics)|QpSecondOrderReport\{\})\s*[!=]=|[!=]=\s*[\w.>-]*(\.|->)(second_order|second_order_diagnostics)\b(?![.\w]))");
    for (const std::string &rel : audited_sources()) {
        if (rel.rfind("src/", 0) != 0) {
            continue;
        }
        std::istringstream in(repo_code_of(rel));
        std::string line;
        int no = 0;
        while (std::getline(in, line)) {
            ++no;
            EXPECT_FALSE(std::regex_search(line, compare))
                << rel << ":" << no << " compares reports: " << line;
        }
    }
}

// No 0.2.0 producer certifies -- `QpSecondOrder::kCertified` is named only by the
// enum's spelling, invariant W, identity 7 and the counter switch.
TEST(QpSecondOrderAudit, OnlyTheSpellingTheInvariantsAndTheCounterNameCertified) {
    std::set<std::string> allowed = {"src/core/enum_names.cpp", "src/qp/second_order_report.cpp",
                                     "include/hven/detail/sqp/qp_inexact_acceptance.h"};
    for (const std::string &name : hven::test_support::sqp_driver_file_names()) {
        allowed.insert("src/sqp/" + name);
    }
    for (const std::string &rel : audited_sources()) {
        if (occurrences(repo_code_of(rel), "QpSecondOrder::kCertified") != 0) {
            EXPECT_EQ(allowed.count(rel), 1U) << rel << " names QpSecondOrder::kCertified";
        }
    }
    std::size_t driver_occurrences = 0;
    for (const std::string &name : hven::test_support::sqp_driver_file_names()) {
        driver_occurrences +=
            occurrences(repo_code_of("src/sqp/" + name), "QpSecondOrder::kCertified");
    }
    EXPECT_EQ(driver_occurrences, 1U) << "the counter switch's one case";
}

} // namespace
