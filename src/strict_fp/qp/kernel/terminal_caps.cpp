// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// terminal_caps.cpp -- detail/qp/kernel/terminal_caps.h. A strict floating-point translation unit:
// each operation is one IEEE operation, in the written order.
//
// Two things that the proof of the statement in the header takes as given are kept here:
//   (1) in every comparison the left side is rounded up and the right side down;
//   (2) `floor` bounds the error of the w_j that is computed in double.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <vector>

#include <fmt/format.h>

#include <hven/detail/qp/kernel/terminal_caps.h>
#include <hven/detail/qp/walk/exact_sum.h>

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

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kComplementarityFactor = 100.0;

std::size_t at(Index i) { return static_cast<std::size_t>(i); }

void check_size(std::size_t size, std::size_t expected, const char *what) {
    if (size != expected) {
        throw std::invalid_argument(
            fmt::format("terminal caps: {} has {} entries, expected {}", what, size, expected));
    }
}

void check_point(const TerminalPoint &p, std::span<double> y, std::span<double> z) {
    const std::size_t n = p.x.size();
    const std::size_t m = p.rows.exponent.size();
    check_size(at(p.hessian.n), n, "H");
    check_size(p.cost.size(), n, "c");
    check_size(p.lower.size(), n, "the lower bounds");
    check_size(p.upper.size(), n, "the upper bounds");
    check_size(p.standing.size(), n + m, "the standing");
    check_size(p.price.size(), m, "pi");
    check_size(p.side_lower.size(), m, "the lower sides of the multipliers");
    check_size(p.side_upper.size(), m, "the upper sides of the multipliers");
    check_size(at(p.columns.rows), m, "a column");
    check_size(p.columns.start.size(), n + 1, "the start of the columns");
    check_size(y.size(), m, "y");
    check_size(z.size(), n, "z");
    if (p.columns.start.front() != 0) {
        throw std::invalid_argument("terminal caps: the columns do not start at 0");
    }
    for (std::size_t j = 0; j < n; ++j) {
        if (p.columns.start[j + 1] < p.columns.start[j]) {
            throw std::invalid_argument(
                fmt::format("terminal caps: the start of column {} is decreasing", j));
        }
    }
    check_size(p.columns.row.size(), at(p.columns.start.back()), "the row indices");
    check_size(p.columns.value.size(), p.columns.row.size(), "the matrix");
    for (const Index i : p.columns.row) {
        if (i < 0 || at(i) >= m) {
            throw std::invalid_argument(fmt::format("terminal caps: row {} of {}", i, m));
        }
    }
    const ScaledRows &rows = p.rows;
    check_size(rows.start.size(), m + 1, "the start of the rows");
    if (rows.start.front() != 0) {
        throw std::invalid_argument("terminal caps: the rows do not start at 0");
    }
    for (std::size_t i = 0; i < m; ++i) {
        if (rows.start[i + 1] < rows.start[i]) {
            throw std::invalid_argument(
                fmt::format("terminal caps: the start of row {} is decreasing", i));
        }
    }
    // The other sizes of `rows` are checked by rows_within_tolerance().
    for (const std::int64_t j : rows.column) {
        if (j < 0 || static_cast<std::size_t>(j) >= n) {
            throw std::invalid_argument(fmt::format("terminal caps: column {} of {}", j, n));
        }
    }
}

void check_square(const SymCsrView &h) {
    bool ordered = h.n >= 0 && (h.n == 0 || (h.outer != nullptr && h.outer[0] == 0));
    for (Index j = 0; ordered && j < h.n; ++j) {
        ordered = h.outer[j] <= h.outer[j + 1];
    }
    if (!ordered || (h.n > 0 && h.outer[h.n] > 0 && (h.inner == nullptr || h.values == nullptr))) {
        throw std::invalid_argument("terminal caps: malformed H");
    }
}

bool working(Standing s) { return s == Standing::kAtLower || s == Standing::kAtUpper; }

struct Defect {
    PointDefect what = PointDefect::kNone;
    Index label = -1;
};

HVEN_CERT_NOINLINE Defect defect_body(const TerminalPoint &p) {
    const std::size_t n = p.x.size();
    for (std::size_t l = 0; l < p.standing.size(); ++l) {
        const Standing s = p.standing[l];
        const bool column = l < n;
        const double low = column ? p.lower[l] : p.side_lower[l - n];
        const double high = column ? p.upper[l] : p.side_upper[l - n];
        const double side = s == Standing::kAtLower ? low : high;
        const auto label = static_cast<Index>(l);
        if (column) {
            const double x = p.x[l];
            if (!std::isfinite(x)) {
                return {PointDefect::kNotFinite, label};
            }
            if (!(low <= x && x <= high)) {
                return {PointDefect::kOutsideBox, label};
            }
            if (working(s) && x != side) {
                return {PointDefect::kOffItsSide, label};
            }
        } else if (working(s) && !std::isfinite(side)) {
            return {PointDefect::kNoSide, label};
        }
        if (column && (s == Standing::kSuperbasic || s == Standing::kTemporary) && low == high) {
            return {PointDefect::kFixedAndFree, label};
        }
    }
    return {};
}

