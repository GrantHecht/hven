// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <span>

#include <hven/detail/qp/kernel/fp_outward.h>

/// @file
/// @brief The arithmetic of the active-set kernel on the quadratic model q(x) = c'x + x'Hx / 2 that
/// must not depend on the compiler or on the caller's floating-point environment: the rounded step
/// x + alpha d, enclosures of the gradient, of the slope and curvature along a line and of the
/// objective, and the exact change of the objective between two stored points.
///
/// The step itself carries no claim: whether the objective falls along it is not tested here. An
/// enclosure holds for the stored doubles that it was formed from. The bounds are machine-checked
/// (proofs/lean/QpKernelProofs/DescentFp.lean: gammaHi_sound, kappaHi_sound, kappaLo_sound) in a
/// model of binary64 round-to-nearest with gradual underflow and no overflow. Overflow is handled
/// by the outward-rounded operations themselves (fp_outward.h: the bounds hold for overflowing
/// results too): minus the largest finite number is still an upper bound of a result that
/// overflowed to minus infinity. A routine reports failure when an input is not finite and when a
/// value it would rely on is not finite after rounding. Rounding-error bounds follow Higham,
/// Accuracy and Stability of Numerical Algorithms (2nd ed., 2002), section 3.1 (gamma_n) with an
/// explicit absolute term for underflow.
///
/// Every routine runs its arithmetic in a strict-FP translation unit under FpEnvGuard (round to
/// nearest, no flush-to-zero, no denormals-are-zero), one IEEE operation at a time and in the
/// written order, so the results are bit-identical whatever floating-point environment the caller
/// is in. The step x + alpha d in particular is two operations (a product, then a sum), never a
/// fused multiply-add.
///
/// Conventions (as the rank certificate's): mismatched sizes, a malformed matrix view, and a snap
/// index out of range or repeated are programming errors and throw std::invalid_argument. Data that
/// cannot be used -- a NaN or infinite value, an intermediate that is not finite after rounding, a
/// negative or NaN step length, an unordered box, a dimension or row length of 2^26 or more -- is
/// REPORTED (a false return or `valid == false`), never thrown.

