// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// ray_certificate.cpp -- detail/qp/kernel/ray_certificate.h. A strict floating-point translation
// unit: each operation is one IEEE operation, in the written order.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>

#include <fmt/format.h>

#include <hven/detail/qp/kernel/low_rank.h>
#include <hven/detail/qp/kernel/ray_certificate.h>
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

constexpr double kInf = std::numeric_limits<double>::infinity();

std::size_t at(Index i) { return static_cast<std::size_t>(i); }

void check_size(std::size_t size, std::size_t expected, const char *what) {
    if (size != expected) {
        throw std::invalid_argument(
            fmt::format("ray certificate: {} has {} entries, expected {}", what, size, expected));
    }
}
void check_rows(const ScaledRows &rows, std::size_t structurals) {
    const std::size_t m = rows.exponent.size();
    check_size(rows.start.size(), m + 1, "the start of the rows");
    check_size(rows.column.size(), at(rows.start[m]), "the column indices of the rows");
    check_size(rows.value.size(), rows.column.size(), "the values of the rows");
    for (const std::int64_t j : rows.column) {
        if (j < 0 || at(j) >= structurals) {
            throw std::invalid_argument(
                fmt::format("ray certificate: column {} of {}", j, structurals));
        }
    }
}

void check_labels(std::span<const Index> labels, std::size_t count) {
    for (const Index l : labels) {
        if (l < 0 || at(l) >= count) {
            throw std::invalid_argument(fmt::format("ray certificate: label {} of {}", l, count));
        }
    }
}

void check_role(const RaySystem &s, std::span<const Index> labels, RayLabel role) {
    check_labels(labels, s.role.size());
    for (const Index l : labels) {
        if (s.role[at(l)] != role) {
            throw std::invalid_argument(
                fmt::format("ray certificate: label {} has another role than its list", l));
        }
    }
    check_size(at(std::count(s.role.begin(), s.role.end(), role)), labels.size(),
               "the labels of a role");
}

void check_system(const RaySystem &s) {
    const std::size_t m = s.rows.exponent.size();
    const std::size_t n = s.lower.size();
    check_rows(s.rows, n);
    check_size(s.rows.lower.size(), m, "the lower sides of the rows");
    check_size(s.rows.upper.size(), m, "the upper sides of the rows");
    check_size(s.upper.size(), n, "the upper bounds");
    check_size(s.role.size(), n + m, "the roles");
    check_size(s.basic.size(), m, "the basis");
    check_role(s, s.basic, RayLabel::kBasic);
    check_role(s, s.reduced, RayLabel::kReduced);
}

bool finite_span(std::span<const double> v) {
    return std::all_of(v.begin(), v.end(), [](double t) { return std::isfinite(t); });
}

bool finite_vector(const TwoPartVector &v) { return finite_span(v.hi) && finite_span(v.lo); }

void check_two_parts(const TwoPartVector &v, std::size_t expected, const char *what) {
    check_size(v.lo.size(), v.hi.size(), what);
    if (!v.hi.empty()) {
        check_size(v.hi.size(), expected, what);
    }
}

// factor times the entry.
void add_entry(ExactAccumulator &sum, const TwoPartVector &v, std::size_t l, double factor,
               bool negate) {
    if (!v.hi.empty()) {
        sum.add_product({factor, v.hi[l]}, negate);
        sum.add_product({factor, v.lo[l]}, negate);
    }
}

// factor times the rate of label l along v: the entry of a structural, the row of a slack.
void add_rate(ExactAccumulator &sum, const ScaledRows &rows, std::size_t n, std::size_t l,
              std::span<const double> v, double factor) {
    if (l < n) {
        sum.add_product({factor, v[l]});
        return;
    }
    const std::size_t i = l - n;
    for (std::size_t t = at(rows.start[i]); t < at(rows.start[i + 1]); ++t) {
        sum.add_product({factor, rows.value[t], v[at(rows.column[t])]});
    }
}

