// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// qp_problem.h — the quadratic program solved by the SQP inner loop:
//
//     min   g^T x + 1/2 x^T H x
//     s.t.  Ae x  = be
//           Ai x <= bi
//           l <= x <= u
//
// H is stored as the upper triangle of a symmetric n x n matrix (SpMatRM).
//
// Multiplier sign convention (stationarity of the KKT system):
//
//     grad(f) + Ae^T lambda_e + Ai^T lambda_i - z = 0,   lambda_i >= 0
//
// where grad(f) = Hx + g. The bound multiplier z is >= 0 when the variable
// sits at its active lower bound, <= 0 when it sits at its active upper
// bound, and 0 when the variable is free. For an answer mapped from SSN that
// last clause has not been measured: its z adds every real bound row's
// multiplier whatever the activity partition (recombine_bound_multipliers), so
// a free variable's z(i) is not structurally 0 there.
//
// The trust-region exception (QpSolution::tr_active). A variable held by a
// TRUST-REGION bound, not a real one, is reported in tr_active, and the
// trust-region multiplier is not exported in z; see the STATIONARITY CAVEAT on
// QpSolution::tr_active. What that leaves in z(i) and bound_state[i] depends on
// the engine:
//   - walk (QpEngine::solve, refine_on_face): bound_state kFree and z(i) = 0
//     exactly. On a kOptimal or kInexact walk answer z was re-priced at the
//     returned x before it was cleared, so there the stationarity residual at
//     that coordinate, (Hx + g + Ae^T lambda_e + Ai^T lambda_i)_i, IS the
//     trust-region multiplier the walk priced, in z's sign convention, up to
//     rounding.
//   - IPQP (IpqpResult, and a QpSolution mapped from one): bound_state kFree
//     and z(i) = 0 exactly.
//   - SSN (SsnResult, and a QpSolution mapped from one): the trust-region
//     row's multiplier is left out of both z(i) and bound_state, which read
//     only the real bound rows; z(i) still carries the multiplier of a real
//     bound row on the other side of i, when there is one. That multiplier is
//     bounded by the semismooth-Newton engine's tolerance (the other bound is
//     at least the radius away) and was observed at rounding level on the
//     benchmark sets, so the conventions are not normalised.

#include <algorithm>
#include <limits>
#include <optional>
#include <stdexcept>
#include <vector>

#include <Eigen/SparseCore>
#include <fmt/format.h>

#include <hven/core/solver_status.h>
#include <hven/detail/model/absent_bound.h>
#include <hven/detail/qp/second_order_report.h>
#include <hven/detail/qp/terminal_certificate_types.h>
#include <hven/qp/qp_types.h>

namespace hven::detail {

/// @brief The quadratic program solved by the SQP inner loop (see the
/// formulation and multiplier sign convention in the file header).
struct QpProblem {
    SpMatRM H;                                           ///< n x n, upper triangle only.
    Vec g;                                               ///< n.
    Eigen::SparseMatrix<double, Eigen::RowMajor> Ae, Ai; ///< me x n, mi x n.
    Vec be, bi;                                          ///< me, mi.
    Vec lower, upper;                                    ///< n (+/-inf allowed; see below).

    /// THE QP TIER'S ONE ABSENT-BOUND CUTOFF, carried with the data (it replaces
    /// the four engine constants kEngineInfBound, kIpqpInfBound, kSsnInfBound and
    /// QpDegeneracyParams::inf_bound): `lower(i) <= -infinite_bound` and
    /// `upper(i) >= infinite_bound` are ABSENT in every QP mode (walk, SSN, IPQP,
    /// the degeneracy arm). A problem built by hand keeps the library's default
    /// threshold, 1e20, as before. The SQP engine applies
    /// CommonOptions::infinite_bound once, where a declaration enters its
    /// transcription, so every subproblem it builds already writes an absent side
    /// as an infinity, and it stamps this field +inf: a finite subproblem bound is
    /// a real one, however large (a shifted or column-scaled real bound included).
    /// Derived problems (the trust-region window, the elastic and mixed lifts)
    /// copy it from their source.
    double infinite_bound = detail::kDefaultInfiniteBound;

    /// @brief Whether lower(i) is a bound (not absent under infinite_bound).
    bool has_lower(Index i) const { return lower(i) > -infinite_bound; }
    /// @brief Whether upper(i) is a bound (not absent under infinite_bound).
    bool has_upper(Index i) const { return upper(i) < infinite_bound; }

    Index n() const { return g.size(); }
    Index me() const { return Ae.rows(); }
    Index mi() const { return Ai.rows(); }