namespace hven::detail::cert {

/// A square sparse matrix with BOTH triangles stored, compressed by rows: row j's entries are
/// values[outer[j] .. outer[j+1]) at columns inner[...]. outer has n + 1 entries, outer[0] == 0,
/// non-decreasing; every inner index lies in [0, n).
struct SymCsrView {
    Index n;
    const Index *outer;
    const Index *inner;
    const double *values;
};

/// A coordinate to be placed exactly on one of its bounds by rounded_step() (the blocking bound
/// of a ratio test). `bound` must equal lower[j] or upper[j] and be finite.
struct Snap {
    Index j;
    double bound;
};

/// h_max = max |H_jk| over the stored entries (exact; 0 for an empty matrix), after checking that
/// H can be the matrix of a quadratic model: every value finite, every row's column indices
/// strictly increasing (no duplicate entries), and H exactly symmetric (each stored (j, k) has a
/// stored (k, j) with the same value). Returns false otherwise (h_max is then unusable).
[[nodiscard]] bool hessian_entry_bound(SymCsrView h, double &h_max);

/// The rounded step x_plus = x + alpha d. Per coordinate j, with two separate round-to-nearest
/// operations and never a fused multiply-add:
///   t_j = fl(alpha d_j),  s_j = fl(x_j + t_j),
///   x_plus_j = bound          if j is snapped,
///            = x_j            if d_j == 0 and j is not snapped,
///            = min(max(s_j, lower_j), upper_j)  otherwise.
/// Moved and snapped coordinates lie in [lower_j, upper_j]; a copied coordinate is x_j unchanged.
/// Returns false (output unusable) if alpha is negative or not finite, a value of x or d is not
/// finite, a bound is NaN, a box is unordered (lower_j > upper_j, lower_j = +inf or upper_j =
/// -inf), a snap value is not a finite bound of its coordinate, or a t_j or s_j is not finite.
/// lower/upper may hold infinities (no bound).
[[nodiscard]] bool rounded_step(std::span<const double> x, double alpha, std::span<const double> d,
                                std::span<const double> lower, std::span<const double> upper,
                                std::span<const Snap> snaps, std::span<double> x_plus);

/// The gradient from scratch at the stored x: g_hat_j = fl(g_j + sum_k H_jk x_k) by the plain loop
/// (start at g_j, add each rounded product in stored order), with
///   eps_g_j = (Gamma(r_j + 1) *up (|g_j| +up a_j)) +up r_j eta,  a_j = dot_hi(|H_j.|, |x|),
/// r_j the number of stored entries of row j, so |g_hat_j - (g + H x)_j| <= eps_g_j. dot_hi is the
/// up-rounded accumulation s = 0; s = s +up (|a| *up |b|). Returns false on a non-finite input or
/// output, or n or a row length of 2^26 or more.
[[nodiscard]] bool gradient_with_bound(SymCsrView h, std::span<const double> g,
                                       std::span<const double> x, std::span<double> g_hat,
                                       std::span<double> eps_g);

/// The curvature product h_d = fl(H d) by the plain loop (start at 0), with
///   eps_h_j = (Gamma(r_j) *up dot_hi(|H_j.|, |d|)) +up r_j eta,
/// so |h_d_j - (H d)_j| <= eps_h_j. Returns false on a non-finite input or output, or n or a row
/// length of 2^26 or more.
[[nodiscard]] bool hessian_product_with_bound(SymCsrView h, std::span<const double> d,
                                              std::span<double> h_d, std::span<double> eps_h);

/// Enclosures of the slope gamma = grad q(x)^T d and the curvature kappa = d^T H d:
///   gamma_hat = fl(g_hat^T d),   kappa_hat = fl(d^T h_d)   (plain loops from 0),
///   gamma_hi  = (gamma_hat +up E_dot(n, dot_hi(|g_hat|, |d|))) +up dot_hi(eps_g, |d|),
///   kappa_hi  = (kappa_hat +up E_dot(n, dot_hi(|d|, |h_d|))) +up dot_hi(|d|, eps_h),
///   kappa_lo  = (kappa_hat -dn E_dot(n, dot_hi(|d|, |h_d|))) -dn dot_hi(|d|, eps_h),
/// but kappa_hat = kappa_lo = kappa_hi = 0 if no stored entry H_jk has d_j, H_jk and d_k all
/// different from 0: every term of kappa is then 0. The factors are compared with 0, never their
/// products: three nonzero factors whose product underflows leave the enclosure above, which then
/// holds kappa_lo <= 0 < kappa_hi.
/// h has to be the matrix that h_d and eps_h were formed with.
/// So, when valid and the inputs came from gradient_with_bound / hessian_product_with_bound,
/// gamma <= gamma_hi and kappa_lo <= kappa <= kappa_hi. valid is false on a non-finite input or
/// result, a negative error bound, or n of 2^26 or more. (kappaHi_sound and kappaLo_sound are about
/// the rounded enclosure; the exact 0 needs no rounding argument.)
struct LineModel {
    double gamma_hat;
    double gamma_hi;
    double kappa_hat;
    double kappa_lo;
    double kappa_hi;
    bool valid;
};
[[nodiscard]] LineModel bound_line_model(SymCsrView h, std::span<const double> g_hat,
                                         std::span<const double> eps_g, std::span<const double> d,
                                         std::span<const double> h_d,
                                         std::span<const double> eps_h);

/// The same enclosures from exact sums, for a line on which the rounded ones do not decide:
///   gamma = sum_j c_j d_j + sum_jk x_j H_jk d_k,  kappa = sum_jk d_j H_jk d_k,
/// each formed without rounding (hven::detail::ExactAccumulator), then rounded once to nearest for
/// gamma_hat and kappa_hat. Each interval is the smallest one with double ends that holds the sum:
/// a sum that is a double has no width, and one of 2^-1200 is in [0, eta], never [0, 0]. valid is
/// false if a value is not finite, or an end of an interval.
[[nodiscard]] LineModel exact_line_model(SymCsrView h, std::span<const double> c,
                                         std::span<const double> x, std::span<const double> d);

/// The change q(x_plus) - q(x) between two STORED points, from the QP's own c and H and without
/// rounding, however short the step is.
///   2 (q(x_plus) - q(x)) = sum_j (2 c_j x_plus_j - 2 c_j x_j)
///                          + sum_jk (x_plus_j H_jk x_plus_k - x_j H_jk x_k)
/// is formed as one hven::detail::ExactAccumulator. `falls` iff the exact change is negative; `hi`
/// is the smallest double that is not below it, so it can be 0 although the objective falls. valid
/// is false, and nothing is said about the sign, if a value is not finite or if twice the change is
/// beyond the largest double. A term that overflows and cancels does no harm. h as
/// hessian_entry_bound() accepts it, both triangles stored; without an entry for a linear
/// objective.
struct ObjectiveChange {
    bool valid;
    bool falls;
    double hi;
};
[[nodiscard]] ObjectiveChange exact_change(SymCsrView h, std::span<const double> c,
                                           std::span<const double> x,
                                           std::span<const double> x_plus);

/// lo <= q(x) <= hi for the caller's c and H, from a gradient that is known already: g_hat and
/// eps_g as gradient_with_bound() gives them for the same c, H and x. By
///   2 q(x) = sum_j x_j (c_j + (c + H x)_j)
/// each term is enclosed by outward-rounded operations, and terms with x_j = 0 are left out. The
/// ends are far apart where large terms cancel. An end that cannot be formed is infinite, as both
/// are where a value is not finite or an error bound is negative: nothing is known then.
struct ObjectiveRange {
    double lo;
    double hi;
};
[[nodiscard]] ObjectiveRange objective_bounds(std::span<const double> c,
                                              std::span<const double> g_hat,
                                              std::span<const double> eps_g,
                                              std::span<const double> x);

/// tolerance <= tau max(1, |c|, |H x|), the norms being largest magnitudes: the size a multiplier
/// may have, in the caller's units, and still count as 0 at this x. Each |(H x)_j| is replaced by a
/// lower bound (the plain loop's value less its error bound, as in hessian_product_with_bound) and
/// the product is rounded down: a product with tau that overflows is the largest double, which is
/// below it. Returns false on a non-finite value of H, c or x, if the sums of H x overflow, or if n
/// or a row length is 2^26 or more.
[[nodiscard]] bool scaled_tolerance(SymCsrView h, std::span<const double> c,
                                    std::span<const double> x, double tau, double &tolerance);

} // namespace hven::detail::cert
