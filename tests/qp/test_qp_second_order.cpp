// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The QP second-order report (S0): reporting only.
//
// QpSecondOrderTypes -- the enums' spellings (T1), the structural convexity basis (T2), the
// precedence rule and invariant W (T3).
//
// QpSecondOrderPins -- facts that hold BEFORE and AFTER the report exists (S0 spec r6, T12):
// the legacy decision inputs keep their defaults, an unread certificate is refused, and no
// inertia query is added. A change to any of these is a behaviour change, not a report.

#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/qp_second_order.h>
#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/qp/second_order_report.h>
#include <hven/detail/qp/terminal_certificate_types.h>
#include <hven/detail/qp/walk/walk_engine.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>
#include <hven/qp/qp_types.h>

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

// ---- T1: the spellings, and an out-of-range value throws -----------------------------------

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

// ---- T2: the structural basis never reads the declaration -----------------------------------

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

// ---- T3: the precedence rule and invariant W -------------------------------------------------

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

} // namespace
