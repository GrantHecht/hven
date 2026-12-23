// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstdint>
#include <limits>
#include <span>

#include <hven/detail/qp/kernel/basis_certificate.h>
#include <hven/detail/qp/kernel/fp_outward.h>

/// @file
/// @brief The multipliers of a basis and the bound of their error that decides whether the sign of
/// a computed multiplier is the sign of the exact one.
///
/// The labels are those of the basis layer: j < n is column j of the matrix A, n + i the slack of
/// row i, whose column is -e_i. For a basis B, the exact multiplier of label l is
///   d_l = g_l - a_l'B^-T g_B
/// with the stored columns and the exact gradient g. The computed one starts from any pi that
/// solves B'pi = g_B approximately. With rho = B'pi - g_B, the error of g_l - a_l'pi is
/// |a_l'B^-T rho| <= |a_l| |rho| / sigma for every 0 < sigma <= sigma_min(B); the bound adds the
/// rounding of the loop and the error of the gradient. Proved for the operations below:
/// MultiplierBound.rhoHi_ge, mult_err_cheap, neg_certified, pos_certified in
/// proofs/lean/QpKernelProofs.
///
/// THE CALLER ENSURES that sigma is a lower bound of sigma_min(B) (with an estimate in its place a
/// false sign is possible, and the class of the bound says so), that no column stores a row twice,
/// and that r_max is at least the number of entries of every column a bound is asked for.
///
/// Free functions of a strict-FP translation unit under FpEnvGuard; no solver state.

