// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// kernel_arithmetic.cpp -- detail/qp/kernel/kernel_arithmetic.h. A strict floating-point
// translation unit: each operation is one IEEE operation, in the written order.

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>

#include <fmt/format.h>

#include <hven/detail/qp/kernel/kernel_arithmetic.h>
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

constexpr int kLowestBit = -1074;
constexpr int kHighestBit = 1023;
constexpr double kDriftShare = 0x1p-8; // of the end point's tolerance: what a move may change a row

void check_size(std::size_t size, std::size_t expected, const char *what) {
    if (size != expected) {
        throw std::invalid_argument(
            fmt::format("kernel arithmetic: {} has {} entries, expected {}", what, size, expected));
    }
}

void check_rows(const ScaledRows &rows) {
    const std::size_t m = rows.exponent.size();
    check_size(rows.start.size(), m + 1, "start");
    check_size(rows.lower.size(), m, "the lower sides");
    check_size(rows.upper.size(), m, "the upper sides");
    check_size(rows.column.size(), static_cast<std::size_t>(rows.start[m]), "column");
    check_size(rows.value.size(), rows.column.size(), "value");
}

HVEN_CERT_NOINLINE PairOrder pair_body(double l, double u, double tolerance) {
    if (l <= u) {
        return PairOrder::kOrdered;
    }
    // TwoSum(l, -u): g + e = l - u exactly, unless g overflows.
    // If g is at least 2^1023, bb can overflow although g does not, and e is NaN. Such a pair
    // counts as crossed by more than the tolerance, also where it is not: that it is crossed is
    // true.
    const double b = -u;
    const double g = l + b;
    if (!std::isfinite(g)) {
        return PairOrder::kCrossed;
    }
    const double bb = g - l;
    const double e = (l - (g - bb)) + (b - bb);
    return g < tolerance || (g == tolerance && e <= 0.0) ? PairOrder::kNear : PairOrder::kCrossed;
}

HVEN_CERT_NOINLINE double snap_body(double l, double u) {
    // Halved first: the sum of the two bounds may overflow.
    const double half_l = 0.5 * l;
    const double half_u = 0.5 * u;
    return std::min(std::max(half_l + half_u, u), l);
}

// c + r rounded down, for finite c and r >= 0; infinite only with r. At least c: only a rounded sum
// above the exact one moves, and the next double below it is still at or above c.
double end_dn(double c, double r) {
    const double g = c + r;
    if (!std::isfinite(g)) {
        return std::isfinite(r) ? pred(g) : g;
    }
    const double b = g - c; // TwoSum: g + e = c + r exactly
    const double e = (c - (g - b)) + (r - b);
    // Not as e < 0 ? pred(g) : g. b can overflow although g does not, and only if g is above the
    // exact sum, since b = r - e and r does not overflow: then e is NaN.
    return e >= 0.0 ? g : pred(g);
}

HVEN_CERT_NOINLINE Window window_body(double centre, double l, double u, double radius) {
    const double c = std::min(std::max(centre, l), u);
    return {std::max(l, -end_dn(-c, radius)), std::min(u, end_dn(c, radius))};
}

// Exponents of the lowest and the highest set bit of a finite nonzero double.
struct Bits {
    int low;
    int top;
};
Bits bits_of(double v) {
    const auto raw = std::bit_cast<std::uint64_t>(v);
    const int biased = static_cast<int>((raw >> 52U) & 0x7ffU);
    std::uint64_t m = raw & 0xfffffffffffffU;
    m |= biased != 0 ? std::uint64_t{1} << 52U : 0U;
    const int unit = std::max(biased, 1) - 1075;
    return {unit + std::countr_zero(m), unit + static_cast<int>(std::bit_width(m)) - 1};
}

// The outward-rounded 2-norm of the row times 2^k.
double norm_hi(std::span<const double> entries, int k) {
    double sum = 0.0;
    Index count = 0;
    for (const double v : entries) {
        if (v != 0.0) {
            const double w = std::scalbn(v, k);
            sum += w * w;
            ++count;
        }
    }
    return nrm2_hi_from_sumsq(sum, count);
}

