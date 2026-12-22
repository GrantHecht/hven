// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// derived_sides.cpp -- detail/qp/kernel/derived_sides.h. A strict floating-point translation unit:
// each operation is one IEEE operation, in the written order.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>

#include <fmt/format.h>

#include <hven/detail/qp/kernel/derived_sides.h>
#include <hven/detail/qp/kernel/fp_outward.h>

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

    HVEN_CERT_NOINLINE void run() {
        for (std::size_t r = 0; r < missing_.size(); ++r) {
            for (std::size_t t = begin(r / 2); t < begin(r / 2 + 1); ++t) {
                missing_[r] += rows_.value[t] != 0.0 && !exists(needed(r, t)) ? 1 : 0;
            }
            enter(r);
        }
        for (std::size_t next = 0; next < queue_.size(); ++next) {
            read(queue_[next]);
        }
        for (const std::int64_t reads : reads_) {
            out_.largest_reads = std::max(out_.largest_reads, reads);
        }
    }

  private:
    struct Entry {
        std::size_t row;
        std::size_t at;
    };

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
        out_.entries_read += static_cast<std::int64_t>(count);

        const double k = (static_cast<double>(count) + 1.0) * kUnitRoundoff; // exact, like 1 - k
        const double gamma = div_up(k, 1.0 - k);
        double norm1 = 0.0;
        before_[0] = 0.0; // of the terms before each entry, a lower bound of the sum
        for (std::size_t c = 0; c < count; ++c) {
            const double a = size_of(first + c, r / 2);
            norm1 = add_up(norm1, a);
            term_[c] =
                a == 0.0 ? 0.0 : least(a, needed(r, first + c), positive(r, first + c), gamma);
            before_[c + 1] = add_dn(before_[c], term_[c]);
        }
        const double b = side_of(r);
        const double underflow = mul_up(add_up(static_cast<double>(count), norm1), kEtaSubnormal);
        const double most =
            add_up(b, add_up(ftol_, add_up(mul_up(gamma, std::fabs(b)), underflow)));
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
    const FpEnvGuard guard;
    derivation.run();
    return out;
}

} // namespace hven::detail::cert
