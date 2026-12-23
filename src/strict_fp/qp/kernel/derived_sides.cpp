// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// derived_sides.cpp -- detail/qp/kernel/derived_sides.h. A strict floating-point translation unit:
// each operation is one IEEE operation, in the written order.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

#include <fmt/format.h>

#include <hven/detail/qp/kernel/block_bounds.h>
#include <hven/detail/qp/kernel/column_blocks.h>
#include <hven/detail/qp/kernel/derived_sides.h>
#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/walk/exact_sum.h>

#if defined(__clang__)
#pragma float_control(precise, on)
#pragma clang fp contract(off)
#pragma clang fp reassociate(off)
#endif

// Not inlined, so that no arithmetic can move across the guard's writes of the control register.
#if defined(__GNUC__) || defined(__clang__)
#define HVEN_CERT_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define HVEN_CERT_NOINLINE __declspec(noinline)
#else
#define HVEN_CERT_NOINLINE
#endif

namespace hven::detail::cert {

namespace {

constexpr double kInfinity = std::numeric_limits<double>::infinity();
constexpr std::size_t kLargestBlock = 16; // columns; the work grows with the third power
constexpr std::int64_t kBlockSearch = 16; // entries read by the search, per stored one

void check_size(std::size_t size, std::size_t expected, const char *what) {
    if (size != expected) {
        throw std::invalid_argument(
            fmt::format("derived sides: {} has {} entries, expected {}", what, size, expected));
    }
}

// Side 2i of the numbering is a_i'x <= upper_i, side 2i + 1 is -a_i'x <= -lower_i.
class Derivation {
  public:
    // Allocates everything; the arithmetic runs in run().
    Derivation(const ScaledRows &rows, std::span<const double> row_lower,
               std::span<const double> row_upper, double infinite_bound, double ftol,
               DerivedSides &out)
        : rows_(rows), row_lower_(row_lower), row_upper_(row_upper),
          infinite_bound_(infinite_bound), ftol_(ftol), out_(out) {
        const std::size_t m = rows.exponent.size();
        const std::size_t n = out.lower.size();
        col_start_.assign(n + 1, 0);
        for (const std::int64_t j : rows.column) {
            ++col_start_[static_cast<std::size_t>(j) + 1];
        }
        for (std::size_t j = 0; j < n; ++j) {
            col_start_[j + 1] += col_start_[j];
        }
        std::vector<std::size_t> next(col_start_.begin(), col_start_.end() - 1);
        by_column_.resize(rows.column.size());
        std::size_t longest = 0;
        for (std::size_t i = 0; i < m; ++i) {
            const std::size_t first = begin(i);
            const std::size_t last = begin(i + 1);
            longest = std::max(longest, last - first);
            for (std::size_t t = first; t < last; ++t) {
                by_column_[next[static_cast<std::size_t>(rows.column[t])]++] = {i, t};
            }
        }
        before_.resize(longest + 1);
        term_.resize(longest);
        result_.resize(longest);
        missing_.assign(2 * m, 0);
        reads_.assign(2 * m, 0);
        queue_.reserve(4 * m); // each side is read at most twice
    }

    HVEN_CERT_NOINLINE void read_rows() {
        for (std::size_t r = 0; r < missing_.size(); ++r) {
            for (std::size_t t = begin(r / 2); t < begin(r / 2 + 1); ++t) {
                missing_[r] += rows_.value[t] != 0.0 && !exists(needed(r, t)) ? 1 : 0;
            }
            enter(r);
        }
        drain();
    }

    // The blocks of the rows with two sides and the columns that still lack one. No arithmetic.
    [[nodiscard]] ColumnBlocks blocks() const {
        std::vector<std::uint8_t> two_sides(reads_.size() / 2);
        for (std::size_t i = 0; i < two_sides.size(); ++i) {
            two_sides[i] = exists(row_lower_[i]) && exists(row_upper_[i]) ? 1 : 0;
        }
        std::vector<std::uint8_t> open(out_.lower.size());
        for (std::size_t j = 0; j < open.size(); ++j) {
            open[j] = lacks_side(j) ? 1 : 0;
        }
        return find_blocks(rows_.start, rows_.column, rows_.value, two_sides, open,
                           kBlockSearch * static_cast<std::int64_t>(rows_.value.size()));
    }