// The parts of v above and below 0. A NaN stays one.
double above(double v) { return v <= 0.0 ? 0.0 : v; }
double below(double v) { return v >= 0.0 ? 0.0 : -v; }

// The part of a multiplier that is against the sign of a label's standing.
double wrong_part(Standing s, bool fixed, double v) {
    if (s == Standing::kTemporary) {
        return std::fabs(v);
    }
    if (!working(s) || fixed) {
        return 0.0;
    }
    return s == Standing::kAtLower ? below(v) : above(v);
}

// The largest one, the first of equal ones; a NaN is larger than every number.
void see(double &largest, Index &label, double part, Index of) {
    if (part > largest || (std::isnan(part) && !std::isnan(largest))) {
        largest = part;
        label = of;
    }
}

// What could not be formed is no small number.
double or_infinite(double size) { return std::isnan(size) ? kInf : size; }

// An upper bound of size / divisor. 0 stays 0.
double quotient_up(double size, double divisor) {
    return size == 0.0 && divisor > 0.0 ? 0.0 : or_infinite(div_up(size, divisor));
}

void see_weak(TerminalCaps &out, Standing s, bool fixed, double v) {
    out.weak_sides += working(s) && !fixed && std::fabs(v) <= out.tolerance ? 1 : 0;
}

bool fixed_row(const TerminalPoint &p, std::size_t i) { return p.side_lower[i] == p.side_upper[i]; }

HVEN_CERT_NOINLINE void read_rows_body(const RowTest &test, std::span<const int> exponent,
                                       RowReading &out) {
    out.holds = test.passed;
    out.failed_rows = test.failed;
    out.row = test.row;
    out.violation_absolute = test.violation;
    out.limit_absolute = test.limit;
    out.over_limit = test.worst;
    out.violation_of_scaled_row = test.violation;
    if (test.row >= 0) {
        const int e = exponent[static_cast<std::size_t>(test.row)];
        const double v = std::scalbn(test.violation, e);
        out.violation_of_scaled_row = std::scalbn(v, -e) < test.violation ? succ(v) : v;
    }
    out.formed = !std::isnan(test.violation) && !std::isnan(test.limit);
    out.violation_absolute = or_infinite(out.violation_absolute);
    out.violation_of_scaled_row = or_infinite(out.violation_of_scaled_row);
}

// t = tau *dn s, so t /dn tau is below s; and s is at least 1.
HVEN_CERT_NOINLINE double scale_body(double t, double tau) {
    return tau > 0.0 && std::isfinite(t) ? std::max(1.0, div_dn(t, tau)) : kNaN;
}

// The steps (i) to (iii) and their part of test 2. Returns the first row whose y is not finite, -1
// if there is none.
HVEN_CERT_NOINLINE Index rows_body(const TerminalPoint &p, std::span<double> y,
                                   std::span<const double> row_max, TerminalCaps &out) {
    const std::size_t n = p.x.size();
    Index bad = -1;
    out.sign.size = 0.0;
    out.wrong_signed.rows = 0.0;
    for (std::size_t i = 0; i < y.size(); ++i) {
        const Standing s = p.standing[n + i];
        const bool fixed = fixed_row(p, i);
        // One operation: the power of two alone can be infinite where the result is not.
        y[i] = working(s) || s == Standing::kTemporary ? std::scalbn(p.price[i], p.rows.exponent[i])
                                                       : 0.0;
        if (!std::isfinite(y[i]) && bad < 0) {
            bad = static_cast<Index>(i);
        }
        const double part = wrong_part(s, fixed, y[i]);
        see(out.sign.size, out.sign.label, part, static_cast<Index>(n + i));
        if (part > 0.0 && part <= out.tolerance) {
            y[i] = 0.0;
            ++out.zeroed;
        } else if (part != 0.0) {
            see(out.wrong_signed.rows, out.wrong_signed.row,
                mul_up(part, std::max(1.0, row_max[i])), static_cast<Index>(i));
        }
        see_weak(out, s, fixed, y[i]);
    }
    return bad;
}

// Of the caller's matrix: the entry was multiplied by a power of two, so this is exact.
double callers_entry(const TerminalPoint &p, std::size_t t) {
    return std::scalbn(p.columns.value[t], -p.rows.exponent[at(p.columns.row[t])]);
}

// The caller's matrix, with the largest magnitude of each row.
HVEN_CERT_NOINLINE void unscale_body(const TerminalPoint &p, std::span<double> value,
                                     std::span<double> row_max) {
    for (std::size_t t = 0; t < value.size(); ++t) {
        const std::size_t i = at(p.columns.row[t]);
        value[t] = callers_entry(p, t);
        row_max[i] = std::max(row_max[i], std::fabs(value[t]));
    }
}