void add_rate(ExactAccumulator &sum, const ScaledRows &rows, std::size_t n, std::size_t l,
              const TwoPartVector &v, double factor) {
    if (!v.hi.empty()) {
        add_rate(sum, rows, n, l, v.hi, factor);
        add_rate(sum, rows, n, l, v.lo, factor);
    }
}

bool has_side(const RaySystem &s, std::size_t l, bool upper) {
    const std::size_t n = s.lower.size();
    const double side = l < n ? (upper ? s.upper[l] : s.lower[l])
                              : (upper ? s.rows.upper[l - n] : s.rows.lower[l - n]);
    return std::isfinite(side);
}

HVEN_CERT_NOINLINE Index approached_body(const RaySystem &s, std::span<const double> d) {
    if (!finite_span(d)) {
        return -1;
    }
    Index count = 0;
    ExactAccumulator sum;
    for (std::size_t l = 0; l < s.role.size(); ++l) {
        sum.clear();
        add_rate(sum, s.rows, s.lower.size(), l, d, 1.0);
        const ExactSign sign = sum.sign();
        if (sign == ExactSign::kRefused) {
            return -1;
        }
        count += sign != ExactSign::kZero && has_side(s, l, sign == ExactSign::kPositive) ? 1 : 0;
    }
    return count;
}

// Rounds the sum once and notes what it is.
double take(ExactAccumulator &sum, RayResidual &found) {
    const ExactSign sign = sum.sign();
    const double v = sum.value();
    if (sign == ExactSign::kRefused || !std::isfinite(v)) {
        found = RayResidual::kInvalid;
    } else if (sign != ExactSign::kZero && found == RayResidual::kZero) {
        found = RayResidual::kNonzero;
    }
    return v;
}

// The error-free sum: s + z = a + b, s = a + b rounded.
struct TwoSum {
    double s;
    double z;
};
TwoSum two_sum(double a, double b) {
    const double s = a + b;
    const double t = s - a;
    return {s, (a - (s - t)) + (b - t)};
}

HVEN_CERT_NOINLINE void add_body(std::span<double> hi, std::span<double> lo,
                                 std::span<const double> correction) {
    for (std::size_t l = 0; l < hi.size(); ++l) {
        const TwoSum first = two_sum(hi[l], correction[l]);
        const TwoSum second = two_sum(first.s, lo[l] + first.z);
        hi[l] = second.s;
        lo[l] = second.z;
    }
}

HVEN_CERT_NOINLINE RayResidual residuals_body(const RaySystem &s, std::span<const double> d,
                                              const TwoPartVector &e, std::span<const double> y,
                                              const TwoPartVector &dy, const RayResiduals &out,
                                              LowRankParts &parts_d, LowRankParts &parts_hi,
                                              LowRankParts &parts_lo) {
    const std::size_t n = s.lower.size();
    RayResidual found = RayResidual::kZero;
    ExactAccumulator sum;
    const LowRankView &lr = s.h.low_rank;
    const bool has_low = !low_rank_empty(lr);
    bool parts_exact = true;
    if (has_low && !s.reduced.empty()) {
        parts_exact = low_rank_exact_parts(lr, d, parts_d);
        if (parts_exact && !e.hi.empty()) {
            parts_exact = low_rank_exact_parts(lr, e.hi, parts_hi) &&
                          low_rank_exact_parts(lr, e.lo, parts_lo);
        }
    }
    if (!parts_exact) {
        found = RayResidual::kInvalid;
    }
    for (std::size_t i = 0; i < out.rows.size(); ++i) {
        out.rows[i] = 0.0;
        if (s.role[n + i] == RayLabel::kBasic) {
            continue;
        }
        sum.clear();
        add_rate(sum, s.rows, n, n + i, d, 1.0);
        add_rate(sum, s.rows, n, n + i, e, 1.0);
        sum.add_product({d[n + i]}, true);
        add_entry(sum, e, n + i, 1.0, true);
        out.rows[i] = take(sum, found);
    }
    if (s.reduced.empty()) {
        return found;
    }
    const auto column = [&](Index label) {
        const std::size_t l = at(label);
        sum.clear();
        if (l >= n) {
            sum.add_product({y[l - n]});
            add_entry(sum, dy, l - n, 1.0, false);
            return take(sum, found);
        }
        // The sparse and low-rank parts of H (d + e).
        for (Index p = s.h.n > 0 ? s.h.outer[l] : 0; s.h.n > 0 && p < s.h.outer[l + 1]; ++p) {
            const std::size_t k = at(s.h.inner[p]);
            sum.add_product({s.h.values[p], d[k]});
            add_entry(sum, e, k, s.h.values[p], false);
        }
        if (has_low) {
            if (!parts_exact) {
                sum.add_product({std::numeric_limits<double>::quiet_NaN()});
            } else {
                low_rank_add_entry(sum, lr, static_cast<Index>(l), parts_d);
                if (!e.hi.empty()) {
                    low_rank_add_entry(sum, lr, static_cast<Index>(l), parts_hi);
                    low_rank_add_entry(sum, lr, static_cast<Index>(l), parts_lo);
                }
            }
        }
        for (Index t = s.a.start[l]; t < s.a.start[l + 1]; ++t) {
            const std::size_t i = at(s.a.row[at(t)]);
            sum.add_product({s.a.value[at(t)], y[i]}, true);
            add_entry(sum, dy, i, s.a.value[at(t)], true);
        }
        return take(sum, found);
    };
    for (std::size_t k = 0; k < s.basic.size(); ++k) {
        out.basic[k] = column(s.basic[k]);
    }
    for (std::size_t k = 0; k < s.reduced.size(); ++k) {
        out.reduced[k] = column(s.reduced[k]);
    }
    return found;
}

