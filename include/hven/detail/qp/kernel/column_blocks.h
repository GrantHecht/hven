// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

/// @file column_blocks.h
/// @brief Square blocks of rows and columns that determine one another (cert::derive_sides).

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace hven::detail::cert {

struct ColumnBlocks {
    /// Block k has the columns at start[k] .. start[k + 1] - 1, ascending, and as many rows: the
    /// row at the same place is the one its column was matched to. A block comes after those whose
    /// columns its rows contain.
    std::vector<std::size_t> start{0};
    std::vector<std::size_t> column;
    std::vector<std::size_t> row;
    std::int64_t entries_read = 0; ///< by the search for the matching
    bool stopped = false;          ///< at more than `limit` of them: then there is no block
};

/// Matches the open columns to the usable rows that contain them, by augmenting paths, breadth
/// first, columns and rows ascending. The blocks are the strongly connected components of the
/// matched columns, where a column leads to the open ones in its row. The rows that a search read
/// without finding a path are left out of the later ones: none of their paths would lead to a row
/// without a partner. An entry with the value 0 is not in the matrix.
[[nodiscard]] ColumnBlocks
find_blocks(std::span<const std::int64_t> row_start, std::span<const std::int64_t> column_of,
            std::span<const double> value, std::span<const std::uint8_t> usable_row,
            std::span<const std::uint8_t> open_column, std::int64_t limit);

} // namespace hven::detail::cert