HVEN_CERT_NOINLINE RowPower scale_body(std::span<const double> entries,
                                       std::span<const double> sides) {
    int low = std::numeric_limits<int>::max();
    int top = std::numeric_limits<int>::min();
    const auto see = [&](double v) {
        if (v != 0.0 && std::isfinite(v)) {
            const Bits b = bits_of(v);
            low = std::min(low, b.low);
            top = std::max(top, b.top);
        }
    };
    for (const double v : entries) {
        see(v);
    }
    if (top == std::numeric_limits<int>::min()) {
        return {};
    }
    const int row_top = top;
    for (const double v : sides) {
        see(v);
    }
    const int k_lo = kLowestBit - low;
    const int k_hi = kHighestBit - top;

    // The norm of the row with its largest entry in [1, 2): no square overflows.
    double sum = 0.0;
    for (const double v : entries) {
        const double w = std::scalbn(v, -row_top);
        sum += w * w;
    }
    int e = 0;
    (void)std::frexp(std::sqrt(sum), &e);
    const int ideal = -row_top - e;

    int k = std::min(std::max(ideal, k_lo), k_hi);
    double norm = norm_hi(entries, k);
    if (!(norm <= 1.0) && k - 1 >= k_lo) {
        --k;
        norm = norm_hi(entries, k);
    }
    return {k, (k != ideal && k != ideal - 1) || !(norm <= 1.0)};
}

HVEN_CERT_NOINLINE void power_body(std::span<const double> in, int exponent,
                                   std::span<double> out) {
    for (std::size_t i = 0; i < in.size(); ++i) {
        out[i] = std::scalbn(in[i], exponent);
    }
}

HVEN_CERT_NOINLINE double slope_body(std::span<const double> change) {
    double sum = 0.0;
    for (const double c : change) {
        sum += c;
    }
    return sum;
}

HVEN_CERT_NOINLINE double end_tolerance_body(double ftol, double side, double norm1, double x_max,
                                             int exponent) {
    // Rounded down, no product is above the largest double: an infinite tolerance would accept all.
    const double data = std::max(mul_dn(ftol, std::fabs(side)), mul_dn(mul_dn(ftol, norm1), x_max));
    // Scaled in one operation. The power of two alone can be infinite where this product is not,
    // and rounded down an infinite factor gives the largest double: a tolerance far too large. The
    // result may be subnormal and rounded, or overflow: one double down is a lower bound.
    return std::max(data, pred(std::scalbn(ftol, exponent)));
}

// The 1-norm, rounded down.
double norm1_dn(std::span<const double> entries) {
    double sum = 0.0;
    for (const double v : entries) {
        sum = std::max(0.0, add_dn(sum, std::fabs(v)));
    }
    return sum;
}

HVEN_CERT_NOINLINE EndPoint end_point_body(const ScaledRows &rows, std::span<const double> x,
                                           std::span<const double> lower,
                                           std::span<const double> upper, double ftol) {
    EndPoint out;
    out.passed = true;
    double x_max = 0.0;
    for (std::size_t j = 0; j < x.size(); ++j) {
        const bool inside = std::isfinite(x[j]) && lower[j] <= x[j] && x[j] <= upper[j];
        if (!inside && out.outside_box < 0) {
            out.outside_box = static_cast<std::int64_t>(j);
            out.passed = false;
        }
        x_max = std::max(x_max, std::fabs(x[j]));
    }
    double worst = 0.0;
    for (std::size_t i = 0; i < rows.exponent.size(); ++i) {
        const auto first = static_cast<std::size_t>(rows.start[i]);
        const auto last = static_cast<std::size_t>(rows.start[i + 1]);
        double activity = 0.0;
        double size = 0.0; // of |a|'|x|, upwards
        for (std::size_t t = first; t < last; ++t) {
            const double v = x[static_cast<std::size_t>(rows.column[t])];
            const double p = rows.value[t] * v;
            activity += p;
            size = add_up(size, mul_up(std::fabs(rows.value[t]), std::fabs(v)));
        }
        const double norm1 = norm1_dn(rows.value.subspan(first, last - first));
        const auto terms = static_cast<Index>(last - first);
        for (const bool below : {true, false}) {
            const double side = below ? rows.lower[i] : rows.upper[i];
            if (std::isinf(side)) {
                continue;
            }
            const double r = below ? side - activity : activity - side;
            const double error = add_up(mul_up(gamma_up(terms + 1), add_up(size, std::fabs(side))),
                                        eta_times(terms));
            const double high = add_up(r, error);
            const double tolerance = end_tolerance_body(ftol, side, norm1, x_max, rows.exponent[i]);
            const bool passed = high <= tolerance;
            // A failing side comes before every side that passes, whatever the quotient rounds to.
            const double part =
                passed ? std::min(high / tolerance, 1.0) : 1.0 + std::max(1.0, high / tolerance);
            if (out.row < 0 || part > worst) {
                worst = part;
                out.row = static_cast<std::int64_t>(i);
                out.residual = std::scalbn(high, -rows.exponent[i]);
                out.tolerance = std::scalbn(tolerance, -rows.exponent[i]);
            }
            out.passed = out.passed && passed;
        }
    }
    return out;
}

