// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// reduced_factor.cpp -- detail/qp/kernel/reduced_factor.h. A strict floating-point translation
// unit: each operation is one IEEE operation, in the written order. start() and append() form an
// entry of R in the same order of operations, so a factor built with them, label by label, is the
// one start() gives for the same entries of M in the same order, bit by bit. remove() forms the
// entries with rotations instead, and what it gives is not promised to be that.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <stdexcept>

#include <fmt/format.h>

#include <hven/detail/qp/kernel/reduced_factor.h>

#if defined(__clang__)
#pragma float_control(precise, on)
#pragma clang fp contract(off)
#pragma clang fp reassociate(off)
#endif

// The arithmetic stands in functions of its own that are not inlined, so that none of it can move
// across the guard's writes of the control register.
#if defined(__GNUC__) || defined(__clang__)
#define HVEN_CERT_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define HVEN_CERT_NOINLINE __declspec(noinline)
#else
#define HVEN_CERT_NOINLINE
#endif

namespace hven::detail::cert {

namespace {

constexpr double kPivotTolerance = 100.0 * 0x1p-53;
constexpr std::uint8_t kOpen = 0;
constexpr std::uint8_t kTaken = 1;
constexpr std::uint8_t kRefused = 2;

std::size_t at(Index i) { return static_cast<std::size_t>(i); }
std::size_t packed(std::size_t columns) { return columns * (columns + 1) / 2; }
// r_ grows by a step of labels, at least 64 and an eighth of them. Doubled, the old and the new
// triangle together could need more than the bound of KernelOptions::superbasic_limit.
constexpr std::size_t kGrowFloor = 64;
constexpr std::size_t kGrowDivisor = 8;
// enter_body() and the first half of solve_body() take kWide columns at once where there are that
// many, so that the processor does not wait for one operation after the other: the loops over w
// become vector instructions. Each number keeps its operations and their order.
constexpr std::size_t kWide = 8;
// Below this order enter_body() takes one column at a time: measured on x86-64 and arm64, the
// copies and what each column of a block has alone cost about as much as the blocks save.
constexpr std::size_t kWideFrom = 24;

void check_size(std::size_t size, std::size_t expected, const char *what) {
    if (size != expected) {
        throw std::invalid_argument(
            fmt::format("reduced factor: {} has {} entries, expected {}", what, size, expected));
    }
}

bool good_pivot(double v) { return std::isfinite(v) && v > 0.0; }

// ---- the choice of the labels -----------------------------------------------------------------

HVEN_CERT_NOINLINE void refuse_nonfinite(std::span<const double> pivot,
                                         std::span<std::uint8_t> state) {
    for (std::size_t i = 0; i < pivot.size(); ++i) {
        if (state[i] == kOpen && !std::isfinite(pivot[i])) {
            state[i] = kRefused;
        }
    }
}

// What a pivot has to exceed as the last of `order` labels: a part of its diagonal entry.
double pivot_limit(std::size_t order, double diagonal) {
    return least_pivot_part(static_cast<Index>(order)) * diagonal;
}

// The same for candidate k where the rounding errors of the diagonal are given.
double least_pivot(std::span<const double> error, std::size_t k, std::size_t order,
                   double diagonal) {
    return std::max(error.empty() ? 0.0 : error[k], // a NaN stays one
                    pivot_limit(order, diagonal));
}

// Of the open pivots, all finite, the one that is the largest part of its diagonal entry, of equal
// parts the largest pivot if `by_size`, and the first of those. -1 if none is open.
HVEN_CERT_NOINLINE Index largest_part(std::span<const double> pivot,
                                      std::span<const double> diagonal,
                                      std::span<const std::uint8_t> state, bool by_size) {
    Index best = -1;
    double largest = 0.0;
    for (std::size_t i = 0; i < pivot.size(); ++i) {
        const double part = good_pivot(pivot[i]) ? pivot[i] / diagonal[i] : 0.0;
        if (state[i] == kOpen && (best < 0 || part > largest ||
                                  (by_size && part == largest && pivot[i] > pivot[at(best)]))) {
            best = static_cast<Index>(i);
            largest = part;
        }
    }
    return best;
}

HVEN_CERT_NOINLINE bool finite_where_open(std::span<const double> column,
                                          std::span<const std::uint8_t> state) {
    for (std::size_t i = 0; i < column.size(); ++i) {
        if (state[i] == kOpen && !std::isfinite(column[i])) {
            return false;
        }
    }
    return true;
}

// The next row of R in `rows`, which has room for it after the `taken` ones before. False if the
// pivot of k does not exceed `least`.
HVEN_CERT_NOINLINE bool eliminate(std::span<const double> column, std::size_t k, std::size_t taken,
                                  std::span<double> rows, std::span<double> pivot,
                                  std::span<const std::uint8_t> state, double least) {
    const std::size_t n = column.size();
    const std::span<double> row = rows.subspan(taken * n, n);
    std::copy(column.begin(), column.end(), row.begin());
    for (std::size_t t = 0; t < taken; ++t) {
        const std::span<const double> before = rows.subspan(t * n, n);
        const double f = before[k];
        for (std::size_t i = 0; i < n; ++i) {
            row[i] = row[i] - before[i] * f;
        }
    }
    if (!good_pivot(row[k]) || !(row[k] > least)) {
        return false;
    }
    const double root = std::sqrt(row[k]);
    for (std::size_t i = 0; i < n; ++i) {
        row[i] = row[i] / root;
        if (state[i] == kOpen) {
            pivot[i] = pivot[i] - row[i] * row[i];
        }
    }
    row[k] = root;
    return true;
}

// ---- the factor, by columns: R_ij at i + j (j + 1) / 2 ----------------------------------------

// Column j from the entries m of M, the columns before it done: R'v = m. Written to `v`. False if
// the pivot is not above its limit.
HVEN_CERT_NOINLINE bool factor_column(std::span<const double> r, std::span<const double> m,
                                      std::span<double> v) {
    const std::size_t j = m.size() - 1;
    const auto rest = [&](std::span<const double> column, std::size_t i) {
        double s = m[i];
        for (std::size_t t = 0; t < i; ++t) {
            s = s - column[t] * v[t];
        }
        return s;
    };
    for (std::size_t i = 0; i < j; ++i) {
        const std::span<const double> column = r.subspan(packed(i), i + 1);
        v[i] = rest(column, i) / column[i];
    }
    const double pivot = rest(v, j);
    v[j] = std::sqrt(pivot);
    return good_pivot(pivot) && pivot > pivot_limit(j + 1, m[j]);
}

double length(double a, double b) {
    const double large = std::max(std::fabs(a), std::fabs(b));
    if (!good_pivot(large)) {
        return large;
    }
    const double part = std::min(std::fabs(a), std::fabs(b)) / large;
    return large * std::sqrt(1.0 + part * part);
}

// Without column k the ones after it have one entry below the diagonal each, which a rotation of
// two rows removes. `rotation`: cosine and sine of each. The columns move to the front.
HVEN_CERT_NOINLINE bool remove_body(std::span<double> r, std::size_t n, std::size_t k,
                                    std::span<double> rotation) {
    for (std::size_t j = k + 1; j < n; ++j) {
        const std::span<const double> from = r.subspan(packed(j), j + 1);
        const std::span<double> to = r.subspan(packed(j - 1), j);
        std::copy_n(from.begin(), k, to.begin());
        double a = from[k];
        for (std::size_t t = k; t + 1 < j; ++t) {
            const double b = from[t + 1];
            const double c = rotation[2 * t];
            const double s = rotation[2 * t + 1];
            to[t] = c * a + s * b;
            // A turned entry can overflow; then the factor is lost.
            if (!std::isfinite(to[t])) {
                return false;
            }
            a = c * b - s * a;
        }
        const double size = length(a, from[j]);
        if (!good_pivot(size)) {
            return false;
        }
        rotation[2 * (j - 1)] = a / size;
        rotation[2 * (j - 1) + 1] = from[j] / size;
        to[j - 1] = size;
    }
    return true;
}

// enter_body() for the columns j..j+W-1, all before column k or all after it. v[i W + w]: row i of
// column j + w. False if one of them is lost.
template <std::size_t W>
bool enter_columns(std::span<double> r, std::size_t j, std::size_t k, std::span<const double> entry,
                   double top, std::span<const double> up, std::span<double> down,
                   std::span<double> v) {
    const std::size_t m = j < k ? j : j - 1; // where the first of them goes
    const auto turn = [&v](std::size_t i, std::size_t w, std::span<const double> by) {
        const double a = v[i * W + w];
        const double b = v[(i + 1) * W + w];
        v[i * W + w] = by[2 * i] * a + by[2 * i + 1] * b;
        v[(i + 1) * W + w] = by[2 * i] * b - by[2 * i + 1] * a;
    };
    // f(i, w) for the rows i < rows + w of each column w, row by row where all have the row, so
    // that v is passed in order.
    const auto by_rows = [](std::size_t rows, auto f) {
        for (std::size_t i = 0; i < rows; ++i) {
            for (std::size_t w = 0; w < W; ++w) {
                f(i, w);
            }
        }
        for (std::size_t w = 0; w < W; ++w) {
            for (std::size_t i = rows; i < rows + w; ++i) {
                f(i, w);
            }
        }
    };
    by_rows(j + 1, [&](std::size_t i, std::size_t w) { v[i * W + w] = r[packed(j + w) + i]; });
    // The sweep up: first what a column has below the rows that all of them have, then those.
    const std::size_t shared = std::min(k, j + 1);
    std::array<double, W> carry{}; // the row that the next rotation turns again
    for (std::size_t w = 0; w < W; ++w) {
        v[(j + w + 1) * W + w] = 0.0;
        for (std::size_t i = std::min(k, j + w + 1); i-- > shared;) {
            turn(i, w, up);
        }
        carry[w] = v[shared * W + w];
    }
    for (std::size_t i = shared; i-- > 0;) {
        const double c = up[2 * i]; // read once: v could alias them
        const double d = up[2 * i + 1];
        for (std::size_t w = 0; w < W; ++w) {
            const double a = v[i * W + w];
            v[(i + 1) * W + w] = c * carry[w] - d * a;
            carry[w] = c * a + d * carry[w];
        }
    }
    for (std::size_t w = 0; w < W; ++w) {
        carry[w] = carry[w] - top * (entry[j + w] / entry[k]); // row 0
    }
    // The sweep down with the rotations of the columns before these.
    std::array<double, W> zero{}; // stays 0 while the rows that are done are finite
    for (std::size_t i = 0; i < m; ++i) {
        const double c = down[2 * i];
        const double d = down[2 * i + 1];
        for (std::size_t w = 0; w < W; ++w) {
            const double b = v[(i + 1) * W + w];
            const double done = c * carry[w] + d * b;
            v[i * W + w] = done;
            zero[w] = zero[w] + (done - done);
            carry[w] = c * b - d * carry[w];
        }
    }
    std::copy_n(carry.begin(), W, v.begin() + static_cast<std::ptrdiff_t>(m * W));
    // What each has alone: the rotations of the columns of the block before it, and its own.
    for (std::size_t w = 0; w < W; ++w) {
        const std::size_t p = m + w;
        for (std::size_t i = m; i < p; ++i) {
            turn(i, w, down);
        }
        const double a = v[p * W + w];
        const double b = v[(p + 1) * W + w];
        const double size = length(a, b);
        // The rows above the pivot are rotated without a test, and one can have overflowed.
        bool finite = zero[w] == 0.0;
        for (std::size_t i = m; i < p; ++i) {
            finite = finite && std::isfinite(v[i * W + w]);
        }
        if (!good_pivot(size) || !finite) {
            return false;
        }
        down[2 * p] = a / size;
        down[2 * p + 1] = b / size;
        v[p * W + w] = size;
    }
    by_rows(m + 1, [&](std::size_t i, std::size_t w) { r[packed(m + w) + i] = v[i * W + w]; });
    return true;
}

// M becomes T'MT, T the identity without its column k and with t_j = -entry_j / entry_k in the row
// k. R T is R without its column k, plus that column times t'. Rotations of two rows from the
// bottom up leave of the column its first entry alone, so that t' is added to one row; a sweep down
// makes the matrix triangular again (R. Fletcher, Stable reduced Hessian updates for indefinite
// quadratic programming, 2000). `work`: (kWide + 4) n + kWide entries.
HVEN_CERT_NOINLINE bool enter_body(std::span<double> r, std::size_t n, std::size_t k,
                                   std::span<const double> entry, std::span<double> work) {
    const std::span<double> up = work.subspan(0, 2 * k);
    const std::span<double> down = work.subspan(2 * k, 2 * (n - 1));
    const std::span<double> v = work.subspan(2 * k + 2 * (n - 1), kWide * (n + 1));
    double top = r[packed(k) + k];
    for (std::size_t i = k; i-- > 0;) {
        const double a = r[packed(k) + i];
        const double size = length(a, top);
        if (!good_pivot(size)) {
            return false;
        }
        up[2 * i] = a / size;
        up[2 * i + 1] = top / size;
        top = size;
    }
    bool good = true;
    for (std::size_t j = 0; j < n && good;) {
        if (j == k) {
            ++j;
        } else if (n >= kWideFrom && (j < k ? k : n) - j >= kWide) {
            good = enter_columns<kWide>(r, j, k, entry, top, up, down, v);
            j += kWide;
        } else {
            good = enter_columns<1>(r, j, k, entry, top, up, down, v);
            ++j;
        }
    }
    return good;
}

// The entries j..j+W-1 of y in R'y = b, those from `first` to j done: the W sums side by side.
template <std::size_t W>
void forward_columns(std::span<const double> r, std::span<double> b, std::size_t first,
                     std::size_t j) {
    std::array<std::size_t, W> column{};
    std::array<double, W> s{};
    for (std::size_t w = 0; w < W; ++w) {
        column[w] = packed(j + w);
        s[w] = b[j + w];
    }
    for (std::size_t t = first; t < j; ++t) {
        const double y = b[t];
        for (std::size_t w = 0; w < W; ++w) {
            s[w] = s[w] - r[column[w] + t] * y;
        }
    }
    for (std::size_t w = 0; w < W; ++w) {
        for (std::size_t t = j; t < j + w; ++t) {
            s[w] = s[w] - r[column[w] + t] * b[t];
        }
        b[j + w] = s[w] / r[column[w] + j + w];
    }
}

// A product with a zero of b is left out. That is exact: every entry of a factor that stands is
// finite. start_whole() tests every entry; factor_column() by its pivot (a v[i] that is not
// finite makes m_j - sum v_i^2 not finite or negative); PartialCholesky by refuse_nonfinite() on
// the updated pivots; enter_body() and remove_body() test their entries. Only the sign of a zero
// in the result can differ, and nothing in the kernel looks at it.
HVEN_CERT_NOINLINE void solve_body(std::span<const double> r, std::span<double> b) {
    const std::size_t n = b.size();
    std::size_t first = 0;
    while (first < n && b[first] == 0.0) {
        ++first;
    }
    if (first == n) {
        return;
    }
    std::size_t j = first;
    for (; j + kWide <= n; j += kWide) {
        forward_columns<kWide>(r, b, first, j);
    }
    for (; j < n; ++j) {
        forward_columns<1>(r, b, first, j);
    }
    for (j = n; j-- > 0;) {
        if (b[j] == 0.0) {
            continue;
        }
        const std::span<const double> column = r.subspan(packed(j), j + 1);
        const double u = b[j] / column[j];
        b[j] = u;
        for (std::size_t t = 0; t < j; ++t) {
            b[t] = b[t] - column[t] * u;
        }
    }
}

} // namespace

double least_pivot_part(Index order) {
    return std::max(kPivotTolerance, (static_cast<double>(order) + 1.0) * 0x1p-53);
}

PartialCholesky::PartialCholesky(std::span<const double> diagonal, Index limit,
                                 std::span<const double> error, EqualParts equal)
    : diagonal_(diagonal.begin(), diagonal.end()), error_(error.begin(), error.end()),
      pivot_(diagonal_), state_(diagonal.size(), kOpen), limit_(limit), equal_(equal) {
    if (limit < 0) {
        throw std::invalid_argument(fmt::format("reduced factor: a limit of {}", limit));
    }
    if (!error.empty()) {
        check_size(error.size(), diagonal.size(), "the error of the diagonal");
    }
    if (!FpEnvGuard::supported()) {
        stop_ = Stop::kUnsupported;
        return;
    }
    choose();
}

void PartialCholesky::choose() {
    const std::size_t order = taken_.size() + 1;
    bool passes = false;
    {
        const FpEnvGuard guard;
        refuse_nonfinite(pivot_, state_);
        next_ = largest_part(pivot_, diagonal_, state_, equal_ == EqualParts::kLargestPivot);
        passes = next_ >= 0 && good_pivot(pivot_[at(next_)]) &&
                 pivot_[at(next_)] > least_pivot(error_, at(next_), order, diagonal_[at(next_)]);
    }
    stop_ = next_ < 0                                     ? Stop::kNoCandidate
            : !passes                                     ? Stop::kPivot
            : static_cast<Index>(taken_.size()) == limit_ ? Stop::kLimit
                                                          : Stop::kNotYet;
    if (stop_ != Stop::kNotYet) {
        next_ = -1;
    }
}

bool PartialCholesky::take(std::span<const double> column) {
    check_size(column.size(), pivot_.size(), "a column of a candidate");
    if (next_ < 0) {
        throw std::invalid_argument("reduced factor: no candidate was named");
    }
    const std::size_t k = at(next_);
    if (row_.empty()) {
        // Never doubled.
        row_.reserve(std::min(at(limit_), pivot_.size()) * pivot_.size());
    }
    row_.resize((taken_.size() + 1) * pivot_.size());
    taken_.reserve(taken_.size() + 1);
    bool good = false;
    {
        const FpEnvGuard guard;
        state_[k] = kTaken;
        good = finite_where_open(column, state_) &&
               eliminate(column, k, taken_.size(), row_, pivot_, state_,
                         least_pivot(error_, k, taken_.size() + 1, column[k]));
    }
    if (good) {
        taken_.push_back(next_);
    } else {
        state_[k] = kRefused;
    }
    choose();
    return good;
}

ReducedFactor::ReducedFactor(Index capacity) { restart(capacity); }

void ReducedFactor::restart(Index capacity) {
    if (capacity < 0) {
        throw std::invalid_argument(fmt::format("reduced factor: a capacity of {}", capacity));
    }
    r_.clear();
    work_.clear();
    capacity_ = capacity;
    clear();
}

Index ReducedFactor::position(Index label) const {
    const auto found = std::find(labels_.begin(), labels_.end(), label);
    return found == labels_.end() ? -1 : static_cast<Index>(found - labels_.begin());
}

void ReducedFactor::clear() {
    labels_.clear();
    stands_ = FpEnvGuard::supported();
    updated_ = false;
    turned_ = false;
}

void ReducedFactor::make_room(std::size_t entries) {
    if (r_.capacity() < entries) {
        std::vector<double>().swap(r_);
        r_.reserve(entries);
    }
    r_.resize(entries);
}

void ReducedFactor::start(const PartialCholesky &p, std::span<const Index> label) {
    const std::size_t candidates = p.pivot_.size();
    check_size(label.size(), candidates, "the labels of the candidates");
    const std::size_t n = p.taken_.size();
    if (n > at(capacity_)) {
        throw std::invalid_argument(
            fmt::format("reduced factor: {} labels, room for {}", n, capacity_));
    }
    for (std::size_t j = 0; j < n; ++j) {
        for (std::size_t i = 0; i < j; ++i) {
            if (label[at(p.taken_[i])] == label[at(p.taken_[j])]) {
                throw std::invalid_argument(
                    fmt::format("reduced factor: label {} is given twice", label[at(p.taken_[j])]));
            }
        }
    }
    clear();
    make_room(packed(n));
    for (std::size_t j = 0; j < n; ++j) {
        const std::size_t k = at(p.taken_[j]);
        labels_.push_back(label[k]);
        for (std::size_t i = 0; i <= j; ++i) {
            r_[packed(j) + i] = p.row_[i * candidates + k];
        }
    }
}

bool ReducedFactor::start_whole(std::span<const double> r, std::span<const double> diagonal,
                                std::span<const Index> label) {
    const std::size_t n = label.size();
    check_size(r.size(), n * n, "the factor");
    check_size(diagonal.size(), n, "the diagonal");
    if (n > at(capacity_)) {
        throw std::invalid_argument(
            fmt::format("reduced factor: {} labels, room for {}", n, capacity_));
    }
    // The candidates come in increasing order: strictly increasing labels cannot repeat one, and a
    // repeat would be adjacent.
    for (std::size_t j = 1; j < n; ++j) {
        if (label[j - 1] >= label[j]) {
            throw std::invalid_argument(
                fmt::format("reduced factor: label {} follows {}", label[j], label[j - 1]));
        }
    }
    bool good = true;
    {
        const FpEnvGuard guard;
        for (std::size_t j = 0; j < n && good; ++j) {
            for (std::size_t i = 0; i <= j; ++i) {
                if (!std::isfinite(r[i + j * n])) {
                    good = false;
                    break;
                }
            }
            if (good) {
                const double pivot = r[j + j * n] * r[j + j * n];
                good = good_pivot(pivot) && pivot > pivot_limit(j + 1, diagonal[j]);
            }
        }
    }
    if (!good) {
        return false;
    }
    clear();
    make_room(packed(n));
    for (std::size_t j = 0; j < n; ++j) {
        labels_.push_back(label[j]);
        for (std::size_t i = 0; i <= j; ++i) {
            r_[packed(j) + i] = r[i + j * n];
        }
    }
    return true;
}

bool ReducedFactor::append(Index label, std::span<const double> column) {
    const std::size_t n = labels_.size();
    check_size(column.size(), n + 1, "the new column");
    if (full() || position(label) >= 0) {
        throw std::invalid_argument(fmt::format("reduced factor: label {} {}", label,
                                                full() ? "finds no room" : "is there already"));
    }
    if (!stands_) {
        return false;
    }
    work_.resize(n + 1);
    {
        const FpEnvGuard guard;
        if (!factor_column(r_, column, work_)) {
            return false;
        }
    }
    r_.resize(packed(n));
    if (r_.capacity() < packed(n + 1)) {
        const std::size_t labels =
            std::min(at(capacity_), n + 1 + std::max(kGrowFloor, (n + 1) / kGrowDivisor));
        r_.reserve(packed(labels));
    }
    r_.insert(r_.end(), work_.begin(), work_.end());
    labels_.push_back(label);
    return true;
}

bool ReducedFactor::remove(Index k) {
    const std::size_t n = labels_.size();
    if (k < 0 || at(k) >= n) {
        throw std::invalid_argument(fmt::format("reduced factor: position {} of {}", k, n));
    }
    work_.resize(2 * n);
    if (stands_) {
        const FpEnvGuard guard;
        stands_ = remove_body(r_, n, at(k), work_);
    }
    labels_.erase(labels_.begin() + static_cast<std::ptrdiff_t>(k));
    if (labels_.empty()) {
        clear();
    }
    return stands_;
}

bool ReducedFactor::enter_basis(Index k, std::span<const double> entry) {
    const std::size_t n = labels_.size();
    if (k < 0 || at(k) >= n) {
        throw std::invalid_argument(fmt::format("reduced factor: position {} of {}", k, n));
    }
    check_size(entry.size(), n, "the row of the basis label that leaves");
    work_.resize((kWide + 4) * n + kWide);
    if (stands_ && n > 1) {
        const FpEnvGuard guard;
        stands_ = enter_body(r_, n, at(k), entry, work_);
        turned_ = true;
    }
    labels_.erase(labels_.begin() + static_cast<std::ptrdiff_t>(k));
    updated_ = true;
    if (labels_.empty()) {
        clear();
    }
    return stands_;
}

bool ReducedFactor::enter_from_outside(std::span<const double> entry) {
    check_size(entry.size(), labels_.size(), "the row of the basis label that leaves");
    if (std::all_of(entry.begin(), entry.end(), [](double v) { return v == 0.0; })) {
        updated_ = true;
    } else {
        lose();
    }
    return stands_;
}

void ReducedFactor::lose() { stands_ = false; }

void ReducedFactor::solve(std::span<double> b) const {
    check_size(b.size(), labels_.size(), "the right side");
    if (!stands_) {
        throw std::invalid_argument("reduced factor: a solve without a factor");
    }
    const FpEnvGuard guard;
    solve_body(r_, b);
}

double ReducedFactor::entry(Index i, Index j) const {
    if (!stands_ || i < 0 || i > j || j >= size()) {
        throw std::invalid_argument(fmt::format("reduced factor: entry {}, {}", i, j));
    }
    return r_[packed(at(j)) + at(i)];
}

} // namespace hven::detail::cert