    // Sides from one block, and then from the rows that waited for them.
    HVEN_CERT_NOINLINE void read_block(std::span<const std::size_t> columns,
                                       std::span<const std::size_t> its_rows) {
        const std::size_t s = columns.size();
        const auto place = [&](std::size_t j) { // in the block, or s
            const auto at = std::lower_bound(columns.begin(), columns.end(), j);
            return at != columns.end() && *at == j ? static_cast<std::size_t>(at - columns.begin())
                                                   : s;
        };
        if (std::none_of(columns.begin(), columns.end(),
                         [&](std::size_t j) { return lacks_side(j); })) {
            return;
        }
        for (const std::size_t i : its_rows) {
            for (std::size_t t = begin(i); t < begin(i + 1); ++t) {
                if (rows_.value[t] != 0.0 && place(column(t)) == s && lacks_side(column(t))) {
                    return;
                }
            }
        }
        if (s > kLargestBlock) {
            ++out_.blocks_skipped;
            return;
        }
        const std::span<double> matrix(matrix_.data(), s * s);
        std::fill(matrix.begin(), matrix.end(), 0.0);
        for (std::size_t p = 0; p < s; ++p) {
            const std::size_t i = its_rows[p];
            for (const std::size_t r : {2 * i, 2 * i + 1}) {
                const Row row = limit_of(r);
                double others = 0.0;
                for (std::size_t t = begin(i); t < begin(i + 1); ++t) {
                    const std::size_t q = place(column(t));
                    if (rows_.value[t] == 0.0) {
                        continue;
                    }
                    if (q < s) {
                        matrix[p * s + q] = std::scalbn(rows_.value[t], -rows_.exponent[i]);
                    } else {
                        others = add_dn(
                            others, least(size_of(t, i), needed(r, t), positive(r, t), row.gamma));
                    }
                }
                const double most = sub_up(row.most, others);
                (r % 2 == 0 ? most_[p] : least_[p]) = r % 2 == 0 ? most : -most;
                gamma_[p] = row.gamma;
            }
        }
        const auto first = [s](auto &v) { return std::span<double>(v.data(), s); };
        invert(s);
        if (!bound_block(matrix, std::span<const double>(inverse_.data(), s * s), first(least_),
                         first(most_), first(gamma_), first(lower_), first(upper_))) {
            ++out_.blocks_singular;
            return;
        }
        ++out_.blocks_used;
        for (std::size_t q = 0; q < s; ++q) {
            for (const bool above : {false, true}) {
                const double v = above ? upper_[q] : -lower_[q];
                if (exists(v)) {
                    take(columns[q], above, v);
                }
            }
        }
        drain();
    }

  private:
    struct Entry {
        std::size_t row;
        std::size_t at;
    };
    struct Row {
        double gamma;
        double most;
    };

    void drain() {
        for (; next_ < queue_.size(); ++next_) {
            read(queue_[next_]);
        }
    }

    [[nodiscard]] bool lacks_side(std::size_t j) const {
        return !exists(out_.lower[j]) || !exists(out_.upper[j]);
    }

    // Every point that the row test accepts has sum (t_j - gamma |t_j|) <= most over the terms t_j
    // of the side r.
    [[nodiscard]] Row limit_of(std::size_t r) const {
        const std::size_t first = begin(r / 2);
        const std::size_t last = begin(r / 2 + 1);
        const auto count = static_cast<double>(last - first);
        const double k = (count + 1.0) * kUnitRoundoff; // exact, like 1 - k
        const double gamma = div_up(k, 1.0 - k);
        double norm1 = 0.0;
        for (std::size_t t = first; t < last; ++t) {
            norm1 = add_up(norm1, size_of(t, r / 2));
        }
        const double b = side_of(r);
        const double underflow = mul_up(add_up(count, norm1), kEtaSubnormal);
        return {gamma, add_up(b, add_up(ftol_, add_up(mul_up(gamma, std::fabs(b)), underflow)))};
    }

    // A rounded inverse of the block, by elimination with row exchanges. Not finite if there is
    // none: bound_block refuses it.
    void invert(std::size_t s) {
        std::array<double, kLargestBlock * kLargestBlock> work;
        std::copy_n(matrix_.begin(), s * s, work.begin());
        for (std::size_t a = 0; a < s * s; ++a) {
            inverse_[a] = a % (s + 1) == 0 ? 1.0 : 0.0;
        }
        for (std::size_t c = 0; c < s; ++c) {
            std::size_t pivot = c;
            for (std::size_t i = c + 1; i < s; ++i) {
                if (std::fabs(work[i * s + c]) > std::fabs(work[pivot * s + c])) {
                    pivot = i;
                }
            }
            for (std::size_t j = 0; j < s; ++j) {
                std::swap(work[c * s + j], work[pivot * s + j]);
                std::swap(inverse_[c * s + j], inverse_[pivot * s + j]);
            }
            const double p = work[c * s + c];
            for (std::size_t j = 0; j < s; ++j) {
                work[c * s + j] /= p;
                inverse_[c * s + j] /= p;
            }
            for (std::size_t i = 0; i < s; ++i) {
                const double f = work[i * s + c];
                for (std::size_t j = 0; j < s && i != c; ++j) {
                    work[i * s + j] -= f * work[c * s + j];
                    inverse_[i * s + j] -= f * inverse_[c * s + j];
                }
            }
        }
    }

