// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstddef>
#include <span>
#include <vector>

#include <hven/detail/qp/kernel/descent_certificate.h>
#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/walk/exact_sum.h>

/// @file
/// @brief The arithmetic of a low-rank Hessian part u diag(theta) u' - v v' on the first `vars`
/// variables: rounded inner products with their bounds, exact inner products as sums of doubles,
/// exact additions to an accumulator, and an entry bound.
///
/// The routines of the strict-FP kernel that read H call these. An empty part (p == 0 and q == 0)
/// does no work and allocates nothing. The work structures are sized before an FpEnvGuard stands;
/// the routines themselves allocate nothing when the caller has prepared them.

namespace hven::detail::cert {

/// True when the low-rank part is empty.
[[nodiscard]] inline bool low_rank_empty(const LowRankView &view) noexcept {
    return view.p == 0 && view.q == 0;
}

/// How many doubles exact_parts() can write for one inner product: the accumulator spans 6528
/// bits and each extraction removes at least 52, so at most 127 parts, with a margin.
inline constexpr std::size_t kLowRankPartCapacity = 256;

/// The exact inner products of x with the columns of u and v, each as doubles whose exact sum is
/// the inner product (exact_parts()).
struct LowRankParts {
    std::vector<std::vector<double>> u; ///< p columns
    std::vector<std::vector<double>> v; ///< q columns
    /// True on a false return of low_rank_exact_parts() when every inner product is finite and
    /// its parts differ from it by less than 2^-1074, and at least one is not exact.
    bool short_of_zero = false;
    /// Sizes and reserves the columns; does nothing for an empty part.
    void prepare(const LowRankView &view);
};

/// Storage of the rounded inner products of one vector, their bounds and the row sums built from
/// them.
struct LowRankWork {
    std::vector<double> t_u;           ///< p: fl(theta_k fl(u_k'd))
    std::vector<double> f_u;           ///< p: bound of theta_k (u_k'd) - t_u
    std::vector<double> t_v;           ///< q: fl(v_j'd)
    std::vector<double> e_v;           ///< q: bound of v_j'd - t_v
    std::vector<double> row_sum;       ///< vars: sum over columns of u_ik t_u[k] - v_ik t_v[k]
    std::vector<double> row_magnitude; ///< vars: sum |u_ik| |t_u[k]| + |v_ik| |t_v[k]|
    std::vector<double> row_error;     ///< vars: plain sum of |u_ik| f_u[k] + |v_ik| e_v[k]
    std::vector<Index> nonzero;        ///< positions i < vars with d_i != 0
    Index nonzero_count = 0;           ///< entries of nonzero in use
    /// Sizes the arrays; does nothing for an empty part.
    void prepare(const LowRankView &view);
};

/// Sets the row arrays of work to 0 and adds, for every k and every row i < vars, u_ik t_u[k],
/// |u_ik| |t_u[k]| and |u_ik| f_u[k], then -v_ik t_v[k], |v_ik| |t_v[k]| and |v_ik| e_v[k], all
/// in rounding to nearest. Allocates nothing. The caller holds an FpEnvGuard.
void low_rank_rows(const LowRankView &view, LowRankWork &work);

/// The low-rank part's sum of magnitudes over the coordinates with x_i != 0, in plain
/// round-to-nearest sums:
///   sum_k theta_k (sum_i |u_ik|)^2 + sum_j (sum_i |v_ij|)^2.
/// Throws std::invalid_argument if x has fewer than vars entries.
[[nodiscard]] double low_rank_active_entries(const LowRankView &view, std::span<const double> x);

/// t_v[j] = fl(v_j'd) with bound e_v[j], and t_u[k] = fl(theta_k fl(u_k'd)) with bound f_u[k]. The
/// inner-product bounds are those of one inner product over the r terms that are added: the
/// nonzero entries of d, or vars where every entry of d is not 0; the bound of the weighted
/// product is theta_k e + Gamma(1) theta_k (|a| + e) + eta, every operation upward, where
/// a = fl(u_k'd) and e is its bound. Also fills the row arrays of work (low_rank_rows), skipping
/// the zeros of d in the inner products. The row arrays of work are not checked for being finite;
/// the callers check them. d has at least vars entries. Returns false on a non-finite value or
/// bound. Throws std::invalid_argument if a size does not fit.
[[nodiscard]] bool low_rank_product(const LowRankView &view, std::span<const double> d,
                                    LowRankWork &work);

/// Fills parts with the exact sums of u_k'x and v_j'x as doubles that add up to each. Returns false
/// if one of them is not exact, or if a value is not finite; on false short_of_zero tells whether
/// every inner product is finite and within 2^-1074 of its parts, with at least one not exact.
/// parts is prepared() as needed. Only the column test of terminal_caps.cpp uses short parts (it
/// widens). exact_line_model(), exact_change(), the objective reading of terminal_caps.cpp,
/// ray_residuals() and terminal_certificate() refuse them: that answer is then lost, not wrong.
[[nodiscard]] bool low_rank_exact_parts(const LowRankView &view, std::span<const double> x,
                                        LowRankParts &parts);

/// Adds (with negate, subtracts) `factor` times the exact x' (low-rank) y to sum, from the parts
/// of x and of y. factor is 1 or 2; a product has at most three factors, so factor 2 adds twice.
void low_rank_add_quadratic(ExactAccumulator &sum, const LowRankView &view, const LowRankParts &x,
                            const LowRankParts &y, bool negate = false, int factor = 1);

/// Adds (with negate, subtracts) `factor` times the exact entry j of (low-rank) x to sum, from the
/// parts of x. Entries j >= vars are 0. factor is 1 or 2.
void low_rank_add_entry(ExactAccumulator &sum, const LowRankView &view, Index j,
                        const LowRankParts &x, bool negate = false, int factor = 1);

/// An upper bound of max_i |H_lr_ik|, rounded up:
///   sum_k theta_k (max_i |u_ik|)^2 + sum_j (max_i |v_ij|)^2.
/// Returns false on a non-finite value or a missing array.
[[nodiscard]] bool low_rank_entry_bound(const LowRankView &view, double &bound);

} // namespace hven::detail::cert