// Rounded down and not below 0, for terms that are not negative.
double sum_dn(double a, double b) { return std::max(0.0, add_dn(a, b)); }
double product_dn(double a, double b) { return std::max(0.0, mul_dn(a, b)); }

std::span<const double> entries_of(const ScaledRows &rows, std::size_t i) {
    const auto first = static_cast<std::size_t>(rows.start[i]);
    return rows.value.subspan(first, static_cast<std::size_t>(rows.start[i + 1]) - first);
}
double variable_of(const ScaledRows &rows, std::size_t i, std::size_t t,
                   std::span<const double> x) {
    return x[static_cast<std::size_t>(rows.column[static_cast<std::size_t>(rows.start[i]) + t])];
}

// What the limits of one row share, on the caller's row.
struct RowSize {
    double terms;
    double weighted = 0.0; // |a|'|x|
    double sum = 0.0;      // |a|_1
};
RowSize size_of(const ScaledRows &rows, std::size_t i, std::span<const double> x) {
    const std::span<const double> entries = entries_of(rows, i);
    RowSize out{static_cast<double>(entries.size())};
    for (std::size_t t = 0; t < entries.size(); ++t) {
        const double a = std::fabs(std::scalbn(entries[t], -rows.exponent[i]));
        out.weighted = sum_dn(out.weighted, product_dn(a, std::fabs(variable_of(rows, i, t, x))));
        out.sum = sum_dn(out.sum, a);
    }
    return out;
}
// gamma_{terms+1}
double gamma_dn(double terms) {
    const double k = (terms + 1.0) * kUnitRoundoff; // exact
    return std::max(0.0, div_dn(k, sub_up(1.0, k)));
}
// The part of a limit that covers the rounding of x and of the row.
double rounding_of(const RowSize &row, double side) {
    const double rounding = product_dn(gamma_dn(row.terms), sum_dn(row.weighted, std::fabs(side)));
    const double underflow = product_dn(sum_dn(row.terms, row.sum), kEtaSubnormal);
    return sum_dn(rounding, underflow);
}
// Without a rounding term the sum rounded down is below ftol, and a miss of ftol itself is allowed.
double limit_of(const RowSize &row, double side, double ftol) {
    return std::max(ftol, sum_dn(ftol, rounding_of(row, side)));
}
// How far a miss is explained by the rounding of x alone: ftol + N_i.
double explained_by(const RowSize &row, double ftol) {
    return sum_dn(ftol, product_dn(kUnitRoundoff, row.weighted));
}

HVEN_CERT_NOINLINE double crossed_row_body(double terms, double l, double u, double ftol) {
    const double rounding = product_dn(gamma_dn(terms), std::min(std::fabs(l), std::fabs(u)));
    // Without a rounding term the sum is below ftol, and a point can miss both sides by ftol.
    const double limit = std::max(2.0 * ftol, 2.0 * sum_dn(ftol, rounding));
    return std::min(limit, std::numeric_limits<double>::max());
}

HVEN_CERT_NOINLINE RowChange change_body(const ScaledRows &rows, std::span<const double> x,
                                         std::span<const double> x_new, double ftol) {
    RowChange out;
    double x_max = 0.0;
    for (const double v : x_new) {
        x_max = std::max(x_max, std::fabs(v));
    }
    double worst = 0.0;
    for (std::size_t i = 0; i < rows.exponent.size(); ++i) {
        const std::span<const double> entries = entries_of(rows, i);
        double change = 0.0;
        for (std::size_t t = 0; t < entries.size(); ++t) {
            const double from = variable_of(rows, i, t, x);
            const double to = variable_of(rows, i, t, x_new);
            if (from != to) {
                const double move = succ(std::fabs(to - from));
                change = add_up(change, mul_up(std::fabs(entries[t]), move));
            }
        }
        const double norm1 = norm1_dn(entries);
        double tolerance = std::numeric_limits<double>::infinity();
        for (const double side : {rows.lower[i], rows.upper[i]}) {
            if (!std::isinf(side)) {
                tolerance = std::min(
                    tolerance, end_tolerance_body(ftol, side, norm1, x_max, rows.exponent[i]));
            }
        }
        if (std::isinf(tolerance)) {
            continue; // no side
        }
        const double limit = mul_dn(kDriftShare, tolerance);
        const bool allowed = change <= limit;
        // A row beyond its limit comes before every row within it.
        const double part = allowed ? 0.0 : std::max(1.0, change / limit);
        if (part > worst) {
            worst = part;
            out.row = static_cast<std::int64_t>(i);
            out.change = std::scalbn(change, -rows.exponent[i]);
            out.limit = std::scalbn(limit, -rows.exponent[i]);
        }
        out.allowed = out.allowed && allowed;
    }
    return out;
}