// An exact sum: rounded to nearest, and the smallest interval of doubles that holds it.
struct Enclosure {
    double lo;
    double value;
    double hi;
};
// The sum is less by `value` afterwards if that is finite.
Enclosure enclose(ExactAccumulator &sum) {
    const double v = sum.value();
    if (!std::isfinite(v)) {
        return {v, v, v};
    }
    sum.add_product({v}, true); // what the rounding left out
    const ExactSign rest = sum.sign();
    return {rest == ExactSign::kNegative ? pred(v) : v, v,
            rest == ExactSign::kPositive ? succ(v) : v};
}

Enclosed finite_ends(double lo, double hi) {
    return std::isfinite(lo) && std::isfinite(hi) ? Enclosed{lo, hi} : Enclosed{};
}

// x'Hx, and then 2 q(x) = 2 c'x + x'Hx in the same sum.
HVEN_CERT_NOINLINE void objective_body(const TerminalPoint &p, TerminalCaps &out) {
    ExactAccumulator sum; // refuses what is not finite, also beside a 0
    for (Index j = 0; j < p.hessian.n; ++j) {
        for (Index t = p.hessian.outer[j]; t < p.hessian.outer[j + 1]; ++t) {
            sum.add_product({p.x[at(j)], p.hessian.values[t], p.x[at(p.hessian.inner[t])]});
        }
    }
    const Enclosure curvature = enclose(sum);
    out.curvature = finite_ends(curvature.lo, curvature.hi);
    if (std::isfinite(curvature.value)) {
        sum.add_product({curvature.value});
    }
    for (std::size_t j = 0; j < p.x.size(); ++j) {
        sum.add_product({2.0, p.cost[j], p.x[j]});
    }
    const Enclosure twice = enclose(sum);
    // Half of a double is one, unless it is subnormal: then the next one outward.
    const double lo = 0.5 * twice.lo;
    const double hi = 0.5 * twice.hi;
    out.objective =
        finite_ends(2.0 * lo > twice.lo ? pred(lo) : lo, 2.0 * hi < twice.hi ? succ(hi) : hi);
}

Enclosure exact_price(const TerminalPoint &p, const SparseColumns &a, std::span<const double> y,
                      std::size_t j, ExactAccumulator &sum) {
    sum.clear();
    sum.add_product({p.cost[j]});
    for (Index t = p.hessian.outer[j]; t < p.hessian.outer[j + 1]; ++t) {
        sum.add_product({p.hessian.values[t], p.x[at(p.hessian.inner[t])]});
    }
    for (Index t = a.start[j]; t < a.start[j + 1]; ++t) {
        sum.add_product({a.value[at(t)], y[at(a.row[at(t)])]}, true);
    }
    return enclose(sum);
}

// The part of w that no multiplier of a bound can take, for w in [lo, hi]: an upper bound.
double left_over(Standing s, bool fixed, double lo, double hi) {
    if (!working(s)) {
        return std::max(std::fabs(lo), std::fabs(hi));
    }
    if (fixed) {
        return 0.0;
    }
    return s == Standing::kAtLower ? below(lo) : above(hi);
}

// The step (iv) with test 3 and the rest of test 2. `w` holds the values in double. Returns the
// first column whose z is not finite, -1 if there is none.
HVEN_CERT_NOINLINE Index columns_body(const TerminalPoint &p, const SparseColumns &a,
                                      std::span<const double> gradient,
                                      std::span<const double> gradient_error,
                                      std::span<const double> y, std::span<const double> w,
                                      std::span<double> z, TerminalCaps &out) {
    ExactAccumulator sum;
    Index bad = -1;
    double worst = 0.0;
    Index unused = -1;
    StationarityReading &cap = out.stationarity;
    cap.holds = std::isfinite(out.tolerance);
    cap.largest = 0.0;
    out.wrong_signed.bounds = 0.0;
    for (std::size_t j = 0; j < z.size(); ++j) {
        const Standing s = p.standing[j];
        const bool fixed = p.lower[j] == p.upper[j];
        const auto label = static_cast<Index>(j);
        // (2): the error of the gradient, H x included, and that of the sum with the returned y.
        const double floor = multiplier_rounding_bound(a, label, gradient[j], gradient_error[j], y);
        const bool exact = !(floor <= out.tolerance);
        Enclosure e{w[j], w[j], w[j]};
        if (exact) {
            e = exact_price(p, a, y, j, sum);
            ++out.exact_columns;
        }
        const double rho = left_over(s, fixed, e.lo, e.hi);
        // (1): rho + floor up, t + floor down; an exact rho is rounded up already.
        // Nothing is left over in a fixed column, whatever its w is.
        const double size = exact || (working(s) && fixed) ? rho : add_up(rho, floor);
        const double limit = exact ? out.tolerance : add_dn(out.tolerance, floor);
        const bool holds = size <= limit;
        see(cap.largest, unused, size, label);
        if (cap.label < 0 || (cap.holds && !holds) || (cap.holds == holds && size > worst)) {
            worst = size;
            cap.rho = rho;
            cap.floor = floor;
            cap.exact = exact;
            cap.label = label;
        }
        cap.holds = cap.holds && holds;

        z[j] = working(s) || fixed ? e.value : 0.0;
        if (!std::isfinite(z[j]) && bad < 0) {
            bad = label;
        }
        const double part = wrong_part(s, fixed, z[j]); // 0 for a temporary, whose z is 0
        see(out.wrong_signed.bounds, out.wrong_signed.column, part, label);
        see(out.sign.size, out.sign.label, s == Standing::kTemporary ? rho : part, label);
        see_weak(out, s, fixed, z[j]);
    }
    cap.limit = 2.0 * out.tolerance;
    cap.formed = !std::isnan(cap.largest) && !std::isnan(cap.limit);
    cap.largest = or_infinite(cap.largest);
    cap.relative = quotient_up(cap.largest, out.scale);
    out.sign.limit = out.tolerance;
    out.sign.formed = !std::isnan(out.sign.size) && !std::isnan(out.sign.limit);
    // (1): nothing is rounded in the parts of y and z; that of a temporary is an exact rho or w_j.
    out.sign.size = or_infinite(out.sign.size);
    out.sign.holds = std::isfinite(out.tolerance) && out.sign.size <= out.sign.limit;
    out.sign.relative = quotient_up(out.sign.size, out.scale);
    return bad;
}