namespace hven::detail::cert {

/// What is known of the sigma a bound was formed with: a proven lower bound, or an estimate.
enum class EvidenceClass : std::uint8_t { kIndicated, kCertified };

/// value_l = gradient_l - a_l'pi for every label, each product and each difference rounded to
/// nearest, in the stored order. For a slack with gradient 0 that is pi_i, exactly.
/// @throws std::invalid_argument if the sizes differ.
void multipliers(const SparseColumns &a, std::span<const double> gradient,
                 std::span<const double> pi, std::span<double> value);

/// An upper bound of |B'pi - g_B|, the 2-norm over the basic labels, for the exact gradient g_B:
///   norm_bound(r) +up norm_bound(E) +up norm_bound(e),
///   r_k = g_k - b_k'pi as in multipliers(),  E_k = Gamma(n_k + 1) (|g_k| + |b_k|'|pi|) + n_k eta,
/// e_k being the error bound of the stored gradient; without gradient_error the gradient is exact.
/// +inf if anything is not finite; 0 for an empty basis.
/// @throws std::invalid_argument if the sizes differ or a label does not exist.
[[nodiscard]] double basis_residual_bound(const SparseColumns &a, std::span<const Index> basic,
                                          std::span<const double> gradient,
                                          std::span<const double> gradient_error,
                                          std::span<const double> pi);

/// The parts of that bound by basic label, not under a norm: rho_k >= |b_k'pi - g_k| for the exact
/// gradient, |r_k| +up E_k +up e_k. NaN or +inf where a part is not finite.
/// @throws as basis_residual_bound, and if rho does not have an entry for each basic label
void basis_residual_bounds(const SparseColumns &a, std::span<const Index> basic,
                           std::span<const double> gradient, std::span<const double> gradient_error,
                           std::span<const double> pi, std::span<double> rho);

/// An upper bound of |v|, the 2-norm; +inf if it overflows or v is not finite; 0 if v is empty or
/// 0. Every operation is rounded up, and the exponent of the largest entry is taken out before the
/// squares and put back at the end: the squares of 1e200 are not finite, the norm is.
[[nodiscard]] double norm_bound(std::span<const double> v);

/// norm_j >= the 2-norm of column j, for each of the a.cols() columns: every operation is rounded
/// up, on the magnitudes, with the exponent of the largest entry taken out first and put back at
/// the end, so that neither the squares nor their sum leave the range. A power of two common to a
/// whole column comes out exactly as long as nothing is subnormal or overflows. 0 for a column
/// without a nonzero entry; +inf if the norm overflows as it is rounded, or an entry is not finite.
/// @throws std::invalid_argument if the sizes differ.
void column_norm_bounds(const SparseColumns &a, std::span<double> norm);

/// The part of the bound that all labels share, formed once for each pi:
///   c = rho_hi /up sigma +up Gamma(r_max + 1) *up pi_hi.
/// Not valid, and every bound from it undefined, if sigma is not finite or not > 0, r_max is
/// negative or above 2^26 - 1, rho_hi or pi_hi is not in [0, DBL_MAX], c is not finite, or there is
/// no guard for this environment.
struct MultiplierErrorPass {
    double c = std::numeric_limits<double>::infinity();
    double rho_over_sigma = std::numeric_limits<double>::infinity();
    double gamma = std::numeric_limits<double>::infinity(); ///< Gamma(r_max + 1)
    Index r_max = -1;
    bool valid = false;
    EvidenceClass cls = EvidenceClass::kIndicated;
};
[[nodiscard]] MultiplierErrorPass multiplier_error_pass(double rho_hi, double pi_hi, double sigma,
                                                        EvidenceClass cls, Index r_max);
/// The same for a problem without rows: c = 0, and there is no sigma.
[[nodiscard]] MultiplierErrorPass multiplier_error_pass_without_rows();

/// The bound of the error of one computed multiplier:
///   e = nu *up c +up (Gamma(r_max + 1) *up |gradient| +up r_max eta) +up gradient_error,
/// `entries` being the number of stored entries of the column and nu >= its 2-norm.
/// +inf means undefined, and then no sign is certified: the pass is not valid, entries is negative
/// or above r_max, nu or gradient_error is not in [0, DBL_MAX], or the result is not finite. Never
/// an exception.
[[nodiscard]] double multiplier_error_bound(const MultiplierErrorPass &pass, Index entries,
                                            double nu, double gradient, double gradient_error);
/// The bound for a slack whose gradient is exactly 0: rho_hi /up sigma, since nothing is rounded.
[[nodiscard]] double multiplier_error_bound_slack(const MultiplierErrorPass &pass);

/// A second bound of the same error, from the solution w of B w = a_l, for a label whose sign the
/// first one leaves open. With r_w = a_l - B w the error of g_l - a_l'pi is
///   |a_l'B^-T rho| = |rho'w + rho'B^-1 r_w| <= sum rho_k |w_k| + |rho| |r_w| / sigma,
/// so sigma stands only at a product of two residuals, and a small sigma that comes from columns
/// which have nothing to do with l does not count. Neither bound is always the smaller one.
///   e' = rho_w +up rho_over_sigma *up r_w +up rounding
/// with rho_w = weighted_size_bound(rho, w), rho from basis_residual_bounds(); r_w from
/// column_solve_residual_bound(); rounding from multiplier_rounding_bound(). +inf means undefined:
/// the pass is not valid, one of the three is not in [0, DBL_MAX], or the result is not finite.
[[nodiscard]] double multiplier_error_bound_solved(const MultiplierErrorPass &pass, double rho_w,
                                                   double r_w, double rounding);
/// An upper bound of sum rho_k |w_k|; +inf if it is not finite.
/// @throws std::invalid_argument if the sizes differ.
[[nodiscard]] double weighted_size_bound(std::span<const double> rho, std::span<const double> w);
/// An upper bound of |a_l - B w|, the 2-norm: that of the residuals computed row by row, and that
/// of their rounding bounds, formed as E_k above. +inf if anything is not finite.
/// @throws std::invalid_argument if the sizes differ or a label does not exist.
[[nodiscard]] double column_solve_residual_bound(const SparseColumns &a,
                                                 std::span<const Index> basic, Index label,
                                                 std::span<const double> w);
/// An upper bound of the rounding of g_l - a_l'pi as multipliers() forms it, for the n_l stored
/// entries of the column, plus the error of the stored gradient:
///   Gamma(n_l + 1) (|g_l| + |a_l|'|pi|) + n_l eta + gradient_error;
/// for a slack whose gradient is exactly 0 the last part alone. +inf if it is not finite.
/// @throws std::invalid_argument if the sizes differ or the label does not exist.
[[nodiscard]] double multiplier_rounding_bound(const SparseColumns &a, Index label, double gradient,
                                               double gradient_error, std::span<const double> pi);

/// Whether a bound is one. False is "undefined", which is not the same as "sign not certified".
[[nodiscard]] bool multiplier_bound_defined(double e);
/// Whether a multiplier wrong-signed by the computed `amount` has the wrong sign exactly: both
/// numbers are finite and amount > e.
[[nodiscard]] bool wrong_signed_beyond(double amount, double e);

} // namespace hven::detail::cert