// The exact sum, rounded once; up, or to nearest. NaN if a term was not finite.
double value_up(ExactAccumulator &sum) {
    const double v = sum.value();
    if (!std::isfinite(v)) {
        return v;
    }
    sum.add_product({v}, true);
    const bool above = sum.sign() == ExactSign::kPositive;
    sum.add_product({v});
    return above ? succ(v) : v;
}

// side - a'x (below) or a'x - side, on the row times 2^power.
void violation_sum(const ScaledRows &rows, std::size_t i, std::span<const double> x, double side,
                   bool below, int power, ExactAccumulator &sum) {
    sum.clear();
    const std::span<const double> entries = entries_of(rows, i);
    for (std::size_t t = 0; t < entries.size(); ++t) {
        sum.add_product({std::scalbn(entries[t], power), variable_of(rows, i, t, x)}, below);
    }
    sum.add_product({side}, !below);
}

enum class RowLimit : std::uint8_t { kForWork, kTolerance }; // read_rows, rows_within_tolerance

// `failed` may be empty.
HVEN_CERT_NOINLINE RowsMet rows_body(const ScaledRows &rows, std::span<const double> x, double ftol,
                                     RowLimit kind, std::span<std::uint8_t> failed) {
    RowsMet met;
    RowTest &out = met.test;
    ExactAccumulator sum;
    for (std::size_t i = 0; i < rows.exponent.size(); ++i) {
        bool fails = false;
        bool beyond_rounding = false;
        const RowSize size = size_of(rows, i, x);
        for (const bool below : {true, false}) {
            const double stored = below ? rows.lower[i] : rows.upper[i];
            if (std::isinf(stored)) {
                continue;
            }
            const double side = std::scalbn(stored, -rows.exponent[i]);
            violation_sum(rows, i, x, side, below, -rows.exponent[i], sum);
            const double violation = value_up(sum);
            const double limit = kind == RowLimit::kForWork ? limit_of(size, side, ftol) : ftol;
            const bool finite = std::isfinite(violation);
            const bool passed = finite && violation <= limit;
            fails = fails || !passed;
            if (!passed && !(finite && violation <= explained_by(size, ftol))) {
                beyond_rounding = true;
            }
            // A failing side comes before every side that passes, whatever the quotient rounds to.
            double part = std::numeric_limits<double>::infinity();
            if (std::isfinite(violation)) {
                part = violation <= 0.0 ? 0.0 : violation / limit;
                part = passed ? std::min(part, 1.0) : std::max(part, succ(1.0));
            }
            if (out.row < 0 || part > out.worst) {
                out.row = static_cast<std::int64_t>(i);
                out.violation = violation;
                out.limit = limit;
                out.worst = part;
            }
        }
        out.failed += fails ? 1 : 0;
        met.beyond_rounding += beyond_rounding ? 1 : 0;
        if (!failed.empty()) {
            failed[i] = fails ? 1 : 0;
        }
    }
    out.passed = out.failed == 0;
    return met;
}

HVEN_CERT_NOINLINE void off_side_body(const ScaledRows &rows, std::span<const double> x,
                                      double ftol, std::span<const double> y,
                                      std::span<std::uint8_t> off,
                                      std::span<std::uint8_t> beyond_rounding,
                                      std::span<double> distance) {
    ExactAccumulator sum;
    for (std::size_t i = 0; i < rows.exponent.size(); ++i) {
        off[i] = 0;
        beyond_rounding[i] = 0;
        distance[i] = 0.0;
        if (y[i] == 0.0) {
            continue;
        }
        const double stored = y[i] > 0.0 ? rows.lower[i] : rows.upper[i];
        if (std::isinf(stored)) {
            off[i] = 1;
            beyond_rounding[i] = 1;
            distance[i] = std::numeric_limits<double>::infinity();
            continue;
        }
        const double side = std::scalbn(stored, -rows.exponent[i]);
        for (const bool below : {true, false}) {
            violation_sum(rows, i, x, side, below, -rows.exponent[i], sum);
            const double v = value_up(sum);
            distance[i] =
                std::isnan(v) ? std::numeric_limits<double>::infinity() : std::max(distance[i], v);
        }
        off[i] = distance[i] <= ftol ? 0 : 1;
        const bool explained = distance[i] <= explained_by(size_of(rows, i, x), ftol);
        beyond_rounding[i] = off[i] != 0 && !explained ? 1 : 0;
    }
}