    [[nodiscard]] std::size_t begin(std::size_t row) const {
        return static_cast<std::size_t>(rows_.start[row]);
    }
    [[nodiscard]] std::size_t column(std::size_t t) const {
        return static_cast<std::size_t>(rows_.column[t]);
    }
    [[nodiscard]] bool exists(double side) const { return std::fabs(side) < infinite_bound_; }
    // Whether the coefficient of the entry t in the side r is positive.
    [[nodiscard]] bool positive(std::size_t r, std::size_t t) const {
        return (rows_.value[t] > 0.0) == (r % 2 == 0);
    }
    // The end of the box at which the term is smallest.
    [[nodiscard]] double needed(std::size_t r, std::size_t t) const {
        return positive(r, t) ? out_.lower[column(t)] : out_.upper[column(t)];
    }
    [[nodiscard]] double side_of(std::size_t r) const {
        const std::size_t i = r / 2;
        return r % 2 == 0 ? row_upper_[i] : -row_lower_[i];
    }

    // Of a side that does not exist nothing can be derived.
    void enter(std::size_t r) {
        if (missing_[r] <= 1 && exists(side_of(r))) {
            queue_.push_back(r);
        }
    }

    // What the side r says of each column that has no side in the other direction.
    void read(std::size_t r) {
        const std::size_t first = begin(r / 2);
        const std::size_t count = begin(r / 2 + 1) - first;
        ++reads_[r];
        out_.largest_reads = std::max(out_.largest_reads, reads_[r]);
        out_.entries_read += static_cast<std::int64_t>(count);

        const auto [gamma, most] = limit_of(r);
        before_[0] = 0.0; // of the terms before each entry, a lower bound of the sum
        for (std::size_t c = 0; c < count; ++c) {
            const double a = size_of(first + c, r / 2);
            term_[c] =
                a == 0.0 ? 0.0 : least(a, needed(r, first + c), positive(r, first + c), gamma);
            before_[c + 1] = add_dn(before_[c], term_[c]);
        }
        double after = 0.0; // of the terms after each entry
        for (std::size_t c = count; c-- > 0;) {
            const double a = size_of(first + c, r / 2);
            const bool others_exist = missing_[r] == 0 || !exists(needed(r, first + c));
            result_[c] = a != 0.0 && others_exist
                             ? quotient(sub_up(most, add_dn(before_[c], after)), a, gamma)
                             : kInfinity;
            after = add_dn(after, term_[c]);
        }
        for (std::size_t c = 0; c < count; ++c) {
            if (exists(result_[c])) {
                take(column(first + c), positive(r, first + c), result_[c]);
            }
        }
    }

    // A lower bound of the term t - gamma |t| with t = +-a s. 0 without a side: no sum that is used
    // has such a term.
    [[nodiscard]] double least(double a, double s, bool positive, double gamma) const {
        if (!exists(s)) {
            return 0.0;
        }
        const double x = std::fabs(s);
        const double product = positive == (s > 0.0) ? mul_dn(a, x) : -mul_up(a, x);
        return sub_dn(product, mul_up(gamma, mul_up(a, x)));
    }

    [[nodiscard]] double size_of(std::size_t t, std::size_t row) const {
        return std::fabs(std::scalbn(rows_.value[t], -rows_.exponent[row])); // exact
    }

    // The largest z with a z - gamma |a z| <= r, or more. Infinite: there is none.
    static double quotient(double r, double a, double gamma) {
        const double divisor =
            r >= 0.0 ? mul_dn(a, sub_dn(1.0, gamma)) : mul_up(a, add_up(1.0, gamma));
        // The divisor of a tiny coefficient is rounded down to 0.
        return divisor > 0.0 && r < kInfinity ? div_up(r, divisor) : kInfinity;
    }

    // x_j <= v, or -x_j <= v, for every accepted point.
    void take(std::size_t j, bool above, double v) {
        double &side = above ? out_.upper[j] : out_.lower[j];
        const double other = above ? out_.lower[j] : out_.upper[j];
        if (exists(side)) {
            return;
        }
        side = above ? v : -v;
        if (exists(other)) { // the box stays ordered
            side = above ? std::max(side, other) : std::min(side, other);
        }
        ++out_.sides;
        for (std::size_t t = col_start_[j]; t < col_start_[j + 1]; ++t) {
            const Entry e = by_column_[t];
            if (rows_.value[e.at] == 0.0) {
                continue;
            }
            // The row side that needed this side: a positive coefficient needs a lower one.
            const std::size_t r = 2 * e.row + (positive(2 * e.row, e.at) != above ? 0 : 1);
            --missing_[r];
            enter(r);
        }
    }

