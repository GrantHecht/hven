// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

#include <hven/detail/qp/kernel/reduced_factor.h>
#include <hven/detail/qp/kernel/reduced_hessian_run.h>

/// @file
/// @brief The factor of the reduced Hessian from the stored numbers: which of the superbasic labels
/// it takes in. It is formed so at the start of the optimality phase, wherever the loop has lost it
/// and, with the condition of the basis, at the finished point: whether it takes in all.
///
/// cert::PartialCholesky chooses, always the label whose pivot is the largest part of its own
/// diagonal entry, of equal parts the one with the largest pivot, or at the finished point the
/// first one; here are the solves that it needs, and those for one label more. For k candidates of
/// which t are taken: k + t solves with B, t with B' and k + t products with H; each column taken
/// also costs a sparse product with every candidate's column of A. The direction of a label that is
/// taken is needed twice: with a ReducedReuse (reduced_reuse.h), while the factors of the basis
/// stay as they are and it has room, it is formed once, up to t solves with B and t products less
/// are made, and the run that follows finds it there.
///
/// Nothing is proved: run_reduced_hessian() has to follow before a proof rests on the choice.
/// Ordinary code, to be called while a cert::SolveFpGuard is in force.

namespace hven::detail::kernel {

/// The most labels that a start takes: `capacity`, or less where a row over all candidates for each
/// of them would need more than 13,500,000 doubles (108 MB). Without candidates, capacity.
[[nodiscard]] Index start_limit(Index capacity, std::size_t candidates);

struct ReducedStart {
    /// kNone: the factor holds the labels taken, also if that is none, and stands. Otherwise it is
    /// what it was: kSolveFailed or kBasisChanged at `label`, or kUnsupported.
    ReducedReason reason = ReducedReason::kNone;
    Index label = -1;
    cert::PartialCholesky::Stop stop = cert::PartialCholesky::Stop::kNotYet; ///< of kNone
    Index columns = 0;  ///< needed: one for each candidate and one more for each one named
    Index formed = 0;   ///< of these, those that `kept` did not have
    bool whole = false; ///< kNone, and the factor was formed at once
    /// formed at once was refused, and it was formed anew the other way
    bool whole_refused = false;
};
/// `candidates` are labels that are not basic, in increasing order; at most factor.capacity() are
/// taken. A factor that is formed label by label without a `condition` takes no more than
/// max(start_limit(factor.capacity(), candidates.size()), factor.size()): start_limit() is for a
/// first choice of labels, and a factor formed anew still has its labels and can keep them all.
/// With `at_once`, no `condition`, H with an entry, at least one candidate and no more
/// than factor.capacity(), the reduced Hessian is formed at once and factorized by Cholesky with
/// `threads` if it is positive definite; if that is refused, the way below is taken from its
/// beginning. That only chooses how a factor is formed; no answer rests on it.
/// With `condition`, an estimate of that of the basis, a pivot has to exceed the estimated rounding
/// error of its diagonal entry z'Hz too: 10 u condition (sum_ij |H_ij| + sum_k theta_k
/// (sum_{i: z_i != 0} |u_ik|)^2 + sum_j (sum_{i: z_i != 0} |v_ij|)^2) max_i z_i^2, u = 2^-53
/// (PartialCholesky's `error`). It is an estimate, no bound: the condition is estimated itself, and
/// the factor 10 is taken from bases that were tried. And a later pivot carries the error of the
/// earlier ones too, which is not in it. KernelOptions::certify_second_order asks for a proof.
/// `a` and `h` are as in run_reduced_hessian(). A candidate whose direction or column has a number
/// that is not finite is left out, and the others go on. If H has no entry, nothing is solved and
/// none is taken.
/// After it the caller looks at the solver as after a run: a solve can have factorized again.
/// @throws std::invalid_argument if the view of `a` is malformed, sizes do not fit, the candidates
/// are not in increasing order, or one does not exist or is basic.
[[nodiscard]] ReducedStart
start_reduced_factor(const cert::SparseColumns &a, const cert::CheckedHessian &h,
                     std::span<const Index> candidates, BasisSolver &solver,
                     cert::ReducedFactor &factor, ReducedReuse *kept = nullptr,
                     std::optional<double> condition = {}, bool at_once = false, int threads = 1);

/// Whether the reduced Hessian M over all candidates, as computed, is positive definite beyond a
/// margin, from one factorization. Of M_ij and M_ji only one is computed, with the column of the
/// later candidate; M_kk is the smaller of the two values that start_reduced_factor() uses, and
/// error[k] the estimated error that it has there with this `condition`. S = D^(-1/2) M D^(-1/2),
/// D = diag M, is asked for a smallest eigenvalue above `margin`, the largest of error[k] / M_kk
/// and of max(100, n + 1) u, u = 2^-53 (scaled_definite_beyond()). In exact elimination each pivot
/// of this matrix, in any order, is then above `margin` M_kk. A pivot of start_reduced_factor() can
/// still miss its limit, by rounding: of some pairs it takes the other entry, and it eliminates in
/// double precision. `definite` does not say either that M is positive definite whatever the errors
/// of its entries do together. It is an estimate, no proof.
struct ReducedDefinite {
    ReducedReason reason = ReducedReason::kNone; ///< as ReducedStart
    Index label = -1;                            ///< as ReducedStart
    bool definite = false;
    Index columns = 0; ///< needed: one for each candidate
    Index formed = 0;  ///< of these, those that `kept` did not have
};
/// `candidates`, `kept` and `condition` as in start_reduced_factor(); `threads` as in
/// dense_cholesky(). Not definite for no candidates, for H without an entry, for a column or a
/// diagonal value that is not finite and for a NaN in the errors. A solve that fails gives its
/// reason and label as in ReducedStart.
/// @throws std::invalid_argument as start_reduced_factor().
[[nodiscard]] ReducedDefinite
reduced_definite_at_once(const cert::SparseColumns &a, const cert::CheckedHessian &h,
                         std::span<const Index> candidates, BasisSolver &solver,
                         ReducedReuse *kept = nullptr, std::optional<double> condition = {},
                         int threads = 1);

/// The column of M for the last of `labels`, in their order: what ReducedFactor::append() takes.
struct ReducedEntries {
    ReducedReason reason; ///< not kNone: `entry` is of no use
    bool formed;          ///< with a solve or a product with H
    std::vector<double> entry;
};
/// `labels` are not basic, each is there once, and there is one. Two solves and a product with H,
/// less what `kept` has. As after start_reduced_factor() the caller then looks at the solver.
/// @throws std::invalid_argument as there.
[[nodiscard]] ReducedEntries reduced_entries(const cert::SparseColumns &a,
                                             const cert::CheckedHessian &h,
                                             std::span<const Index> labels, BasisSolver &solver,
                                             ReducedReuse *kept = nullptr);

} // namespace hven::detail::kernel