HVEN_CERT_NOINLINE bool improve_body(const RowTest &before, const RowTest &after) {
    return after.worst < before.worst;
}

HVEN_CERT_NOINLINE void lower_body(const ScaledRows &rows, std::span<const double> x, double ftol,
                                   std::span<double> tolerance_lower,
                                   std::span<double> tolerance_upper) {
    for (std::size_t i = 0; i < rows.exponent.size(); ++i) {
        const RowSize size = size_of(rows, i, x);
        for (const bool below : {true, false}) {
            const double stored = below ? rows.lower[i] : rows.upper[i];
            if (std::isinf(stored)) {
                continue;
            }
            const double limit = limit_of(size, std::scalbn(stored, -rows.exponent[i]), ftol);
            double &tolerance = (below ? tolerance_lower : tolerance_upper)[i];
            tolerance = std::min(tolerance, std::scalbn(limit, rows.exponent[i]));
        }
    }
}

HVEN_CERT_NOINLINE Index move_body(const ScaledRows &rows, double ftol, std::span<double> lower,
                                   std::span<double> upper) {
    Index changed = 0;
    for (std::size_t i = 0; i < rows.exponent.size(); ++i) {
        // One double down covers the rounding of the product and that of a subnormal result.
        const double scaled = std::scalbn(kRowSideMove * ftol, rows.exponent[i]);
        if (!std::isfinite(scaled) || !(scaled > 0.0)) {
            continue;
        }
        const double move = pred(scaled);
        const double l = rows.lower[i];
        const double u = rows.upper[i];
        if (std::isfinite(l) && std::isfinite(l - move)) {
            const double moved = std::min(lower[i], -end_dn(-l, move));
            changed += moved != lower[i] ? 1 : 0;
            lower[i] = moved;
        }
        if (std::isfinite(u) && std::isfinite(u + move)) {
            const double moved = std::max(upper[i], end_dn(u, move));
            changed += moved != upper[i] ? 1 : 0;
            upper[i] = moved;
        }
    }
    return changed;
}

// Lowers a tolerance of the stored row to `limit`, which is in the caller's units.
void lower_to(double &tolerance, double limit, int exponent) {
    tolerance = std::min(tolerance, std::scalbn(limit, exponent));
}

HVEN_CERT_NOINLINE void at_move_body(const ScaledRows &rows, std::span<const double> x, double ftol,
                                     std::span<double> tolerance_lower,
                                     std::span<double> tolerance_upper) {
    const double rest = product_dn(kRowSideRest, ftol);
    for (std::size_t i = 0; i < rows.exponent.size(); ++i) {
        const RowSize size = size_of(rows, i, x);
        for (const bool below : {true, false}) {
            const double stored = below ? rows.lower[i] : rows.upper[i];
            if (!std::isinf(stored)) {
                const double side = std::scalbn(stored, -rows.exponent[i]);
                lower_to((below ? tolerance_lower : tolerance_upper)[i],
                         sum_dn(rest, rounding_of(size, side)), rows.exponent[i]);
            }
        }
    }
}

HVEN_CERT_NOINLINE void moved_body(const ScaledRows &rows, std::span<const double> lower,
                                   std::span<const double> upper, std::span<const double> x,
                                   double ftol, bool moved, std::span<double> tolerance_lower,
                                   std::span<double> tolerance_upper) {
    const double rest = product_dn(kRowSideRest, ftol);
    for (std::size_t i = 0; i < rows.exponent.size(); ++i) {
        const RowSize size = size_of(rows, i, x);
        const bool crossed = rows.lower[i] > rows.upper[i];
        for (const bool below : {true, false}) {
            const double stored = below ? rows.lower[i] : rows.upper[i];
            if (std::isinf(stored)) {
                continue;
            }
            // Outwards from the caller's side.
            const double beyond = below ? sub_up(stored, lower[i]) : sub_up(upper[i], stored);
            const double distance =
                crossed ? succ(std::scalbn(std::max(0.0, beyond), -rows.exponent[i]))
                        : mul_up(kRowSideMove, ftol);
            const double limit = limit_of(size, std::scalbn(stored, -rows.exponent[i]), ftol);
            const bool same = !crossed && !moved;
            lower_to((below ? tolerance_lower : tolerance_upper)[i],
                     same ? limit : std::max(sub_dn(limit, distance), rest), rows.exponent[i]);
        }
    }
}

