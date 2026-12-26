// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <span>

#include <hven/detail/qp/kernel/fp_outward.h>

/// @file
/// @brief The descent certificate of the certified active-set kernel: the one operation that moves
/// an iterate (a rounded step x + alpha d with an exact per-coordinate deviation bound, clamped to
/// the box or snapped onto a blocking bound), certified enclosures of the slope and curvature of
/// the quadratic model q(x) = g^T x + 1/2 x^T H x along a direction, the step rule that picks a
/// step length from those enclosures, and the test that certifies a stored step decreases q.
///
/// What is certified. If certify_descent() reports `certified` for a step length alpha and the
/// stored x_plus that certified_axpy() produced from the stored x, then q(x_plus) < q(x) in exact
/// arithmetic, for the QP's own g and H -- provided every input to certify_descent() came from
/// this module's own routines for the same x, d, alpha, g and H, and h_max came from
/// hessian_entry_bound() for that H. The claim is about the stored doubles, so it does not depend
/// on how accurately the direction d was computed. The proof is the line identity
///   q(x+) - q(x) = [alpha gamma + 1/2 alpha^2 kappa] + [grad q(y)^T delta + 1/2 delta^T H delta],
/// with y = x + alpha d, delta = x+ - y, gamma = grad q(x)^T d and kappa = d^T H d, each term
/// bounded above by an outward-rounded double. The exact-real statement and the floating-point
/// statement are machine-checked (proofs/lean/QpKernelProofs/Descent.lean and DescentFp.lean,
/// theorems certified_descent_fp, dense_descent_fp, axpy_coord_sound, gammaHi_sound,
/// kappaHi_sound, kappaLo_sound, computed_stepRule_descent) in a model of binary64 round-to-nearest
/// with gradual underflow and no overflow. Overflow is handled by the outward-rounded operations
/// themselves (fp_outward.h: the bounds hold for overflowing results too): an overflow inside one
/// can still give a valid finite bound (minus the largest finite number is still an upper bound
/// on a result that overflowed to minus infinity, and the largest finite number a lower bound on
/// one that overflowed to plus infinity), so such a case may still be certified, soundly. The
/// module refuses (reports invalid / not certified) when an input is not finite and when a value it
/// would rely on is not finite after rounding. Rounding-error bounds follow Higham, Accuracy and
/// Stability of Numerical Algorithms (2nd ed., 2002), section 3.1 (gamma_n) with an explicit
/// absolute term for underflow.
///
/// Every routine runs its arithmetic in a strict-FP translation unit under FpEnvGuard (round to
/// nearest, no flush-to-zero, no denormals-are-zero), one IEEE operation at a time and in the
/// written order, so the results are bit-identical whatever floating-point environment the caller
/// is in. The step x + alpha d in particular is two operations (a product, then a sum), never a
/// fused multiply-add: the deviation bound rests on each operation's error being at most half an
/// ulp of its own rounded result and on a sum of two doubles being exact when it is subnormal,
/// both false under flush-to-zero.
///
/// Conventions (as the rank certificate's): mismatched sizes, a malformed matrix view, and a snap
/// index out of range or repeated are programming errors and throw std::invalid_argument. Data the
/// certificate cannot use -- a NaN or infinite value, an intermediate that is not finite after
/// rounding (an overflow that outward rounding turns into a finite bound may still be certified,
/// see above), a negative or NaN step length, an unordered box, a dimension or row length of 2^26
/// or more -- is REPORTED (a false return, `valid == false`, kind kNoCertifiedStep, or
/// `certified == false`), never thrown, and never turned into a certificate. A certificate may
/// always decline; it never certifies a false descent. Nothing in the kernel calls this module yet.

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

/// A coordinate to be placed exactly on one of its bounds by certified_axpy() (the blocking bound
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

/// The rounded step. Per coordinate j, with two separate round-to-nearest operations:
///   t_j = fl(alpha d_j),  s_j = fl(x_j + t_j),
///   x_plus_j = bound          if j is snapped,
///            = x_j            if d_j == 0 and j is not snapped (delta_hi_j = 0),
///            = min(max(s_j, lower_j), upper_j)  otherwise,
/// and the deviation bound
///   delta_hi_j = ((u *up (|s_j| +up |t_j|)) +up eta) +up c_j,
///   c_j = 0 if x_plus_j == s_j, else succ(|fl(x_plus_j - s_j)|),
/// so that |x_plus_j - (x_j + alpha d_j)| <= delta_hi_j exactly. Moved and snapped coordinates lie
/// in [lower_j, upper_j]; a copied coordinate is x_j unchanged. Returns false (outputs unusable)
/// if alpha is negative or not finite, a value of x or d is not finite, a bound is NaN, a box is
/// unordered (lower_j > upper_j, lower_j = +inf or upper_j = -inf), a snap value is not a finite
/// bound of its coordinate, or a t_j, s_j or delta_hi_j is not finite. lower/upper may hold
/// infinities (no bound).
[[nodiscard]] bool certified_axpy(std::span<const double> x, double alpha,
                                  std::span<const double> d, std::span<const double> lower,
                                  std::span<const double> upper, std::span<const Snap> snaps,
                                  std::span<double> x_plus, std::span<double> delta_hi);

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
/// holds kappa_lo <= 0 < kappa_hi, and choose_step() finds no step for a slope of ordinary size.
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
/// rounding, however short the step is. With certify_descent() the rounding of x_plus can hide the
/// gain of a step of a few units in the last place.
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

