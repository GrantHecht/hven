// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// column_blocks.cpp -- detail/qp/kernel/column_blocks.h. No floating-point arithmetic; the file is
// with its only caller, and has the pragmas that every source of the strict library must have.

#include <algorithm>
#include <limits>
#include <utility>

#include <hven/detail/qp/kernel/column_blocks.h>

#if defined(__clang__)
#pragma float_control(precise, on)
#pragma clang fp contract(off)
#pragma clang fp reassociate(off)
#endif

namespace hven::detail::cert {

namespace {

constexpr std::size_t kNone = std::numeric_limits<std::size_t>::max();

struct Pattern {
    std::vector<std::size_t> start; // by column, rows ascending
    std::vector<std::size_t> row;
};

Pattern by_column(std::span<const std::int64_t> row_start, std::span<const std::int64_t> column_of,
                  std::span<const double> value, std::size_t columns) {
    Pattern out;
    out.start.assign(columns + 1, 0);
    for (std::size_t t = 0; t < column_of.size(); ++t) {
        out.start[static_cast<std::size_t>(column_of[t]) + 1] += value[t] != 0.0 ? 1 : 0;
    }
    for (std::size_t j = 0; j < columns; ++j) {
        out.start[j + 1] += out.start[j];
    }
    out.row.resize(out.start[columns]);
    std::vector<std::size_t> next(out.start.begin(), out.start.end() - 1);
    for (std::size_t i = 0; i + 1 < row_start.size(); ++i) {
        for (auto t = static_cast<std::size_t>(row_start[i]);
             t < static_cast<std::size_t>(row_start[i + 1]); ++t) {
            if (value[t] != 0.0) {
                out.row[next[static_cast<std::size_t>(column_of[t])]++] = i;
            }
        }
    }
    return out;
}

} // namespace

ColumnBlocks find_blocks(std::span<const std::int64_t> row_start,
                         std::span<const std::int64_t> column_of, std::span<const double> value,
                         std::span<const std::uint8_t> usable_row,
                         std::span<const std::uint8_t> open_column, std::int64_t limit) {
    const std::size_t m = usable_row.size();
    const std::size_t n = open_column.size();
    ColumnBlocks out;
    const Pattern a = by_column(row_start, column_of, value, n);
    std::vector<std::size_t> row_of(n, kNone);
    std::vector<std::size_t> column_at(m, kNone); // the partner of a row
    std::vector<std::size_t> seen(m, kNone);      // the last search that read the row
    std::vector<std::uint8_t> left_out(m, 0);
    std::vector<std::size_t> from(m, kNone); // the column that led to it
    std::vector<std::size_t> queue;
    std::vector<std::size_t> read;
    for (std::size_t s = 0; s < n; ++s) {
        if (open_column[s] == 0) {
            continue;
        }
        queue.assign(1, s);
        read.clear();
        std::size_t free = kNone;
        for (std::size_t next = 0; next < queue.size() && free == kNone; ++next) {
            const std::size_t c = queue[next];
            for (std::size_t t = a.start[c]; t < a.start[c + 1] && free == kNone; ++t) {
                const std::size_t i = a.row[t];
                ++out.entries_read;
                if (usable_row[i] == 0 || left_out[i] != 0 || seen[i] == s) {
                    continue;
                }
                seen[i] = s;
                from[i] = c;
                read.push_back(i);
                if (column_at[i] == kNone) {
                    free = i;
                } else {
                    queue.push_back(column_at[i]);
                }
            }
            if (out.entries_read > limit) {
                out.stopped = true;
                return out;
            }
        }
        if (free == kNone) {
            for (const std::size_t i : read) {
                left_out[i] = 1;
            }
            continue;
        }
        for (std::size_t i = free; i != kNone;) {
            const std::size_t c = from[i];
            column_at[i] = c;
            i = std::exchange(row_of[c], i); // the row it had, unless c is where the search began
        }
    }

    // Tarjan's depth-first search, without recursion.
    std::vector<std::size_t> number(n, kNone);
    std::vector<std::size_t> low(n, 0);
    std::vector<std::uint8_t> on_stack(n, 0);
    std::vector<std::size_t> stack;
    std::vector<std::pair<std::size_t, std::size_t>> path; // a column and its next entry
    std::size_t count = 0;
    const auto enter = [&](std::size_t c) {
        number[c] = low[c] = count++;
        on_stack[c] = 1;
        stack.push_back(c);
        path.emplace_back(c, static_cast<std::size_t>(row_start[row_of[c]]));
    };
    for (std::size_t s = 0; s < n; ++s) {
        if (row_of[s] == kNone || number[s] != kNone) {
            continue;
        }
        enter(s);
        while (!path.empty()) {
            const std::size_t c = path.back().first;
            const std::size_t t = path.back().second;
            if (t < static_cast<std::size_t>(row_start[row_of[c] + 1])) {
                ++path.back().second;
                const auto d = static_cast<std::size_t>(column_of[t]);
                if (value[t] == 0.0 || row_of[d] == kNone) {
                    continue;
                }
                if (number[d] == kNone) {
                    enter(d);
                } else if (on_stack[d] != 0) {
                    low[c] = std::min(low[c], number[d]);
                }
                continue;
            }
            path.pop_back();
            if (!path.empty()) {
                low[path.back().first] = std::min(low[path.back().first], low[c]);
            }
            if (low[c] != number[c]) {
                continue;
            }
            const std::size_t first = out.column.size();
            for (std::size_t d = kNone; d != c;) {
                d = stack.back();
                stack.pop_back();
                on_stack[d] = 0;
                out.column.push_back(d);
            }
            std::sort(out.column.begin() + static_cast<std::ptrdiff_t>(first), out.column.end());
            out.start.push_back(out.column.size());
        }
    }
    for (const std::size_t c : out.column) {
        out.row.push_back(row_of[c]);
    }
    return out;
}

} // namespace hven::detail::cert