// ---- the tests by column ----

using Dropped = CapsWork::Dropped;

// Step (a). `lost` receives |y_i| of what is set to 0. Returns the first row whose y is not finite,
// -1 if there is none.
HVEN_CERT_NOINLINE Index signs_body(const TerminalPoint &p, std::span<double> y,
                                    std::span<Dropped> why, std::span<double> lost,
                                    TerminalCaps &out) {
    const std::size_t n = p.x.size();
    Index bad = -1;
    out.sign.size = 0.0;
    for (std::size_t i = 0; i < y.size(); ++i) {
        const Standing s = p.standing[n + i];
        y[i] = s == Standing::kBasic ? 0.0 : std::scalbn(p.price[i], p.rows.exponent[i]);
        if (!std::isfinite(y[i])) {
            bad = bad < 0 ? static_cast<Index>(i) : bad;
            continue;
        }
        const bool right = fixed_row(p, i) || (s == Standing::kAtLower && y[i] >= 0.0) ||
                           (s == Standing::kAtUpper && y[i] <= 0.0);
        if (!right && y[i] != 0.0) {
            why[i] = Dropped::kSign;
            lost[i] = std::fabs(y[i]);
            y[i] = 0.0;
            ++out.by_column.rows_wrong_sign;
            see(out.sign.size, out.sign.label, lost[i], static_cast<Index>(n + i));
        }
    }
    out.sign.formed = true;
    return bad;
}

// Step (b).
HVEN_CERT_NOINLINE void drop_body(std::span<const std::uint8_t> off,
                                  std::span<const double> distance, std::span<double> y,
                                  std::span<Dropped> why, std::span<double> lost,
                                  TerminalCaps &out) {
    double sum = 0.0;
    for (std::size_t i = 0; i < y.size(); ++i) {
        if (off[i] != 0) {
            why[i] = Dropped::kDistance;
            lost[i] = std::fabs(y[i]);
            y[i] = 0.0;
            ++out.by_column.rows_off_side;
        } else if (y[i] != 0.0) {
            sum = add_up(sum, mul_up(std::fabs(y[i]), distance[i]));
        }
    }
    out.complementarity.size = or_infinite(sum);
    out.complementarity.formed = !std::isnan(sum);
    out.wrong_signed.rows = 0.0;
}

// Gives the rows that step (b) has dropped their multipliers back.
HVEN_CERT_NOINLINE void put_back_body(const TerminalPoint &p, std::span<const Dropped> why,
                                      std::span<double> y) {
    for (std::size_t i = 0; i < y.size(); ++i) {
        if (why[i] == Dropped::kDistance) {
            y[i] = std::scalbn(p.price[i], p.rows.exponent[i]);
        }
    }
}

// What the rows that were dropped for one reason had in one column, and the one with the most.
struct Lost {
    double sum = 0.0;
    double most = 0.0;
    Index row = -1;
};
HVEN_CERT_NOINLINE Lost share_body(const SparseColumns &a, Index j, std::span<const Dropped> why,
                                   std::span<const double> lost, Dropped reason) {
    Lost out;
    for (Index t = a.start[at(j)]; t < a.start[at(j) + 1]; ++t) {
        const Index i = a.row[at(t)];
        if (why[at(i)] == reason) {
            const double part = mul_up(std::fabs(a.value[at(t)]), lost[at(i)]);
            out.sum = add_up(out.sum, part);
            see(out.most, out.row, part, i);
        }
    }
    return out;
}

