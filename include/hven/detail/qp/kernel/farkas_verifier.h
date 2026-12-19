// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <limits>
#include <span>

#include <hven/core/types.h>

/// @file
/// @brief The exact Farkas verifier: decides, in integer arithmetic on the decoded bit patterns,
/// whether a candidate multiplier vector proves that a linear system over a box has no solution.
///
/// The system is A_E x = b_E, A_I x <= b_I, l <= x <= u, where the box is the EFFECTIVE one: the
/// bounds actually in force for the problem being judged (a trust-region window or an elastic
/// window already intersected in by the caller). The verifier depends on no engine; any caller
/// that can name the data, the box and a candidate y = (y_E, y_I) can use it.
///
/// The reading (every step exact; no floating-point operation is applied to a value):
///   1. Validity (V0). The input is INVALID (verdict kInvalidInput) if any value is NaN; if any
///      stored entry of A_E or A_I, or any entry of b_E, b_I, y_E, y_I, is infinite; if the margin
///      T is infinite or negative; if infinite_bound is NaN or not positive; if some l_j = +inf or
///      u_j = -inf; or if, after step 2, both sides of a column are finite and l_j > u_j (a column
///      with crossed sides: the box is empty, and the reading below would then not be the minimum
///      over it).
///   2. Sides (V1). The lower side of column j is finite iff |l_j| < infinite_bound, the upper iff
///      |u_j| < infinite_bound; a side that is not finite is absent (this only enlarges the box).
///      infinite_bound = +inf is accepted: then exactly the infinite sides are absent.
///   3. y_I is replaced by max(y_I, 0) componentwise (a negative or zero entry contributes
///      nothing).
///   4. Per column, w_j = sum_i A_E(i,j) y_E,i + sum_i A_I(i,j) y_I,i exactly. Its exact sign
///      selects the minimizing side: w_j = 0 no term; w_j > 0 the lower side c_j = l_j; w_j < 0
///      the upper side c_j = u_j. If that side is absent the minimum over the box is -inf and the
///      verdict is kNotCertified (the column is reported).
///   5. The gap S = sum_j sum_i a_ij y_i c_j - y_E'b_E - y_I'b_I - T, exactly (a sum of products
///      of three, two and one doubles in a fixed-point long accumulator, detail::ExactAccumulator).
///   6. kCertified iff S > 0; otherwise kNotCertified.
///
/// The guarantee: if the verdict is kCertified then, in exact real arithmetic on the given
/// doubles, y_E'(A_E x - b_E) + y_I'(A_I x - b_I) >= S + T > T >= 0 (y_I clipped as in 3) for
/// every x in the box of step 2, so no x in that box -- hence none in the caller's box, which it
/// contains -- satisfies A_E x = b_E and A_I x <= b_I; more generally none satisfies
/// |A_E x - b_E| <= r_E and A_I x - b_I <= r_I for slacks r >= 0 with sum_i |y_i| r_i <= T. This
/// is the theorem of the alternative for linear inequalities (Farkas' lemma; e.g. A. Schrijver,
/// "Theory of Linear and Integer Programming", Wiley 1986, section 7.3) read in the sufficient
/// direction, with the box minimum taken side by side. Conversely, on valid input the
/// verdict is kCertified exactly when every needed side is finite and
/// sum_j min over [l_j, u_j] of w_j x_j > y'b + T in the reals: the verifier declines no true
/// certificate of this form (what it cannot see is a y that is not one).
///
/// Structural errors -- span sizes that disagree with the matrix dimensions, a malformed
/// compressed-row view, a column index out of range -- are programming errors and throw
/// std::invalid_argument; value conditions are verdicts (kInvalidInput), never exceptions.
///
/// Floating-point independence: values are read from their bit patterns and every decision is an
/// exact comparison or an integer operation, so neither the floating-point mode of the caller
/// (flush-to-zero, denormals-are-zero, rounding direction) nor the compiler's fast-math flags can
/// change a verdict; this TU needs no strict-floating-point treatment of its own (the accumulator
/// it calls lives in exact_sum.cpp, which has one). The reported gap is the only rounded output;
/// it is rounded under FpEnvGuard (fp_outward.h), so it too is environment-independent wherever
/// the guard is supported (elsewhere only the gap, never the verdict, may depend on it).

