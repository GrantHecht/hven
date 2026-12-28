// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <optional>
#include <span>

#include <hven/detail/qp/kernel/reduced_factor.h>
#include <hven/detail/qp/kernel/reduced_hessian_run.h>

/// @file
/// @brief The first factor of the reduced Hessian: which of the superbasic labels of a feasible
/// point it takes in. With the condition of the basis, the last one: whether it takes in all.
///
/// cert::PartialCholesky chooses, always the label with the largest pivot left; here are the solves
/// that it needs. For k candidates of which t are taken: k + t solves with B, t with B' and k + t
/// products with H; each column taken also costs a sparse product with every candidate's column of
/// A. The direction of a label that is taken is needed twice: with a ReducedReuse
/// (reduced_reuse.h) it is formed once, and t solves with B and t products less are made. Whatever
/// is formed here is there for the run that follows.
///
/// Nothing is proved: run_reduced_hessian() has to follow before a proof rests on the choice.
/// Ordinary code, to be called while a cert::SolveFpGuard is in force.

namespace hven::detail::kernel {

struct ReducedStart {
    /// kNone: the factor holds the labels taken, also if that is none, and stands. Otherwise it is
    /// what it was: kSolveFailed or kBasisChanged at `label`, or kUnsupported.
    ReducedReason reason = ReducedReason::kNone;
    Index label = -1;
    cert::PartialCholesky::Stop stop = cert::PartialCholesky::Stop::kNotYet; ///< of kNone
    Index columns = 0; ///< needed: one for each candidate and one more for each one named
    Index formed = 0;  ///< of these, those that `kept` did not have
};
/// `candidates` are labels that are not basic, in increasing order; at most factor.capacity() are
/// taken.
/// With `condition`, an estimate of that of the basis, a pivot has to exceed the estimated rounding
/// error of its diagonal entry z'Hz too: 10 u condition sum_ij |H_ij| max_i z_i^2, u = 2^-53
/// (PartialCholesky's `error`). It is an estimate, no bound: the condition is estimated itself, and
/// the factor 10 is taken from bases that were tried. And a later pivot carries the error of the
/// earlier ones too, which is not in it. KernelOptions::certify_second_order asks for a proof.
/// `a` and `h` are as in run_reduced_hessian(). A candidate whose direction or column has a number
/// that is not finite is left out, and the others go on. If H has no entry, nothing is solved and
/// none is taken.
/// After it the caller looks at the solver as after a run: a solve can have factorized again.
/// @throws std::invalid_argument if a view is malformed, sizes do not fit, the candidates are not
/// in increasing order, or one does not exist or is basic.
[[nodiscard]] ReducedStart start_reduced_factor(const cert::SparseColumns &a, cert::SymCsrView h,
                                                std::span<const Index> candidates,
                                                BasisSolver &solver, cert::ReducedFactor &factor,
                                                ReducedReuse *kept = nullptr,
                                                std::optional<double> condition = {});

} // namespace hven::detail::kernel
