// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// reduced_factor.cpp -- detail/qp/kernel/reduced_factor.h. A strict floating-point translation
// unit: each operation is one IEEE operation, in the written order. An entry of R is formed in the
// same order of operations wherever it is formed, so a factor that grew label by label is the one
// that make() gives, bit by bit.

#include <algorithm>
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

void check_size(std::size_t size, std::size_t expected, const char *what) {
    if (size != expected) {
        throw std::invalid_argument(
            fmt::format("reduced factor: {} has {} entries, expected {}", what, size, expected));
    }
}

bool good_pivot(double v) { return std::isfinite(v) && v > 0.0; }

// The diagonal entry of R'R that belongs to a column of R, in the unit of its label.
double diagonal_in_units(std::span<const double> column, double unit) {
    double sum = 0.0;
    for (const double t : column) {
        const double v = unit * t;
        sum += v * v;
    }
    return sum;
}

// ---- the choice of the labels -----------------------------------------------------------------

HVEN_CERT_NOINLINE void refuse_nonfinite(std::span<const double> pivot,
                                         std::span<std::uint8_t> state) {
    for (std::size_t i = 0; i < pivot.size(); ++i) {
        if (state[i] == kOpen && !std::isfinite(pivot[i])) {
            state[i] = kRefused;
        }
    }
}

// What a pivot has to exceed as the last of `order` labels: a part of `size`, the trace with its
// own diagonal entry or that entry alone.
double pivot_limit(std::size_t order, double size) {
    return std::max(kPivotTolerance, (static_cast<double>(order) + 1.0) * 0x1p-53) * size;
}

// Of the open pivots, all finite, the one that is the largest part of its diagonal entry. -1 if
// none is open.
HVEN_CERT_NOINLINE Index largest_part(std::span<const double> pivot,
                                      std::span<const double> diagonal,
                                      std::span<const std::uint8_t> state) {
    Index best = -1;
    double largest = 0.0;
    for (std::size_t i = 0; i < pivot.size(); ++i) {
        const double part = good_pivot(pivot[i]) ? pivot[i] / diagonal[i] : 0.0;
        if (state[i] == kOpen && (best < 0 || part > largest)) {
            best = static_cast<Index>(i);
            largest = part;
        }
    }
    return best;
}