double largest_size(std::span<const double> v) {
    double out = 0.0;
    for (const double t : v) {
        out = std::fmax(out, std::fabs(t));
    }
    return out;
}

// The size of the last correction is multiplied by powers of two: that is exact, or infinite where
// the product is above every double. A limit formed from the other side could be subnormal.
HVEN_CERT_NOINLINE CorrectionJudgement judge_body(std::span<const double> d,
                                                  std::span<const double> correction,
                                                  double previous_size, Index k) {
    if (!finite_span(d) || !finite_span(correction) || (k > 1 && !std::isfinite(previous_size))) {
        return {};
    }
    const double direction = largest_size(d);
    const double size = largest_size(correction);
    if (k == 1) {
        return {std::ldexp(size, 10) > direction ? CorrectionVerdict::kUndecided
                                                 : CorrectionVerdict::kMore,
                size};
    }
    if (std::ldexp(size, 70) <= direction) {
        return {CorrectionVerdict::kStop, size};
    }
    if (std::ldexp(size, 1) > previous_size || k == kMaxRayCorrections) {
        return {CorrectionVerdict::kUndecided, size};
    }
    return {CorrectionVerdict::kMore, size};
}

HVEN_CERT_NOINLINE SideReading sides_body(const RaySystem &s, std::span<const double> d,
                                          const TwoPartVector &e, std::span<const double> last,
                                          std::span<RealSide> list) {
    if (!finite_span(d) || !finite_vector(e) || !finite_span(last)) {
        return {};
    }
    const std::size_t n = s.lower.size();
    SideReading out;
    ExactAccumulator sum;
    for (std::size_t l = 0; l < s.role.size(); ++l) {
        if (s.role[l] == RayLabel::kGiven) {
            continue;
        }
        // The sign of a s + b t, s the rate along d + e and t that along `last`.
        const auto sign = [&](double a, double b) {
            sum.clear();
            add_rate(sum, s.rows, n, l, d, a);
            add_rate(sum, s.rows, n, l, e, a);
            add_rate(sum, s.rows, n, l, last, b);
            return sum.sign();
        };
        const ExactSign rate = sign(1.0, 0.0);
        if (rate == ExactSign::kRefused) {
            return {};
        }
        const bool upper = rate == ExactSign::kPositive;
        if (rate == ExactSign::kZero || !has_side(s, l, upper)) {
            continue;
        }
        const double o = upper ? 1.0 : -1.0; // s and t towards the side
        const auto below_zero = [&](double a, double b) {
            return sign(o * a, o * b) == ExactSign::kNegative;
        };
        if (!below_zero(1.0, -2.0) && !below_zero(1.0, 2.0)) { // -s <= 2 t <= s
            if (at(out.real) == list.size()) {
                return {};
            }
            sum.clear();
            add_rate(sum, s.rows, n, l, d, o);
            const bool met = sum.sign() == ExactSign::kPositive;
            const double value = met ? std::fmax(sum.value(), kEtaSubnormal) : sum.value();
            if (!std::isfinite(value)) {
                return {};
            }
            list[at(out.real++)] = {static_cast<Index>(l), upper, met, value};
            out.not_met += met ? 0 : 1;
        } else if (below_zero(-1.0, -2.0) || below_zero(3.0, 2.0)) { // not -s <= 2 (s + t) <= s
            ++out.undecided;
        }
    }
    out.valid = true;
    return out;
}