// The test of every column. `over` is by how much the worst one is beyond its limit, a NaN if it
// has none. `weak` is 1 for each row and becomes 0 where its multiplier is no small one in some
// column.
// Returns the first column whose z is not finite, -1 if there is none.
HVEN_CERT_NOINLINE Index each_column_body(const TerminalPoint &p, const SparseColumns &a,
                                          std::span<const double> gradient,
                                          std::span<const double> gradient_error,
                                          std::span<const double> y, std::span<const double> w,
                                          std::span<double> z, std::span<std::uint8_t> weak,
                                          double &over, TerminalCaps &out) {
    ExactAccumulator sum;
    Index bad = -1;
    double worst = 0.0;
    Index unused = -1;
    StationarityReading &cap = out.stationarity;
    ColumnTests &tests = out.by_column;
    cap.holds = true;
    cap.formed = true;
    cap.largest = 0.0;
    cap.relative = 0.0;
    out.wrong_signed.bounds = 0.0;
    for (std::size_t j = 0; j < z.size(); ++j) {
        const Standing s = p.standing[j];
        const bool fixed = p.lower[j] == p.upper[j];
        const auto label = static_cast<Index>(j);
        const ColumnLimit l = column_limit_at_end(a, label, gradient[j], gradient_error[j], y,
                                                  p.optimality_tolerance);
        const double limit = end_limit(l);
        // The bound of the rounding counts against the point. Exact also without a limit.
        // A z_j that is returned is wrong by no more than m_j, or it is the nearest double.
        const bool returned = working(s) || fixed;
        const bool exact = !(add_up(left_over(s, fixed, w[j], w[j]), l.rounding) <= limit) ||
                           (returned && !(l.rounding <= l.unit));
        Enclosure e{w[j], w[j], w[j]};
        if (exact) {
            e = exact_price(p, a, y, j, sum);
            ++out.exact_columns;
        }
        z[j] = returned ? e.value : 0.0;
        if (!std::isfinite(z[j]) && bad < 0) {
            bad = label;
        }
        see(out.wrong_signed.bounds, out.wrong_signed.column, wrong_part(s, fixed, z[j]), label);
        out.weak_sides += working(s) && !fixed && std::fabs(z[j]) <= limit ? 1 : 0;
        for (Index t = a.start[j]; t < a.start[j + 1]; ++t) {
            const std::size_t i = at(a.row[at(t)]);
            const double entry = std::fabs(a.value[at(t)]);
            if (!(mul_up(entry, std::fabs(y[i])) <= limit)) {
                weak[i] = 0;
            }
        }
        if (fixed) {
            continue; // one of its two sides takes whatever is left
        }

        const double rho = left_over(s, fixed, e.lo, e.hi);
        const bool holds = rho <= limit;
        if (!holds) {
            ++tests.failed;
            tests.beyond_exact_limit += rho <= kept_limit(l) ? 1 : 0;
        }
        see(cap.largest, unused, rho, label);
        const double quotient = quotient_up(rho, l.unit);
        see(tests.largest_quotient, tests.quotient_column, quotient, label);
        if (cap.label < 0 || (cap.holds && !holds) || (cap.holds == holds && quotient > worst)) {
            worst = quotient;
            over = l.formed ? sub_dn(rho, limit) : kNaN;
            cap.relative = quotient;
            cap.rho = rho;
            cap.floor = l.rounding;
            cap.exact = exact;
            cap.label = label;
        }
        cap.holds = cap.holds && holds;
    }
    cap.formed = !std::isnan(cap.largest);
    cap.largest = or_infinite(cap.largest);
    for (std::size_t i = 0; i < weak.size(); ++i) {
        const Standing s = p.standing[z.size() + i];
        const bool fixed = fixed_row(p, i);
        out.weak_sides += working(s) && !fixed && weak[i] != 0 ? 1 : 0;
    }
    return bad;
}

// `mark`, by label: 1 for a label that is weakly held, empty columns among them.
HVEN_CERT_NOINLINE void weakly_held_body(const TerminalPoint &p, std::span<const double> gradient,
                                         std::span<const double> gradient_error,
                                         std::span<const double> y, std::span<const double> z,
                                         std::span<std::uint8_t> mark) {
    const std::size_t n = z.size();
    for (std::size_t l = 0; l < mark.size(); ++l) {
        const bool fixed = l < n ? p.lower[l] == p.upper[l] : fixed_row(p, l - n);
        const Standing s = p.standing[l];
        mark[l] = !fixed && (working(s) || s == Standing::kTemporary) ? 1 : 0;
    }
    // Whether the side of l holds it with this multiplier, whose size is taken as given.
    const auto holds = [&](std::size_t l, double multiplier, double size, double limit) {
        return working(p.standing[l]) && wrong_part(p.standing[l], false, multiplier) == 0.0 &&
               size > limit;
    };
    for (std::size_t j = 0; j < n; ++j) {
        if (p.lower[j] == p.upper[j]) {
            continue; // no direction has a part along it, so no row is needed there
        }
        const double limit = weak_limit(gradient[j], gradient_error[j], p.optimality_tolerance);
        if (holds(j, z[j], std::fabs(z[j]), limit)) {
            mark[j] = 0;
        }
        for (Index t = p.columns.start[j]; t < p.columns.start[j + 1]; ++t) {
            const std::size_t i = at(p.columns.row[at(t)]);
            const double entry = std::fabs(callers_entry(p, at(t)));
            if (holds(n + i, y[i], mul_dn(entry, std::fabs(y[i])), limit)) {
                mark[n + i] = 0;
            }
        }
    }
}