HVEN_CERT_NOINLINE RowViolation violation_body(const ScaledRows &rows, std::span<const double> x,
                                               std::span<const double> lower,
                                               std::span<const double> upper) {
    RowViolation out;
    ExactAccumulator sum;
    for (std::size_t i = 0; i < rows.exponent.size(); ++i) {
        for (const bool below : {true, false}) {
            const double side = below ? lower[i] : upper[i];
            if (std::isinf(side)) {
                continue;
            }
            violation_sum(rows, i, x, side, below, -rows.exponent[i], sum);
            double violation = value_up(sum);
            if (std::isnan(violation)) {
                violation = std::numeric_limits<double>::infinity();
            }
            if (violation > out.size) {
                out = {violation, static_cast<std::int64_t>(i)};
            }
        }
    }
    return out;
}

HVEN_CERT_NOINLINE void activity_error_body(const ScaledRows &rows, std::span<double> weight) {
    std::fill(weight.begin(), weight.end(), 0.0);
    for (std::size_t i = 0; i < rows.exponent.size(); ++i) {
        const auto first = static_cast<std::size_t>(rows.start[i]);
        const auto last = static_cast<std::size_t>(rows.start[i + 1]);
        const double gamma = gamma_up(static_cast<Index>(last - first));
        for (std::size_t t = first; t < last; ++t) {
            double &w = weight[static_cast<std::size_t>(rows.column[t])];
            w = add_up(w, mul_up(gamma, std::fabs(rows.value[t])));
        }
    }
}

// Adds up terms >= 0 in four sums, for speed. An addition of 0 is exact, so each term has passed as
// many additions that round as there are positive ones, and two more at the end.
struct SumOfFour {
    double a = 0.0;
    double b = 0.0;
    double c = 0.0;
    double d = 0.0;
    Index positive = 0;

    template <class Term> void add(std::size_t count, const Term &term) {
        std::size_t i = 0;
        for (; i + 4 <= count; i += 4) {
            const double s = term(i);
            const double t = term(i + 1);
            const double u = term(i + 2);
            const double v = term(i + 3);
            a += s;
            b += t;
            c += u;
            d += v;
            positive += static_cast<Index>(s > 0.0) + static_cast<Index>(t > 0.0) +
                        static_cast<Index>(u > 0.0) + static_cast<Index>(v > 0.0);
        }
        for (; i < count; ++i) {
            const double s = term(i);
            a += s;
            positive += static_cast<Index>(s > 0.0);
        }
    }
    [[nodiscard]] double value() const { return (a + b) + (c + d); }
};

HVEN_CERT_NOINLINE ObjectiveRange violation_range_body(
    const ScaledRows &rows, std::span<const double> activity, std::span<const double> x,
    std::span<const double> lower, std::span<const double> upper, std::span<const double> weight) {
    constexpr double kInf = std::numeric_limits<double>::infinity();
    // What the stored activities are off by in all. A violation changes by no more than its
    // activity does. Each product rounds once more, by no more than eta if it is subnormal.
    SumOfFour parts;
    parts.add(x.size(), [&](std::size_t j) { return weight[j] * std::fabs(x[j]); });
    const auto n = static_cast<Index>(x.size());
    double error = add_up(parts.value(), eta_times(n));
    error = mul_up(error, add_up(1.0, mul_up(2.0, gamma_up(n + 3))));
    error = add_up(error, eta_times(2 * static_cast<Index>(rows.value.size())));
    // Beyond this size an activity could have overflowed. False for a NaN: x is not finite then, or
    // a row is too long for a bound.
    if (!(error < 0x1p900)) {
        return {-kInf, kInf};
    }
    SumOfFour violations;
    const auto add = [&](std::span<const double> value, std::span<const double> low,
                         std::span<const double> high) {
        violations.add(value.size(), [&](std::size_t i) {
            return std::max(0.0, std::max(low[i] - value[i], value[i] - high[i]));
        });
    };
    add(activity, rows.lower, rows.upper);
    add(x, lower, upper);
    const double sum = violations.value();
    const double gamma = gamma_up(violations.positive + 3); // its own rounding too
    const double hi = add_up(div_up(sum, sub_dn(1.0, gamma)), error);
    if (!(hi < kInf)) {
        return {-kInf, kInf};
    }
    return {std::max(0.0, sub_dn(div_dn(sum, add_up(1.0, gamma)), error)), hi};
}

