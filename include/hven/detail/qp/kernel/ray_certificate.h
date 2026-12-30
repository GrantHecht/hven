// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstdint>
#include <span>

#include <hven/detail/qp/kernel/basis_certificate.h>
#include <hven/detail/qp/kernel/descent_certificate.h>
#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/kernel_arithmetic.h>

/// @file
/// @brief A direction along which the objective falls and that the ratio test found no side for:
/// which sides it approaches in exact arithmetic, whether such a side is real or the rounding of
/// the direction, and what is proved about the ray.
///
/// The ratio test passes over a side whose rate is below the rounding noise of the direction. Such
/// a rate can be the noise of a 0 or that of a side far away. The direction d solves a linear
/// system, so corrections e_1, e_2, ... of it, each from residuals that are summed exactly, tell
/// the two apart: a rate that belongs to the direction stays as it is, and a rate that should be 0
/// falls with each correction. This is a decision and no proof. What is proved is in RayReport.
///
/// Order of work: approached_sides(). If there is one, with E = 0 and for k = 1, 2, ...:
/// ray_residuals() at d + E, the solves for e_k, judge_correction(). When that says kStop,
/// read_sides() with E as it is; when it says kMore, add_correction() adds e_k to E. The sum E has
/// two doubles for each entry: with one its own rounding, which every later correction has to make
/// good, would keep these above the size asked for once E is larger than some 2^-17 of d. At the
/// point that is returned, report_ray().
///
/// Labels: j < n is column j of A, n + i the slack of row i, whose column is -e_i. A direction has
/// an entry for every label. The rate towards a side of a slack is always the sum over its row,
/// never the entry of the slack. Rows are the stored ones, scaled, unless it says otherwise.
///
/// Free functions of a strict-FP translation unit under FpEnvGuard; no solver state. Storage for a
/// low-rank part is prepared before the guard. Every sum on which something is decided is formed
/// without rounding (hven::detail::ExactAccumulator).