    ScaledRows rows_;
    std::span<const double> row_lower_;
    std::span<const double> row_upper_;
    double infinite_bound_;
    double ftol_;
    DerivedSides &out_;
    std::vector<std::size_t> col_start_;
    std::vector<Entry> by_column_; // rows ascending in each column
    std::vector<double> before_;
    std::vector<double> term_;
    std::vector<double> result_;
    std::vector<std::int64_t> missing_; // by row side: needed sides that do not exist
    std::vector<std::int64_t> reads_;
    std::vector<std::size_t> queue_;
    std::size_t next_ = 0;

    std::array<double, kLargestBlock * kLargestBlock> matrix_{};
    std::array<double, kLargestBlock * kLargestBlock> inverse_{};
    std::array<double, kLargestBlock> least_{};
    std::array<double, kLargestBlock> most_{};
    std::array<double, kLargestBlock> gamma_{};
    std::array<double, kLargestBlock> lower_{};
    std::array<double, kLargestBlock> upper_{};
};

} // namespace

DerivedSides derive_sides(const ScaledRows &rows, std::span<const double> row_lower,
                          std::span<const double> row_upper, std::span<const double> lower,
                          std::span<const double> upper, double infinite_bound,
                          double feasibility_tolerance) {
    const std::size_t m = rows.exponent.size();
    check_size(rows.start.size(), m + 1, "start");
    check_size(row_lower.size(), m, "the lower sides");
    check_size(row_upper.size(), m, "the upper sides");
    check_size(rows.column.size(), static_cast<std::size_t>(rows.start[m]), "column");
    check_size(rows.value.size(), rows.column.size(), "value");
    check_size(upper.size(), lower.size(), "the upper bounds");
    DerivedSides out;
    out.lower.assign(lower.begin(), lower.end());
    out.upper.assign(upper.begin(), upper.end());
    Derivation derivation(rows, row_lower, row_upper, infinite_bound, feasibility_tolerance, out);
    {
        const FpEnvGuard guard;
        derivation.read_rows();
    }
    const ColumnBlocks blocks = derivation.blocks();
    out.search_entries = blocks.entries_read;
    out.search_stopped = blocks.stopped;
    const FpEnvGuard guard;
    for (std::size_t k = 0; k + 1 < blocks.start.size(); ++k) {
        const std::size_t first = blocks.start[k];
        const std::size_t size = blocks.start[k + 1] - first;
        derivation.read_block(std::span(blocks.column).subspan(first, size),
                              std::span(blocks.row).subspan(first, size));
    }
    return out;
}

std::int64_t largest_derived_term(const ScaledRows &rows, std::span<const double> weight,
                                  std::span<const double> lower, std::span<const double> upper,
                                  const DerivedSides &derived) {
    const std::size_t n = lower.size();
    check_size(rows.start.size(), rows.exponent.size() + 1, "start");
    check_size(weight.size(), rows.exponent.size(), "the weights");
    check_size(upper.size(), n, "the upper bounds");
    check_size(derived.lower.size(), n, "the derived lower sides");
    check_size(derived.upper.size(), n, "the derived upper sides");
    struct Product {
        std::int64_t column;
        double value;
        double weight;
    };
    std::vector<Product> products;
    for (std::size_t i = 0; i < weight.size(); ++i) {
        for (auto t = static_cast<std::size_t>(rows.start[i]);
             t < static_cast<std::size_t>(rows.start[i + 1]) && weight[i] != 0.0; ++t) {
            products.push_back(
                {rows.column[t], std::scalbn(rows.value[t], -rows.exponent[i]), weight[i]});
        }
    }
    std::sort(products.begin(), products.end(),
              [](const Product &a, const Product &b) { return a.column < b.column; });
    ExactAccumulator sum; // rounding could turn the sign, and with it the side
    std::int64_t label = -1;
    double largest = 0.0;
    for (std::size_t t = 0; t < products.size();) {
        const std::int64_t column = products[t].column;
        sum.clear();
        for (; t < products.size() && products[t].column == column; ++t) {
            sum.add_product({products[t].value, products[t].weight});
        }
        const double c = sum.value();
        const auto j = static_cast<std::size_t>(column);
        const double side = c > 0.0 ? derived.lower[j] : derived.upper[j];
        const double own = c > 0.0 ? lower[j] : upper[j];
        const double term = std::fabs(c * side);
        if (c != 0.0 && side != own && term > largest) {
            largest = term;
            label = column;
        }
    }
    return label;
}

} // namespace hven::detail::cert