HVEN_CERT_NOINLINE void distances_body(const ScaledRows &rows, std::span<const double> x,
                                       std::span<const double> target,
                                       std::span<const std::uint8_t> wanted,
                                       std::span<double> distance) {
    ExactAccumulator sum;
    for (std::size_t i = 0; i < rows.exponent.size(); ++i) {
        distance[i] = 0.0;
        if (wanted[i] != 0) {
            violation_sum(rows, i, x, target[i], true, 0, sum);
            distance[i] = sum.value();
        }
    }
}

HVEN_CERT_NOINLINE Index clamped_body(std::span<const double> x, double alpha,
                                      std::span<const double> d, std::span<const double> x_plus,
                                      std::span<std::uint8_t> clamped) {
    Index count = 0;
    for (std::size_t j = 0; j < x.size(); ++j) {
        const double t = alpha * d[j];
        const double s = x[j] + t;
        clamped[j] = x_plus[j] == s ? 0 : 1;
        count += clamped[j];
    }
    return count;
}

} // namespace

PairOrder read_pair(double lower, double upper, double tolerance) {
    const FpEnvGuard guard;
    return pair_body(lower, upper, tolerance);
}

double crossed_row_tolerance(std::int64_t terms, double lower, double upper,
                             double feasibility_tolerance) {
    const FpEnvGuard guard;
    return crossed_row_body(static_cast<double>(terms), lower, upper, feasibility_tolerance);
}

double snap_value(double lower, double upper) {
    const FpEnvGuard guard;
    return snap_body(lower, upper);
}

Window window_around_origin(double lower, double upper, double radius) {
    const FpEnvGuard guard;
    return window_body(0.0, lower, upper, radius);
}

Window window_around(double centre, double lower, double upper, double radius) {
    const FpEnvGuard guard;
    return window_body(centre, lower, upper, radius);
}

RowPower row_scale(std::span<const double> entries, std::span<const double> sides) {
    const FpEnvGuard guard;
    return scale_body(entries, sides);
}

void scale_by_power(std::span<const double> in, int exponent, std::span<double> out) {
    check_size(out.size(), in.size(), "out");
    const FpEnvGuard guard;
    power_body(in, exponent, out);
}

double phase1_slope(std::span<const double> change) {
    const FpEnvGuard guard;
    return slope_body(change);
}

double end_point_tolerance(double feasibility_tolerance, double side, double norm1, double x_max,
                           int exponent) {
    const FpEnvGuard guard;
    return end_tolerance_body(feasibility_tolerance, side, norm1, x_max, exponent);
}

EndPoint read_end_point(const ScaledRows &rows, std::span<const double> x,
                        std::span<const double> lower, std::span<const double> upper,
                        double feasibility_tolerance) {
    check_rows(rows);
    check_size(lower.size(), x.size(), "the lower bounds");
    check_size(upper.size(), x.size(), "the upper bounds");
    const FpEnvGuard guard;
    return end_point_body(rows, x, lower, upper, feasibility_tolerance);
}

RowTest read_rows(const ScaledRows &rows, std::span<const double> x, double feasibility_tolerance,
                  std::span<std::uint8_t> failed) {
    check_rows(rows);
    check_size(failed.size(), rows.exponent.size(), "failed");
    const FpEnvGuard guard;
    return rows_body(rows, x, feasibility_tolerance, RowLimit::kForWork, failed).test;
}

RowsMet rows_within_tolerance(const ScaledRows &rows, std::span<const double> x,
                              double feasibility_tolerance) {
    check_rows(rows);
    const FpEnvGuard guard;
    return rows_body(rows, x, feasibility_tolerance, RowLimit::kTolerance, {});
}

RowChange read_change(const ScaledRows &rows, std::span<const double> x,
                      std::span<const double> x_new, double feasibility_tolerance) {
    check_rows(rows);
    check_size(x_new.size(), x.size(), "the new point");
    const FpEnvGuard guard;
    return change_body(rows, x, x_new, feasibility_tolerance);
}

void rows_off_side(const ScaledRows &rows, std::span<const double> x, double feasibility_tolerance,
                   std::span<const double> y, std::span<std::uint8_t> off,
                   std::span<std::uint8_t> beyond_rounding, std::span<double> distance) {
    check_rows(rows);
    const std::size_t m = rows.exponent.size();
    check_size(y.size(), m, "the multipliers");
    check_size(off.size(), m, "off");
    check_size(beyond_rounding.size(), m, "beyond_rounding");
    check_size(distance.size(), m, "the distances");
    const FpEnvGuard guard;
    off_side_body(rows, x, feasibility_tolerance, y, off, beyond_rounding, distance);
}

