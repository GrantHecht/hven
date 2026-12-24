// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

/// @file derived_sides.h
/// @brief Finite sides for variables without one, from the rows.
///
/// A certificate of infeasibility needs a finite side of every variable whose combined coefficient
/// is not 0, and the margin farkas_margin().limit needs both sides of every variable in a weighted
/// row. Where the caller gave none, the rows can: if every point that the row test accepts
/// (cert::read_rows) and that lies in the box has x_j <= v, then v can stand in for the missing
/// upper side. A certificate over the box with such sides excludes the same points as one over the
/// caller's box. It does so only for points that pass the row test on every row.
///
/// One side a'x <= b of a row: an accepted point has a'x <= b + ftol + gamma (|a|'|x| + |b|) + w.
/// If every column but k has the side s_j at which a_j x_j is smallest, then
///   a_k x_k - gamma |a_k x_k| <= r = b + ftol + gamma |b| + w - sum (a_j s_j - gamma |a_j s_j|),
/// which bounds x_k. Every operation is rounded so that the derived side lies outside the exact
/// one.
///
/// The rows are read from a queue: a row side when at most one of the sides it needs is missing,
/// and again when a derived side leaves at most one. So each is read at most twice. Which sides are
/// derived does not depend on the order of the rows, their values can.
///
/// Two or more variables without sides that occur only together, as in an implicit integration
/// step, get none that way. Where as many rows with two sides determine them (column_blocks.h) and
/// every other variable in these rows has both sides, block_bounds.h bounds them together, and the
/// queue goes on. A block of more than 16 variables is skipped, and there is none if the search
/// reads more than 16 times the stored entries.
///
/// Both functions are to be called where subnormal numbers are not flushed to zero: parts of them
/// compare numbers outside a guard of their own.

#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include <hven/detail/qp/kernel/kernel_arithmetic.h>

namespace hven::detail::cert {

struct DerivedSides {
    std::vector<double> lower; ///< the box, with the derived sides in place of missing ones
    std::vector<double> upper;
    std::int64_t sides = 0;         ///< derived
    std::int64_t entries_read = 0;  ///< at most four times the stored ones
    std::int64_t largest_reads = 0; ///< of one row side, at most 2
    std::int64_t blocks_used = 0;
    std::int64_t blocks_singular = 0; ///< too near to a singular one for a bound
    std::int64_t blocks_skipped = 0;  ///< too large
    std::int64_t search_entries = 0;  ///< read in the search for the blocks
    bool search_stopped = false;      ///< at its limit: no block was formed
};

/// Of `rows` only the entries and exponents are used. [row_lower, row_upper] are the unscaled sides
/// that the row test reads; a row with lower > upper is read as two rows with one side each.
/// [lower, upper] is an ordered box. A side of a magnitude of
/// infinite_bound or more does not exist, and none is derived. A side that exists is not changed.
/// @throws std::invalid_argument if the sizes differ.
[[nodiscard]] DerivedSides derive_sides(const ScaledRows &rows, std::span<const double> row_lower,
                                        std::span<const double> row_upper,
                                        std::span<const double> lower,
                                        std::span<const double> upper, double infinite_bound,
                                        double feasibility_tolerance);

/// The column j with the largest |c_j s_j|, where c = sum weight_i a_i and s_j is the side that a
/// certificate with these weights reads (the lower one for c_j > 0), among those whose s_j is
/// derived and not in [lower, upper]. The smallest such j if there are several, -1 if there is
/// none. Each c_j is the exact sum, rounded once.
/// @throws std::invalid_argument if the sizes differ.
[[nodiscard]] std::int64_t largest_derived_term(const ScaledRows &rows,
                                                std::span<const double> weight,
                                                std::span<const double> lower,
                                                std::span<const double> upper,
                                                const DerivedSides &derived);

} // namespace hven::detail::cert
