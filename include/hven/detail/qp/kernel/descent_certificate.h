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
/// enclosure holds for the stored doubles that it was formed from. The bounds of the gradient and
/// of H d are machine-checked in a model of binary64 round-to-nearest with gradual underflow and no
/// overflow: proofs/lean/QpKernelProofs/DescentFp.lean (rowGHat_err, rowHHat_err), and with a
/// low-rank part LowRankFp.lean: gradient_plain_err and product_plain_err for the rows that it has
/// no entry in (j >= vars, or all rows without such a part), gradient_lowRank_err and
/// product_lowRank_err for the rows j < vars whose inner products have at least one term (x, or d,
/// has a nonzero entry among the first vars). With none, the inner products, their errors and the
/// row's low-rank terms are 0 in the code (the bound of a product with theta keeps its underflow
/// term); that case is not proved. Overflow is handled by the outward-rounded operations
/// themselves (fp_outward.h: the bounds hold for overflowing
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

/// A dense low-rank part u diag(theta) u' - v v' on the first `vars` coordinates, stored column
/// by column with leading dimension vars: column k of u is u[k * vars .. (k + 1) * vars), and
/// likewise for v. theta has p entries, all positive. An empty part has p == q == 0.
struct LowRankView {
    Index vars = 0;
    Index p = 0;
    Index q = 0;
    const double *u = nullptr;
    const double *theta = nullptr;
    const double *v = nullptr;
};

/// A square sparse matrix with BOTH triangles stored, compressed by rows: row j's entries are
/// values[outer[j] .. outer[j+1]) at columns inner[...]. outer has n + 1 entries, outer[0] == 0,
/// non-decreasing; every inner index lies in [0, n). The matrix is this sparse part plus its
/// low-rank part.
struct SymCsrView {
    Index n;
    const Index *outer;
    const Index *inner;
    const double *values;
    LowRankView low_rank{};
};

/// A symmetric view that has passed check_csr() and a scan of its values. It can only be made by
/// the check, so a reader trusts its structure and does not scan every value again. The arrays
/// behind the view must not change while the object is used.
class CheckedHessian {
  public:
    /// Calls check_csr(h).
    /// @throws std::invalid_argument if the view is malformed, as check_csr() does
    explicit CheckedHessian(SymCsrView h);

    [[nodiscard]] const SymCsrView &view() const noexcept;
    /// Every stored value is finite, and u, theta and v are finite with theta > 0.
    [[nodiscard]] bool values_finite() const noexcept;
    /// n, vars, p, q, p + q and every row length plus p + q are below kMaxCertTerms.
    [[nodiscard]] bool terms_fit() const noexcept;

  private:
    SymCsrView h_;
    bool values_finite_ = false;
    bool terms_fit_ = false;
};

/// A coordinate to be placed exactly on one of its bounds by rounded_step() (the blocking bound
/// of a ratio test). `bound` must equal lower[j] or upper[j] and be finite.
struct Snap {
    Index j;
    double bound;
};

/// h_max >= max |H_jk| over the matrix, exact without a low-rank part and 0 for an empty matrix,
/// after checking that the sparse part can be the matrix of a quadratic model: every value finite,
/// every row's column indices strictly increasing (no duplicate entries), and the sparse part
/// exactly symmetric (each stored (j, k) has a stored (k, j) with the same value). With a low-rank
/// part its entry bound is added to the sparse maximum, upward. Returns false otherwise (h_max is
/// then unusable).
[[nodiscard]] bool hessian_entry_bound(const CheckedHessian &h, double &h_max);