    /// @brief Checks dimensional consistency of every block against
    /// n()/me()/mi() and the upper-triangle convention for H.
    /// @throws std::invalid_argument On any inconsistency, including a
    ///   below-diagonal entry in H.
    void validate() const {
        const Index nn = n();
        if (!(infinite_bound > 0.0)) {
            throw std::invalid_argument(fmt::format(
                "QpProblem::validate: infinite_bound must be > 0 (+inf is legal), got {}",
                infinite_bound));
        }
        if (H.rows() != nn || H.cols() != nn) {
            throw std::invalid_argument(fmt::format(
                "QpProblem::validate: H is {}x{}, expected {}x{}", H.rows(), H.cols(), nn, nn));
        }
        // Callout: H must store ONLY its upper triangle (row <= col). Every
        // consumer reads H via selfadjointView<Upper>()/symmetrizes off that
        // convention alone, so a lower-triangle population would be silently
        // interpreted as a DIFFERENT (transposed-contribution) matrix rather
        // than rejected -- the dense oracle symmetrizes explicitly and would
        // agree with the wrong answer. Rejected here instead.
        for (Index i = 0; i < nn; ++i) {
            for (SpMatRM::InnerIterator it(H, i); it; ++it) {
                if (it.row() > it.col()) {
                    throw std::invalid_argument(
                        fmt::format("QpProblem::validate: H has a lower-triangle entry at "
                                    "(row={}, col={}); H must store only its upper triangle "
                                    "(row <= col)",
                                    it.row(), it.col()));
                }
            }
        }
        if (Ae.cols() != nn) {
            throw std::invalid_argument(
                fmt::format("QpProblem::validate: Ae has {} columns, expected {}", Ae.cols(), nn));
        }
        if (be.size() != me()) {
            throw std::invalid_argument(fmt::format(
                "QpProblem::validate: be has size {}, expected {} (= Ae.rows())", be.size(), me()));
        }
        if (Ai.cols() != nn) {
            throw std::invalid_argument(
                fmt::format("QpProblem::validate: Ai has {} columns, expected {}", Ai.cols(), nn));
        }
        if (bi.size() != mi()) {
            throw std::invalid_argument(fmt::format(
                "QpProblem::validate: bi has size {}, expected {} (= Ai.rows())", bi.size(), mi()));
        }
        if (lower.size() != nn) {
            throw std::invalid_argument(fmt::format(
                "QpProblem::validate: lower has size {}, expected {}", lower.size(), nn));
        }
        if (upper.size() != nn) {
            throw std::invalid_argument(fmt::format(
                "QpProblem::validate: upper has size {}, expected {}", upper.size(), nn));
        }
    }