// Which of the tests 2 to 4 a column that fails is counted for. It is by `over` beyond its limit, a
// NaN if it has none, and then no share explains it.
HVEN_CERT_NOINLINE void reason_body(const Lost &by_sign, const Lost &by_distance, double over,
                                    std::span<const double> lost, Index first_slack,
                                    TerminalCaps &out) {
    const bool some = by_sign.row >= 0 || by_distance.row >= 0;
    if (!some || !(add_up(by_sign.sum, by_distance.sum) >= over)) {
        return;
    }
    out.stationarity.holds = true;
    if (by_sign.sum >= by_distance.sum) {
        out.sign.holds = false;
        out.sign.size = lost[at(by_sign.row)];
        out.sign.label = first_slack + by_sign.row;
    } else {
        out.complementarity.holds = false;
    }
}

// The side that each multiplier weights, 0 for one that is 0 or weights a side that is not there.
HVEN_CERT_NOINLINE void sides_body(const TerminalPoint &p, std::span<const double> y,
                                   std::span<double> side, std::span<std::uint8_t> wanted) {
    for (std::size_t i = 0; i < y.size(); ++i) {
        const double r = y[i] > 0.0 ? p.side_lower[i] : p.side_upper[i];
        wanted[i] = y[i] != 0.0 && std::isfinite(r) ? 1 : 0;
        side[i] = wanted[i] != 0 ? r : 0.0;
    }
}

// `distance` is rounded to nearest, on the scaled rows.
HVEN_CERT_NOINLINE void complementarity_body(const TerminalPoint &p, std::span<const double> y,
                                             std::span<const std::uint8_t> wanted,
                                             std::span<const double> distance, TerminalCaps &out) {
    double sum = 0.0;
    for (std::size_t i = 0; i < y.size(); ++i) {
        if (wanted[i] != 0) {
            // (1), the left side. One double up on the scaled row covers the rounding of the
            // distance, before a power of two can enlarge that of a subnormal one; one more covers
            // a subnormal result.
            const double r = succ(std::scalbn(succ(std::fabs(distance[i])), -p.rows.exponent[i]));
            sum = add_up(sum, mul_up(std::fabs(y[i]), r));
        } else if (y[i] != 0.0) {
            sum = kInf;
        }
    }
    CapReading &cap = out.complementarity;
    cap.size = sum;
    if (out.objective.formed()) {
        // (1), the right side. The end nearer to 0 is a lower bound of |q(x)|; it is below 0 if 0
        // is inside.
        const double scale = std::max(1.0, std::max(out.objective.lo, -out.objective.hi));
        cap.limit = mul_dn(mul_dn(kComplementarityFactor, p.feasibility_tolerance), scale);
        cap.relative = quotient_up(sum, scale);
    }
    cap.formed = !std::isnan(cap.size) && !std::isnan(cap.limit);
    cap.size = or_infinite(cap.size);
    cap.holds = cap.size <= cap.limit; // no if there is no limit
}

HVEN_CERT_NOINLINE bool diagonal_body(const SymCsrView &h) {
    for (Index j = 0; j < h.n; ++j) {
        for (Index t = h.outer[j]; t < h.outer[j + 1]; ++t) {
            const double v = h.values[t];
            const bool passes = h.inner[t] == j ? std::isfinite(v) && v >= 0.0 : v == 0.0;
            if (!passes) {
                return false;
            }
        }
    }
    return true;
}

HVEN_CERT_NOINLINE SecondOrder order_body(const SecondOrderEvidence &e) {
    if (e.convex) {
        return SecondOrder::kConvex;
    }
    if (e.declared) {
        return SecondOrder::kDeclared;
    }
    const bool reduced = e.reduced_positive_definite && !e.temporary_left;
    const bool proven = e.reduced_sigma_class == EvidenceClass::kCertified && e.reduced_sigma > 0.0;
    if (reduced && proven && !e.weakly_active && e.basis == EvidenceClass::kCertified &&
        e.sigma_certified >= kCertifiedBasisSigma) {
        return SecondOrder::kCertified;
    }
    return e.joint_labels >= 0 && e.joint_pivots == e.joint_labels ? SecondOrder::kIndicated
                                                                   : SecondOrder::kUnverified;
}

// The gradient of the objective with its error bound. Without values in double every column is
// summed exactly.
void read_gradient(const TerminalPoint &p, std::span<double> gradient, std::span<double> error) {
    if (!gradient_with_bound(p.hessian, p.cost, p.x, gradient, error)) {
        std::fill(gradient.begin(), gradient.end(), kNaN);
        std::fill(error.begin(), error.end(), kInf);
    }
}

// The outcome without multipliers, for the label whose multiplier is not finite.
TerminalCaps without(TerminalCaps out, Index label, std::span<double> y, std::span<double> z) {
    std::fill(y.begin(), y.end(), 0.0);
    std::fill(z.begin(), z.end(), 0.0);
    out.outcome = CapsOutcome::kNonfiniteMultiplier;
    out.label = label;
    return out;
}

