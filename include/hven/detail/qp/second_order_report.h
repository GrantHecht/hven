// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// second_order_report.h -- detail::QpSecondOrderReport, the second-order report of one QP answer
// (the STABLE label plus its DIAGNOSTIC provenance, core/qp_second_order.h), built once by a
// producer (the walk, face refinement, SSN, IPQP) and copied verbatim by every carrier.
// REPORTING ONLY: no solver decision reads a report.

#include <optional>

#include <hven/core/qp_second_order.h>
#include <hven/core/solver_counters.h>
#include <hven/core/types.h>
#include <hven/linear/symmetric_factor.h>

namespace hven::detail {

struct QpProblem; // detail/qp/qp_problem.h, which includes this header

/// The report of one QP answer: the stable label and its provenance. Reporting only.
struct QpSecondOrderReport {
    QpSecondOrder value = QpSecondOrder::kUnverified;
    QpSecondOrderDiagnostics diagnostics;
    bool operator==(const QpSecondOrderReport &) const = default;
};

/// kStructural iff every stored entry of H is FINITE and hessian_is_nonneg_diagonal(qp.H) holds
/// (every stored entry exactly 0 off the diagonal and >= 0 on it); else nullopt. The finiteness
/// clause is the report's own: hessian_is_nonneg_diagonal accepts a +inf diagonal entry. Never
/// reads QpOptions: a declaration is not a basis.
std::optional<QpConvexityBasis> qp_convexity_basis(const QpProblem &qp);

/// THE PRECEDENCE RULE, in one place: kConvex if `basis` (the indication is then dropped); else
/// kIndicated if `indication`; else kUnverified. Never returns kCertified. The formulation is
/// kAsPosed (only the quasi-Newton lift bridge changes it).
QpSecondOrderReport make_second_order_report(std::optional<QpConvexityBasis> basis,
                                             std::optional<QpIndication> indication,
                                             std::optional<Index> weak_working_members,
                                             bool hessian_declared_convex);

/// The four counts of a read whose evidence was observed. Requires e.state == kObserved.
QpInertiaCounts make_inertia_counts(const hven::linear::InertiaEvidence &e, Index expected_positive,
                                    Index expected_negative);

/// Invariant W (S0 spec r6, 3.3): every enum member a declared enumerator; never kCertified (no
/// 0.2.0 producer); convexity_basis present iff kConvex, indication present iff kIndicated;
/// weak_working_members absent or >= 0, and absent on an SSN or IPQP matrix; the indication's
/// matrix/diagonal pairing, finite nonnegative shifts, the IPQP-only fields present iff IPQP
/// (barrier_mu finite and >= 0, kept_tight_sides >= 0), inertia present on the refined-face, SSN
/// and IPQP matrices, and, when present, agreeing counts (observed == expected, >= 0) with no
/// perturbed pivot.
bool second_order_report_well_formed(const QpSecondOrderReport &r) noexcept;

/// Folds a restoration sub-solve's qp_second_order_{certified,convex,indicated,unverified}
/// counters into the parent's total (the four additions; S0 spec r6 6.8).
void fold_qp_second_order_counters(SqpCounters &total, const SqpCounters &phase) noexcept;

} // namespace hven::detail