/// Called by CheckedHessian's constructor.
/// @throws std::invalid_argument if the starts of H do not begin at 0 or decrease, an index does
/// not exist, an array is missing, a low-rank size is negative, or vars is above n
void check_csr(const SymCsrView &h);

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
///   eps_g_j = (Gamma(r_j + 1) *up (|g_j| +up a_j)) +up r_j eta,
///   a_j = sum_hi(plain sum |H_jk| |x_k|, r_j),
/// r_j the number of stored entries of row j, plus p + q for a row j < vars of a low-rank part, so
/// |g_hat_j - (g + H x)_j| <= eps_g_j. The plain sum adds |H_jk| * |x_k| rounded to nearest in
/// stored order; sum_hi bounds it (fp_outward.h). A row j < vars also sums u_jk t_u[k] and then
/// -v_jk t_v[k] on their own and adds that sum last, their magnitudes likewise to a_j, and adds
/// upward the error of the computed inner products, sum_k |u_jk| f_u[k] + sum_k |v_jk| e_v[k]
/// (low_rank.h).
/// Returns false on a non-finite input or output, or n or a row length of 2^26 or more.
[[nodiscard]] bool gradient_with_bound(const CheckedHessian &h, std::span<const double> g,
                                       std::span<const double> x, std::span<double> g_hat,
                                       std::span<double> eps_g);

/// The curvature product h_d = fl(H d) by the plain loop (start at 0), with
///   eps_h_j = (Gamma(r_j) *up a_j) +up r_j eta,  a_j = sum_hi(plain sum |H_jk| |d_k|, r_j),
/// so |h_d_j - (H d)_j| <= eps_h_j; with a low-rank part on a row j < vars, as for the gradient:
/// p + q more terms in the sum and a_j and the computed inner products' error added upward.
/// Returns false on a non-finite input or output, or n or a row length of 2^26 or more.
[[nodiscard]] bool hessian_product_with_bound(const CheckedHessian &h, std::span<const double> d,
                                              std::span<double> h_d, std::span<double> eps_h);

/// Enclosures of the slope gamma = grad q(x)^T d and the curvature kappa = d^T H d of a line, from
/// exact sums:
///   gamma = sum_j c_j d_j + sum_jk x_j H_jk d_k,  kappa = sum_jk d_j H_jk d_k,
/// each formed without rounding (hven::detail::ExactAccumulator), then rounded once to nearest for
/// gamma_hat and kappa_hat. A low-rank part is added from the exact inner products u_k'x, u_k'd,
/// v_j'x and v_j'd (low_rank.h). Each interval is the smallest one with double ends that holds the
/// sum: a sum that is a double has no width, and one of 2^-1200 is in [0, eta], never [0, 0].
/// valid is false if a value is not finite, if one of those inner products is not exact, or if an
/// end of an interval is not finite.
struct LineModel {
    double gamma_hat;
    double gamma_hi;
    double kappa_hat;
    double kappa_lo;
    double kappa_hi;
    bool valid;
};
[[nodiscard]] LineModel exact_line_model(const CheckedHessian &h, std::span<const double> c,
                                         std::span<const double> x, std::span<const double> d);

/// The change q(x_plus) - q(x) between two STORED points, from the QP's own c and H and without
/// rounding, however short the step is.
///   2 (q(x_plus) - q(x)) = sum_j (2 c_j x_plus_j - 2 c_j x_j)
///                          + sum_jk (x_plus_j H_jk x_plus_k - x_j H_jk x_k)
/// is formed as one hven::detail::ExactAccumulator, with a low-rank part added from the exact
/// inner products of x and x_plus (low_rank.h). `falls` iff the exact change is negative; `hi` is
/// the smallest double that is not below it, so it can be 0 although the objective falls. valid is
/// false, and nothing is said about the sign, if a value is not finite, if an inner product is not
/// exact, or if twice the change is beyond the largest double. A term that overflows and cancels
/// does no harm. h is checked (CheckedHessian), both triangles stored; without an entry for a
/// linear objective.
struct ObjectiveChange {
    bool valid;
    bool falls;
    double hi;
};
[[nodiscard]] ObjectiveChange exact_change(const CheckedHessian &h, std::span<const double> c,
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

} // namespace hven::detail::cert