// The vector as a new one of this length would be.
template <class T> std::vector<T> &anew(std::vector<T> &v, std::size_t size, T value = {}) {
    v.assign(size, value);
    return v;
}

// The tests by column. `out` holds what needs x only, `work.value` the caller's matrix.
TerminalCaps read_by_column(const TerminalPoint &p, std::span<double> y, std::span<double> z,
                            TerminalCaps out, CapsWork &work) {
    const std::size_t n = p.x.size();
    const std::size_t m = y.size();
    const TerminalCaps without_multipliers = out;
    const SparseColumns a{p.columns.rows, p.columns.start, p.columns.row, work.value};
    auto &gradient = anew(work.gradient, n + m); // by label; that of a slack is 0
    auto &gradient_error = anew(work.gradient_error, n);
    auto &w = anew(work.w, n + m);
    auto &distance = anew(work.distance, m);
    auto &lost = anew(work.lost, m);
    auto &why = anew(work.why, m, Dropped::kNo);
    auto &off = anew(work.off, m);
    auto &beyond_rounding = anew(work.beyond_rounding, m);
    auto &weak = anew(work.weak, m, std::uint8_t{1});

    Index bad = -1;
    {
        const FpEnvGuard guard;
        bad = signs_body(p, y, why, lost, out);
    }
    if (bad >= 0) {
        return without(without_multipliers, bad + static_cast<Index>(n), y, z);
    }
    const TerminalCaps after_signs = out;
    const ScaledRows sides{p.rows.start, p.rows.column, p.rows.value,
                           p.side_lower, p.side_upper,  p.rows.exponent};
    rows_off_side(sides, p.x, p.feasibility_tolerance, y, off, beyond_rounding, distance);
    {
        const FpEnvGuard guard;
        drop_body(off, distance, y, why, lost, out);
    }
    // Now that y is what it stays.
    read_gradient(p, std::span<double>(gradient).first(n), gradient_error);
    multipliers(a, gradient, y, w);
    {
        const FpEnvGuard guard;
        double over = kNaN;
        bad = each_column_body(p, a, gradient, gradient_error, y, w, z, weak, over, out);
        if (bad < 0) {
            out.sign.holds = true;
            out.complementarity.holds = true;
            if (!out.stationarity.holds) {
                const Index worst = out.stationarity.label;
                reason_body(share_body(a, worst, why, lost, Dropped::kSign),
                            share_body(a, worst, why, lost, Dropped::kDistance), over, lost,
                            static_cast<Index>(n), out);
            }
        }
    }
    if (bad >= 0) {
        return without(without_multipliers, bad, y, z);
    }
    // The second reading: the multipliers of (b) are put back where the rounding of the rows can
    // explain every distance and every miss that there is. Not where the point has passed.
    const bool passed =
        out.rows.holds && out.stationarity.holds && out.sign.holds && out.complementarity.holds;
    if (out.by_column.rows_off_side > 0 && !passed &&
        std::find(beyond_rounding.begin(), beyond_rounding.end(), 1) == beyond_rounding.end() &&
        rows_within_tolerance(p.rows, p.x, p.feasibility_tolerance).beyond_rounding == 0) {
        std::vector<double> with_y(y.begin(), y.end());
        std::vector<double> with_z(n);
        const std::vector<std::uint8_t> none(m, 0);
        TerminalCaps second = after_signs;
        {
            const FpEnvGuard guard;
            put_back_body(p, why, with_y);
            drop_body(none, distance, with_y, why, lost, second); // the sum over all that hold
        }
        multipliers(a, gradient, with_y, w);
        std::fill(weak.begin(), weak.end(), 1);
        const FpEnvGuard guard;
        double over = kNaN;
        const Index unformed =
            each_column_body(p, a, gradient, gradient_error, with_y, w, with_z, weak, over, second);
        if (unformed < 0 && second.stationarity.holds) {
            second.by_column.rows_off_side = out.by_column.rows_off_side;
            second.by_column.off_side_by_rounding = out.rows.holds;
            second.sign.holds = true;
            // The word stays: with every row met the distances are still a failed test.
            second.complementarity.holds = !out.rows.holds;
            std::copy(with_y.begin(), with_y.end(), y.begin());
            std::copy(with_z.begin(), with_z.end(), z.begin());
            out = second;
        }
    }
    out.outcome = CapsOutcome::kFailed; // until none is in the set
    return out;
}