// The exact sum rounded once to a double on the wanted side; NaN if it is refused.
double value_up(ExactAccumulator &sum) {
    const double v = sum.value();
    if (std::isnan(v) || v == kInf) {
        return v;
    }
    if (v == -kInf) {
        return -std::numeric_limits<double>::max();
    }
    sum.add_product({v}, true);
    return sum.sign() == ExactSign::kPositive ? succ(v) : v;
}
double value_dn(ExactAccumulator &sum) {
    const double v = sum.value();
    if (std::isnan(v) || v == -kInf) {
        return v;
    }
    if (v == kInf) {
        return std::numeric_limits<double>::max();
    }
    sum.add_product({v}, true);
    return sum.sign() == ExactSign::kNegative ? pred(v) : v;
}

// Whether S d = 0 exactly and u_k'd = 0 and v_j'd = 0 exactly for all k and j. That is enough for
// H d = 0, not necessary: nonzero inner products can cancel.
bool product_is_zero(const SymCsrView &h, std::span<const double> d) {
    ExactAccumulator sum;
    for (Index j = 0; j < h.n; ++j) {
        sum.clear();
        for (Index p = h.outer[j]; p < h.outer[j + 1]; ++p) {
            sum.add_product({h.values[p], d[at(h.inner[p])]});
        }
        if (sum.sign() != ExactSign::kZero) {
            return false;
        }
    }
    const LowRankView &lr = h.low_rank;
    for (Index k = 0; k < lr.p; ++k) {
        const double *column = lr.vars > 0 ? lr.u + k * lr.vars : nullptr;
        set_inner_product(sum, column, d.data(), lr.vars);
        if (sum.sign() != ExactSign::kZero) {
            return false;
        }
    }
    for (Index j = 0; j < lr.q; ++j) {
        const double *column = lr.vars > 0 ? lr.v + j * lr.vars : nullptr;
        set_inner_product(sum, column, d.data(), lr.vars);
        if (sum.sign() != ExactSign::kZero) {
            return false;
        }
    }
    return true;
}