namespace hven::detail::cert {

/// A compressed-row (CSR) view of a sparse matrix: row r holds entries [outer[r], outer[r] +
/// count_r) of `inner` (column indices) and `values`, where count_r = inner_nnz[r] when
/// `inner_nnz` is non-null (Eigen's uncompressed mode) and outer[r + 1] - outer[r] otherwise.
/// Pointers may be null only when the matrix has no rows (outer) or no stored entry (inner,
/// values). Duplicate (row, column) entries are legal and are summed.
struct CsrView {
    Index rows = 0;
    Index cols = 0;
    const int *outer = nullptr;
    const int *inner = nullptr;
    const double *values = nullptr;
    const int *inner_nnz = nullptr;
};

/// The view of an Eigen row-major sparse matrix (compressed or not); valid while @p a lives and
/// is not modified.
[[nodiscard]] CsrView csr_view(const SpMatRM &a);

/// The verifier's input. Spans refer to caller storage.
struct FarkasInput {
    CsrView ae;                    ///< A_E (me x n)
    std::span<const double> be;    ///< b_E (me)
    CsrView ai;                    ///< A_I (mi x n), rows A_I x <= b_I
    std::span<const double> bi;    ///< b_I (mi)
    std::span<const double> lower; ///< the effective box, lower sides (n); -inf allowed
    std::span<const double> upper; ///< the effective box, upper sides (n); +inf allowed
    double infinite_bound =
        std::numeric_limits<double>::infinity(); ///< sides at or beyond are absent
    std::span<const double> y_e; ///< candidate multipliers of the equality rows (me)
    std::span<const double>
        y_i;             ///< candidate multipliers of the inequality rows (mi); clipped at 0
    double margin = 0.0; ///< T >= 0: the gap must exceed it
};

enum class FarkasVerdict {
    kCertified,    ///< y proves the system infeasible over the box (the guarantee above)
    kNotCertified, ///< y is not such a proof (S <= 0, or a needed side is absent)
    kInvalidInput, ///< step 1 refused the input
};

/// Why an input was refused (kInvalidInput) or why a candidate was declined before the gap
/// (kNotCertified with kAbsentSide); kNone otherwise.
enum class FarkasRefusal {
    kNone,
    kNonFiniteData,        ///< NaN or infinity in A_E, A_I, b_E, b_I, y_E or y_I
    kNonFiniteBox,         ///< NaN in the box, l_j = +inf or u_j = -inf (`column` names it)
    kCrossedSides,         ///< both processed sides finite and l_j > u_j (`column` names it)
    kInvalidMargin,        ///< T NaN, infinite or negative
    kInvalidInfiniteBound, ///< infinite_bound NaN or not positive
    kAbsentSide,           ///< (kNotCertified) the side w_j selects is absent (`column` names it)
};

struct FarkasReading {
    FarkasVerdict verdict = FarkasVerdict::kNotCertified;
    FarkasRefusal refusal = FarkasRefusal::kNone;
    /// The column a box refusal or an absent needed side refers to; -1 otherwise.
    Index column = -1;
    /// The compared quantity S = min over the box of (A'y)'x - y'b - T, the exact value rounded
    /// once to nearest. Its sign is the verdict's whenever |S| > 2^-1075 (a smaller exact S, which
    /// the verdict still reads exactly, rounds to a signed zero). NaN when S was not formed
    /// (kInvalidInput, or an absent needed side).
    double gap = std::numeric_limits<double>::quiet_NaN();
};

/// The exact Farkas verifier (see the file comment for the reading and its guarantee).
/// @throws std::invalid_argument on a structural error (sizes, a malformed view, a column index
///   out of range); never on values.
[[nodiscard]] FarkasReading verify_farkas_exact(const FarkasInput &in);

} // namespace hven::detail::cert