namespace hven::detail::cert {

/// How a label takes part in the system that defines a direction.
enum class RayLabel : std::uint8_t {
    kGiven,   ///< its entry is given and is not corrected: nonbasic, held or released
    kBasic,   ///< solved for with the basis
    kReduced, ///< solved for with the factor of the reduced Hessian
};

/// The problem of a direction. `basic` holds one label for each row, and `role` is kBasic for
/// exactly these labels and kReduced for exactly those of `reduced`. The caller ensures that no
/// label is in a list twice and that `rows` and `a` are the same matrix; `a` and `h` are looked at
/// only if `reduced` is not empty.
struct RaySystem {
    ScaledRows rows;
    std::span<const double> lower; ///< by structural
    std::span<const double> upper;
    SparseColumns a;
    SymCsrView h;
    std::span<const RayLabel> role; ///< by label
    std::span<const Index> basic;   ///< labels by position
    std::span<const Index> reduced;
};

/// The number of finite sides that d approaches in exact arithmetic, of all labels. -1 if an entry
/// is not finite.
/// @throws std::invalid_argument if sizes do not fit.
[[nodiscard]] Index approached_sides(const RaySystem &s, std::span<const double> d);

/// A vector of sums hi + lo, by entry; both parts empty: 0.
struct TwoPartVector {
    std::span<const double> hi;
    std::span<const double> lo;
};
/// Adds `correction` to hi + lo: with TwoSum the error-free sum of two doubles,
///   (s, z) = TwoSum(hi, c), then (hi, lo) = TwoSum(s, lo + z).
/// Only lo + z is rounded. What is not finite stays so.
/// @throws std::invalid_argument if sizes do not fit.
void add_correction(std::span<double> hi, std::span<double> lo, std::span<const double> correction);

/// The residuals of the system at d + e with the multipliers y + dy, each summed exactly and
/// rounded once:
///   rho_i     = a_i'(d + e) - (d + e) at the slack of i;  0 if that slack is basic,
///   omega_l   = (H (d + e))_l - a_l'(y + dy) for l in the basis, and for l in `reduced`; the
///               column of a slack in A is -e_i, and H has no entry for it.
/// `e` and `dy` may be empty and then are 0. If `reduced` is empty, the omegas and the multipliers
/// are not looked at. An entry of e at a label whose role is kGiven has to be 0.
///
/// One correction is then, with B the basis, R the columns of `reduced` and M the reduced Hessian:
///   B w = -rho;  B'v = omega_B + (H w)_B;  M e_R = -(omega_R + (H w)_R - R'v);
///   B e_B = -rho - R e_R;  B'dy = omega_B + (H e)_B.   Without `reduced`: B e = -rho.
struct RayResiduals {
    std::span<double> rows;    ///< rho
    std::span<double> basic;   ///< omega by position
    std::span<double> reduced; ///< omega by reduced label
};
enum class RayResidual : std::uint8_t {
    kZero,    ///< every residual is exactly 0: there is nothing to correct
    kNonzero, ///< also if each of them is too small for a double
    kInvalid, ///< something is not finite, or a low-rank inner product is not exact
};
/// @throws std::invalid_argument if sizes do not fit, a label does not exist, or a given entry is
/// corrected.
[[nodiscard]] RayResidual ray_residuals(const RaySystem &s, std::span<const double> d,
                                        const TwoPartVector &e, std::span<const double> y,
                                        const TwoPartVector &dy, const RayResiduals &out);

/// The most corrections of one direction.
inline constexpr Index kMaxRayCorrections = 8;

enum class CorrectionVerdict : std::uint8_t {
    kMore,      ///< the next correction is needed
    kStop,      ///< this one is as small as asked for: the sides can be read
    kUndecided, ///< the solves carry too few digits
    kInvalid,   ///< something is not finite
};
struct CorrectionJudgement {
    CorrectionVerdict verdict = CorrectionVerdict::kInvalid;
    double size = 0.0; ///< of the correction
};
/// What follows from the k-th correction e_k of d; `previous_size` is the size of the one before it
/// (not looked at for k = 1). With the size |.| the largest magnitude over the structurals, in this
/// order:
///   k = 1:   kUndecided if |e_1| > 2^-10 |d|, else kMore,
///   k >= 2:  kStop if |e_k| <= 2^-70 |d|,
///            kUndecided if |e_k| > |e_{k-1}| / 2, or if k is kMaxRayCorrections,
///            else kMore.
/// The comparisons are exact, also where one side is subnormal.
/// @throws std::invalid_argument if there are fewer entries than structurals, or k is not in range.
[[nodiscard]] CorrectionJudgement judge_correction(std::span<const double> d,
                                                   std::span<const double> correction,
                                                   double previous_size, Index k,
                                                   Index structurals);

/// A side that belongs to the direction.
struct RealSide {
    Index label;
    bool upper;
    bool met;    ///< the stored d approaches it; if not, only the corrected direction does
    double rate; ///< of the stored d towards it, summed exactly and rounded once; above 0 if met
};
struct SideReading {
    bool valid = false;  ///< false: something is not finite, or there was no room for a real side
    Index real = 0;      ///< that many entries of the list are set
    Index not_met = 0;   ///< of these, those with met == false
    Index undecided = 0; ///< sides
};
/// For every finite side of a label whose role is not kGiven, with s the rate along d + e, e
/// what the corrections before the last one add up to, and t the rate along the last one, compared
/// without rounding:
///   real        if s > 0 and 2 |t| <= s,
///   noise       if s <= 0, or if it is not real and 2 |s + t| <= s,
///   undecided   otherwise.
/// The rate along d itself plays no part: the noise can turn its sign. A true rate that is smaller
/// than what the corrections leave is taken for noise, and by chance a true 0 can be called real.
/// `list` needs room for one side of each such label.
/// @throws std::invalid_argument if sizes do not fit.
[[nodiscard]] SideReading read_sides(const RaySystem &s, std::span<const double> d,
                                     const TwoPartVector &e, std::span<const double> last,
                                     std::span<RealSide> list);

/// What is proved about the points x + t d, t >= 0, as real numbers.
struct RayReport {
    /// The curvature is negative, or S d = 0 and every inner product of d with a column of U and V
    /// is 0, or x misses no side of a row, all exactly. Otherwise the slope can come from the rows
    /// that x misses: it can be another one, or none, at the points that meet them.
    bool stands = false;
    /// The same, and no finite side is approached. Then: if any point meets all bounds and rows,
    /// the objective has no lower limit.
    bool exact = false;
    /// Up to the t at which the variable that moves most has moved this far, the points are inside
    /// all bounds and miss no row by more than the larger of the tolerance and what x misses it by.
    /// +inf if no side is approached.
    double length = 0.0;
    /// Only a number above 0 says something: at the end of `length` the objective is lower by at
    /// least this. +inf if `length` is and the objective falls without limit. 0 says nothing: the
    /// objective can even be higher there.
    double fall = 0.0;
};
/// `rows.lower` and `rows.upper` are not read; `row_lower` and `row_upper` stand in their place, in
/// the units of the caller's rows, and so does the tolerance. gamma_hi and kappa_hi are upper
/// bounds of the slope at x and of the curvature of the objective along d. x is inside its bounds.
/// Everything is rounded to the smaller number. All of it is 0 or false unless kappa_hi <= 0 and
/// one of the two is below 0, or if something is not finite.
/// @throws std::invalid_argument if sizes do not fit.
[[nodiscard]] RayReport report_ray(const ScaledRows &rows, std::span<const double> row_lower,
                                   std::span<const double> row_upper, std::span<const double> lower,
                                   std::span<const double> upper, SymCsrView h,
                                   std::span<const double> x, std::span<const double> d,
                                   double gamma_hi, double kappa_hi, double feasibility_tolerance);

} // namespace hven::detail::cert
