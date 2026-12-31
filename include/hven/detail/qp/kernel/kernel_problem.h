// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstdint>
#include <limits>
#include <span>
#include <vector>

#include <hven/detail/qp/kernel/basis_layer.h>
#include <hven/detail/qp/kernel/descent_certificate.h>

/// @file
/// @brief The QP kernel's problem data: the caller's problem, its validation, and the scaled copy
/// with the kernel's box that every rule of the kernel reads.
///
/// The problem is min c'x + 1/2 x'Hx subject to row_lower <= A x <= row_upper and
/// lower <= x <= upper; a row with equal sides is an equality row. Labels are those of the basis
/// layer: j for a structural, n + i for the slack of row i.

namespace hven::detail::kernel {

using basis::Index;

/// The caller's problem. All storage is the caller's.
struct KernelInput {
    basis::MatrixView a;
    std::span<const double> row_lower;
    std::span<const double> row_upper;
    std::span<const double> lower;
    std::span<const double> upper;
    std::span<const double> cost;
    /// Both triangles, sorted; outer == nullptr means the sparse part of H is 0. A low-rank part
    /// may still be carried.
    cert::SymCsrView hessian{0, nullptr, nullptr, nullptr, {}};
    /// x is kept within this distance of the point of its bounds nearest 0, in every coordinate;
    /// for a pair of bounds that cross and is opened, of its midpoint as rounded (SnappedPair). An
    /// end of that range that is no double is the next one towards the centre
    /// (cert::window_around_origin, cert::window_around).
    double trust_radius = std::numeric_limits<double>::infinity();
    double feasibility_tolerance = 1e-9;
    double optimality_tolerance = 1e-9;
    /// By column: a cap on m_j, +inf allowed; empty: none.
    std::span<const double> price_cap;
    /// A lower side at or below its negative, or an upper side at or above it, does not exist; a
    /// lower side at or above it, or an upper side at or below its negative, is invalid.
    double infinite_bound = 1e20;
    /// The caller's word that H is positive semidefinite. It is not checked, and a false word is
    /// not detected: then kOptimal says no more than that the point satisfies the first-order
    /// conditions within the tolerances. A result that rests on the word says so: finished->report
    /// is kDeclared, or kConvex if the entries of H show it by themselves.
    bool convex_declared = false;
};

/// A pair of bounds that cross, but by so little that it is taken for a rounding: both became the
/// midpoint, and `value` is that, until open_snapped gives the label the range [upper, lower]
/// between the two.
struct SnappedPair {
    Index label;
    double value;
    double above_upper; ///< value - upper, at the caller's bounds
    double below_lower; ///< lower - value
    bool opened = false;
};

/// The kernel's copy. Rows are multiplied by powers of two, exactly; columns and the box are not
/// scaled. Zeros are not stored.
struct KernelProblem {
    Index rows = 0;
    Index cols = 0;
    double feasibility_tolerance = 0.0;
    double optimality_tolerance = 0.0;
    double trust_radius = 0.0;
    bool convex_declared = false; ///< KernelInput::convex_declared
    double infinite_bound = 0.0;

    std::vector<Index> col_start; ///< by columns, scaled
    std::vector<Index> row_index;
    std::vector<double> values;
    std::vector<Index> row_start; ///< the same by rows
    std::vector<Index> col_index;
    std::vector<double> row_values;

    /// By label: the box inside the trust region, then the scaled row sides.
    std::vector<double> lower;
    std::vector<double> upper;
    /// Structurals without the trust region.
    std::vector<double> bound_lower;
    std::vector<double> bound_upper;
    /// By column: the caller's cap on m_j; empty: none.
    std::vector<double> price_cap;
    /// Feasibility tolerance of each row side in the scaled rows; 0 for a side that does not exist.
    std::vector<double> delta_lower;
    std::vector<double> delta_upper;
    std::vector<int> exponent; ///< row i was multiplied by 2^exponent[i]
    std::vector<std::uint8_t> off_scale;

    /// Whether a row whose own sides cross is read like the two rows with one side each that it
    /// stands for (KernelOptions::crossed_rows_as_two).
    bool crossed_rows_as_two = false;
    /// By row: the caller's sides, scaled; lower > upper where they cross.
    std::vector<double> caller_lower;
    std::vector<double> caller_upper;

    /// What an infeasibility certificate is read against: the box with [upper, lower] of a snapped
    /// pair in place of its value, and the unscaled row sides, likewise, unless crossed_rows_as_two
    /// is set: then the caller's sides also where they cross.
    std::vector<double> verifier_lower;
    std::vector<double> verifier_upper;
    std::vector<double> verifier_row_lower;
    std::vector<double> verifier_row_upper;