// Every open pivot is finite. -1 if there is none.
HVEN_CERT_NOINLINE Index largest_open(std::span<const double> pivot,
                                      std::span<const std::uint8_t> state) {
    Index best = -1;
    for (std::size_t i = 0; i < pivot.size(); ++i) {
        if (state[i] == kOpen && (best < 0 || pivot[i] > pivot[at(best)])) {
            best = static_cast<Index>(i);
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

// Column j from the entries m of M, the columns before it done: R'v = m. False if the pivot fails.
bool factor_column(std::span<double> r, std::size_t j, std::span<const double> m) {
    const std::span<double> v = r.subspan(packed(j), j + 1);
    for (std::size_t i = 0; i <= j; ++i) {
        const std::span<const double> column = r.subspan(packed(i), i + 1);
        double s = m[i];
        for (std::size_t t = 0; t < i; ++t) {
            s = s - column[t] * v[t];
        }
        if (i == j) {
            v[j] = std::sqrt(s);
            return good_pivot(s);
        }
        v[i] = s / column[i];
    }
    return false;
}

HVEN_CERT_NOINLINE bool append_body(std::span<double> r, std::size_t j,
                                    std::span<const double> column) {
    return factor_column(r, j, column);
}

HVEN_CERT_NOINLINE bool make_body(std::span<double> r, std::size_t n,
                                  std::span<const double> matrix) {
    for (std::size_t j = 0; j < n; ++j) {
        if (!factor_column(r, j, matrix.subspan(j * n, j + 1))) {
            return false;
        }
    }
    return true;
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

// M becomes T'MT, T the identity without its column k and with t_j = -entry_j / entry_k in the row
// k. R T is R without its column k, plus that column times t'. Rotations of two rows from the
// bottom up leave of the column its first entry alone, so that t' is added to one row; a sweep down
// makes the matrix triangular again (R. Fletcher, Stable reduced Hessian updates for indefinite
// quadratic programming, 2000). One column after the other. `work`: 5 n entries.
HVEN_CERT_NOINLINE bool enter_body(std::span<double> r, std::size_t n, std::size_t k,
                                   std::span<const double> entry, std::span<double> work) {
    const std::span<double> up = work.subspan(0, 2 * k);
    const std::span<double> down = work.subspan(2 * k, 2 * (n - 1));
    const std::span<double> v = work.subspan(2 * k + 2 * (n - 1), n + 1);
    const auto turn = [&v](std::size_t i, std::span<const double> by) {
        const double a = v[i];
        const double b = v[i + 1];
        v[i] = by[2 * i] * a + by[2 * i + 1] * b;
        v[i + 1] = by[2 * i] * b - by[2 * i + 1] * a;
    };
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
    for (std::size_t j = 0, m = 0; j < n; ++j) {
        if (j == k) {
            continue;
        }
        std::copy_n(r.begin() + static_cast<std::ptrdiff_t>(packed(j)), j + 1, v.begin());
        v[j + 1] = 0.0;
        for (std::size_t i = std::min(k, j + 1); i-- > 0;) {
            turn(i, up);
        }
        v[0] = v[0] - top * (entry[j] / entry[k]);
        for (std::size_t i = 0; i < m; ++i) {
            turn(i, down);
        }
        const double size = length(v[m], v[m + 1]);
        // The rows above the pivot are rotated without a test, and one can have overflowed.
        if (!good_pivot(size) || !std::all_of(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(m),
                                              [](double x) { return std::isfinite(x); })) {
            return false;
        }
        down[2 * m] = v[m] / size;
        down[2 * m + 1] = v[m + 1] / size;
        v[m] = size;
        std::copy_n(v.begin(), m + 1, r.begin() + static_cast<std::ptrdiff_t>(packed(m)));
        ++m;
    }
    return true;
}

HVEN_CERT_NOINLINE void solve_body(std::span<const double> r, std::span<double> b) {
    const std::size_t n = b.size();
    for (std::size_t j = 0; j < n; ++j) {
        const std::span<const double> column = r.subspan(packed(j), j + 1);
        double s = b[j];
        for (std::size_t t = 0; t < j; ++t) {
            s = s - column[t] * b[t];
        }
        b[j] = s / column[j];
    }
    for (std::size_t j = n; j-- > 0;) {
        const std::span<const double> column = r.subspan(packed(j), j + 1);
        const double u = b[j] / column[j];
        b[j] = u;
        for (std::size_t t = 0; t < j; ++t) {
            b[t] = b[t] - column[t] * u;
        }
    }
}

} // namespace

PartialCholesky::PartialCholesky(std::span<const double> diagonal, Index limit,
                                 std::span<const double> error)
    : diagonal_(diagonal.begin(), diagonal.end()), error_(error.begin(), error.end()),
      pivot_(diagonal_), state_(diagonal.size(), kOpen), limit_(limit) {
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

double PartialCholesky::least_pivot(std::size_t k, double diagonal) const {
    const std::size_t order = taken_.size() + 1;
    if (error_.empty()) {
        return pivot_limit(order, trace_ + diagonal);
    }
    return std::max(error_[k], pivot_limit(order, diagonal)); // a NaN as error stays one
}

void PartialCholesky::choose() {
    bool passes = false;
    {
        const FpEnvGuard guard;
        refuse_nonfinite(pivot_, state_);
        next_ =
            error_.empty() ? largest_open(pivot_, state_) : largest_part(pivot_, diagonal_, state_);
        passes = next_ >= 0 && good_pivot(pivot_[at(next_)]) &&
                 pivot_[at(next_)] > least_pivot(at(next_), diagonal_[at(next_)]);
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
    row_.resize((taken_.size() + 1) * pivot_.size());
    taken_.reserve(taken_.size() + 1);
    bool good = false;
    {
        const FpEnvGuard guard;
        state_[k] = kTaken;
        good = finite_where_open(column, state_) &&
               eliminate(column, k, taken_.size(), row_, pivot_, state_, least_pivot(k, column[k]));
        trace_ = good ? trace_ + column[k] : trace_;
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
    r_.resize(packed(n));
    clear();
    for (std::size_t j = 0; j < n; ++j) {
        const std::size_t k = at(p.taken_[j]);
        labels_.push_back(label[k]);
        for (std::size_t i = 0; i <= j; ++i) {
            r_[packed(j) + i] = p.row_[i * candidates + k];
        }
    }
}

bool ReducedFactor::make(std::span<const double> matrix) {
    const std::size_t n = labels_.size();
    check_size(matrix.size(), n * n, "the matrix");
    r_.resize(packed(n));
    stands_ = FpEnvGuard::supported();
    updated_ = false;
    if (stands_) {
        const FpEnvGuard guard;
        stands_ = make_body(r_, n, matrix);
    }
    return stands_;
}

// Its column of R is not written yet.
void ReducedFactor::add(Index label) {
    if (full() || position(label) >= 0) {
        throw std::invalid_argument(fmt::format("reduced factor: label {} {}", label,
                                                full() ? "finds no room" : "is there already"));
    }
    r_.resize(packed(labels_.size() + 1));
    labels_.push_back(label);
}

bool ReducedFactor::accepts(double curvature, const KeptBound &kept, double diagonal) const {
    if (!FpEnvGuard::supported()) {
        return false;
    }
    if (!stands_) {
        throw std::invalid_argument("reduced factor: a pivot test without a factor");
    }
    if (kept.lambda.defined && !labels_.empty()) {
        check_size(kept.unit.size(), labels_.size(), "the units");
    }
    const double unit = reduced_unit(diagonal);
    const FpEnvGuard guard;
    // Each term is below 2, unless its unit is at the end of the range, or those kept are of an
    // older matrix: after an exchange with no new bound since. The limit is then another one, and
    // no bound rests on it. A sum that is not finite leaves a limit that nothing is above.
    double trace = unit * diagonal * unit;
    for (std::size_t j = 0; j < labels_.size() && kept.lambda.defined; ++j) {
        const std::span<const double> column =
            std::span<const double>(r_).subspan(packed(j), j + 1);
        trace += diagonal_in_units(column, kept.unit[j]);
    }
    const double limit = pivot_limit(labels_.size() + 1, trace);
    const auto above = [&](double v) { return std::isfinite(v) && v > limit; };
    return diagonal > 0.0 && above(unit * curvature * unit) &&
           (labels_.empty() || (kept.lambda.defined && above(kept.lambda.value)));
}

void ReducedFactor::join(Index label) {
    add(label);
    lose();
}

bool ReducedFactor::append(Index label, std::span<const double> column) {
    const std::size_t n = labels_.size();
    check_size(column.size(), n + 1, "the new column");
    add(label);
    if (stands_) {
        const FpEnvGuard guard;
        stands_ = append_body(r_, n, column);
    }
    return stands_;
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

bool remove_label(ReducedFactor &factor, KeptBound &kept, Index k) {
    if (kept.lambda.defined) {
        check_size(kept.unit.size(), at(factor.size()), "the units");
    }
    const bool stands = factor.remove(k);
    if (kept.lambda.defined) {
        kept.unit.erase(kept.unit.begin() + static_cast<std::ptrdiff_t>(k));
    }
    return stands;
}

bool ReducedFactor::enter_basis(Index k, std::span<const double> entry) {
    const std::size_t n = labels_.size();
    if (k < 0 || at(k) >= n) {
        throw std::invalid_argument(fmt::format("reduced factor: position {} of {}", k, n));
    }
    check_size(entry.size(), n, "the row of the basis label that leaves");
    work_.resize(5 * n);
    if (stands_ && n > 1) {
        const FpEnvGuard guard;
        stands_ = enter_body(r_, n, at(k), entry, work_);
    }
    labels_.erase(labels_.begin() + static_cast<std::ptrdiff_t>(k));
    updated_ = true;
    if (labels_.empty()) {
        clear();
    }
    return stands_;
}

bool exchange_label(ReducedFactor &factor, KeptBound &kept, Index k,
                    std::span<const double> entry) {
    if (kept.lambda.defined) {
        check_size(kept.unit.size(), at(factor.size()), "the units");
    }
    if (k != -1) {
        const bool stands = factor.enter_basis(k, entry);
        if (kept.lambda.defined) {
            kept.unit.erase(kept.unit.begin() + static_cast<std::ptrdiff_t>(k));
        }
        return stands;
    }
    check_size(entry.size(), at(factor.size()), "the row of the basis label that leaves");
    if (std::all_of(entry.begin(), entry.end(), [](double v) { return v == 0.0; })) {
        factor.keep_over_exchange();
    } else {
        kept = {};
        factor.lose();
    }
    return factor.stands();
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