bool rows_improve(const RowTest &before, const RowTest &after) {
    const FpEnvGuard guard;
    return improve_body(before, after);
}

void lower_tolerances(const ScaledRows &rows, std::span<const double> x,
                      double feasibility_tolerance, std::span<double> tolerance_lower,
                      std::span<double> tolerance_upper) {
    check_rows(rows);
    check_size(tolerance_lower.size(), rows.exponent.size(), "the lower tolerances");
    check_size(tolerance_upper.size(), rows.exponent.size(), "the upper tolerances");
    const FpEnvGuard guard;
    lower_body(rows, x, feasibility_tolerance, tolerance_lower, tolerance_upper);
}

Index move_row_sides(const ScaledRows &rows, double feasibility_tolerance, std::span<double> lower,
                     std::span<double> upper) {
    check_rows(rows);
    check_size(lower.size(), rows.exponent.size(), "the present lower sides");
    check_size(upper.size(), rows.exponent.size(), "the present upper sides");
    const FpEnvGuard guard;
    return move_body(rows, feasibility_tolerance, lower, upper);
}

void lower_tolerances_at_move(const ScaledRows &rows, std::span<const double> x,
                              double feasibility_tolerance, std::span<double> tolerance_lower,
                              std::span<double> tolerance_upper) {
    check_rows(rows);
    check_size(tolerance_lower.size(), rows.exponent.size(), "the lower tolerances");
    check_size(tolerance_upper.size(), rows.exponent.size(), "the upper tolerances");
    const FpEnvGuard guard;
    at_move_body(rows, x, feasibility_tolerance, tolerance_lower, tolerance_upper);
}

void lower_moved_tolerances(const ScaledRows &rows, std::span<const double> lower,
                            std::span<const double> upper, std::span<const double> x,
                            double feasibility_tolerance, bool moved,
                            std::span<double> tolerance_lower, std::span<double> tolerance_upper) {
    check_rows(rows);
    check_size(lower.size(), rows.exponent.size(), "the present lower sides");
    check_size(upper.size(), rows.exponent.size(), "the present upper sides");
    check_size(tolerance_lower.size(), rows.exponent.size(), "the lower tolerances");
    check_size(tolerance_upper.size(), rows.exponent.size(), "the upper tolerances");
    const FpEnvGuard guard;
    moved_body(rows, lower, upper, x, feasibility_tolerance, moved, tolerance_lower,
               tolerance_upper);
}

RowViolation largest_violation(const ScaledRows &rows, std::span<const double> x,
                               std::span<const double> lower, std::span<const double> upper) {
    check_rows(rows);
    check_size(lower.size(), rows.exponent.size(), "the caller's lower sides");
    check_size(upper.size(), rows.exponent.size(), "the caller's upper sides");
    const FpEnvGuard guard;
    return violation_body(rows, x, lower, upper);
}

void activity_error_weights(const ScaledRows &rows, std::span<double> weight) {
    check_rows(rows);
    const FpEnvGuard guard;
    activity_error_body(rows, weight);
}

ObjectiveRange violation_bounds(const ScaledRows &rows, std::span<const double> activity,
                                std::span<const double> x, std::span<const double> lower,
                                std::span<const double> upper, std::span<const double> weight) {
    check_rows(rows);
    check_size(activity.size(), rows.exponent.size(), "activity");
    check_size(lower.size(), x.size(), "lower");
    check_size(upper.size(), x.size(), "upper");
    check_size(weight.size(), x.size(), "weight");
    const FpEnvGuard guard;
    return violation_range_body(rows, activity, x, lower, upper, weight);
}

void exact_distances(const ScaledRows &rows, std::span<const double> x,
                     std::span<const double> target, std::span<const std::uint8_t> wanted,
                     std::span<double> distance) {
    check_rows(rows);
    check_size(target.size(), rows.exponent.size(), "target");
    check_size(wanted.size(), rows.exponent.size(), "wanted");
    check_size(distance.size(), rows.exponent.size(), "distance");
    const FpEnvGuard guard;
    distances_body(rows, x, target, wanted, distance);
}

Index mark_clamped(std::span<const double> x, double alpha, std::span<const double> d,
                   std::span<const double> x_plus, std::span<std::uint8_t> clamped) {
    check_size(d.size(), x.size(), "d");
    check_size(x_plus.size(), x.size(), "x_plus");
    check_size(clamped.size(), x.size(), "clamped");
    const FpEnvGuard guard;
    return clamped_body(x, alpha, d, x_plus, clamped);
}

} // namespace hven::detail::cert