HVEN_CERT_NOINLINE RayReport report_body(const ScaledRows &rows, std::span<const double> row_lower,
                                         std::span<const double> row_upper,
                                         std::span<const double> lower,
                                         std::span<const double> upper, const SymCsrView &h,
                                         std::span<const double> x, std::span<const double> d,
                                         double gamma_hi, double kappa_hi, double ftol) {
    if (!finite_span(x) || !finite_span(d) || !std::isfinite(gamma_hi) ||
        !std::isfinite(kappa_hi) || !(kappa_hi <= 0.0) || !(gamma_hi < 0.0 || kappa_hi < 0.0) ||
        !std::isfinite(ftol) || !(ftol >= 0.0)) {
        return {};
    }
    double t = kInf; // the largest one proved
    double largest = 0.0;
    for (std::size_t j = 0; j < x.size(); ++j) {
        largest = std::fmax(largest, std::fabs(d[j]));
        const double side = d[j] > 0.0 ? upper[j] : lower[j];
        if (std::isnan(side)) {
            return {};
        }
        if (d[j] == 0.0 || std::isinf(side)) {
            continue;
        }
        const double way = d[j] > 0.0 ? sub_dn(side, x[j]) : sub_dn(x[j], side);
        t = std::fmin(t, std::fmax(0.0, div_dn(way, std::fabs(d[j]))));
    }
    bool misses = false; // a side of a row, at x
    ExactAccumulator rate;
    ExactAccumulator room;
    for (std::size_t i = 0; i < rows.exponent.size(); ++i) {
        // The caller's row is the stored one times 2^-exponent, exactly.
        const auto each = [&](auto &&f) {
            for (std::size_t p = at(rows.start[i]); p < at(rows.start[i + 1]); ++p) {
                f(std::scalbn(rows.value[p], -rows.exponent[i]), at(rows.column[p]));
            }
        };
        rate.clear();
        each([&](double a, std::size_t j) { rate.add_product({a, d[j]}); });
        const ExactSign sign = rate.sign();
        if (sign == ExactSign::kRefused) {
            return {};
        }
        for (const bool up : {false, true}) {
            const double side = up ? row_upper[i] : row_lower[i];
            if (std::isinf(side)) {
                continue;
            }
            room.clear(); // the way to the side, negative beyond it
            room.add_product({side}, !up);
            each([&](double a, std::size_t j) { room.add_product({a, x[j]}, up); });
            const ExactSign way = room.sign();
            if (way == ExactSign::kRefused) {
                return {};
            }
            misses = misses || way == ExactSign::kNegative;
            if (sign != (up ? ExactSign::kPositive : ExactSign::kNegative)) {
                continue;
            }
            // max(ftol, v) + way, where v = -way if the point is beyond the side: with -way > ftol
            // that is 0.
            room.add_product({ftol});
            const double numerator = room.sign() == ExactSign::kPositive ? value_dn(room) : 0.0;
            rate.clear();
            each([&](double a, std::size_t j) { rate.add_product({a, d[j]}, !up); });
            const double quotient = div_dn(numerator, value_up(rate));
            t = std::fmin(t, std::fmax(0.0, quotient));
        }
    }
    RayReport out;
    out.stands = kappa_hi < 0.0 || !misses || product_is_zero(h, d);
    if (t == kInf) { // set, not computed: 0 times infinity is not a number
        out.exact = out.stands;
        out.length = largest > 0.0 ? kInf : 0.0;
        out.fall = kInf;
        return out;
    }
    if (t > 0.0) {
        out.length = std::fmax(0.0, mul_dn(t, largest));
        // The length has been rounded down, by much if it overflows. The fall is one at its end;
        // where it is above 0 it grows with t.
        const double end = std::fmax(0.0, div_dn(out.length, largest));
        const double bent = kappa_hi < 0.0 ? mul_dn(mul_dn(0.5, -kappa_hi), end) : 0.0;
        out.fall = std::fmax(0.0, mul_dn(end, sub_dn(bent, gamma_hi)));
    }
    return out;
}

} // namespace

Index approached_sides(const RaySystem &s, std::span<const double> d) {
    check_system(s);
    check_size(d.size(), s.role.size(), "the direction");
    if (!FpEnvGuard::supported()) {
        return -1;
    }
    const FpEnvGuard guard;
    return approached_body(s, d);
}

void add_correction(std::span<double> hi, std::span<double> lo,
                    std::span<const double> correction) {
    check_size(lo.size(), hi.size(), "the second part of a sum");
    check_size(correction.size(), hi.size(), "the correction");
    const FpEnvGuard guard;
    add_body(hi, lo, correction);
}

