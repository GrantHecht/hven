// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// second_order_report.cpp -- the second-order report's builders and invariant W
// (detail/qp/second_order_report.h). Reporting only: nothing here is read by a solver decision.

#include <cmath>

#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/qp/second_order_report.h>
#include <hven/detail/qp/walk/walk_engine.h>

namespace hven::detail {

std::optional<QpConvexityBasis> qp_convexity_basis(const QpProblem &qp) {
    // kStructural's ground is "FINITE, exactly diagonal, nonnegative". hessian_is_nonneg_diagonal
    // alone passes a +inf diagonal entry (!(+inf >= 0.0) is false), and a non-finite H can reach
    // a QP engine handed a QpProblem directly (QpProblem::validate checks shapes, not values);
    // the SQP driver refuses a non-finite subproblem before any engine runs
    // (subproblem_data_finite, src/sqp/sqp_solver.cpp). The report requires finiteness itself;
    // the engine decisions that read hessian_is_nonneg_diagonal are unchanged (reporting only).
    for (Index r = 0; r < qp.H.outerSize(); ++r) {
        for (SpMatRM::InnerIterator it(qp.H, r); it; ++it) {
            if (!std::isfinite(it.value())) {
                return std::nullopt;
            }
        }
    }
    if (hessian_is_nonneg_diagonal(qp.H)) {
        return QpConvexityBasis::kStructural;
    }
    return std::nullopt;
}

QpSecondOrderReport make_second_order_report(std::optional<QpConvexityBasis> basis,
                                             std::optional<QpIndication> indication,
                                             std::optional<Index> weak_working_members,
                                             bool hessian_declared_convex) {
    QpSecondOrderReport r;
    r.diagnostics.hessian_declared_convex = hessian_declared_convex;
    r.diagnostics.weak_working_members = weak_working_members;
    if (basis.has_value()) {
        r.value = QpSecondOrder::kConvex;
        r.diagnostics.convexity_basis = basis;
    } else if (indication.has_value()) {
        r.value = QpSecondOrder::kIndicated;
        r.diagnostics.indication = std::move(indication);
    }
    return r;
}

QpInertiaCounts make_inertia_counts(const hven::linear::InertiaEvidence &e, Index expected_positive,
                                    Index expected_negative) {
    QpInertiaCounts c;
    c.expected_positive = expected_positive;
    c.expected_negative = expected_negative;
    c.observed_positive = e.positive;
    c.observed_negative = e.negative;
    c.perturbed_pivots = e.perturbed_pivots;
    return c;
}

namespace {

bool finite_nonneg(double v) noexcept { return std::isfinite(v) && v >= 0.0; }

bool declared(QpSecondOrder v) noexcept {
    switch (v) {
    case QpSecondOrder::kCertified:
    case QpSecondOrder::kConvex:
    case QpSecondOrder::kIndicated:
    case QpSecondOrder::kUnverified:
        return true;
    }
    return false;
}
bool declared(QpFormulation v) noexcept {
    return v == QpFormulation::kAsPosed || v == QpFormulation::kQuasiNewtonMixedLift;
}
bool declared(QpConvexityBasis v) noexcept { return v == QpConvexityBasis::kStructural; }
bool declared(QpIndicationMatrix v) noexcept {
    switch (v) {
    case QpIndicationMatrix::kWorkingFaceKkt:
    case QpIndicationMatrix::kRefinedFaceKkt:
    case QpIndicationMatrix::kSsnGeneralizedJacobian:
    case QpIndicationMatrix::kIpqpProximalKkt:
        return true;
    }
    return false;
}
bool declared(QpIndicationDiagonal v) noexcept {
    switch (v) {
    case QpIndicationDiagonal::kScalarShifts:
    case QpIndicationDiagonal::kSsnActivityWeights:
    case QpIndicationDiagonal::kIpqpBarrierWeights:
        return true;
    }
    return false;
}

} // namespace

bool second_order_report_well_formed(const QpSecondOrderReport &r) noexcept {
    const QpSecondOrderDiagnostics &d = r.diagnostics;
    // (1) every enum member holds a declared enumerator.
    if (!declared(r.value) || !declared(d.formulation) ||
        (d.convexity_basis.has_value() && !declared(*d.convexity_basis)) ||
        (d.indication.has_value() &&
         (!declared(d.indication->matrix) || !declared(d.indication->diagonal)))) {
        return false;
    }
    // (2) 0.2.0 has no certifying producer (S0 spec r6, 3.3 clause 2): relaxed when a certifying
    // kernel lands.
    if (r.value == QpSecondOrder::kCertified) {
        return false;
    }
    // (3) the provenance matches the label.
    if (d.convexity_basis.has_value() != (r.value == QpSecondOrder::kConvex) ||
        d.indication.has_value() != (r.value == QpSecondOrder::kIndicated)) {
        return false;
    }
    // (4) the weak working-set count: only a producer with a discrete working set counts it.
    if (d.weak_working_members.has_value() &&
        (*d.weak_working_members < 0 ||
         (d.indication.has_value() &&
          (d.indication->matrix == QpIndicationMatrix::kSsnGeneralizedJacobian ||
           d.indication->matrix == QpIndicationMatrix::kIpqpProximalKkt)))) {
        return false;
    }
    if (!d.indication.has_value()) {
        return true;
    }
    // (5) the indication.
    const QpIndication &ind = *d.indication;
    const bool face = ind.matrix == QpIndicationMatrix::kWorkingFaceKkt ||
                      ind.matrix == QpIndicationMatrix::kRefinedFaceKkt;
    const bool ssn = ind.matrix == QpIndicationMatrix::kSsnGeneralizedJacobian;
    const bool ipqp = ind.matrix == QpIndicationMatrix::kIpqpProximalKkt;
    const bool paired = (face && ind.diagonal == QpIndicationDiagonal::kScalarShifts) ||
                        (ssn && ind.diagonal == QpIndicationDiagonal::kSsnActivityWeights) ||
                        (ipqp && ind.diagonal == QpIndicationDiagonal::kIpqpBarrierWeights);
    if (!paired) {
        return false;
    }
    if (!finite_nonneg(ind.regularization_primal) || !finite_nonneg(ind.regularization_dual)) {
        return false;
    }
    const bool any_barrier = ind.barrier_mu.has_value() || ind.kept_tight_sides.has_value() ||
                             ind.kept_tight.has_value();
    const bool all_barrier = ind.barrier_mu.has_value() && ind.kept_tight_sides.has_value() &&
                             ind.kept_tight.has_value();
    if (ipqp ? !all_barrier : any_barrier) {
        return false;
    }
    if (ipqp && (!finite_nonneg(*ind.barrier_mu) || *ind.kept_tight_sides < 0)) {
        return false;
    }
    if (ind.matrix != QpIndicationMatrix::kWorkingFaceKkt && !ind.inertia.has_value()) {
        return false;
    }
    if (ind.inertia.has_value()) {
        const QpInertiaCounts &c = *ind.inertia;
        if (c.expected_positive < 0 || c.expected_negative < 0 || c.observed_positive < 0 ||
            c.observed_negative < 0 || c.observed_positive != c.expected_positive ||
            c.observed_negative != c.expected_negative ||
            (c.perturbed_pivots.has_value() && *c.perturbed_pivots != 0)) {
            return false;
        }
    }
    return true;
}

void fold_qp_second_order_counters(SqpCounters &total, const SqpCounters &phase) noexcept {
    total.diagnostics.qp_second_order_certified += phase.diagnostics.qp_second_order_certified;
    total.diagnostics.qp_second_order_convex += phase.diagnostics.qp_second_order_convex;
    total.diagnostics.qp_second_order_indicated += phase.diagnostics.qp_second_order_indicated;
    total.diagnostics.qp_second_order_unverified += phase.diagnostics.qp_second_order_unverified;
}

} // namespace hven::detail