// Everything but the set of the failed tests.
TerminalCaps read_all(const TerminalPoint &p, std::span<double> y, std::span<double> z,
                      CapsWork &work) {
    const std::size_t n = p.x.size();
    const std::size_t m = y.size();
    TerminalCaps out;
    // No work array is made under a guard.
    auto &value = anew(work.value, p.columns.value.size());
    auto &row_max = anew(work.row_max, m);

    Defect defect;
    {
        const FpEnvGuard guard;
        defect = defect_body(p);
    }
    if (defect.what != PointDefect::kNone) {
        out.outcome = CapsOutcome::kNotAnEnd;
        out.defect = defect.what;
        out.label = defect.label;
        return out;
    }

    // What needs x only.
    const RowTest rows = rows_within_tolerance(p.rows, p.x, p.feasibility_tolerance).test;
    if (!scaled_tolerance(p.hessian, p.cost, p.x, p.dual_tolerance, out.tolerance)) {
        out.tolerance = kNaN;
    }
    {
        const FpEnvGuard guard;
        read_rows_body(rows, p.rows.exponent, out.rows);
        out.scale = scale_body(out.tolerance, p.dual_tolerance);
        objective_body(p, out);
    }
    const TerminalCaps without_multipliers = out;

    Index bad = -1;
    {
        const FpEnvGuard guard;
        unscale_body(p, value, row_max);
    }
    if (p.dual_rule != DualRule::kOneScale) {
        return read_by_column(p, y, z, out, work);
    }
    auto &gradient = anew(work.gradient, n + m); // by label; that of a slack is 0
    auto &gradient_error = anew(work.gradient_error, n);
    auto &w = anew(work.w, n + m);
    auto &side = anew(work.side, m);
    auto &distance = anew(work.distance, m);
    auto &mark = anew(work.mark, m);
    {
        const FpEnvGuard guard;
        bad = rows_body(p, y, row_max, out);
    }
    bad = bad < 0 ? bad : bad + static_cast<Index>(n);
    if (bad < 0) {
        const SparseColumns a{p.columns.rows, p.columns.start, p.columns.row, value};
        read_gradient(p, std::span<double>(gradient).first(n), gradient_error);
        multipliers(a, gradient, y, w);
        const FpEnvGuard guard;
        bad = columns_body(p, a, gradient, gradient_error, y, w, z, out);
    }
    if (bad >= 0) {
        return without(without_multipliers, bad, y, z);
    }
    {
        const FpEnvGuard guard;
        sides_body(p, y, side, mark);
    }
    exact_distances(p.rows, p.x, side, mark, distance);
    const FpEnvGuard guard;
    complementarity_body(p, y, mark, distance, out);
    out.outcome = CapsOutcome::kFailed; // until none is in the set
    return out;
}

} // namespace

bool empty_column(const SymCsrView &hessian, std::span<const double> cost, const SparseColumns &a,
                  Index j) {
    if (cost[at(j)] != 0.0) {
        return false;
    }
    for (Index t = hessian.outer[j]; t < hessian.outer[j + 1]; ++t) {
        if (hessian.values[t] != 0.0) {
            return false;
        }
    }
    for (Index t = a.start[at(j)]; t < a.start[at(j) + 1]; ++t) {
        if (a.value[at(t)] != 0.0) {
            return false;
        }
    }
    return true;
}

TerminalCaps read_terminal_caps(const TerminalPoint &p, std::span<double> y, std::span<double> z) {
    CapsWork work;
    return read_terminal_caps(p, y, z, work);
}

TerminalCaps read_terminal_caps(const TerminalPoint &p, std::span<double> y, std::span<double> z,
                                CapsWork &work) {
    check_point(p, y, z);
    std::fill(y.begin(), y.end(), 0.0);
    std::fill(z.begin(), z.end(), 0.0);
    TerminalCaps out;
    if (FpEnvGuard::supported()) {
        out = read_all(p, y, z, work);
    }
    const auto see_failed = [&](bool holds, Cap cap) {
        if (!holds) {
            out.failed.add(cap);
        }
    };
    see_failed(out.rows.holds, Cap::kRows);
    see_failed(out.sign.holds, Cap::kSign);
    see_failed(out.stationarity.holds, Cap::kStationarity);
    see_failed(out.complementarity.holds, Cap::kComplementarity);
    if (out.outcome == CapsOutcome::kFailed && out.failed.empty()) {
        out.outcome = CapsOutcome::kPassed;
    }
    return out;
}

void weakly_held(const TerminalPoint &p, std::span<const double> y, std::span<const double> z,
                 CapsWork &work, std::vector<Index> &labels) {
    const std::size_t n = z.size();
    auto &gradient = anew(work.gradient, n);
    auto &gradient_error = anew(work.gradient_error, n);
    auto &mark = anew(work.weak, n + y.size());
    read_gradient(p, gradient, gradient_error);
    {
        const FpEnvGuard guard;
        weakly_held_body(p, gradient, gradient_error, y, z, mark);
    }
    labels.clear();
    for (std::size_t l = 0; l < mark.size(); ++l) {
        const auto label = static_cast<Index>(l);
        if (mark[l] != 0 && !(l < n && empty_column(p.hessian, p.cost, p.columns, label))) {
            labels.push_back(label);
        }
    }
}

bool convex_by_entries(SymCsrView h) {
    check_square(h);
    if (!FpEnvGuard::supported()) {
        return false;
    }
    const FpEnvGuard guard;
    return diagonal_body(h);
}

SecondOrder second_order(const SecondOrderEvidence &evidence) {
    const FpEnvGuard guard;
    return order_body(evidence);
}

} // namespace hven::detail::cert