    /// The objective c'x + x'Hx / 2, not scaled. The sparse part of H has both triangles, each row
    /// sorted; u, theta and v hold the low-rank part on the first hessian_vars variables.
    std::vector<double> cost;
    std::vector<Index> hessian_start;
    std::vector<Index> hessian_index;
    std::vector<double> hessian_values;
    std::vector<double> hessian_u;
    std::vector<double> hessian_theta;
    std::vector<double> hessian_v;
    Index hessian_vars = 0;
    Index hessian_p = 0;
    Index hessian_q = 0;

    std::vector<SnappedPair> snapped;
    std::vector<Index> trust_region_pins; ///< structurals that only the trust region fixed
    Index rows_off_scale = 0;
    Index bounds = 0; ///< variables with a finite bound of the caller

    [[nodiscard]] basis::MatrixView matrix() const {
        return {rows, cols, col_start, row_index, values};
    }
    [[nodiscard]] basis::LabelBox box() const { return {lower, upper}; }
    /// The stored H, sparse part and low-rank part. Only read_problem() writes these arrays; they
    /// stay fixed during a solve.
    [[nodiscard]] cert::SymCsrView hessian() const {
        return {cols,
                hessian_start.data(),
                hessian_index.data(),
                hessian_values.data(),
                {hessian_vars, hessian_p, hessian_q, hessian_u.data(), hessian_theta.data(),
                 hessian_v.data()}};
    }
    [[nodiscard]] bool fixed(Index label) const {
        return lower[static_cast<std::size_t>(label)] == upper[static_cast<std::size_t>(label)];
    }
    /// The smallest feasibility tolerance of a finite row side, scaled; 0 if there is none.
    [[nodiscard]] double smallest_tolerance() const;
};

/// Opens the snapped pairs: a variable gets the part of [upper, lower] within the trust radius of
/// its value, a row gets both sides back, with their tolerances. With crossed_rows_as_two a row
/// whose sides cross by more than the feasibility tolerance keeps its value: its range has points
/// too far from one of the sides. Changes only the labels that end with lower < upper, and marks
/// them. Returns them, by increasing label.
std::vector<Index> open_snapped(KernelProblem &problem);

struct ProblemReading {
    /// The smallest label whose bounds cross by more than the feasibility tolerance, or, for a row
    /// with crossed_rows_as_two, by more than cert::crossed_row_tolerance; -1 if there is none.
    /// Then no point is inside the bounds, or no point satisfies the row at both sides within the
    /// feasibility tolerance, and `problem` is not complete. For a row that says nothing about
    /// cert::read_rows: at large |x| its limits are wider, and a point can pass at both sides.
    /// Without crossed_rows_as_two the middle of such a row can be within the tolerance of both.
    Index crossed = -1;
    /// lower <= upper for every structural of the box; false is a defect.
    bool box_ordered = true;
    /// Every finite side stayed finite, and nonzero if it was, in the scaling; false is a defect.
    bool scaling_exact = true;
    KernelProblem problem;
};

/// Validates and copies the problem. For a thread that does not flush subnormal numbers, as inside
/// a solve (cert::SolveFpGuard): two bounds can differ by so little. It holds no guard of its own,
/// because it allocates.
/// @throws std::invalid_argument naming the offending index: inconsistent sizes, a malformed or
/// repeated matrix entry, a value of A, c or H that is not finite, a NaN bound, a lower side at or
/// above infinite_bound or an upper side at or below its negative (so two equal sides beyond it,
/// too), an H that is not exactly symmetric with both triangles stored and sorted, a trust radius
/// that is NaN or negative, a price cap that is not positive (a NaN too), or a tolerance or
/// infinite_bound that is not positive (a tolerance: finite too).
[[nodiscard]] ProblemReading read_problem(const KernelInput &in, bool crossed_rows_as_two = false);

/// Work space of read_problem.
struct ProblemBuffers {
    struct Pair {
        double lower;
        double upper;
    };
    std::vector<Pair> pairs; ///< by label
    std::vector<Pair> given;
    std::vector<char> was_crossed;
    std::vector<Index> entries; ///< by row
    std::vector<Index> next;
};
/// The same into `out`. Of what `out` and `work` hold only the storage is used.
void read_problem(const KernelInput &in, bool crossed_rows_as_two, ProblemReading &out,
                  ProblemBuffers &work);

} // namespace hven::detail::kernel