/// Whether the slope along the direction of a label is within the tolerance of the label's
/// multiplier: 2^exponent |slope| <= tolerance *dn |entry|. `entry` is the direction's entry at the
/// label, so the answer does not depend on the direction's length; `exponent` is that of the row
/// for a slack, 0 for a structural. A left side that overflows, or a NaN, is not within.
[[nodiscard]] bool slope_within(double slope, double tolerance, double entry, int exponent);

/// tolerance <= tau max(1, |c|, |H x|), the norms being largest magnitudes: the size a multiplier
/// may have, in the caller's units, and still count as 0 at this x. Each |(H x)_j| is replaced by a
/// lower bound (the plain loop's value less its error bound, as in hessian_product_with_bound) and
/// the product is rounded down: a product with tau that overflows is the largest double, which is
/// below it. Returns false on a non-finite value of H, c or x, if the sums of H x overflow, or if n
/// or a row length is 2^26 or more.
[[nodiscard]] bool scaled_tolerance(SymCsrView h, std::span<const double> c,
                                    std::span<const double> x, double tau, double &tolerance);

/// The step kinds of the step rule (inertia-controlling active-set practice: Gill, Murray,
/// Saunders and Wright, "Inertia-controlling methods for general quadratic programming", SIAM
/// Review 33 (1991), with the curvature test replaced by the certified enclosures above).
enum class StepKind { kToBlocker, kLineMinimizer, kSafeUndecided, kNoCertifiedStep, kUnbounded };

/// `alpha` is the step for kToBlocker, kLineMinimizer and kSafeUndecided; it is 0 (and carries no
/// meaning) for kNoCertifiedStep and kUnbounded.
struct StepChoice {
    StepKind kind;
    double alpha;
};

/// The step rule. alpha_max in [0, +inf] is the ratio test's step to the nearest blocker (+inf:
/// none). The caller orients d so that gamma_hat <= 0. With m valid:
///   (a) gamma_hi < 0, kappa_hi <= 0: kUnbounded if alpha_max = +inf, else kToBlocker alpha_max;
///   (b) gamma_hi < 0, kappa_hi > 0: alpha_D = (2 *dn (-gamma_hi)) /dn kappa_hi (the end of the
///       certified-decrease interval; kNoCertifiedStep if 2 (-gamma_hi) or the quotient overflows),
///       alpha_s = max(0, (-gamma_hi) /dn kappa_hi). If kappa_lo > 0 (positive curvature
///       certified): alpha_N = alpha_c = fl(-gamma_hat / kappa_hat) when alpha_c < alpha_D, else
///       alpha_s, kind kLineMinimizer; otherwise alpha_N = alpha_s, kind kSafeUndecided. Then
///       kToBlocker alpha_max if alpha_max <= alpha_N, else kNoCertifiedStep if alpha_N == 0, else
///       the kind with alpha_N;
///   (c) gamma_hi >= 0, kappa_hi < 0: kUnbounded if alpha_max = +inf; kToBlocker alpha_max if
///       alpha_max > (2 *up gamma_hi) /up (-kappa_hi); else kNoCertifiedStep;
///   (d) gamma_hi >= 0, kappa_hi >= 0: kNoCertifiedStep.
/// An invalid m, a NaN or negative alpha_max, or (in (b), with kappa_lo > 0) gamma_hat > 0 or a
/// negative or NaN alpha_c gives kNoCertifiedStep. Properties: the returned alpha is never
/// negative; it is 0 for a moving kind only with kToBlocker; for every returned alpha > 0,
/// alpha gamma_hi + 1/2 alpha^2 kappa_hi < 0 exactly (so the ideal point x + alpha d decreases q).
/// Whether the STORED step decreases q is certify_descent()'s question.
[[nodiscard]] StepChoice choose_step(const LineModel &m, double alpha_max);

/// The descent test for a stored step:
///   T_hi = ((alpha *up gamma_hi) +up (0.5 *up P))
///          +up sum_up_j (BIG_j *up delta_hi_j)
///          +up (((0.5 *up h_max) *up S) *up S),
///   BIG_j = (|g_hat_j| +up eps_g_j) +up (alpha *up (|h_d_j| +up eps_h_j)),  S = sum_up_j
///   delta_hi_j, P = (alpha *up alpha) *up kappa_hi if kappa_hi > 0, (alpha *dn alpha) *up
///   kappa_hi if kappa_hi < 0, and 0 if kappa_hi = 0,
/// (sum_up: s = 0; s = s +up v_j in index order). `certified` iff alpha > 0, every input and T_hi
/// are finite, every error bound and h_max are non-negative, and T_hi < 0. t_hi is T_hi (an upper
/// bound on q(x+) - q(x) whenever it is finite and the inputs are as stated in the file comment),
/// NaN when the inputs are refused.
struct DescentReading {
    bool certified;
    double t_hi;
};
[[nodiscard]] DescentReading
certify_descent(double alpha, const LineModel &m, std::span<const double> g_hat,
                std::span<const double> eps_g, std::span<const double> h_d,
                std::span<const double> eps_h, std::span<const double> delta_hi, double h_max);

} // namespace hven::detail::cert