    /// @brief Checks the VALUES of every block (validate() checks shapes; call it first):
    /// every stored entry of H, Ae and Ai and every entry of g, be and bi is finite; no bound
    /// is NaN; no lower bound is +inf and no upper bound is -inf (an infinite side describes no
    /// interval on the wrong side, as the model layer's absent-bound rule refuses it).
    /// Legal and not refused: an absent side at -inf/+inf or beyond infinite_bound, a fixed
    /// variable (lower == upper), crossed finite bounds (lower > upper: the walk reports the box
    /// kInfeasible and the interior-point tier declines it; no engine refuses it), explicit
    /// zeros, and an uncompressed matrix. Eigen's own storage
    /// invariants (sorted inner indices, no duplicate entries) are a precondition: every
    /// matrix Eigen builds keeps them, and only a hand-made raw-storage map can break them.
    /// One pass over the stored entries, O(nnz(H) + nnz(Ae) + nnz(Ai) + n + me + mi).
    /// @param entry The public entry doing the check, named first in the message.
    /// @throws std::invalid_argument naming the block, the index and the value.
    void validate_values(const char *entry) const;
};

/// @brief The QP engines' boundary check on a warm start's bound-state hints: every entry one
/// of BoundState's four enumerators. O(size).
/// @param entry The public entry and argument, named first in the message.
/// @throws std::invalid_argument naming the index and the value.
void validate_bound_states(const std::vector<BoundState> &states, const char *entry);

/// @brief Keeps a box shifted into step space (l - x, u - x) a box validate_values accepts. A
/// finite lower bound minus a point below it by more than the double range overflows to +inf, a
/// lower bound no finite step satisfies (an upper bound to -inf, likewise); such a side is set to
/// the largest finite value of its sign, the nearest bound the double range holds -- the step it
/// asks for is beyond any trust region either way. Every other entry is unchanged, so a shift that
/// does not overflow is bit-identical. Only a point outside its box reaches this (a start point
/// left unprojected); the SQP subproblem builders apply it. O(size).
inline void clamp_shifted_box(Vec &lower, Vec &upper) noexcept {
    constexpr double kInf = std::numeric_limits<double>::infinity();
    constexpr double kMax = std::numeric_limits<double>::max();
    for (Index i = 0; i < lower.size(); ++i) {
        if (lower(i) == kInf) {
            lower(i) = kMax;
        }
    }
    for (Index i = 0; i < upper.size(); ++i) {
        if (upper(i) == -kInf) {
            upper(i) = -kMax;
        }
    }
}

/// @brief The verified certificate behind the walk's no-admissible-member rule.
/// c is Ai's row `blocker` (blocker_is_ineq) or e_blocker, s = sign, and
/// s * c = Ae^T y_e + Ai^T y_i + box_part with y_i <= 0; `implied` is
/// y_e^T be + y_i^T bi + min over the box of box_part^T x, taken over the
/// entries NOT dropped (below). Verified: implied - limit > margin, limit the
/// blocker's own bound (s * c^T x <= limit).
///
/// y_e, y_i are refined mu-free before verification (the regularized solve's
/// are O(mu) off).
///
/// `residual`: the norm of the box_part entries DROPPED because their
/// coordinate is unbounded on the needed side, each <= kDepTol * ||c||.
/// `exact_tol`: the rounding floor kCertExactKappa * (n + m) * eps * ||y||_1 *
/// max_k ||a_k|| (standard model; derived at kCertExactKappa, walk_engine.h).
///   - residual <= exact_tol: an exact Farkas certificate for the QP up to
///     rounding -- every x in the box with Ae x = be, Ai x <= bi has
///     s * c^T x >= implied > limit -- behind a kInfeasible.
///   - residual > exact_tol: a TOLERANCED certificate. It proves infeasible only the
///     QP with the dropped coefficients zeroed; for this QP the dropped term
///     is unbounded on its coordinate and can outweigh any margin, so it is
///     NOT a certificate. The walk ends kNumericalError at its current iterate
///     (inside the box) and returns it here for the driver and telemetry
///     (QpCounters::diagnostics.dep_certificate_toleranced).
struct QpFarkasCertificate {
    bool present = false;
    bool blocker_is_ineq = false;
    Index blocker = -1;
    double sign = 1.0;
    Vec y_e, y_i, box_part;
    double implied = 0.0;
    double limit = 0.0;
    double margin = 0.0;
    double residual = 0.0;
    double exact_tol = 0.0;
};

/// @brief The solution of one QpProblem: primal/dual vectors, working-set
/// state, counters, and the trust-region activity flags.
///
/// MULTIPLIERS BY STATUS. Of the three QP engines only the walk (QpEngine) returns a QpSolution
/// itself; SSN and IPQP return SsnResult / IpqpResult and reach this type only through the SQP
/// driver.
///   - Walk, QpEngine::solve: kInfeasible and kNumericalError zero ALL multipliers -- lambda_e,
///     lambda_i and z; x and the activity are the final iterate's. kIterationLimit and kInexact
///     return multipliers that are UNCERTIFIED: present, but not certified by the exit test (the
///     terminal certificate, `certificate`).
///     kIterationLimit's are the prices the last pass computed, or, on a cycle-budget exit that
///     swapped in its best point, the prices recorded with that point (z re-priced at the
///     returned x when the exit re-seated perturbed pins), z zeroed on every kFree column;
///     kInexact's are the re-priced ones the failing certificate reading was taken on. A kOptimal
///     answer's passed that certificate.
///   - Walk, QpEngine::refine_on_face: kInexact as above. Its kNumericalError is the RETURN
///     value only: `out` is then the caller's `face` verbatim, status and multipliers included,
///     with this call's own cost and reading.
///   - SQP driver (resolve_qp_inexact): a kInexact answer it refuses is rewritten kNumericalError,
///     all multipliers zeroed and `bound_exports` undone; one it accepts is rewritten kOptimal,
///     its uncertified multipliers kept (`inexact_reason` stays present). The driver's answer
///     guard (admit_qp_answer) refuses a broken kOptimal or kInexact answer -- a block missized or
///     not finite -- the same way and also drops `inexact_reason` and `second_order`;
///     take_back_qp_answer (qp_inexact_acceptance.cpp) lists what each field is left as.
///   - SSN and IPQP: SsnResult and IpqpResult carry the final iterate's multipliers on every
///     status -- neither zeroes them on kInfeasible or kNumericalError (IPQP's declined-pinned
///     kNumericalError returns before any iterate and carries none). Neither reports kInexact,
///     and IPQP never reports kInfeasible. ssn_result_to_qp_solution and
///     ipqp_result_to_qp_solution stamp kOptimal whatever the engine's own status, and run no
///     certificate; the elastic rung solved on the IPQP engine stamps kOptimal on an exit
///     ipqp_exit_is_a_usable_step accepts and kIterationLimit otherwise, its multipliers carried
///     as they are. The multipliers of an exit the driver does not use as a step are read only
///     as what they are: an IPQP escape's iterate is the evidence the feasibility fallback
///     reads, an IPQP saddle-suspect exit's seeds the SSN warm grade, and an unusable SSN exit's
///     are read by nothing (the walk re-solves the subproblem). None is read as an answer's
///     prices, so none is zeroed.
struct QpSolution {
    QpStatus status = QpStatus::kOptimal;
    Vec x, lambda_e, lambda_i, z;        ///< z: bound multipliers (>=0 at lower, <=0 at upper).
    std::vector<BoundState> bound_state; ///< Size n.
    std::vector<bool> ineq_active;       ///< Size mi.
    QpCounters counters;