RayResidual ray_residuals(const RaySystem &s, std::span<const double> d, const TwoPartVector &e,
                          std::span<const double> y, const TwoPartVector &dy,
                          const RayResiduals &out) {
    check_system(s);
    const std::size_t m = s.rows.exponent.size();
    const std::size_t n = s.lower.size();
    check_size(d.size(), n + m, "the direction");
    check_two_parts(e, n + m, "the correction");
    check_size(out.rows.size(), m, "the residuals of the rows");
    for (std::size_t l = 0; l < e.hi.size(); ++l) {
        if (s.role[l] == RayLabel::kGiven && (e.hi[l] != 0.0 || e.lo[l] != 0.0)) {
            throw std::invalid_argument(
                fmt::format("ray certificate: the given entry of label {} is corrected", l));
        }
    }
    if (!s.reduced.empty()) {
        check_size(y.size(), m, "the multipliers");
        check_two_parts(dy, m, "the correction of the multipliers");
        check_size(out.basic.size(), m, "the residuals of the basic columns");
        check_size(out.reduced.size(), s.reduced.size(), "the residuals of the reduced columns");
        check_size(s.a.start.size(), n + 1, "the start of the columns");
        check_labels(s.a.row, m);
        if (s.h.n != 0) {
            check_size(at(s.h.n), n, "the Hessian");
        }
    }
    if (!FpEnvGuard::supported()) {
        return RayResidual::kInvalid;
    }
    LowRankParts parts_d;
    LowRankParts parts_hi;
    LowRankParts parts_lo;
    if (!s.reduced.empty() && !low_rank_empty(s.h.low_rank)) {
        parts_d.prepare(s.h.low_rank);
        if (!e.hi.empty()) {
            parts_hi.prepare(s.h.low_rank);
            parts_lo.prepare(s.h.low_rank);
        }
    }
    const FpEnvGuard guard;
    return residuals_body(s, d, e, y, dy, out, parts_d, parts_hi, parts_lo);
}

CorrectionJudgement judge_correction(std::span<const double> d, std::span<const double> correction,
                                     double previous_size, Index k, Index structurals) {
    const std::size_t n = at(structurals);
    if (structurals < 0 || d.size() < n || correction.size() < n) {
        throw std::invalid_argument(
            fmt::format("ray certificate: {} and {} entries for {} variables", d.size(),
                        correction.size(), structurals));
    }
    if (k < 1 || k > kMaxRayCorrections) {
        throw std::invalid_argument(
            fmt::format("ray certificate: correction {} of {}", k, kMaxRayCorrections));
    }
    if (!FpEnvGuard::supported()) {
        return {};
    }
    const FpEnvGuard guard;
    return judge_body(d.first(n), correction.first(n), previous_size, k);
}

SideReading read_sides(const RaySystem &s, std::span<const double> d, const TwoPartVector &e,
                       std::span<const double> last, std::span<RealSide> list) {
    check_system(s);
    check_size(d.size(), s.role.size(), "the direction");
    check_two_parts(e, s.role.size(), "the correction");
    check_size(last.size(), s.role.size(), "the last correction");
    if (!FpEnvGuard::supported()) {
        return {};
    }
    const FpEnvGuard guard;
    return sides_body(s, d, e, last, list);
}

RayReport report_ray(const ScaledRows &rows, std::span<const double> row_lower,
                     std::span<const double> row_upper, std::span<const double> lower,
                     std::span<const double> upper, SymCsrView h, std::span<const double> x,
                     std::span<const double> d, double gamma_hi, double kappa_hi,
                     double feasibility_tolerance) {
    check_rows(rows, x.size());
    check_size(row_lower.size(), rows.exponent.size(), "the lower sides of the rows");
    check_size(row_upper.size(), rows.exponent.size(), "the upper sides of the rows");
    check_size(lower.size(), x.size(), "the lower bounds");
    check_size(upper.size(), x.size(), "the upper bounds");
    check_size(d.size(), x.size(), "the direction");
    if (h.n != 0) {
        check_size(at(h.n), x.size(), "the Hessian");
    }
    if (!FpEnvGuard::supported()) {
        return {};
    }
    const FpEnvGuard guard;
    return report_body(rows, row_lower, row_upper, lower, upper, h, x, d, gamma_hi, kappa_hi,
                       feasibility_tolerance);
}

} // namespace hven::detail::cert
