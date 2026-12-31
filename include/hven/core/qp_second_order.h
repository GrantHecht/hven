// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// qp_second_order.h -- the second-order evidence report of one QP answer: the STABLE four-way
// label QpSecondOrder and its DIAGNOSTIC provenance QpSecondOrderDiagnostics
// (docs/qp-subproblems.md, "Second-order evidence"). REPORTING ONLY: no solver decision reads
// either.

#include <optional>

#include <hven/core/types.h>

namespace hven {

/// @brief STABLE. The primary class of second-order evidence behind one QP answer.
///
/// Exactly one value is reported, the first that applies, by precedence
/// kCertified > kConvex > kIndicated > kUnverified. Only kCertified is a claim about the returned
/// point; kConvex classifies the Hessian and kIndicated a factorization read, and either may
/// accompany a raw kInexact answer, so neither implies first-order optimality: read it with the
/// status. Reporting only: no solver decision reads it.
enum class QpSecondOrder {
    /// A proof, checked in outward-rounded or exact arithmetic, that the returned point is a
    /// local minimizer of the QP as perturbed by the reported tolerances. No QP engine of hven
    /// 0.2.0 produces it; the value exists so that a switch over this enum stays exhaustive when
    /// one does.
    kCertified = 0,
    /// The QP's Hessian was ESTABLISHED positive semidefinite on R^n by the stated
    /// QpConvexityBasis (QpSecondOrderDiagnostics::convexity_basis). A first-order point of such a
    /// QP is a global minimizer. A caller's or the driver's assertion
    /// (QpOptions::hessian_known_convex) never yields it.
    kConvex = 1,
    /// The inertia read from the factorization of one matrix (QpIndication) agreed with the count
    /// a positive definite reduced Hessian gives, with no perturbed pivot reported (a backend that
    /// reports no count leaves this unknown). Floating-point evidence about a regularized matrix,
    /// not a proof; with weakly active constraints not even the right condition for a local
    /// minimizer.
    kIndicated = 2,
    /// None of the above. The default.
    kUnverified = 3,
};

// ---- Everything below is DIAGNOSTIC: it may change at any breaking release without a
// ---- deprecation period, never in a patch release (docs/stability.md;
// ---- docs/trace-schema-v1.md section 6.1).

/// @brief DIAGNOSTIC. How the QP's Hessian was established positive semidefinite. A caller's
///        assertion is not a basis.
enum class QpConvexityBasis {
    /// Every stored entry of H is exactly 0.0 off the diagonal and >= 0 on it (exact
    /// comparisons, no tolerance, no factorization; a NaN fails).
    kStructural = 0,
};

/// @brief DIAGNOSTIC. The QP the report describes, relative to the QP posed to the layer that
///        reports it: on an SQP iteration record, the SQP subproblem; on a ledger SolveRecord,
///        the QP handed to the QP engine (always kAsPosed there: an engine cannot know that its
///        caller lifted the problem).
enum class QpFormulation {
    kAsPosed = 0,
    /// The quasi-Newton Hessian of the bridge: on the active-set kernel the matrix and the
    /// convexity test are the scalar matrix S and its two factors; on the other engines they are
    /// the lifted problem's; the answer is un-lifted.
    kQuasiNewtonMixedLift = 1,
};

/// @brief DIAGNOSTIC. The matrix whose factorization's inertia was read.
enum class QpIndicationMatrix {
    /// Active-set walk: the KKT matrix of the terminal working face (trust-region pins fixed).
    kWorkingFaceKkt = 0,
    /// Face refinement: the KKT matrix of the face handed in.
    kRefinedFaceKkt = 1,
    /// Semismooth Newton: the generalized-Jacobian KKT matrix. No discrete face.
    kSsnGeneralizedJacobian = 2,
    /// Interior-point QP: the proximal, barrier-weighted KKT matrix. No discrete face.
    kIpqpProximalKkt = 3,
};

/// @brief DIAGNOSTIC. What stands on the read matrix's diagonal besides H and zero. The diagonal
///        itself is not retained.
enum class QpIndicationDiagonal {
    /// Exactly +regularization_primal * I on H and -regularization_dual * I on the rows.
    kScalarShifts = 0,
    /// The scalar shifts plus the semismooth system's per-row and per-bound diagonal.
    kSsnActivityWeights = 1,
    /// The scalar shifts plus the barrier diagonal at barrier_mu.
    kIpqpBarrierWeights = 2,
};

/// @brief DIAGNOSTIC. Inertia counts of the deciding read, where the producer had them in hand.
struct QpInertiaCounts {
    Index expected_positive = 0;
    Index expected_negative = 0;
    Index observed_positive = 0;
    Index observed_negative = 0;
    /// The backend's perturbed-pivot count; absent where the backend reports none (Apple
    /// Accelerate): absent is UNKNOWN, never zero.
    std::optional<Index> perturbed_pivots;
    bool operator==(const QpInertiaCounts &) const = default;
};

/// @brief DIAGNOSTIC. The provenance of a kIndicated label.
struct QpIndication {
    QpIndicationMatrix matrix = QpIndicationMatrix::kWorkingFaceKkt;
    QpIndicationDiagonal diagonal = QpIndicationDiagonal::kScalarShifts;
    /// The scalar on H's diagonal in the matrix the deciding read was taken on (0 if none). Exact.
    double regularization_primal = 0.0;
    /// The magnitude of the scalar on the constraint-row block of that matrix (0 if none). Exact.
    double regularization_dual = 0.0;
    /// kIpqpProximalKkt only: the measured barrier parameter at the stopping iterate (0 when the
    /// QP has no complementarity pair). Absent elsewhere.
    std::optional<double> barrier_mu;
    /// kIpqpProximalKkt only: the bound sides the read kept tight.
    std::optional<Index> kept_tight_sides;
    /// kIpqpProximalKkt only: the engine's disclosure flag that the read kept sides tight.
    std::optional<bool> kept_tight;
    /// Absent where the producer did not retain the counts (the walk's main exit in 0.2.0):
    /// UNKNOWN.
    std::optional<QpInertiaCounts> inertia;
    bool operator==(const QpIndication &) const = default;
};

/// @brief DIAGNOSTIC. The provenance of a QpSecondOrder label.
struct QpSecondOrderDiagnostics {
    QpFormulation formulation = QpFormulation::kAsPosed;
    /// QpOptions::hessian_known_convex was set for this solve (by the caller, or by the SQP
    /// driver in quasi-Newton mode). An unverified assertion: it never yields kConvex.
    bool hessian_declared_convex = false;
    /// Present iff the label is kConvex.
    std::optional<QpConvexityBasis> convexity_basis;
    /// Present iff the label is kIndicated.
    std::optional<QpIndication> indication;
    /// Working-set members whose computed multiplier is within the weak tolerance, counted by a
    /// producer that has a discrete working set and read it (the walk, face refinement). Absent =
    /// not counted (SSN, IPQP), which says nothing about whether there are any; never 0 for "not
    /// counted". When > 0, a positive definite reduced Hessian on the working face does not imply
    /// a local minimizer. 0 is no assurance: rounding can put a multiplier that is exactly zero
    /// above the tolerance (docs/known-limitations.md, 28).
    std::optional<Index> weak_working_members;
    bool operator==(const QpSecondOrderDiagnostics &) const = default;
};

/// @brief Maps a label to its lower-case snake name: `certified`, `convex`, `indicated`,
///        `unverified` (STABLE spellings). Throws std::invalid_argument for a value outside the
///        enum.
const char *to_string(QpSecondOrder v);
/// @brief `structural`. Throws std::invalid_argument for a value outside the enum.
const char *to_string(QpConvexityBasis v);
/// @brief `as_posed`, `quasi_newton_mixed_lift`. Throws std::invalid_argument for a value outside
///        the enum.
const char *to_string(QpFormulation v);
/// @brief `working_face_kkt`, `refined_face_kkt`, `ssn_generalized_jacobian`,
///        `ipqp_proximal_kkt`. Throws std::invalid_argument for a value outside the enum.
const char *to_string(QpIndicationMatrix v);
/// @brief `scalar_shifts`, `ssn_activity_weights`, `ipqp_barrier_weights`. Throws
///        std::invalid_argument for a value outside the enum.
const char *to_string(QpIndicationDiagonal v);

} // namespace hven