    /// Trust-region activity set (walk_engine.h's "Section 6"), size n. True at
    /// index i iff variable i is held by a TR-tight effective bound rather
    /// than a real one. TR pins are deliberately EXCLUDED from bound_state, a
    /// real-bound-only view, and the TR multiplier is never exported in z;
    /// what that leaves at i depends on the engine (this file's header, the
    /// trust-region exception): the walk and IPQP report bound_state[i] kFree
    /// and z(i) = 0 exactly, while SSN leaves out only the TR row, so z(i)
    /// still carries the multiplier of a real bound row on the other side of
    /// i, when there is one, and bound_state[i] reports that row when it is
    /// active. Read tr_active to detect a binding
    /// radius; warm-start seed ingestion never reads this field (a TR pin
    /// from a previous solve does not carry into one with a different
    /// radius).
    ///
    /// STATIONARITY CAVEAT: at a TR-pinned index the reported quantities do
    /// NOT satisfy stationarity — grad(f) + Ae^T lambda_e + Ai^T lambda_i -
    /// z(i) != 0 in general, because z(i) here leaves out the internal
    /// (nonzero) TR dual that actually balanced the residual. A
    /// kFree entry there means "unconstrained by any REAL bound", NOT
    /// "stationary treated as free".
    std::vector<bool> tr_active;

    /// Set by the walk's no-admissible-member rule only: an exact certificate
    /// (residual <= exact_tol) on a kInfeasible, a toleranced one (above it) on
    /// a kNumericalError -- see QpFarkasCertificate.
    QpFarkasCertificate farkas;

    /// The terminal certificate reading of a would-be kOptimal exit (walk run() and
    /// refine_on_face; detail/qp/walk/terminal_certificate.h): its verdict and the residuals
    /// read. `read` is false where no such exit was reached. ENFORCED: kOptimal is returned only
    /// when it holds; a kInexact answer carries the failing reason and readings here
    /// (qp-cert-contract), and so does a refusal (kNumericalError on a structural row, a bound
    /// or the cap).
    TerminalCertificate certificate;

    /// The columns a kOptimal or kInexact walk exit reported AT A BOUND that its working set left
    /// kFree (the certified-bound export, detail::certified_bound_export), ascending. A caller that
    /// refuses a kInexact answer (the SQP driver, qp-cert-contract) restores them to kFree, so the
    /// refused answer's activity is the walk's own, as a kNumericalError exit's is.
    std::vector<Index> bound_exports;

    /// The public reason a RAW kInexact exit reports (detail::public_inexact_reason of
    /// `certificate.reason`): written by the walk and refine_on_face at their kInexact exit, so
    /// present iff the raw status was kInexact. Never cleared by the SQP driver, which rewrites
    /// `status` to the effective one (qp_inexact_acceptance.h).
    std::optional<QpInexactReason> inexact_reason;
    /// What the SQP driver decided on this kInexact answer: written by resolve_qp_inexact /
    /// face_refinement_taken before they rewrite `status`; present iff `inexact_reason` is and
    /// the driver has decided.
    std::optional<QpInexactDisposition> inexact_disposition;

    /// The second-order report of this answer (detail/qp/second_order_report.h): built once by
    /// the engine that produced the answer, copied verbatim by every converter and carrier, the
    /// default (kUnverified, nothing established) where no producer wrote one. REPORTING ONLY:
    /// no solver decision reads it.
    QpSecondOrderReport second_order;

    /// `x` is not the engine's: the call ended in an exception and gave no iterate, and a zero
    /// step stands in for it (detail/sqp/inner_boundary.h). Nothing may be concluded from its
    /// value: the decrease the model predicts for it and its length are NOT KNOWN, not 0.
    bool x_stands_in = false;
};

/// The QP tier's one definition of NO MOTION: a step of inf-norm at most this moves nothing the
/// kernel can resolve. `x_inf` is the inf-norm of the QP iterate (step space in the SQP driver).
inline double qp_no_motion_tol(double feasibility_tol, double x_inf) {
    return feasibility_tol * std::max(1.0, x_inf);
}

} // namespace hven::detail
