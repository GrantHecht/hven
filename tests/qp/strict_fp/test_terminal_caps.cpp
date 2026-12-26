// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The four tests of an end that may be called optimal, against exact arithmetic on the caller's
// data. No solve: points, labels and prices are put in by hand or drawn.

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <tuple>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/basis_factor.h>
#include <hven/detail/qp/kernel/reduced_hessian.h>
#include <hven/detail/qp/kernel/terminal_caps.h>

#include "qp/support/basis_test_support.h"
#include "qp/support/cert_exact_oracle.h"

#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#elif defined(__aarch64__)
#include "qp/support/fp_control_aarch64.h"
#endif

namespace {

using namespace hven::detail::cert;
using namespace cert_oracle;
using hven::basis_test::Draw;
using S = Standing;
using Values = std::vector<double>;
using Dense = std::vector<Values>;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kEta = std::numeric_limits<double>::denorm_min();
constexpr double kTau = 1e-8; // the default dual tolerance

std::size_t at(Index i) { return static_cast<std::size_t>(i); }

// A sparse H by rows, zeros left out unless `all`.
struct Hessian {
    explicit Hessian(const Dense &h, bool all = false) {
        for (const Values &row : h) {
            for (std::size_t k = 0; k < row.size(); ++k) {
                if (all || row[k] != 0.0) {
                    inner.push_back(static_cast<Index>(k));
                    values.push_back(row[k]);
                }
            }
            outer.push_back(static_cast<Index>(values.size()));
        }
    }
    [[nodiscard]] SymCsrView view() const {
        return {static_cast<Index>(outer.size()) - 1, outer.data(), inner.data(), values.data()};
    }
    std::vector<Index> outer{0};
    std::vector<Index> inner;
    Values values;
};

// A point as a solve would hand it over: `y` in the caller's units, the rows times powers of two.
struct End {
    Dense h, a;
    Values c, x, y;
    Values lower, upper;
    Values row_lower, row_upper;   // the caller's
    Values side_lower, side_upper; // those that multipliers belong to
    std::vector<S> standing;
    std::vector<int> exponent;
    double feasibility_tolerance = 1e-9;
    double dual_tolerance = kTau;
    DualRule rule = DualRule::kOneScale;
    bool stores_zeros = false; // of the rows

    // Without a row, H = 0, every variable free and at 0.
    explicit End(Values cost) : c(std::move(cost)) {
        x.assign(c.size(), 0.0);
        h.assign(c.size(), Values(c.size(), 0.0));
        lower.assign(c.size(), -kInf);
        upper.assign(c.size(), kInf);
        standing.assign(c.size(), S::kBasic);
    }
    End &row(Values entries, double low, double high, S where, double multiplier, int power = 0) {
        a.push_back(std::move(entries));
        row_lower.push_back(low);
        row_upper.push_back(high);
        side_lower.push_back(low);
        side_upper.push_back(high);
        standing.push_back(where);
        y.push_back(multiplier);
        exponent.push_back(power);
        return *this;
    }
    End &column(std::size_t j, double low, double high, double value, S where) {
        lower[j] = low;
        upper[j] = high;
        x[j] = value;
        standing[j] = where;
        return *this;
    }
    [[nodiscard]] bool nonbasic(std::size_t l) const {
        return standing[l] == S::kAtLower || standing[l] == S::kAtUpper;
    }
};

struct Reading {
    TerminalCaps caps;
    Values y, z;
};

// Everything in a reading, to the bit.
std::vector<std::uint64_t> all_of(const Reading &r) {
    const TerminalCaps &c = r.caps;
    std::vector<std::uint64_t> out;
    const auto add = [&out](auto... v) {
        (out.push_back(std::bit_cast<std::uint64_t>(static_cast<double>(v))), ...);
    };
    add(static_cast<int>(c.outcome), static_cast<int>(c.defect), c.label);
    for (const Cap cap : {Cap::kRows, Cap::kSign, Cap::kStationarity, Cap::kComplementarity}) {
        add(c.failed.contains(cap));
    }
    add(c.rows.holds, c.rows.formed, c.rows.failed_rows, c.rows.row, c.rows.violation_absolute,
        c.rows.limit_absolute, c.rows.violation_of_scaled_row, c.rows.over_limit);
    for (const CapReading &t : {c.sign, c.complementarity}) {
        add(t.holds, t.formed, t.size, t.limit, t.relative, t.label);
    }
    const StationarityReading &s = c.stationarity;
    add(s.holds, s.formed, s.largest, s.limit, s.relative, s.label, s.rho, s.floor, s.exact);
    const ColumnTests &b = c.by_column;
    add(b.rows_wrong_sign, b.rows_off_side, b.off_side_by_rounding, b.failed, b.beyond_exact_limit,
        b.largest_quotient, b.quotient_column);
    add(c.tolerance, c.scale, c.objective.lo, c.objective.hi, c.curvature.lo, c.curvature.hi,
        c.wrong_signed.rows, c.wrong_signed.row, c.wrong_signed.bounds, c.wrong_signed.column,
        c.zeroed, c.exact_columns, c.weak_sides, c.weakly_active);
    for (const Values &v : {r.y, r.z}) {
        for (const double x : v) {
            add(x);
        }
    }
    return out;
}

// A second reading with the storage that all readings of this program share, as others have left it
// and with every element set to what no reading writes.
void expect_same_with_kept_work(const TerminalPoint &in, const Reading &first) {
    static CapsWork work;
    for (auto *v : {&work.value, &work.row_max, &work.gradient, &work.gradient_error, &work.w,
                    &work.side, &work.distance, &work.lost}) {
        std::fill(v->begin(), v->end(), kNaN);
        v->push_back(kNaN);
    }
    for (auto *v : {&work.mark, &work.off, &work.beyond_rounding, &work.weak}) {
        std::fill(v->begin(), v->end(), std::uint8_t{0xff});
        v->push_back(0xff);
    }
    work.why.assign(work.why.size() + 1, static_cast<CapsWork::Dropped>(0xff));
    work.held.assign(work.held.size() + 1, static_cast<CapsWork::Held>(0xff));
    Reading again{{}, Values(first.y.size(), kNaN), Values(first.z.size(), kNaN)};
    again.caps = read_terminal_caps(in, again.y, again.z, work);
    EXPECT_EQ(all_of(first), all_of(again));
}

Reading read(const End &p) {
    const std::size_t n = p.c.size();
    const std::size_t m = p.a.size();
    const Hessian h(p.h);
    std::vector<std::int64_t> row_start{0};
    std::vector<std::int64_t> col;
    Values row_value;
    std::vector<Index> col_start{0};
    std::vector<Index> row;
    Values value;
    std::array<Values, 5> scaled; // sides, sides of the multipliers, prices
    for (std::size_t i = 0; i < m; ++i) {
        const int e = p.exponent[i];
        for (std::size_t j = 0; j < n; ++j) {
            if (p.a[i][j] != 0.0 || p.stores_zeros) {
                col.push_back(static_cast<std::int64_t>(j));
                row_value.push_back(std::ldexp(p.a[i][j], e));
            }
        }
        row_start.push_back(static_cast<std::int64_t>(col.size()));
        scaled[0].push_back(std::ldexp(p.row_lower[i], e));
        scaled[1].push_back(std::ldexp(p.row_upper[i], e));
        scaled[2].push_back(std::ldexp(p.side_lower[i], e));
        scaled[3].push_back(std::ldexp(p.side_upper[i], e));
        scaled[4].push_back(std::ldexp(p.y[i], -e));
    }
    for (std::size_t j = 0; j < n; ++j) {
        for (std::size_t i = 0; i < m; ++i) {
            if (p.a[i][j] != 0.0 || p.stores_zeros) {
                row.push_back(static_cast<Index>(i));
                value.push_back(std::ldexp(p.a[i][j], p.exponent[i]));
            }
        }
        col_start.push_back(static_cast<Index>(row.size()));
    }
    TerminalPoint in;
    in.hessian = h.view();
    in.cost = p.c;
    in.rows = {row_start, col, row_value, scaled[0], scaled[1], p.exponent};
    in.columns = {static_cast<Index>(m), col_start, row, value};
    in.side_lower = scaled[2];
    in.side_upper = scaled[3];
    in.lower = p.lower;
    in.upper = p.upper;
    in.x = p.x;
    in.standing = p.standing;
    in.price = scaled[4];
    in.feasibility_tolerance = p.feasibility_tolerance;
    in.dual_tolerance = p.dual_tolerance;
    in.dual_rule = p.rule;
    in.optimality_tolerance = 0.1 * p.dual_tolerance;
    Reading out{{}, Values(m, kNaN), Values(n, kNaN)};
    out.caps = read_terminal_caps(in, out.y, out.z);
    expect_same_with_kept_work(in, out);
    return out;
}

// The set of failed tests as digits, 0 if every one holds: 24 for the second and the fourth.
int failed(const TerminalCaps &caps) {
    int digits = 0;
    int k = 0;
    for (const Cap cap : {Cap::kRows, Cap::kSign, Cap::kStationarity, Cap::kComplementarity}) {
        ++k;
        digits = caps.failed.contains(cap) ? 10 * digits + k : digits;
    }
    EXPECT_EQ(caps.failed.empty(), digits == 0);
    EXPECT_EQ(caps.rows.holds, !caps.failed.contains(Cap::kRows));
    EXPECT_EQ(caps.sign.holds, !caps.failed.contains(Cap::kSign));
    EXPECT_EQ(caps.stationarity.holds, !caps.failed.contains(Cap::kStationarity));
    EXPECT_EQ(caps.complementarity.holds, !caps.failed.contains(Cap::kComplementarity));
    EXPECT_EQ(caps.passed(), digits == 0);
    return digits;
}

class TerminalCapsTest : public ::testing::Test {
  protected:
    void SetUp() override {
        if (!FpEnvGuard::supported()) {
            GTEST_SKIP() << "no guard for this environment";
        }
    }
};

// ---- the exact quantities, from the caller's data ---------------------------------------------

Dyadic exact(double v) { return decode(v); }
Dyadic larger(const Dyadic &a, const Dyadic &b) { return dy_cmp(a, b) >= 0 ? a : b; }
Dyadic dot(const Values &a, const Values &b) {
    Dyadic s = dy_zero();
    for (std::size_t k = 0; k < a.size(); ++k) {
        s = dy_add(s, dy_mul(exact(a[k]), exact(b[k])));
    }
    return s;
}

struct ExactEnd {
    std::vector<Dyadic> w;   // c + H x - A'y
    std::vector<Dyadic> rho; // what no multiplier of a bound can take of it
    Dyadic scale;            // max(1, |c|, |H x|)
    Dyadic curvature;
    Dyadic twice_objective;
    Dyadic complementarity;
    bool sides_exist = true;
};
ExactEnd exact_end(const End &p, const Values &y) {
    ExactEnd out;
    out.scale = exact(1.0);
    out.curvature = out.twice_objective = out.complementarity = dy_zero();
    for (std::size_t j = 0; j < p.c.size(); ++j) {
        const Dyadic hx = dot(p.h[j], p.x);
        out.scale = larger(out.scale, larger(dy_abs(exact(p.c[j])), dy_abs(hx)));
        out.curvature = dy_add(out.curvature, dy_mul(exact(p.x[j]), hx));
        out.twice_objective =
            dy_add(out.twice_objective,
                   dy_mul(exact(p.x[j]), dy_add(hx, dy_mul(exact(2.0), exact(p.c[j])))));
        Dyadic w = dy_add(exact(p.c[j]), hx);
        for (std::size_t i = 0; i < p.a.size(); ++i) {
            w = dy_sub(w, dy_mul(exact(p.a[i][j]), exact(y[i])));
        }
        out.w.push_back(w);
        const Dyadic zero = dy_zero();
        out.rho.push_back(!p.nonbasic(j)                 ? dy_abs(w)
                          : p.lower[j] == p.upper[j]     ? zero
                          : p.standing[j] == S::kAtLower ? larger(zero, dy_neg(w))
                                                         : larger(zero, w));
    }
    for (std::size_t i = 0; i < p.a.size(); ++i) {
        const double side = y[i] > 0.0 ? p.side_lower[i] : p.side_upper[i];
        if (y[i] == 0.0) {
            continue;
        }
        if (std::isinf(side)) {
            out.sides_exist = false;
            continue;
        }
        const Dyadic r = dy_abs(dy_sub(dot(p.a[i], p.x), exact(side)));
        out.complementarity = dy_add(out.complementarity, dy_mul(dy_abs(exact(y[i])), r));
    }
    return out;
}
Dyadic times(double f, const Dyadic &v) { return dy_mul(exact(f), v); }
int compare(double a, const Dyadic &b) { return dy_cmp(exact(a), b); }

// ---- the third test ---------------------------------------------------------------------------

TEST_F(TerminalCapsTest, AResidualJustAboveTheLimit) {
    for (const double part : {0.99, 1.01, 1.5}) {
        SCOPED_TRACE(part);
        End p({part * kTau});
        p.standing[0] = S::kSuperbasic;
        const Reading r = read(p);
        EXPECT_EQ(failed(r.caps), part < 1.0 ? 0 : 3);
        const StationarityReading &s = r.caps.stationarity;
        EXPECT_TRUE(s.formed);
        EXPECT_FALSE(s.exact);
        EXPECT_EQ(s.rho, part * kTau);
        EXPECT_GT(s.floor, 0.0);
        EXPECT_LT(s.floor, 1e-20);
        EXPECT_EQ(s.label, 0);
        EXPECT_EQ(s.limit, 2.0 * pred(kTau));
        EXPECT_EQ(s.largest, add_up(s.rho, s.floor));
        EXPECT_NEAR(s.relative, part * kTau, 1e-20);
        EXPECT_EQ(r.caps.tolerance, pred(kTau));
        EXPECT_EQ(r.z[0], 0.0);
    }
}

// Left sides are rounded up and right sides down: rho = t is within the limit, and the sums with
// `floor` refuse it. One double below, or two, it can be read either way; well below it passes.
TEST_F(TerminalCapsTest, AResidualAtTheLimitIsRefused) {
    const double t = pred(kTau);
    End p({t});
    StationarityReading s = read(p).caps.stationarity;
    EXPECT_FALSE(s.exact);
    EXPECT_EQ(s.rho, t);
    EXPECT_EQ(t + s.floor, s.rho + s.floor); // rounded to nearest it would pass
    EXPECT_FALSE(s.holds);
    p.c[0] = t * (1.0 - 1e-15);
    EXPECT_TRUE(read(p).caps.stationarity.holds);
}

// The same for more limits and for residuals some doubles below them: the right side is rounded
// down, also where t + floor to the nearest double would be larger and would let rho pass.
TEST_F(TerminalCapsTest, TheLimitIsRoundedDown) {
    int told_apart = 0;
    for (int k = 0; k < 16; ++k) {
        const double tau = 1e-8 * (1.0 + 0.0625 * k);
        const double t = pred(tau);
        double rho = t;
        for (int below = 0; below < 4; ++below, rho = pred(rho)) {
            SCOPED_TRACE(k);
            SCOPED_TRACE(below);
            End p({rho});
            p.dual_tolerance = tau;
            const TerminalCaps caps = read(p).caps;
            const StationarityReading &s = caps.stationarity;
            ASSERT_EQ(caps.tolerance, t);
            ASSERT_EQ(s.rho, rho);
            ASSERT_FALSE(s.exact);
            const double left = add_up(rho, s.floor);
            EXPECT_EQ(s.holds, left <= add_dn(t, s.floor));
            told_apart += !s.holds && left <= t + s.floor ? 1 : 0;
        }
    }
    EXPECT_GT(told_apart, 3);
}

// `floor` holds the error of w_j in double, that of H x included: in double w_0 is 0.
TEST_F(TerminalCapsTest, TheFloorHoldsTheRoundingOfTheProductWithH) {
    End p({0.0, 0.0, 0.0});
    p.h = {{0.0, 0.1, 0.7}, {0.1, 0.0, 0.0}, {0.7, 0.0, 0.0}};
    p.x = {0.0, 7e6, -1e6};
    const Reading r = read(p);
    const StationarityReading &s = r.caps.stationarity;
    EXPECT_EQ(s.label, 0);
    EXPECT_EQ(s.rho, 0.0);
    EXPECT_FALSE(s.exact);
    const Dyadic w = dy_abs(exact_end(p, r.y).w[0]);
    EXPECT_GT(dy_cmp(w, exact(1e-11)), 0);
    EXPECT_LT(dy_cmp(w, exact(s.floor)), 0);
    EXPECT_LT(dy_cmp(w, exact(s.largest)), 0);
    EXPECT_TRUE(s.holds);
}

// min -x with x + z = 0 given twice, the multipliers K and -K. Whatever K is, (0, 0) is no optimum
// and (1, -1) is one. At 1e17 the sum in double is 0 where the exact one is -1.
TEST_F(TerminalCapsTest, LargeMultipliersThatCancel) {
    for (const double k : {1.0, 5e7, 1e17}) {
        SCOPED_TRACE(k);
        End p({-1.0, 0.0});
        p.column(0, -1.0, 1.0, 0.0, S::kBasic).column(1, -1.0, 1.0, 0.0, S::kBasic);
        p.row({1.0, 1.0}, 0.0, 0.0, S::kAtLower, k).row({1.0, 1.0}, 0.0, 0.0, S::kAtLower, -k);
        Reading r = read(p);
        EXPECT_EQ(failed(r.caps), 3);
        EXPECT_EQ(r.caps.stationarity.rho, 1.0);
        EXPECT_EQ(r.caps.stationarity.label, 0);
        EXPECT_EQ(r.caps.stationarity.exact, k > 1.0);
        EXPECT_EQ(r.caps.stationarity.floor > r.caps.tolerance, k > 1.0);

        p.column(0, -1.0, 1.0, 1.0, S::kAtUpper).column(1, -1.0, 1.0, -1.0, S::kAtLower);
        r = read(p);
        EXPECT_EQ(failed(r.caps), 0);
        EXPECT_EQ(r.z, (Values{-1.0, 0.0}));
        EXPECT_EQ(r.y, (Values{k, -k}));
        EXPECT_EQ(r.caps.exact_columns, k > 1.0 ? 2 : 0);
    }
}

// The multiplier of the bound of x1 is 1.75e10 and is wrong by more than 1e-6 as a double. That is
// no residual: x1 is at its lower side, and the exact value is positive.
TEST_F(TerminalCapsTest, TheRoundingOfALargeMultiplierIsNoResidual) {
    End p({-1.0, 1.0});
    p.h = {{0.01, 0.0}, {0.0, 0.01}};
    p.column(0, 0.0, 1.0, 0.0, S::kBasic).column(1, 0.0, 1.0, 0.0, S::kAtLower);
    p.row({4e-11, 0.7}, -kInf, 0.0, S::kAtUpper, -2.5e10);
    Reading r = read(p);
    EXPECT_EQ(failed(r.caps), 0);
    EXPECT_EQ(r.z, (Values{0.0, 17500000001.0}));
    EXPECT_LE(r.caps.stationarity.largest, 1e-14);
    EXPECT_EQ(r.caps.exact_columns, 1);
    EXPECT_GT(dy_cmp(dy_abs(dy_sub(exact_end(p, r.y).w[1], exact(r.z[1]))), exact(1e-7)), 0);

    p.standing[1] = S::kSuperbasic;
    r = read(p);
    EXPECT_EQ(failed(r.caps), 3);
    EXPECT_EQ(r.caps.stationarity.label, 1);
}

// With the exact sum the limit is t, not 2 t: here `floor` is above t and w_0 = 1.5 t.
TEST_F(TerminalCapsTest, TheExactSumGetsNoAllowanceForRounding) {
    for (const double part : {0.5, 1.5}) {
        SCOPED_TRACE(part);
        End p({part * 0x1p-26});
        p.dual_tolerance = 0x1p-26;
        p.row({1.0}, 0.0, 0.0, S::kAtLower, 0x1p40).row({1.0}, 0.0, 0.0, S::kAtLower, -0x1p40);
        const StationarityReading s = read(p).caps.stationarity;
        EXPECT_EQ(s.holds, part < 1.0);
        EXPECT_TRUE(s.exact);
        EXPECT_EQ(s.rho, part * 0x1p-26);
        EXPECT_EQ(s.largest, s.rho);
        EXPECT_GT(s.floor, pred(0x1p-26));
        EXPECT_LT(s.largest, s.limit); // although it fails with 1.5
    }
}

// An exact sum that is no double is rounded up: 2^-26 - 2^-90 is within a limit of 2^-26, and
// 2^-26 + 2^-90 is not.
TEST_F(TerminalCapsTest, TheExactResidualIsRoundedUp) {
    for (const bool more : {false, true}) {
        for (const double sign : {-1.0, 1.0}) {
            SCOPED_TRACE(more);
            End p({sign * 0x1p-26});
            p.dual_tolerance = succ(0x1p-26); // t is one double below
            p.row({1.0}, 0.0, 0.0, S::kAtLower, 0x1p60).row({1.0}, 0.0, 0.0, S::kAtLower, -0x1p60);
            p.row({1.0}, 0.0, 0.0, S::kAtLower, (more ? -sign : sign) * 0x1p-90);
            const Reading r = read(p);
            EXPECT_EQ(r.caps.tolerance, 0x1p-26);
            EXPECT_EQ(r.caps.stationarity.rho, more ? succ(0x1p-26) : 0x1p-26);
            EXPECT_EQ(r.caps.stationarity.holds, !more);
        }
    }
}

TEST_F(TerminalCapsTest, TheResidualDependsOnWhereAColumnStands) {
    struct Case {
        S where;
        double low, high, cost;
        int failed;
    };
    for (const Case &c :
         {Case{S::kAtLower, 0.0, 1.0, 1.0, 0}, Case{S::kAtLower, 0.0, 1.0, -1.0, 23},
          Case{S::kAtUpper, -1.0, 0.0, -1.0, 0}, Case{S::kAtUpper, -1.0, 0.0, 1.0, 23},
          Case{S::kAtLower, 0.0, 0.0, -1.0, 0}, Case{S::kAtUpper, 0.0, 0.0, 1.0, 0},
          Case{S::kBasic, 0.0, 0.0, 1.0, 3}, Case{S::kBasic, 0.0, 1.0, 1.0, 3},
          Case{S::kSuperbasic, 0.0, 1.0, -1.0, 3}, Case{S::kTemporary, 0.0, 1.0, 1.0, 23}}) {
        SCOPED_TRACE(c.cost);
        SCOPED_TRACE(static_cast<int>(c.where));
        End p({c.cost});
        p.column(0, c.low, c.high, 0.0, c.where);
        const Reading r = read(p);
        EXPECT_EQ(failed(r.caps), c.failed);
        EXPECT_EQ(r.caps.stationarity.rho, c.failed == 0 ? 0.0 : 1.0);
        // One that is basic with equal sides has its multiplier too, whatever test 3 says.
        EXPECT_EQ(r.z[0], p.nonbasic(0) || c.low == c.high ? c.cost : 0.0);
        EXPECT_EQ(r.caps.sign.size, c.failed == 23 ? 1.0 : 0.0);
        EXPECT_EQ(r.caps.sign.label, c.failed == 23 ? 0 : -1);
        // A temporary's multiplier is not returned.
        const bool returned = c.failed == 23 && p.nonbasic(0);
        EXPECT_EQ(r.caps.wrong_signed.bounds, returned ? 1.0 : 0.0);
        EXPECT_EQ(r.caps.wrong_signed.column, returned ? 0 : -1);
        if (c.low == c.high && p.nonbasic(0)) {
            EXPECT_EQ(r.caps.stationarity.largest, 0.0);
            EXPECT_EQ(r.caps.stationarity.relative, 0.0);
        }
    }
}

// The column that fails is named, and `largest` is that of all: the one is summed exactly and fails
// at 1.1 t, the other passes in double at 0.9 t + floor, which is more.
TEST_F(TerminalCapsTest, TheColumnThatFailsIsNamed) {
    const double t = 0x1p-26;
    for (const std::size_t bad : {std::size_t{0}, std::size_t{1}}) {
        SCOPED_TRACE(bad);
        Values cost(2);
        cost[bad] = 1.1 * t;
        cost[1 - bad] = 0.9 * t;
        End p(cost);
        p.dual_tolerance = t;
        Values big(2, 0.0);
        Values middle(2, 0.0);
        big[bad] = 1.0;
        middle[1 - bad] = 1.0;
        p.row(big, 0.0, 0.0, S::kAtLower, 0x1p40).row(big, 0.0, 0.0, S::kAtLower, -0x1p40);
        p.row(middle, 0.0, 0.0, S::kAtLower, 0x1p24).row(middle, 0.0, 0.0, S::kAtLower, -0x1p24);
        const Reading r = read(p);
        EXPECT_EQ(failed(r.caps), 3);
        EXPECT_EQ(r.caps.exact_columns, 1);
        EXPECT_EQ(r.caps.stationarity.label, static_cast<Index>(bad));
        EXPECT_EQ(r.caps.stationarity.rho, 1.1 * t);
        EXPECT_GT(r.caps.stationarity.largest, 1.2 * t);
        EXPECT_LE(r.caps.stationarity.largest, r.caps.stationarity.limit);
    }
}

// ---- the multipliers and the second test ------------------------------------------------------

// The row 3 x >= 0 with a multiplier of the wrong sign, x at its lower bound with the cost 1.
TEST_F(TerminalCapsTest, ASmallWrongSignIsRemovedBeforeTheRest) {
    for (const int power : {0, 5, -7}) {
        SCOPED_TRACE(power);
        End p({1.0});
        p.column(0, 0.0, 1.0, 0.0, S::kAtLower);
        p.row({3.0}, 0.0, kInf, S::kAtLower, -0.5 * kTau, power);
        Reading r = read(p);
        EXPECT_EQ(failed(r.caps), 0);
        EXPECT_EQ(r.caps.zeroed, 1);
        EXPECT_EQ(r.caps.sign.size, 0.5 * kTau); // read before
        EXPECT_EQ(r.caps.sign.label, 1);
        EXPECT_EQ(r.caps.wrong_signed.rows, 0.0); // read after
        EXPECT_EQ(r.caps.wrong_signed.row, -1);
        EXPECT_EQ(r.y[0], 0.0);
        EXPECT_FALSE(std::signbit(r.y[0]));
        EXPECT_EQ(r.z[0], 1.0); // with it: 1 + 1.5e-8

        p.y[0] = -2.0 * kTau; // it stays, and weights a side that is not there
        r = read(p);
        EXPECT_EQ(failed(r.caps), 24);
        EXPECT_EQ(r.caps.zeroed, 0);
        EXPECT_EQ(r.y[0], -2.0 * kTau);
        EXPECT_GT(r.z[0], 1.0);
        EXPECT_EQ(r.caps.complementarity.size, kInf);
        EXPECT_TRUE(r.caps.complementarity.formed);
        EXPECT_EQ(r.caps.wrong_signed.rows, mul_up(2.0 * kTau, 3.0)); // the caller's 3
        EXPECT_EQ(r.caps.wrong_signed.row, 0);

        p.y[0] = 2.0 * kTau; // the right sign
        r = read(p);
        EXPECT_EQ(failed(r.caps), 0);
        EXPECT_EQ(r.y[0], 2.0 * kTau);
    }
    End small({1.0}); // a row below 1 counts as 1
    small.row({0.25}, 0.0, kInf, S::kAtLower, -1.0);
    EXPECT_EQ(read(small).caps.wrong_signed.rows, succ(1.0));
}

// "Set to 0" and "passes" are one comparison, with the same double.
TEST_F(TerminalCapsTest, TheLimitOfTheSign) {
    const double t = pred(kTau);
    for (const double size : {t, succ(t)}) {
        End p({0.0});
        p.lower[0] = 0.0;
        p.standing[0] = S::kAtLower;
        p.row({1.0}, 0.0, kInf, S::kAtLower, -size);
        const Reading r = read(p);
        EXPECT_EQ(r.caps.sign.limit, t);
        EXPECT_EQ(r.caps.sign.holds, size == t);
        EXPECT_EQ(r.caps.zeroed, size == t ? 1 : 0);
        EXPECT_EQ(r.y[0], size == t ? 0.0 : -size);
    }
}

// What is set to 0 shows in the residual: w = -1.8 t was balanced by y = -0.9 t.
TEST_F(TerminalCapsTest, WhatIsRemovedCountsInTheResidual) {
    End p({-1.8 * kTau});
    p.row({2.0}, 0.0, kInf, S::kAtLower, -0.9 * kTau);
    // With that y nothing would be left over, but for a rounding.
    EXPECT_LE(dy_cmp(exact_end(p, p.y).rho[0], exact(1e-23)), 0);
    const Reading r = read(p);
    EXPECT_EQ(r.y[0], 0.0);
    EXPECT_EQ(r.caps.sign.size, 0.9 * kTau);
    EXPECT_EQ(r.caps.wrong_signed.rows, 0.0);
    EXPECT_EQ(r.caps.stationarity.rho, 1.8 * kTau); // all of 2 |y|
    EXPECT_GE(r.caps.stationarity.largest, 1.8 * kTau);
    EXPECT_EQ(failed(r.caps), 3);
}

TEST_F(TerminalCapsTest, TheSignOfARowMultiplier) {
    struct Case {
        S where;
        double low, high, y;
        bool holds;
    };
    for (const Case &c :
         {Case{S::kAtLower, 0.0, 1.0, 1.0, true}, Case{S::kAtLower, 0.0, 1.0, -1.0, false},
          Case{S::kAtUpper, -1.0, 0.0, -1.0, true}, Case{S::kAtUpper, -1.0, 0.0, 1.0, false},
          Case{S::kAtLower, 0.0, 0.0, -1.0, true}, Case{S::kAtUpper, 0.0, 0.0, 1.0, true},
          Case{S::kTemporary, -1.0, 1.0, 1.0, false},
          Case{S::kTemporary, -1.0, 1.0, -1.0, false}}) {
        SCOPED_TRACE(c.y);
        SCOPED_TRACE(static_cast<int>(c.where));
        End p({c.y});
        p.row({1.0}, c.low, c.high, c.where, c.y);
        const Reading r = read(p);
        EXPECT_EQ(r.caps.sign.holds, c.holds);
        EXPECT_EQ(r.caps.sign.label, c.holds ? -1 : 1);
        EXPECT_EQ(r.caps.sign.size, c.holds ? 0.0 : 1.0);
        EXPECT_EQ(r.caps.wrong_signed.rows, c.holds ? 0.0 : succ(1.0));
        EXPECT_EQ(r.y[0], c.y);
        EXPECT_TRUE(r.caps.stationarity.holds);
    }
    // A price of a row that does not work is no multiplier.
    for (const S where : {S::kBasic, S::kSuperbasic}) {
        End p({0.0});
        p.row({1.0}, -1.0, 1.0, where, 5.0);
        const Reading r = read(p);
        EXPECT_EQ(failed(r.caps), 0);
        EXPECT_EQ(r.y[0], 0.0);
        EXPECT_EQ(r.caps.zeroed, 0);
    }
}

// ---- the fourth and the first test ------------------------------------------------------------

// min x with the row x >= side; the multiplier is 1 and x is above the side by `off`.
End off_side(double side, double off) {
    End p({1.0});
    p.x[0] = side + off;
    p.row({1.0}, side, kInf, S::kAtLower, 1.0);
    return p;
}
TEST_F(TerminalCapsTest, ComplementarityGrowsWithTheObjective) {
    struct Case {
        double side, off;
        bool holds;
    };
    for (const Case &c : {Case{0.0, 0.99e-7, true}, Case{0.0, 1.01e-7, false},
                          Case{0x1p10, 0x1p-14, true}, Case{0x1p10, 0x1p-13, false},
                          Case{-0x1p10, 0x1p-14, true}, Case{-0x1p10, 0x1p-13, false}}) {
        SCOPED_TRACE(c.side);
        SCOPED_TRACE(c.off);
        const TerminalCaps caps = read(off_side(c.side, c.off)).caps;
        EXPECT_EQ(failed(caps), c.holds ? 0 : 4);
        EXPECT_GE(caps.complementarity.size, c.off);
        const double q = std::max(1.0, std::abs(c.side));
        EXPECT_NEAR(caps.complementarity.limit, 1e-7 * q, 1e-10);
        EXPECT_NEAR(caps.complementarity.relative, c.off / q, 1e-3 * c.off);
    }
}

// The limit takes the end of the enclosure that is nearer to 0, not the nearest double, and every
// rounding after it goes down.
TEST_F(TerminalCapsTest, TheLimitTakesALowerBoundOfTheObjective) {
    const auto limit = [](double size) { return mul_dn(mul_dn(100.0, 1e-9), size); };
    for (const double sign : {1.0, -1.0}) {
        SCOPED_TRACE(sign);
        // |q| = 1024 - 2^-60: its nearest double is 1024.
        End p({sign * 1024.0, -sign * 0x1p-60});
        p.x = {1.0, 1.0};
        TerminalCaps caps = read(p).caps;
        EXPECT_EQ(caps.complementarity.limit, limit(pred(1024.0)));
        EXPECT_NE(limit(pred(1024.0)), limit(1024.0));
        EXPECT_EQ(caps.objective.lo, sign > 0.0 ? pred(1024.0) : -1024.0);
        EXPECT_EQ(caps.objective.hi, sign > 0.0 ? 1024.0 : -pred(1024.0));
        // |q| = 1024 + 2^-60.
        p.c[1] = sign * 0x1p-60;
        caps = read(p).caps;
        EXPECT_EQ(caps.complementarity.limit, limit(1024.0));
        // |q| below 1 counts as 1.
        p.c = {sign * 0.5, 0.0};
        EXPECT_EQ(read(p).caps.complementarity.limit, limit(1.0));
    }
}

TEST_F(TerminalCapsTest, TheObjectiveAndTheCurvature) {
    End p({-3.0, 0.0});
    p.h = {{2.0, 1.0}, {1.0, -4.0}};
    p.x = {1.0, 0.5};
    Reading r = read(p); // x'Hx = 2 + 1 - 1, q = -3 + 1
    EXPECT_EQ(r.caps.curvature.lo, 2.0);
    EXPECT_EQ(r.caps.curvature.hi, 2.0);
    EXPECT_EQ(r.caps.objective.lo, -2.0);
    EXPECT_EQ(r.caps.objective.hi, -2.0);
    // In double both are 0; exactly they are below it.
    End q({0x1p-600, 0x1p-600});
    q.x = {1.0, pred(-1.0)};
    q.h = {{-0x1p-1000, 0.0}, {0.0, 0.0}};
    q.x[0] = 0x1p-300;
    q.x[1] = -succ(0x1p-300);
    r = read(q);
    EXPECT_LT(r.caps.objective.hi, 0.0 + kEta);
    EXPECT_LT(r.caps.objective.lo, 0.0);
    EXPECT_LE(r.caps.curvature.hi, 0.0);
    EXPECT_EQ(r.caps.curvature.lo, -kEta); // -2^-1600
    // Half of the smallest subnormal is none: q = 2^-1074 / 2 with x'Hx = 2^-1074.
    End s({0.0});
    s.h = {{kEta}};
    s.x = {1.0};
    r = read(s);
    EXPECT_EQ(r.caps.curvature.lo, kEta);
    EXPECT_EQ(r.caps.objective.lo, 0.0);
    EXPECT_EQ(r.caps.objective.hi, kEta);
    // 3 and -1 times 2^-1075: in double halves are rounded to an even number, here above the value.
    for (const double units : {3.0, -1.0}) {
        End t({units * 0x1p-600});
        t.x = {0x1p-475};
        r = read(t);
        EXPECT_EQ(r.caps.objective.lo, units > 0.0 ? kEta : -kEta);
        EXPECT_EQ(r.caps.objective.hi, units > 0.0 ? 2.0 * kEta : 0.0);
    }
    // Terms that overflow and cancel do no harm; a result that overflows is none.
    End big({1e300, -1e300});
    big.x = {1e10, 1e10};
    r = read(big);
    EXPECT_EQ(r.caps.objective.lo, 0.0);
    EXPECT_EQ(r.caps.objective.hi, 0.0);
    big.x[1] = 0.0;
    r = read(big);
    EXPECT_FALSE(r.caps.objective.formed());
    EXPECT_EQ(r.caps.objective.lo, -kInf);
    EXPECT_EQ(r.caps.objective.hi, kInf);
    EXPECT_TRUE(r.caps.curvature.formed());
}

TEST_F(TerminalCapsTest, TheScale) {
    End p({3.0, -5.0});
    EXPECT_LE(read(p).caps.scale, 5.0);
    EXPECT_NEAR(read(p).caps.scale, 5.0, 1e-14);
    p.h[0][0] = 2.0;
    p.x[0] = 8.0;
    EXPECT_NEAR(read(p).caps.scale, 16.0, 1e-13);
    EXPECT_EQ(read(End({0.5})).caps.scale, 1.0);
    p.dual_tolerance = 0.0;
    EXPECT_TRUE(std::isnan(read(p).caps.scale));
}

// The distance is rounded on the kernel's row, where it can be subnormal or 0 although it is
// neither in the caller's units.
TEST_F(TerminalCapsTest, ADistanceThatIsSubnormalOnTheScaledRow) {
    for (const double units : {0.25, 0.5, 1.25, 1.5, 2.5, 4.5}) {
        SCOPED_TRACE(units);
        End p({1.0});
        p.x[0] = std::ldexp(units, -974); // times 2^-100: `units` times the smallest double
        p.row({1.0}, 0.0, kInf, S::kAtLower, 1.0, -100);
        const Reading r = read(p);
        EXPECT_EQ(failed(r.caps), 0);
        EXPECT_EQ(r.y, (Values{1.0}));
        EXPECT_GE(r.caps.complementarity.size, p.x[0]);
        EXPECT_LE(r.caps.complementarity.size, std::ldexp(units + 2.0, -974));
    }
}

// 1 and many terms below half a unit in its last place: none of them may be lost.
TEST_F(TerminalCapsTest, ComplementarityIsSummedUpward) {
    End p({60.0});
    p.row({1.0}, -1.0, kInf, S::kAtLower, 1.0);
    for (int i = 1; i < 60; ++i) {
        p.row({1.0}, -0.9 * 0x1p-54, kInf, S::kAtLower, 1.0);
    }
    const Reading r = read(p);
    EXPECT_TRUE(r.caps.stationarity.holds);
    const Dyadic sum = exact_end(p, r.y).complementarity;
    EXPECT_GT(dy_cmp(sum, exact(1.0 + 0x1p-49)), 0);
    EXPECT_GE(compare(r.caps.complementarity.size, sum), 0);
    EXPECT_LE(r.caps.complementarity.size, 1.0 + 0x1p-45);
}

// The multiplier belongs to `side_lower` and `side_upper`, not to the sides of the first test.
// Sides that cross by a rounding: 1e-9 and 0, read at 0.5e-9.
TEST_F(TerminalCapsTest, TheTwoPairsOfSides) {
    End p({1e3});
    p.x[0] = 0.5e-9;
    p.row({1.0}, 1e-9, 0.0, S::kAtLower, 1e3);
    p.side_lower[0] = p.side_upper[0] = 0.5e-9;
    Reading r = read(p);
    EXPECT_EQ(failed(r.caps), 0);
    EXPECT_LT(r.caps.complementarity.size, 1e-300);
    p.side_lower[0] = 1e-9; // 1e3 times 0.5e-9
    EXPECT_EQ(failed(read(p).caps), 4);

    // Beyond the caller's side by more than the tolerance, whatever the kernel's side is.
    End q({0.0});
    q.x[0] = 1.5e-9;
    q.row({1.0}, -kInf, 0.0, S::kAtUpper, 0.0);
    q.side_upper[0] = 1.5e-9;
    r = read(q);
    EXPECT_EQ(failed(r.caps), 1);
    q.row_upper[0] = 1e-9;
    EXPECT_EQ(failed(read(q).caps), 0);
}

TEST_F(TerminalCapsTest, TheRowReadingInBothUnits) {
    End p({0.0});
    p.x[0] = 3.0;
    p.row({1.0}, -kInf, 1.0, S::kBasic, 0.0, 4).row({1.0}, -kInf, 2.0, S::kBasic, 0.0, -3);
    RowReading r = read(p).caps.rows;
    EXPECT_FALSE(r.holds);
    EXPECT_TRUE(r.formed);
    EXPECT_EQ(r.failed_rows, 2);
    EXPECT_EQ(r.row, 0);
    EXPECT_EQ(r.violation_absolute, 2.0);
    EXPECT_EQ(r.violation_of_scaled_row, 32.0);
    EXPECT_NEAR(r.limit_absolute, 1e-9, 1e-14);
    EXPECT_NEAR(r.over_limit, 2e9, 1e5);
    p.row_upper = p.side_upper = {4.0, 4.0};
    r = read(p).caps.rows;
    EXPECT_TRUE(r.holds);
    EXPECT_EQ(r.over_limit, 0.0);
    r = read(End({0.0})).caps.rows; // no row
    EXPECT_TRUE(r.holds && r.formed);
    EXPECT_EQ(r.row, -1);
    EXPECT_EQ(r.violation_absolute, 0.0);
    EXPECT_EQ(r.violation_of_scaled_row, 0.0);
}

TEST_F(TerminalCapsTest, EveryTestIsReadAndEveryFailureNamed) {
    End p({1.0, 0.0});
    p.x = {1.0, 0.0};
    p.lower[1] = 0.0;
    p.standing[1] = S::kAtLower;
    p.row({2.0, 0.0}, -kInf, 0.0, S::kBasic, 0.0);   // violated by 2
    p.row({0.0, 1.0}, -5.0, kInf, S::kAtLower, 1.0); // off its side by 5; z1 = -1
    Reading r = read(p);
    EXPECT_EQ(failed(r.caps), 1234);
    EXPECT_EQ(r.caps.failed.first(), Cap::kRows);
    EXPECT_EQ(r.caps.rows.violation_absolute, 2.0);
    EXPECT_EQ(r.caps.sign.size, 1.0);
    EXPECT_NEAR(r.caps.stationarity.largest, 1.0, 1e-14);
    EXPECT_NEAR(r.caps.complementarity.size, 5.0, 1e-14);
    EXPECT_EQ(r.y, (Values{0.0, 1.0}));
    EXPECT_EQ(r.z, (Values{0.0, -1.0}));
    p.row_upper[0] = p.side_upper[0] = 3.0;
    r = read(p);
    EXPECT_EQ(failed(r.caps), 234);
    EXPECT_EQ(r.caps.failed.first(), Cap::kSign);
    p.c[1] = 1.0;
    r = read(p);
    EXPECT_EQ(failed(r.caps), 34);
    EXPECT_EQ(r.caps.failed.first(), Cap::kStationarity);
    p.c[0] = 0.0;
    r = read(p);
    EXPECT_EQ(failed(r.caps), 4);
    EXPECT_EQ(r.caps.failed.first(), Cap::kComplementarity);
    p.side_lower[1] = p.row_lower[1] = 0.0;
    r = read(p);
    EXPECT_EQ(failed(r.caps), 0);
    EXPECT_EQ(r.caps.failed.first(), Cap::kNone);
}

// Four numbers by hand, one for each test, and then the same row with a multiplier so small that it
// is removed: what the caller gets has no wrong sign left, the second test has read one.
TEST_F(TerminalCapsTest, WhatEachTestReads) {
    End p({0.0});
    p.x[0] = 0x1p-12;
    p.row({4.0}, -1.0, 0.0, S::kAtUpper, 1.0);
    Reading r = read(p);
    EXPECT_EQ(failed(r.caps), 1234);
    EXPECT_EQ(r.caps.failed.first(), Cap::kRows);
    EXPECT_EQ(r.caps.rows.violation_absolute, 0x1p-10);
    EXPECT_EQ(r.caps.sign.size, 1.0);
    EXPECT_GE(r.caps.stationarity.largest, 4.0);
    EXPECT_LE(r.caps.stationarity.largest, 4.0 + kTau);
    EXPECT_GE(r.caps.complementarity.size, 1.0 + 0x1p-10);
    EXPECT_LE(r.caps.complementarity.size, 1.0 + 0x1p-10 + 1e-14);
    EXPECT_EQ(r.caps.wrong_signed.rows, succ(4.0));
    EXPECT_EQ(r.caps.wrong_signed.bounds, 0.0);
    EXPECT_EQ(r.y, (Values{1.0}));
    p.x[0] = 0.0;
    p.y[0] = 0.5 * kTau;
    r = read(p);
    EXPECT_EQ(failed(r.caps), 0);
    EXPECT_EQ(r.caps.sign.size, 0.5 * kTau);
    EXPECT_EQ(r.caps.wrong_signed.rows, 0.0);
    EXPECT_EQ(r.y, (Values{0.0}));

    End q({-1.0});
    q.h[0][0] = 3.0;
    q.column(0, 0.0, 0.1, 0.1, S::kAtUpper);
    const TerminalCaps caps = read(q).caps;
    EXPECT_EQ(failed(caps), 0);
    EXPECT_EQ(caps.curvature.lo, 0x1.eb851eb851eb9p-6);
    EXPECT_EQ(caps.curvature.hi, 0x1.eb851eb851ebap-6);
    EXPECT_EQ(caps.objective.lo, -0x1.5c28f5c28f5c3p-4);
    EXPECT_EQ(caps.objective.hi, -0x1.5c28f5c28f5c2p-4);
}

// ---- values that are not finite ---------------------------------------------------------------

TEST_F(TerminalCapsTest, AMultiplierThatIsNotFinite) {
    // 2^33 times the stored price 1.5e300 is beyond the largest double.
    const std::array<std::int64_t, 2> start{0, 1};
    const std::array<std::int64_t, 1> col{0};
    const std::array<Index, 3> col_start{0, 1, 1};
    const std::array<Index, 1> row{0};
    const std::array<Index, 3> outer{0, 0, 0};
    const Values entry{1.0};
    const Values low{0.0};
    const Values high{kInf};
    const std::array<int, 1> exponent{33};
    const Values cost{2.0, 1.0};
    const Values x{3.0, 0.0};
    const Values lower{0.0, 0.0};
    const Values upper{5.0, 1.0};
    const Values price{1.5e300};
    std::array<S, 3> standing{S::kBasic, S::kAtLower, S::kAtLower};
    TerminalPoint in;
    in.hessian = {2, outer.data(), nullptr, nullptr};
    in.cost = cost;
    in.rows = {start, col, entry, low, high, exponent};
    in.columns = {1, col_start, row, entry};
    in.side_lower = low;
    in.side_upper = high;
    in.lower = lower;
    in.upper = upper;
    in.x = x;
    in.standing = standing;
    in.price = price;
    in.feasibility_tolerance = 1e-9;
    in.dual_tolerance = kTau;
    Values y(1, kNaN);
    Values z(2, kNaN);
    TerminalCaps caps = read_terminal_caps(in, y, z);
    EXPECT_EQ(caps.outcome, CapsOutcome::kNonfiniteMultiplier);
    EXPECT_EQ(caps.label, 2);
    EXPECT_EQ(y, (Values{0.0}));
    EXPECT_EQ(z, (Values{0.0, 0.0})); // the finite one too
    // What needs x only is there, and nothing else.
    EXPECT_EQ(failed(caps), 234);
    EXPECT_TRUE(caps.rows.holds && caps.rows.formed);
    EXPECT_FALSE(caps.sign.formed || caps.stationarity.formed || caps.complementarity.formed);
    for (const double size :
         {caps.sign.size, caps.sign.relative, caps.stationarity.largest, caps.stationarity.relative,
          caps.complementarity.size, caps.wrong_signed.rows, caps.wrong_signed.bounds}) {
        EXPECT_EQ(size, kInf);
    }
    EXPECT_EQ(caps.objective.lo, 6.0);
    EXPECT_EQ(caps.objective.hi, 6.0);
    EXPECT_NEAR(caps.scale, 2.0, 1e-14);
    EXPECT_GT(caps.tolerance, 0.0);
    standing[2] = S::kBasic; // then it is no multiplier
    caps = read_terminal_caps(in, y, z);
    EXPECT_EQ(failed(caps), 3);

    // The multiplier of a bound: 2e308.
    End q({1e308, 1.0});
    q.column(0, 0.0, 1.0, 0.0, S::kAtLower).column(1, 0.0, 1.0, 0.0, S::kAtLower);
    q.row({1.0, 0.0}, -kInf, 0.0, S::kAtUpper, -1e308);
    const Reading r = read(q);
    EXPECT_EQ(r.caps.outcome, CapsOutcome::kNonfiniteMultiplier);
    EXPECT_EQ(r.caps.label, 0);
    EXPECT_EQ(r.y, (Values{0.0}));
    EXPECT_EQ(r.z, (Values{0.0, 0.0}));    // the finite one too
    q.column(0, 0.0, 1.0, 0.0, S::kBasic); // not returned: a residual
    EXPECT_EQ(failed(read(q).caps), 3);
}

// The power of two alone, 2^1030, is not finite.
TEST_F(TerminalCapsTest, APriceTimesALargePower) {
    const std::array<std::int64_t, 2> start{0, 0};
    const std::array<double, 1> low{0.0};
    const std::array<double, 1> high{kInf};
    const std::array<int, 1> exponent{1030};
    const std::array<double, 1> price{1e-20};
    const std::array<S, 1> standing{S::kAtLower};
    const std::array<Index, 1> none{0};
    TerminalPoint in;
    in.hessian = {0, none.data(), nullptr, nullptr};
    in.rows = {start, {}, {}, low, high, exponent};
    in.columns = {1, none, {}, {}};
    in.side_lower = low;
    in.side_upper = high;
    in.standing = standing;
    in.price = price;
    in.feasibility_tolerance = 1e-9;
    in.dual_tolerance = kTau;
    std::array<double, 1> y{};
    const TerminalCaps caps = read_terminal_caps(in, y, {});
    EXPECT_EQ(failed(caps), 0);
    EXPECT_EQ(y[0], std::ldexp(1e-20, 1030));
}

// Only the objective overflows, 1e310: the fourth test fails, and what is returned stays.
TEST_F(TerminalCapsTest, AnObjectiveThatIsNotFinite) {
    End p({1e300});
    p.column(0, 0.0, 1e12, 1e10, S::kBasic);
    p.row({1.0}, 1e10, kInf, S::kAtLower, 1e300);
    const Reading r = read(p);
    EXPECT_EQ(failed(r.caps), 4);
    EXPECT_FALSE(r.caps.complementarity.formed);
    EXPECT_LT(r.caps.complementarity.size, kInf);
    EXPECT_TRUE(std::isnan(r.caps.complementarity.limit));
    EXPECT_EQ(r.caps.complementarity.relative, kInf);
    EXPECT_EQ(r.y[0], 1e300);
}

// The first entry of H x is inf - inf in double. Then there is no scale: the second test and the
// third fail, and nothing is set to 0. The multipliers are summed exactly and returned.
TEST_F(TerminalCapsTest, AProductWithHThatIsNotFinite) {
    End p({1.0, 0.0, 0.0});
    p.h = {{0.0, 1e300, -1e300}, {1e300, 0.0, 0.0}, {-1e300, 0.0, 0.0}};
    p.x = {0.0, 1e10, 1e10};
    p.lower[0] = 0.0;
    p.standing[0] = S::kAtLower;
    p.row({1.0, 0.0, 0.0}, -1.0, 0.0, S::kAtLower, -1e-20);
    p.side_lower[0] = 0.0;
    p.side_upper[0] = 1.0;
    const Reading r = read(p);
    EXPECT_EQ(failed(r.caps), 23);
    EXPECT_TRUE(std::isnan(r.caps.tolerance) && std::isnan(r.caps.scale));
    EXPECT_FALSE(r.caps.sign.formed || r.caps.stationarity.formed);
    EXPECT_EQ(r.caps.sign.size, 1e-20);
    EXPECT_EQ(r.caps.stationarity.largest, 0.0);
    EXPECT_EQ(r.caps.exact_columns, 3);
    EXPECT_EQ(r.caps.zeroed, 0);
    EXPECT_EQ(r.y[0], -1e-20);
    EXPECT_EQ(r.z[0], 1.0);
}

// H x and c are finite in column 0, their sum is not, and the multiplier takes it: w_0 = 0. The
// column after it has a residual, for which nothing was formed in double.
TEST_F(TerminalCapsTest, AGradientThatOverflowsAndAToleranceThatDoesNot) {
    End p({0x1.8p1023, 0x1p1010, 0.0});
    p.h = {{0.0, 0.0, 0x1p1000}, {0.0, 0.0, 0.0}, {0x1p1000, 0.0, 0.0}};
    p.x = {0.0, 0.0, 0x1p23};
    p.row({2.0, 0.0, 0.0}, 0.0, 0.0, S::kAtLower, 0x1.4p1023);
    const Reading r = read(p);
    EXPECT_TRUE(std::isfinite(r.caps.tolerance));
    EXPECT_LT(r.caps.tolerance, 0x1p1000);
    EXPECT_EQ(failed(r.caps), 3);
    EXPECT_EQ(r.caps.stationarity.label, 1);
    EXPECT_EQ(r.caps.stationarity.rho, 0x1p1010);
    EXPECT_EQ(r.caps.exact_columns, 3);
}

// What could not be formed counts as infinite, and is not said to be formed.
TEST_F(TerminalCapsTest, AResidualThatIsNoNumber) {
    End p({kNaN});
    p.lower[0] = -1.0;
    p.standing[0] = S::kTemporary;
    const TerminalCaps caps = read(p).caps;
    EXPECT_FALSE(caps.stationarity.formed || caps.sign.formed);
    EXPECT_FALSE(caps.stationarity.holds || caps.sign.holds);
    for (const double size : {caps.stationarity.largest, caps.stationarity.relative, caps.sign.size,
                              caps.sign.relative}) {
        EXPECT_EQ(size, kInf);
    }
}

// Without a tolerance the tests that need one fail, also if there is no column to test.
TEST_F(TerminalCapsTest, WithoutAColumnAndWithoutATolerance) {
    End p(Values{});
    EXPECT_EQ(failed(read(p).caps), 0);
    p.dual_tolerance = kNaN;
    EXPECT_EQ(failed(read(p).caps), 23);
}

// ---- the input --------------------------------------------------------------------------------

TEST_F(TerminalCapsTest, WhatIsNoFinishedPoint) {
    End good({1.0});
    good.column(0, 0.0, 2.0, 0.0, S::kAtLower);
    good.row({1.0}, -1.0, kInf, S::kBasic, 0.0);
    ASSERT_EQ(failed(read(good).caps), 0);
    EXPECT_EQ(read(good).caps.defect, PointDefect::kNone);
    const auto defect = [&](auto &&change, Index label) {
        End p = good;
        change(p);
        const Reading r = read(p);
        EXPECT_EQ(r.caps.outcome, CapsOutcome::kNotAnEnd);
        EXPECT_EQ(r.caps.label, label);
        EXPECT_EQ(failed(r.caps), 1234);
        EXPECT_FALSE(r.caps.rows.formed);
        EXPECT_EQ(r.caps.rows.violation_absolute, kInf);
        EXPECT_EQ(r.y, (Values{0.0}));
        EXPECT_EQ(r.z, (Values{0.0}));
        return r.caps.defect;
    };
    EXPECT_EQ(defect([](End &p) { p.x[0] = kNaN; }, 0), PointDefect::kNotFinite);
    EXPECT_EQ(defect([](End &p) { p.x[0] = kInf; }, 0), PointDefect::kNotFinite);
    EXPECT_EQ(defect([](End &p) { p.x[0] = -kEta; }, 0), PointDefect::kOutsideBox);
    EXPECT_EQ(defect([](End &p) { p.x[0] = succ(2.0); }, 0), PointDefect::kOutsideBox);
    EXPECT_EQ(defect([](End &p) { p.x[0] = kEta; }, 0), PointDefect::kOffItsSide);
    EXPECT_EQ(defect([](End &p) { p.standing[0] = S::kAtUpper; }, 0), PointDefect::kOffItsSide);
    EXPECT_EQ(defect([](End &p) { p.standing[1] = S::kAtUpper; }, 1), PointDefect::kNoSide);
    for (const S where : {S::kSuperbasic, S::kTemporary}) {
        const auto column = [&](End &p) {
            p.upper[0] = 0.0;
            p.standing[0] = where;
        };
        EXPECT_EQ(defect(column, 0), PointDefect::kFixedAndFree);
    }
}

// A row whose two sides are equal, while the kernel has moved its own apart: the slack stands
// between those, superbasic or temporary, at a point that is good.
TEST_F(TerminalCapsTest, AnEqualityRowWhoseSlackIsFree) {
    for (const S where : {S::kSuperbasic, S::kTemporary}) {
        SCOPED_TRACE(static_cast<int>(where));
        for (const double curvature : {0.0, 1.0}) {
            End p({0.0});
            p.h[0][0] = curvature;
            p.column(0, -1.0, 1.0, 0.0, S::kBasic);
            p.row({1.0}, 0.0, 0.0, where, 0.0, 3);
            for (const double x : {0.0, 0.5e-9, -0.5e-9}) { // within the tolerance of the row
                p.x[0] = x;
                const Reading r = read(p);
                EXPECT_EQ(r.caps.outcome, CapsOutcome::kPassed);
                EXPECT_EQ(r.caps.defect, PointDefect::kNone);
                EXPECT_EQ(r.caps.label, -1);
                EXPECT_EQ(failed(r.caps), 0);
                EXPECT_EQ(r.caps.weak_sides, 0);
            }
        }
    }
    // The multiplier of a temporary is no multiplier of a side, also here.
    End p({0.0});
    p.row({1.0}, 0.0, 0.0, S::kTemporary, 0.5 * kTau);
    Reading r = read(p);
    EXPECT_EQ(failed(r.caps), 0);
    EXPECT_EQ(r.caps.zeroed, 1);
    EXPECT_EQ(r.caps.sign.size, 0.5 * kTau);
    EXPECT_EQ(r.y, (Values{0.0}));
    p.c[0] = p.y[0] = 1.0;
    r = read(p);
    EXPECT_EQ(failed(r.caps), 2);
    EXPECT_EQ(r.caps.sign.size, 1.0);
    EXPECT_EQ(r.caps.sign.label, 1);
}

TEST_F(TerminalCapsTest, SizesAreChecked) {
    const Values one(1, 0.0);
    const std::vector<Index> start{0, 0};
    const std::vector<S> standing(1, S::kBasic);
    const std::vector<std::int64_t> no_rows{0};
    TerminalPoint in;
    in.hessian = {1, start.data(), nullptr, nullptr};
    in.cost = in.lower = in.upper = in.x = one;
    in.columns = {0, start, {}, {}};
    in.standing = standing;
    in.rows.start = no_rows;
    in.feasibility_tolerance = 1e-9;
    in.dual_tolerance = kTau;
    Values z(1);
    EXPECT_EQ(failed(read_terminal_caps(in, {}, z)), 0);
    EXPECT_THROW((void)read_terminal_caps(in, {}, {}), std::invalid_argument);
    EXPECT_THROW((void)read_terminal_caps(in, z, z), std::invalid_argument);
    TerminalPoint bad = in;
    bad.cost = {};
    EXPECT_THROW((void)read_terminal_caps(bad, {}, z), std::invalid_argument);
    bad = in;
    bad.standing = {};
    EXPECT_THROW((void)read_terminal_caps(bad, {}, z), std::invalid_argument);
    bad = in;
    bad.hessian.n = 0;
    EXPECT_THROW((void)read_terminal_caps(bad, {}, z), std::invalid_argument);
    bad = in;
    const std::vector<Index> row{0};
    const std::vector<Index> filled{0, 1};
    bad.columns = {0, filled, row, one}; // there is no row 0
    EXPECT_THROW((void)read_terminal_caps(bad, {}, z), std::invalid_argument);
}

// One column and two rows, x = 0: the first row has an entry, the second one none.
TEST_F(TerminalCapsTest, AMalformedViewByRowsIsRefused) {
    using Starts = std::vector<std::int64_t>;
    const Values one(1, 0.0);
    const Values entry(1, 1.0);
    const Values low(2, -kInf);
    const Values high(2, kInf);
    const Values price(2, 0.0);
    const std::vector<int> exponent(2, 0);
    const std::vector<Index> no_hessian{0, 0};
    const std::vector<Index> column_start{0, 1};
    const std::vector<Index> row{0};
    const std::vector<S> standing(3, S::kBasic);
    const auto read_with = [&](const Starts &start, const Starts &column, const Values &value) {
        TerminalPoint in;
        in.hessian = {1, no_hessian.data(), nullptr, nullptr};
        in.cost = in.lower = in.upper = in.x = one;
        in.columns = {2, column_start, row, entry};
        in.rows = {start, column, value, low, high, exponent};
        in.side_lower = low;
        in.side_upper = high;
        in.standing = standing;
        in.price = price;
        in.feasibility_tolerance = 1e-9;
        in.dual_tolerance = kTau;
        Values y(2);
        Values z(1);
        return read_terminal_caps(in, y, z);
    };
    EXPECT_TRUE(read_with({0, 1, 1}, {0}, entry).passed());
    EXPECT_THROW((void)read_with({0, 1, 1}, {5}, entry), std::invalid_argument); // no column 5
    EXPECT_THROW((void)read_with({0, 1, 1}, {1}, entry), std::invalid_argument);
    EXPECT_THROW((void)read_with({0, 1, 1}, {-1}, entry), std::invalid_argument);
    EXPECT_THROW((void)read_with({1, 1, 1}, {0}, entry), std::invalid_argument);
    EXPECT_THROW((void)read_with({0, 2, 1}, {0}, entry), std::invalid_argument);
    EXPECT_THROW((void)read_with({0, 1}, {0}, entry), std::invalid_argument);
    EXPECT_THROW((void)read_with({}, {0}, entry), std::invalid_argument);
    EXPECT_THROW((void)read_with({0, 1, 2}, {0}, entry), std::invalid_argument);
    EXPECT_THROW((void)read_with({0, 1, 1}, {0}, {}), std::invalid_argument);
}

// ---- against exact arithmetic -----------------------------------------------------------------

double small(Draw &draw) { return static_cast<double>(draw.below(9) - 4); }

// Points around the limits of every test: multipliers up to 2^44, rows times powers of two, and the
// cost moved from a stationary one by fractions of the tolerance. H is a diagonal with entries >= 0
// if `convex`.
End random_end(Draw &draw, bool convex) {
    const std::size_t n = at(1 + draw.below(4));
    const std::size_t m = at(draw.below(4));
    End p(Values(n, 0.0));
    p.dual_tolerance = draw.below(2) == 0 ? 1e-8 : 1e-5;
    for (std::size_t j = 0; j < n; ++j) {
        const double whole = small(draw);
        const double x = whole * (draw.below(3) == 0 ? 0.1 : 1.0);
        switch (draw.below(6)) {
        case 0:
            p.column(j, x, x + 3.0, x, S::kAtLower);
            break;
        case 1:
            p.column(j, x - 3.0, x, x, S::kAtUpper);
            break;
        case 2:
            p.column(j, x, x, x, S::kAtLower);
            break;
        case 3:
            p.column(j, x - 1.0, x + 1.0, x, S::kTemporary);
            break;
        default:
            p.column(j, x - 1.0, kInf, x, S::kBasic);
        }
        for (std::size_t k = 0; k <= j; ++k) {
            const double v = 0.3 * small(draw);
            const bool none = draw.below(2) == 0 || (convex && k != j);
            p.h[j][k] = p.h[k][j] = none ? 0.0 : convex ? std::abs(v) : v;
        }
    }
    const double large = std::ldexp(1.0, static_cast<int>(11 * draw.below(5)));
    // Then the multipliers cancel in every column, and t stays small beside the rounding of the
    // sums.
    const bool cancel = draw.below(3) == 0;
    Values sum(n, 0.0);
    for (std::size_t i = 0; i < m; ++i) {
        Values entries(n);
        double activity = 0.0;
        for (std::size_t j = 0; j < n; ++j) {
            const double whole = small(draw);
            entries[j] = whole * (draw.below(3) == 0 ? 0.7 : 1.0);
            activity += entries[j] * p.x[j];
        }
        const Index nudge = draw.below(12);
        const double off = nudge == 0 ? 3e-9 : nudge == 1 ? 1e-7 : 0.0;
        double y = static_cast<double>(1 + draw.below(5)) * large;
        const int power = static_cast<int>(draw.below(21)) - 10;
        S where = S::kBasic;
        double low = activity - 2.0;
        double high = kInf;
        switch (draw.below(5)) {
        case 0:
            where = S::kAtLower;
            low = activity - off;
            break;
        case 1:
            where = S::kAtUpper;
            low = -kInf;
            high = activity + off;
            y = -y;
            break;
        case 2:
            where = S::kAtLower;
            low = high = activity;
            y = draw.below(2) == 0 ? y : -y;
            break;
        case 3: // the sides can be equal: the kernel has moved its own
            where = S::kTemporary;
            if (draw.below(2) == 0) {
                low = high = activity;
            }
            y = 0.0;
            break;
        default:
            y = 0.0;
        }
        const Index wrong = draw.below(8);
        const auto part = static_cast<double>(draw.below(3));
        if (wrong < 2 && where != S::kBasic) { // a small one, of the wrong sign half the time
            y = p.dual_tolerance * (0.4 + 0.8 * part) * (wrong == 0 ? 1.0 : -1.0);
        }
        if (draw.below(30) == 0) { // the caller's side is violated
            low = std::isinf(low) ? low : low + 1e-8;
        }
        p.row(entries, low, std::max(low, high), where, y, power);
        if (cancel && y != 0.0) { // the same row again as an equality with the opposite multiplier
            p.row(entries, activity, activity, S::kAtLower, -y, power);
            continue;
        }
        for (std::size_t j = 0; j < n; ++j) {
            sum[j] += entries[j] * y;
        }
    }
    for (std::size_t j = 0; j < n; ++j) {
        double cost = sum[j];
        for (std::size_t k = 0; k < n; ++k) {
            cost -= p.h[j][k] * p.x[k];
        }
        const auto z = static_cast<double>(draw.below(3));
        if (p.nonbasic(j)) {
            cost += p.standing[j] == S::kAtLower ? z : -z;
        }
        const Index step = draw.below(24);
        p.c[j] = cost + (step < 8 ? p.dual_tolerance * 0.4 * static_cast<double>(step - 4) : 0.0);
    }
    return p;
}

// Not on the wrong side of the exact value, and off it by a few units in the last place only.
testing::AssertionResult close_above(double v, const Dyadic &e) {
    const Dyadic slack = dy_add(dy_mul(dy_abs(e), exact(1e-14)), exact(1e-300));
    if (compare(v, e) >= 0 && compare(v, dy_add(e, slack)) <= 0) {
        return testing::AssertionSuccess();
    }
    return testing::AssertionFailure() << v;
}
testing::AssertionResult close_below(double v, const Dyadic &e) {
    return close_above(-v, dy_neg(e));
}

TEST_F(TerminalCapsTest, RandomEndsAgainstExactArithmetic) {
    Draw draw(20261223);
    std::array<int, 5> ends{}; // by the first test that failed
    int summed_exactly = 0;
    int zeroed = 0;
    for (int c = 0; c < 6000; ++c) {
        SCOPED_TRACE(c);
        const End p = random_end(draw, false);
        const Reading r = read(p);
        const TerminalCaps &caps = r.caps;
        ASSERT_TRUE(caps.outcome == CapsOutcome::kPassed || caps.outcome == CapsOutcome::kFailed);
        (void)failed(caps); // the set agrees with the readings
        ++ends[static_cast<std::size_t>(caps.failed.first())];
        summed_exactly += caps.exact_columns > 0 ? 1 : 0;
        zeroed += caps.zeroed > 0 ? 1 : 0;
        const ExactEnd e = exact_end(p, r.y);
        const Dyadic t = exact(caps.tolerance);

        ASSERT_TRUE(close_below(caps.tolerance, times(p.dual_tolerance, e.scale)));
        ASSERT_TRUE(close_below(caps.scale, e.scale));
        ASSERT_LE(compare(caps.curvature.lo, e.curvature), 0);
        ASSERT_GE(compare(caps.curvature.hi, e.curvature), 0);
        ASSERT_LE(caps.curvature.hi, succ(caps.curvature.lo));
        ASSERT_LE(compare(2.0 * caps.objective.lo, e.twice_objective), 0);
        ASSERT_GE(compare(2.0 * caps.objective.hi, e.twice_objective), 0);
        ASSERT_LE(caps.objective.hi, succ(caps.objective.lo));

        // The first test: the row named has this violation, and if it holds no row has more than
        // the tolerance and a rounding.
        Dyadic violation = exact(-1e300);
        for (std::size_t i = 0; i < p.a.size(); ++i) {
            const Dyadic activity = dot(p.a[i], p.x);
            Dyadic of_row = exact(-1e300);
            if (!std::isinf(p.row_lower[i])) {
                of_row = larger(of_row, dy_sub(exact(p.row_lower[i]), activity));
            }
            if (!std::isinf(p.row_upper[i])) {
                of_row = larger(of_row, dy_sub(activity, exact(p.row_upper[i])));
            }
            violation = larger(violation, of_row);
            if (caps.rows.row == static_cast<std::int64_t>(i) && dy_sign(of_row) > 0) {
                ASSERT_TRUE(close_above(caps.rows.violation_absolute, of_row));
                ASSERT_EQ(caps.rows.violation_of_scaled_row,
                          std::ldexp(caps.rows.violation_absolute, p.exponent[i]));
            }
        }
        ASSERT_EQ(caps.rows.holds, dy_cmp(violation, exact(1e-9 + 1e-13)) <= 0);

        // The second: the parts of the returned multipliers, in absolute units too.
        double wrong_row = 0.0;
        double wrong_column = 0.0;
        for (std::size_t i = 0; i < p.a.size(); ++i) {
            const S s = p.standing[p.c.size() + i];
            const bool equal = p.side_lower[i] == p.side_upper[i];
            const double part = s == S::kTemporary                     ? std::abs(r.y[i])
                                : equal                                ? 0.0
                                : (s == S::kAtLower) == (r.y[i] < 0.0) ? std::abs(r.y[i])
                                                                       : 0.0;
            double size = 1.0;
            for (const double v : p.a[i]) {
                size = std::max(size, std::abs(v));
            }
            wrong_row = std::max(wrong_row, part * size);
            ASSERT_TRUE(r.y[i] == p.y[i] || (r.y[i] == 0.0 && std::abs(p.y[i]) <= caps.tolerance));
            ASSERT_TRUE(part == 0.0 || (part > caps.tolerance && !caps.sign.holds));
        }
        for (std::size_t j = 0; j < p.c.size(); ++j) {
            if (p.nonbasic(j) && p.lower[j] != p.upper[j]) {
                const double z = p.standing[j] == S::kAtLower ? -r.z[j] : r.z[j];
                wrong_column = std::max(wrong_column, z);
            }
        }
        ASSERT_GE(caps.wrong_signed.rows, wrong_row);
        ASSERT_LE(caps.wrong_signed.rows, succ(succ(wrong_row)));
        ASSERT_EQ(caps.wrong_signed.bounds, wrong_column);
        ASSERT_GE(dy_cmp(times(caps.sign.relative, exact(caps.scale)), exact(caps.sign.size)), 0);
        ASSERT_TRUE(!caps.sign.holds || wrong_column <= caps.tolerance);

        // The third.
        const StationarityReading &s = caps.stationarity;
        ASSERT_EQ(s.limit, 2.0 * caps.tolerance);
        for (std::size_t j = 0; j < p.c.size(); ++j) {
            ASSERT_GE(compare(s.largest, e.rho[j]), 0) << j;
            ASSERT_GE(dy_cmp(times(s.relative, exact(caps.scale)), exact(s.largest)), 0);
            if (s.holds) {
                ASSERT_LE(dy_cmp(e.rho[j], exact(s.limit)), 0) << j;
            }
            // The multiplier is the exact value but for t, or for half a unit in its last place.
            if (p.nonbasic(j) || p.lower[j] == p.upper[j]) {
                const Dyadic error = dy_abs(dy_sub(exact(r.z[j]), e.w[j]));
                const double half = 0.5 * (succ(std::abs(r.z[j])) - std::abs(r.z[j]));
                ASSERT_LE(dy_cmp(error, larger(t, exact(half))), 0) << j;
            } else {
                ASSERT_EQ(r.z[j], 0.0);
            }
        }
        const Dyadic &rho = e.rho[at(s.label)];
        if (s.exact) {
            ASSERT_TRUE(close_above(s.rho, rho));
            ASSERT_EQ(s.holds, s.rho <= caps.tolerance);
        } else {
            ASSERT_LE(dy_cmp(dy_abs(dy_sub(exact(s.rho), rho)), exact(s.floor)), 0);
            if (!s.holds) { // a refusal has a reason
                ASSERT_GE(dy_cmp(dy_add(rho, exact(s.floor)), times(1.0 - 1e-13, t)), 0);
            }
        }

        // The fourth.
        if (e.sides_exist) {
            ASSERT_TRUE(close_above(caps.complementarity.size, e.complementarity));
        } else {
            ASSERT_FALSE(caps.sign.holds);
            ASSERT_EQ(caps.complementarity.size, kInf);
        }
        ASSERT_TRUE(close_below(
            2.0 * caps.complementarity.limit,
            dy_mul(times(100.0, exact(1e-9)), larger(exact(2.0), dy_abs(e.twice_objective)))));
        ASSERT_EQ(caps.complementarity.holds,
                  caps.complementarity.size <= caps.complementarity.limit);
    }
    for (const int count : ends) {
        EXPECT_GT(count, 50); // otherwise nothing was shown
    }
    EXPECT_GT(summed_exactly, 300);
    EXPECT_GT(zeroed, 200);
}

// The statement of the header for another point of the box that meets the rows, with a convex H:
// q(x) - q(v) is at most e3 sum |v - x| + e4, exactly.
TEST_F(TerminalCapsTest, NoFeasiblePointIsBetterByMoreThanTheBound) {
    Draw draw(20261224);
    int compared = 0;
    int better = 0;
    for (int c = 0; c < 20000; ++c) {
        SCOPED_TRACE(c);
        const End p = random_end(draw, true);
        const TerminalCaps caps = read(p).caps;
        End other = p;
        bool feasible = caps.passed();
        for (std::size_t j = 0; j < p.x.size(); ++j) {
            other.x[j] += 0x1p-20 * small(draw);
            feasible = feasible && p.lower[j] <= other.x[j] && other.x[j] <= p.upper[j];
        }
        for (std::size_t i = 0; feasible && i < p.a.size(); ++i) {
            const Dyadic activity = dot(p.a[i], other.x);
            const bool low =
                std::isinf(p.row_lower[i]) || dy_cmp(activity, exact(p.row_lower[i])) >= 0;
            const bool high =
                std::isinf(p.row_upper[i]) || dy_cmp(activity, exact(p.row_upper[i])) <= 0;
            feasible = low && high;
        }
        if (!feasible) {
            continue;
        }
        ++compared;
        const Dyadic gain =
            dy_sub(exact_end(p, p.y).twice_objective, exact_end(other, p.y).twice_objective);
        better += dy_sign(gain) > 0 ? 1 : 0;
        Dyadic way = dy_zero();
        for (std::size_t j = 0; j < p.x.size(); ++j) {
            way = dy_add(way, dy_abs(dy_sub(exact(other.x[j]), exact(p.x[j]))));
        }
        const Dyadic bound =
            dy_add(times(caps.stationarity.limit, way), exact(caps.complementarity.limit));
        ASSERT_LE(dy_cmp(gain, times(2.0, bound)), 0);
    }
    EXPECT_GT(compared, 200);
    EXPECT_GT(better, 20);
}

// ---- the tests by column -----------------------------------------------------------------------

// The tolerance of the rules by column is 1e-9 here, a tenth of kTau: m_j = 1e-9 max(1, |g_j|), and
// a column passes up to 10 m_j.
constexpr double kTol = 0.1 * kTau;

Reading by_column(End p) {
    p.rule = DualRule::kOwnGradient;
    return read(p);
}

// Two free columns, the first with the gradient `size` and an equality row that takes all of it but
// `rest`, the second with the gradient 1 and an equality row that takes all of it but `other`.
End two_sizes(double size, double rest, double other) {
    End p({size, 1.0});
    p.row({1.0, 0.0}, 0.0, 0.0, S::kAtLower, size - rest);
    p.row({0.0, 1.0}, 0.0, 0.0, S::kAtLower, 1.0 - other);
    return p;
}

TEST_F(TerminalCapsTest, ByColumnTheLimitIsThatOfTheColumn) {
    for (const auto &[rest, other, expected] : {std::tuple{0.0, 0.0, 0},
                                                {0.009, 0.9e-8, 0},
                                                {0.011, 0.0, 3},
                                                {0.0, 1.1e-8, 3},
                                                {-0.011, 0.0, 3},
                                                {0.0, -1.1e-8, 3}}) {
        SCOPED_TRACE(rest);
        SCOPED_TRACE(other);
        const End p = two_sizes(1e6, rest, other);
        const Reading r = by_column(p);
        EXPECT_EQ(failed(r.caps), expected);
        const StationarityReading &s = r.caps.stationarity;
        EXPECT_TRUE(s.formed);
        EXPECT_EQ(s.exact, expected != 0); // none fails by its value in double alone
        EXPECT_TRUE(std::isnan(s.limit));
        EXPECT_NEAR(s.largest, std::max(std::abs(rest), std::abs(other)), 1e-9);
        EXPECT_EQ(r.caps.by_column.failed, expected == 0 ? 0 : 1);
        if (expected != 0) {
            EXPECT_EQ(s.label, rest == 0.0 ? 1 : 0);
            EXPECT_NEAR(s.relative, 11.0, 1e-6);
            EXPECT_EQ(r.caps.by_column.beyond_exact_limit, 0); // F_j is far smaller than 1.1 m_j
        }
        EXPECT_EQ(r.y, p.y);
        // With one scale every one of them passes: 1e-8 times 1e6.
        EXPECT_EQ(failed(read(p).caps), std::abs(rest) > 0.01 ? 3 : 0);
    }
}

// The limit is 10 m_j and not more. |g_j| < 1, so it is 1e-8 with two roundings down. Two rows with
// 2^-27 and its opposite, which cancel without a rounding, make `floor` a few units in the last
// place of it: the value in double is not enough, and the exact sum decides.
TEST_F(TerminalCapsTest, ByColumnTheLimitIsRoundedDown) {
    const double limit = mul_dn(10.0, mul_dn(kTol, 1.0));
    ASSERT_LT(limit, kTau);
    for (const auto &[rho, holds] : {std::pair{limit, true}, {succ(limit), false}}) {
        End p({rho});
        p.row({1.0}, 0.0, 0.0, S::kAtLower, 0x1p-27);
        p.row({1.0}, 0.0, 0.0, S::kAtLower, -0x1p-27);
        const Reading r = by_column(p);
        EXPECT_EQ(failed(r.caps), holds ? 0 : 3);
        EXPECT_EQ(r.caps.stationarity.rho, rho);
        EXPECT_TRUE(r.caps.stationarity.exact);
        EXPECT_GT(r.caps.stationarity.floor, 2.0 * (succ(limit) - limit));
        // It would pass with F_j added.
        EXPECT_EQ(r.caps.by_column.beyond_exact_limit, holds ? 0 : 1);
        EXPECT_EQ(r.caps.by_column.only_beyond_exact_limit(), !holds);
    }
}

// The bound F_j of the rounding counts against the point. The multipliers K and -K of one row given
// twice cancel; K alone sets F_0 = 3 u 2 K, and also what the double of w_0 is.
TEST_F(TerminalCapsTest, ByColumnTheRoundingCountsAgainstThePoint) {
    struct Case {
        double left;  // the exact w_0, in 1e-9, which is m_0
        double k;     // K
        double seen;  // |w_0| in double, in 1e-9
        double floor; // F_0, in 1e-9
        bool at_lower, exact, holds;
    };
    for (const Case &c : {Case{8.5, 0x1p20, 8.5, 0.7, false, false, true},
                          // enough in double alone, but not together with F_0
                          {9.5, 0x1p20, 9.5, 0.7, false, true, true},
                          // 10.2, of which the double shows 9.3
                          {10.2, 0x1p24, 9.3, 11.2, false, true, false},
                          // at a lower bound: the sign is wrong, and the double is 0
                          {-11.0, 0x1p28, 0.0, 178.8, true, true, false},
                          {11.0, 0x1p28, 0.0, 178.8, true, true, true}}) {
        SCOPED_TRACE(c.left);
        const double left = c.left * kTol;
        End p({left});
        if (c.at_lower) {
            p.column(0, 0.0, 1.0, 0.0, S::kAtLower);
        }
        p.row({1.0}, 0.0, 0.0, S::kAtLower, c.k).row({1.0}, 0.0, 0.0, S::kAtLower, -c.k);
        const double in_double = (left - c.k) + c.k;
        EXPECT_NEAR(std::abs(in_double), c.seen * kTol, 0.1 * kTol);
        const Reading r = by_column(p);
        EXPECT_EQ(failed(r.caps), c.holds ? 0 : 3);
        EXPECT_EQ(r.caps.exact_columns, c.exact ? 1 : 0);
        EXPECT_EQ(r.caps.stationarity.exact, c.exact);
        EXPECT_NEAR(r.caps.stationarity.floor, c.floor * kTol, 0.01 * c.floor * kTol);
        EXPECT_EQ(r.caps.by_column.beyond_exact_limit, c.holds ? 0 : 1);
        if (c.exact) {
            EXPECT_EQ(r.caps.stationarity.rho, c.at_lower && left > 0.0 ? 0.0 : std::abs(left));
        }
    }
}

// A returned z_0 is the sum in double only while F_0 is at most m_0, 1e-9 here. The exact w_0 is
// the cost less a trifle that no double beside it shows, and the sum in double is another number.
TEST_F(TerminalCapsTest, ByColumnAReturnedMultiplierIsTheNearestDouble) {
    for (const auto &[k, floor] : {std::pair{0x1p20, 0.93}, {0x1p21, 1.86}, {0x1p22, 3.73}}) {
        for (const S where : {S::kAtLower, S::kAtUpper, S::kTemporary, S::kBasic}) {
            for (const double trifle : {0x1p-90, -0x1p-90}) {
                for (const bool fixed : {false, true}) {
                    if (fixed && where == S::kTemporary) {
                        continue; // no finished point
                    }
                    SCOPED_TRACE(k);
                    SCOPED_TRACE(static_cast<int>(where));
                    SCOPED_TRACE(trifle);
                    SCOPED_TRACE(fixed);
                    const double left = where == S::kAtUpper ? -3.3e-9 : 3.3e-9;
                    End p({left});
                    p.column(0, 0.0, fixed ? 0.0 : 1.0, where == S::kAtUpper && !fixed ? 1.0 : 0.0,
                             where);
                    for (const double y : {k, -k, trifle}) {
                        p.row({1.0}, p.x[0], p.x[0], S::kAtLower, y);
                    }
                    const double in_double = (left - k) + k;
                    ASSERT_NE(in_double, left);
                    ASSERT_EQ(left - trifle, left);
                    const Reading r = by_column(p);
                    EXPECT_EQ(failed(r.caps), 0);
                    const bool returned = where == S::kAtLower || where == S::kAtUpper || fixed;
                    const bool exact = returned && floor > 1.0;
                    EXPECT_EQ(r.z[0], !returned ? 0.0 : exact ? left : in_double);
                    EXPECT_EQ(r.caps.exact_columns, exact ? 1 : 0);
                    if (!fixed) { // which has no test
                        EXPECT_NEAR(r.caps.stationarity.floor, floor * kTol, 0.01 * floor * kTol);
                    }
                }
            }
        }
    }
}

// The multipliers K and -K, K = 2^53: F_0 = 6 but for a last place. What is left is far beyond
// 10 m_0, and no size of the rounding makes it less.
TEST_F(TerminalCapsTest, ByColumnNothingIsAllowedBesideTheLimit) {
    for (const auto &[left, beyond] :
         {std::pair{0x1p-20, 1}, {1.9, 1}, {5.9, 1}, {6.1, 0}, {8.1, 0}}) {
        SCOPED_TRACE(left);
        End p({left});
        p.row({1.0}, 0.0, 0.0, S::kAtLower, 0x1p53).row({1.0}, 0.0, 0.0, S::kAtLower, -0x1p53);
        const Reading r = by_column(p);
        EXPECT_EQ(failed(r.caps), 3);
        EXPECT_TRUE(r.caps.stationarity.exact);
        EXPECT_EQ(r.caps.stationarity.rho, left);
        EXPECT_NEAR(r.caps.stationarity.floor, 6.0, 1e-6);
        EXPECT_EQ(r.caps.by_column.beyond_exact_limit, beyond);
    }
}

// min (u - v)^2 / 2 - u with u = v, which has no lower limit. At every point one of the two columns
// misses by the 1 of the cost, or both by a half. From about 1.5e15 on F_j is above 1.
TEST_F(TerminalCapsTest, ByColumnAFarPointOfAnUnboundedProblemFails) {
    for (const double x : {0.0, 1e15, 1.51e15, 1e17, 1e20, -1.51e15, -1e17}) {
        for (const double y : {0.0, -0.5, -1.0}) {
            SCOPED_TRACE(x);
            SCOPED_TRACE(y);
            End p({-1.0, 0.0});
            p.h = {{1.0, -1.0}, {-1.0, 1.0}};
            p.x = {x, x};
            p.row({1.0, -1.0}, 0.0, 0.0, S::kAtLower, y);
            const Reading r = by_column(p);
            EXPECT_EQ(failed(r.caps), 3);
            EXPECT_EQ(r.caps.by_column.failed, y == -0.5 ? 2 : 1);
            EXPECT_EQ(r.caps.stationarity.rho, y == -0.5 ? 0.5 : 1.0);
            EXPECT_NEAR(r.caps.by_column.largest_quotient, y == -0.5 ? 5e8 : 1e9, 1.0);
        }
    }
}

// min (x0 + x1 - x2 - x3)^2 / 2 - x0 at a point where the sum is 0: w_0 = -1. The double of g_0 is
// -2^27, and 10 m_0 would be 1.34 with it.
TEST_F(TerminalCapsTest, ByColumnAGradientThatIsRoundingGivesNoRoom) {
    End p({-1.0, 0.0, 0.0, 0.0});
    p.h = {{1.0, 1.0, -1.0, -1.0},
           {1.0, 1.0, -1.0, -1.0},
           {-1.0, -1.0, 1.0, 1.0},
           {-1.0, -1.0, 1.0, 1.0}};
    p.x = {0x1p80, 0x1p27, 0x1p80, 0x1p27};
    const Reading r = by_column(p);
    EXPECT_EQ(failed(r.caps), 3);
    EXPECT_EQ(r.caps.by_column.failed, 1);
    EXPECT_EQ(r.caps.stationarity.label, 0);
    EXPECT_EQ(r.caps.stationarity.rho, 1.0);
    EXPECT_NEAR(r.caps.by_column.largest_quotient, 1e9, 1.0);
}

// The same nearer to 0: H = 2^30 for every pair, x = (2^48, 1.5 2^-5, -2^48, -1.5 2^-5). The double
// of every gradient entry is 2^24: at a tolerance of 1e-8 the limit would be 1.68 with it.
TEST_F(TerminalCapsTest, ByColumnAGradientThatIsRoundingGivesNoRoomNear) {
    End p({-1.0, 0.0, 0.0, 0.0});
    p.h.assign(4, Values(4, 0x1p30));
    p.x = {0x1p48, 1.5 * 0x1p-5, -0x1p48, -1.5 * 0x1p-5};
    p.dual_tolerance = 10.0 * kTau;
    const Reading r = by_column(p);
    EXPECT_EQ(failed(r.caps), 3);
    EXPECT_EQ(r.caps.by_column.failed, 1);
    EXPECT_EQ(r.caps.stationarity.label, 0);
    EXPECT_EQ(r.caps.stationarity.rho, 1.0);
}

// min -(1e16 + 2) x0 + x0 x1 with x0 in [0, 1] and x1 = 1e16: 2 is missing. F_0 is 4.4, and it does
// not matter whether x1 is on a bound.
TEST_F(TerminalCapsTest, ByColumnALargeVariableIsNoReasonForRounding) {
    End p({-1e16 - 2.0, 0.0});
    p.h = {{0.0, 1.0}, {1.0, 0.0}};
    p.column(0, 0.0, 1.0, 0.0, S::kAtLower);
    for (const bool at_bound : {true, false}) {
        SCOPED_TRACE(at_bound);
        p.column(1, 0.0, at_bound ? 1e16 : kInf, 1e16, at_bound ? S::kAtUpper : S::kBasic);
        const Reading r = by_column(p);
        EXPECT_EQ(failed(r.caps), 3);
        EXPECT_EQ(r.caps.stationarity.label, 0);
        EXPECT_EQ(r.caps.stationarity.rho, 2.0);
        EXPECT_EQ(r.caps.by_column.beyond_exact_limit, 1);
        EXPECT_TRUE(r.caps.by_column.only_beyond_exact_limit());
    }
    // Another column with a residual beyond everything: then the rounding is not the only reason.
    p.column(1, 0.0, 1e16, 1e16, S::kAtUpper);
    p.c[1] = 1.0;
    const Reading r = by_column(p);
    EXPECT_EQ(r.caps.by_column.failed, 2);
    EXPECT_EQ(r.caps.by_column.beyond_exact_limit, 1);
    EXPECT_FALSE(r.caps.by_column.only_beyond_exact_limit());
}

// min K b - s / 1000 with both in [0, 1] and at 0: s should be 1. With one scale K hides it.
TEST_F(TerminalCapsTest, ByColumnALargeCostElsewhereHidesNothing) {
    End p({1e12, -1e-3});
    p.column(0, 0.0, 1.0, 0.0, S::kAtLower).column(1, 0.0, 1.0, 0.0, S::kAtLower);
    EXPECT_EQ(failed(read(p).caps), 0);
    const Reading r = by_column(p);
    EXPECT_EQ(failed(r.caps), 3);
    EXPECT_EQ(r.caps.stationarity.label, 1);
    EXPECT_EQ(r.caps.stationarity.rho, 1e-3);
    EXPECT_EQ(r.z, p.c);
}

// min K a + K b - s with a + s = 1, b - s = -1 and s in [0, 1] at 0, the multipliers K and K: again
// s should be 1. Measured with |g_s| + 2 K, the sizes of its own terms, the 1 that is missing would
// pass, as it does with one scale.
TEST_F(TerminalCapsTest, ByColumnLargeMultipliersThatCancelHideNothing) {
    constexpr double k = 1e9;
    End p({k, k, -1.0});
    p.column(0, -5.0, 5.0, 1.0, S::kBasic).column(1, -5.0, 5.0, -1.0, S::kBasic);
    p.column(2, 0.0, 1.0, 0.0, S::kAtLower);
    p.row({1.0, 0.0, 1.0}, 1.0, 1.0, S::kAtLower, k)
        .row({0.0, 1.0, -1.0}, -1.0, -1.0, S::kAtLower, k);
    const Reading r = by_column(p);
    EXPECT_EQ(failed(r.caps), 3);
    EXPECT_EQ(r.caps.stationarity.label, 2);
    EXPECT_EQ(r.caps.stationarity.rho, 1.0);
    EXPECT_EQ(failed(read(p).caps), 0);
}

// min K a + (K - 1) s with a + s = f and f = 1 fixed: the gradient of s is large itself, and 1 is
// less than 10 m_s from K = 1e9 / 10 on. That is what the rule accepts.
TEST_F(TerminalCapsTest, ByColumnALargeGradientOfItsOwnAllowsMore) {
    for (const auto &[k, holds] : {std::pair{0.9e8, false}, {1.1e8, true}, {1e9 + 1.0, true}}) {
        SCOPED_TRACE(k);
        End p({k, k - 1.0, 0.0});
        p.column(0, -5.0, 5.0, 1.0, S::kBasic).column(1, 0.0, 1.0, 0.0, S::kAtLower);
        p.column(2, 1.0, 1.0, 1.0, S::kAtLower);
        p.row({1.0, 1.0, -1.0}, 0.0, 0.0, S::kAtLower, k);
        const Reading r = by_column(p);
        EXPECT_EQ(failed(r.caps), holds ? 0 : 3);
        EXPECT_EQ(r.caps.stationarity.label, 1);
        EXPECT_EQ(r.caps.stationarity.rho, 1.0);
    }
}

// Three rows x >= 0 with multipliers of the wrong sign, which the cost takes up exactly. All are
// set to 0 before the column is read, and what they took is then missing there.
TEST_F(TerminalCapsTest, ByColumnWrongSignsAreDroppedFirst) {
    for (const auto &[part, expected] : {std::pair{0.9, 0}, {3.0, 0}, {3.5, 2}, {9.0, 2}}) {
        SCOPED_TRACE(part);
        const double y = -part * kTol;
        End p({3.0 * y});
        for (int i = 0; i < 3; ++i) {
            p.row({1.0}, 0.0, 1.0, S::kAtLower, y, i);
        }
        const Reading r = by_column(p);
        EXPECT_EQ(failed(r.caps), expected);
        EXPECT_EQ(r.y, (Values{0.0, 0.0, 0.0}));
        EXPECT_EQ(r.caps.by_column.rows_wrong_sign, 3);
        EXPECT_EQ(r.caps.by_column.rows_off_side, 0);
        EXPECT_NEAR(r.caps.stationarity.rho, 3.0 * part * kTol, 1e-20);
        EXPECT_EQ(r.caps.sign.size, -y);
        EXPECT_EQ(r.caps.sign.label, 1);
        EXPECT_EQ(r.caps.wrong_signed.rows, 0.0);
        EXPECT_TRUE(r.caps.weakly_active);
    }
}

// How near the point is to its limits is reported also where it passes.
TEST_F(TerminalCapsTest, ByColumnHowNearTheLimits) {
    const Reading r = by_column(End({0.9e-8, 0.3e-8}));
    EXPECT_EQ(failed(r.caps), 0);
    const ColumnTests &tests = r.caps.by_column;
    EXPECT_NEAR(tests.largest_quotient, 9.0, 1e-6);
    EXPECT_GE(tests.largest_quotient * kTol, 0.9e-8);
    EXPECT_EQ(tests.quotient_column, 0);
    EXPECT_EQ(by_column(End({0.0})).caps.by_column.quotient_column, -1);
}

// The size of a multiplier alone means nothing: here it has 1e-12 in the only column of its row.
TEST_F(TerminalCapsTest, ByColumnALargeWrongSignWithTinyEntriesPasses) {
    End p({0.0});
    p.row({0x1p-50}, 0.0, 1.0, S::kAtLower, -1e3);
    const Reading r = by_column(p);
    EXPECT_EQ(failed(r.caps), 0);
    EXPECT_EQ(r.y, Values{0.0});
    EXPECT_EQ(r.caps.sign.size, 1e3);
    EXPECT_EQ(failed(read(p).caps), 24); // and it weights the side at 1
}

// A row holds nothing where x is further from its side than the tolerance, whichever way.
TEST_F(TerminalCapsTest, ByColumnARowOffItsSideHoldsNothing) {
    struct Case {
        double x, y;
        int failed;
        bool off;
    };
    for (const bool upper : {false, true}) {
        for (const Case &c :
             {Case{0.0, 1.0, 0, false}, Case{0.9e-9, 1.0, 0, false}, Case{-0.9e-9, 1.0, 0, false},
              Case{2e-9, 1.0, 4, true}, Case{-2e-9, 1.0, 14, true}, Case{2e-9, 0.9e-8, 0, true},
              Case{2e-9, 1.1e-8, 4, true}}) {
            SCOPED_TRACE(upper);
            SCOPED_TRACE(c.x);
            SCOPED_TRACE(c.y);
            const double sign = upper ? -1.0 : 1.0;
            End p({sign * c.y});
            p.x[0] = sign * c.x;
            p.row({1.0}, upper ? -1.0 : 0.0, upper ? 0.0 : 1.0, upper ? S::kAtUpper : S::kAtLower,
                  sign * c.y, 3);
            const Reading r = by_column(p);
            EXPECT_EQ(failed(r.caps), c.failed);
            EXPECT_EQ(r.y, Values{c.off ? 0.0 : sign * c.y});
            EXPECT_EQ(r.caps.by_column.rows_off_side, c.off ? 1 : 0);
            EXPECT_EQ(r.caps.by_column.rows_wrong_sign, 0);
            EXPECT_EQ(r.caps.weakly_active, c.off);
            const double gap = c.off ? 0.0 : c.y * std::abs(c.x);
            EXPECT_GE(r.caps.complementarity.size, gap);
            EXPECT_LE(r.caps.complementarity.size, succ(succ(gap)));
            EXPECT_TRUE(r.caps.complementarity.formed);
            EXPECT_TRUE(std::isnan(r.caps.complementarity.limit));
        }
    }
}

// min v - u with u - v <= 1, whose optimum is -1, at u = v: the row is met, 1 away from its side.
// Rounding explains that from about 4.5e15 on, and there the multiplier -1 is returned. The row is
// still off its side, so the point does not pass.
TEST_F(TerminalCapsTest, ByColumnARowFarFromItsSideHoldsNothing) {
    for (const double x : {1.0, 2e15, 1e16, 1e17, 1e20}) {
        SCOPED_TRACE(x);
        End p({-1.0, 1.0});
        p.x = {x, x};
        p.row({1.0, -1.0}, -kInf, 1.0, S::kAtUpper, -1.0);
        const Reading r = by_column(p);
        EXPECT_EQ(failed(r.caps), 4);
        EXPECT_EQ(r.caps.by_column.rows_off_side, 1);
        EXPECT_EQ(r.caps.by_column.off_side_by_rounding, x > 5e15);
        const bool rounding = x > 5e15;
        EXPECT_EQ(r.y, Values{rounding ? -1.0 : 0.0});
        EXPECT_EQ(r.z, (Values{0.0, 0.0}));
        EXPECT_EQ(r.caps.by_column.failed, rounding ? 0 : 2);
        EXPECT_EQ(r.caps.stationarity.rho, rounding ? 0.0 : 1.0);
        EXPECT_NEAR(r.caps.complementarity.size, rounding ? 1.0 : 0.0, 1e-15);
        EXPECT_TRUE(r.caps.sign.holds);
        EXPECT_FALSE(r.caps.complementarity.holds);
    }
}

// min x0 + x1 with 3x0 + x1 >= 2^25 and x1 at its bound 0. The double nearest to the answer misses
// the row by 2^-29, more than the tolerance, and the rounding of 3x0 explains that. The multiplier
// is 1/3, and that of the bound is then 2/3.
TEST_F(TerminalCapsTest, ByColumnARowMissedByRoundingKeepsItsMultiplier) {
    End p({1.0, 1.0});
    p.column(1, 0.0, 1.0, 0.0, S::kAtLower);
    p.x[0] = 0x1p25 / 3.0;
    p.row({3.0, 1.0}, 0x1p25, kInf, S::kAtLower, 1.0 / 3.0);
    const Reading r = by_column(p);
    EXPECT_EQ(failed(r.caps), 1); // the rows and nothing else
    EXPECT_EQ(r.caps.by_column.rows_off_side, 1);
    EXPECT_FALSE(r.caps.by_column.off_side_by_rounding); // test 1 does not hold
    EXPECT_EQ(r.y, Values{1.0 / 3.0});
    ASSERT_EQ(r.z.size(), 2u);
    EXPECT_EQ(r.z[0], 0.0);
    EXPECT_DOUBLE_EQ(r.z[1], 2.0 / 3.0);
    EXPECT_EQ(r.caps.by_column.failed, 0);
    EXPECT_FALSE(r.caps.weakly_active);
    EXPECT_EQ(r.caps.weak_sides, 0);
    EXPECT_NEAR(r.caps.complementarity.size, 0x1p-29 / 3.0, 1e-24);
}

// The second reading is not asked, or is not taken: a second row that is off its side by 1e-3, a
// row without a multiplier that is missed by 2e-9, and a multiplier with which a column fails. All
// stays as the first reading has it.
TEST_F(TerminalCapsTest, ByColumnARowTrulyOffItsSideLeavesTheFirstReading) {
    for (int other = 0; other < 3; ++other) {
        SCOPED_TRACE(other);
        End p({1.0, other == 0 ? 1.0 : 0.0});
        p.x = {0x1p25 / 3.0, other == 0 ? 1e-3 : 0.0};
        p.row({3.0, 0.0}, 0x1p25, kInf, S::kAtLower, 1.0 / 3.0);
        if (other == 0) {
            p.row({0.0, 1.0}, 0.0, kInf, S::kAtLower, 1.0);
        } else if (other == 1) {
            p.row({0.0, 1.0}, 2e-9, kInf, S::kBasic, 0.0);
        } else {
            p.c[0] = 2.0;
        }
        const Reading r = by_column(p);
        EXPECT_TRUE(r.caps.failed.contains(Cap::kRows));
        EXPECT_EQ(r.y, Values(p.a.size(), 0.0));
        EXPECT_EQ(r.caps.by_column.failed, other == 0 ? 2 : 1);
        EXPECT_EQ(r.caps.complementarity.size, 0.0);
    }
}

// The report about that distance is made only if nothing else is wrong: not with a column that
// fails with the multiplier too, a second row that is off its side by more, or a row that is
// missed.
TEST_F(TerminalCapsTest, ByColumnTheDistanceIsReportedOnlyWhereItAloneFails) {
    for (int other = 0; other <= 6; ++other) {
        SCOPED_TRACE(other);
        End p({-1.0, 1.0, other == 1 ? 0.5 : other == 2 ? -0.5 : 0.0});
        p.x = {1e16, 1e16, 0.0};
        p.row({1.0, -1.0, 0.0}, -kInf, 1.0, S::kAtUpper, -1.0, 2);
        if (other == 2) { // 1 away too, and x is short
            p.row({0.0, 0.0, 1.0}, -kInf, 1.0, S::kAtUpper, -0.5);
        } else if (other == 3) { // missed by 2e-9
            p.row({0.0, 0.0, 1.0}, 2e-9, kInf, S::kBasic, 0.0);
        } else if (other == 4) { // a wrong sign, dropped before and small
            p.row({0.0, 0.0, 1.0}, 0.0, kInf, S::kAtLower, -1e-9);
        } else if (other == 5) { // the same, large and named
            p.c[2] = -3.0;
            p.row({0.0, 0.0, 1.0}, 0.0, kInf, S::kAtLower, -3.0);
        } else if (other == 6) { // large and not named: the second reading has to leave it out too
            p.c[2] = -0.1;
            p.row({0.0, 0.0, 1.0}, 0.0, kInf, S::kAtLower, -0.1);
        }
        const Reading r = by_column(p);
        EXPECT_EQ(failed(r.caps), other == 3 ? 14 : other == 5 ? 2 : 4);
        EXPECT_EQ(r.caps.by_column.rows_off_side, other == 2 ? 2 : 1);
        EXPECT_EQ(r.caps.by_column.off_side_by_rounding, other == 0 || other == 4);
    }
}

// u - v = 0 and u - v = 1 have no common point. At 1e16 the row test that decides work passes both.
TEST_F(TerminalCapsTest, NoRowIsMissedByMoreThanTheTolerance) {
    for (const double x : {1.0, 1e8, 1e16, 1e20}) {
        SCOPED_TRACE(x);
        End p({0.0, 0.0});
        p.x = {x, x};
        p.row({1.0, -1.0}, 0.0, 0.0, S::kAtLower, 0.0).row({1.0, -1.0}, 1.0, 1.0, S::kAtLower, 0.0);
        for (const TerminalCaps &caps : {read(p).caps, by_column(p).caps}) {
            EXPECT_EQ(failed(caps), 1);
            EXPECT_EQ(caps.rows.failed_rows, 1);
            EXPECT_EQ(caps.rows.row, 1);
            EXPECT_EQ(caps.rows.violation_absolute, 1.0);
            EXPECT_EQ(caps.rows.limit_absolute, 1e-9);
            EXPECT_NEAR(caps.rows.over_limit, 1e9, 1.0);
        }
    }
}

// A multiplier of the wrong sign weights the other side of its row, which is not there or is far
// away. It is dropped for its sign, not for that distance.
TEST_F(TerminalCapsTest, ByColumnTheSignIsAskedBeforeTheDistance) {
    for (const double high : {5.0, kInf}) {
        End p({-1.0});
        p.row({1.0}, 0.0, high, S::kAtLower, -1.0);
        const Reading r = by_column(p);
        EXPECT_EQ(failed(r.caps), 2);
        EXPECT_EQ(r.caps.by_column.rows_wrong_sign, 1);
        EXPECT_EQ(r.caps.by_column.rows_off_side, 0);
    }
}

// Where a slack stands counts only if the sides of its row differ. With a basic one y_i is 0.
TEST_F(TerminalCapsTest, ByColumnWhereTheSlackStands) {
    for (const S where : {S::kTemporary, S::kSuperbasic, S::kBasic}) {
        for (const bool equal : {true, false}) {
            for (const double y : {1.0, -1.0}) {
                SCOPED_TRACE(static_cast<int>(where));
                SCOPED_TRACE(equal);
                End p({y});
                p.row({1.0}, 0.0, equal ? 0.0 : 1.0, where, y);
                const bool kept = equal && where != S::kBasic;
                const Reading r = by_column(p);
                EXPECT_EQ(r.y, Values{kept ? y : 0.0});
                EXPECT_EQ(failed(r.caps), kept ? 0 : where == S::kBasic ? 3 : 2);
                EXPECT_EQ(r.caps.by_column.rows_wrong_sign, kept || where == S::kBasic ? 0 : 1);
                EXPECT_FALSE(r.caps.weakly_active);
                EXPECT_EQ(r.caps.weak_sides, 0);
            }
        }
    }
}

TEST_F(TerminalCapsTest, ByColumnAFixedColumnHasNoTestAndItsMultiplier) {
    for (const S where : {S::kAtLower, S::kAtUpper, S::kBasic}) {
        End p({-3.0});
        p.column(0, 2.0, 2.0, 2.0, where);
        const Reading r = by_column(p);
        EXPECT_EQ(failed(r.caps), 0);
        EXPECT_EQ(r.z, Values{-3.0});
        EXPECT_EQ(r.caps.stationarity.label, -1);
        EXPECT_EQ(r.caps.stationarity.largest, 0.0);
    }
    End p({kInf});
    p.column(0, 2.0, 2.0, 2.0, S::kBasic); // but it has to be a number
    EXPECT_EQ(by_column(p).caps.outcome, CapsOutcome::kNonfiniteMultiplier);
}

// The reason is read in the column with the largest quotient, not in the one with the largest rest:
// column 0 is off by 11 of 10 allowed, column 1 by 1000 of its 10 units.
TEST_F(TerminalCapsTest, ByColumnTheWorstColumnNamesTheReason) {
    End p({1e9, 0.0});
    p.row({1.0, 0.0}, 0.0, 0.0, S::kAtLower, 1e9 - 11.0);
    p.c[1] = -1e-6;
    p.row({0.0, 1.0}, 0.0, 1.0, S::kAtLower, -1e-6);
    Reading r = by_column(p);
    EXPECT_EQ(failed(r.caps), 2);
    EXPECT_EQ(r.caps.stationarity.label, 1);
    EXPECT_NEAR(r.caps.stationarity.relative, 1000.0, 1e-6);
    EXPECT_NEAR(r.caps.by_column.largest_quotient, 1000.0, 1e-6);
    EXPECT_EQ(r.caps.by_column.quotient_column, 1);
    EXPECT_NEAR(r.caps.stationarity.largest, 11.0, 1e-6);
    EXPECT_EQ(r.caps.by_column.failed, 2);
    p.c[1] = p.y[1] = -0.9e-8; // this one passes, and the other one has no dropped row
    r = by_column(p);
    EXPECT_EQ(failed(r.caps), 3);
    EXPECT_EQ(r.caps.stationarity.label, 0);
}

// Two rows of one column are dropped, one for its sign and one for its distance: the larger share
// names the reason, if the two together explain by how much the column is beyond 1e-8.
TEST_F(TerminalCapsTest, ByColumnTheLargerShareNamesTheReason) {
    struct Case {
        double by_sign, by_distance, rest;
        int failed;
    };
    for (const Case &c : {Case{2.0, 1.0, 2.5, 2}, Case{1.0, 2.0, 2.5, 4}, Case{1.0, 1.0, 1.5, 2},
                          Case{2.0, 1.0, 3.5, 3}, Case{1.0, 2.0, 3.5, 3}, Case{2.0, 0.0, 2.5, 3},
                          // Off by 1, and not by the 2e-9 that a row had.
                          Case{2e-9, 0.5e-9, 1.0, 3}, Case{0.5e-9, 2e-9, 1.0, 3},
                          // Beyond the limit by 2e-9.
                          Case{1.5e-9, 1e-9, 1.2e-8, 2}, Case{1e-9, 1.5e-9, 1.2e-8, 4},
                          Case{1e-9, 0.5e-9, 1.2e-8, 3}, Case{0.0, 0.0, 1.0, 3}}) {
        SCOPED_TRACE(c.by_sign);
        SCOPED_TRACE(c.by_distance);
        SCOPED_TRACE(c.rest);
        End p({c.rest});
        // The entry 2 of the first row: its share is that of 2 y.
        p.row({2.0}, 0.0, 1.0, S::kAtLower, -0.5 * c.by_sign);
        p.row({1.0}, -1e-6, 1.0, S::kAtLower, c.by_distance);
        const Reading r = by_column(p);
        EXPECT_EQ(failed(r.caps), c.failed);
        EXPECT_EQ(r.y, (Values{0.0, 0.0}));
    }
}

// Of the rows with a wrong sign the one is named that has the most in the column that fails: not
// the one with the largest multiplier there, 3 with the entry 2^-10, nor the one of the other
// column, 5.
TEST_F(TerminalCapsTest, ByColumnTheRowIsNamedThatTheColumnMisses) {
    End p({1.0, 0.0});
    p.row({0x1p-10, 0.0}, 0.0, 1.0, S::kAtLower, -3.0);
    p.row({1.0, 0.0}, 0.0, 1.0, S::kAtLower, -1.0);
    p.row({0.5, 0.0}, 0.0, 1.0, S::kAtLower, -1.5);
    p.row({0.0, 1.0}, 0.0, 1.0, S::kAtLower, -5.0);
    Reading r = by_column(p);
    EXPECT_EQ(failed(r.caps), 2);
    EXPECT_EQ(r.caps.stationarity.label, 0);
    EXPECT_EQ(r.caps.sign.label, 2 + 1);
    EXPECT_EQ(r.caps.sign.size, 1.0);
    // If the column is off for another reason, or none is, it is the largest of all.
    for (const double cost : {100.0, 0.0}) {
        p.c[0] = cost;
        r = by_column(p);
        EXPECT_EQ(failed(r.caps), cost == 0.0 ? 0 : 3);
        EXPECT_EQ(r.caps.sign.label, 2 + 3);
        EXPECT_EQ(r.caps.sign.size, 5.0);
    }
}

// min 6e-9 x - x^2 / 2 with the row x >= 0, at x = 4e-9 with y = 2e-9: x is off the side of the
// row, which holds nothing there, and the column passes without it. The objective curves downwards,
// so nothing makes this a strict minimizer. `weakly_active` has to say so, and is read after the
// distance.
TEST_F(TerminalCapsTest, ByColumnARowOffItsSideIsNotStrictlyActive) {
    for (const double x : {4e-9, 0.5e-9}) {
        SCOPED_TRACE(x);
        End p({6e-9});
        p.h = {{-1.0}};
        p.x[0] = x;
        p.row({1.0}, 0.0, kInf, S::kAtLower, 6e-9 - x);
        const TerminalCaps caps = by_column(p).caps;
        EXPECT_EQ(failed(caps), 0);
        EXPECT_EQ(caps.weakly_active, x > 1e-9);
        SecondOrderEvidence e;
        e.reduced_positive_definite = true;
        e.reduced_sigma_class = e.basis = EvidenceClass::kCertified;
        e.reduced_sigma = e.sigma_certified = e.sigma_indicated = 1.0;
        e.weakly_active = caps.weakly_active;
        EXPECT_EQ(second_order(e) == SecondOrder::kCertifiedStrict, x < 1e-9);
    }
}

// The distance is that from the side the multiplier belongs to, not from the one of the first test.
TEST_F(TerminalCapsTest, ByColumnTheDistanceIsThatFromTheSideOfTheMultiplier) {
    for (const double side : {2e-9, 0.0}) {
        End p({1.0});
        p.x[0] = 2e-9;
        p.row({1.0}, 0.0, 1.0, S::kAtLower, 1.0);
        p.side_lower[0] = side;
        const Reading r = by_column(p);
        EXPECT_EQ(failed(r.caps), side == 0.0 ? 4 : 0);
        EXPECT_EQ(r.caps.by_column.rows_off_side, side == 0.0 ? 1 : 0);
        EXPECT_EQ(r.y, Values{side == 0.0 ? 0.0 : 1.0});
    }
}

// Column 0 passes with 0.9e-7 of the 1e-7 that its gradient 10 allows, column 1 fails with 1.1e-8.
// It is the one that is named, though the residual of column 0 is larger.
TEST_F(TerminalCapsTest, ByColumnTheWorstColumnIsOneThatFails) {
    End p({10.0, 1.1e-8});
    p.row({1.0, 0.0}, 0.0, 0.0, S::kAtLower, 10.0 - 0.9e-7);
    const Reading r = by_column(p);
    EXPECT_EQ(failed(r.caps), 3);
    EXPECT_EQ(r.caps.by_column.failed, 1);
    EXPECT_EQ(r.caps.stationarity.label, 1);
    EXPECT_NEAR(r.caps.stationarity.relative, 11.0, 1e-6);
    EXPECT_NEAR(r.caps.stationarity.largest, 0.9e-7, 1e-14);
    EXPECT_EQ(r.caps.by_column.quotient_column, 1); // of all columns
}

// The side of a row is weak if its multiplier is small in every column, that of a column if z_j is.
TEST_F(TerminalCapsTest, ByColumnWeakSides) {
    for (const auto &[entry, weak] : {std::pair{0.0, 1}, {0.9e-5, 1}, {1.1e-5, 0}}) {
        SCOPED_TRACE(entry);
        // The multiplier 1e-3 is small beside the gradient 1e6 of x0; x1 has the gradient 0.
        End p({1e6, 0.0});
        p.row({1.0, entry}, 0.0, 1.0, S::kAtLower, 1e-3);
        p.row({1.0, 0.0}, 0.0, 0.0, S::kAtLower, 1e6 - 1e-3);
        p.row({0.0, 1.0}, 0.0, 0.0, S::kAtLower, -1e-3 * entry);
        const TerminalCaps caps = by_column(p).caps;
        EXPECT_EQ(failed(caps), 0);
        EXPECT_EQ(caps.weak_sides, weak);
        EXPECT_FALSE(caps.weakly_active);
    }
    for (const auto &[z, weak] : {std::pair{0.9e-8, 1}, {1.1e-8, 0}}) {
        End p({z});
        p.column(0, 0.0, 1.0, 0.0, S::kAtLower);
        const TerminalCaps caps = by_column(p).caps;
        EXPECT_EQ(caps.weak_sides, weak);
        EXPECT_FALSE(caps.weakly_active);
    }
}

// Rows with 2^53 and its opposite: F_0 = 6. A bound whose multiplier is smaller is not strictly
// active, although the exact sum shows its sign.
TEST_F(TerminalCapsTest, ByColumnABoundWithinTheRoundingIsNotStrictlyActive) {
    for (const auto &[z, weakly] : {std::pair{5.9, true}, {6.1, false}, {-5.9, true}}) {
        SCOPED_TRACE(z);
        End p({z});
        p.column(0, 0.0, 1.0, z > 0.0 ? 0.0 : 1.0, z > 0.0 ? S::kAtLower : S::kAtUpper);
        p.row({1.0}, p.x[0], p.x[0], S::kAtLower, 0x1p53);
        p.row({1.0}, p.x[0], p.x[0], S::kAtLower, -0x1p53);
        const Reading r = by_column(p);
        EXPECT_EQ(failed(r.caps), 0);
        EXPECT_EQ(r.z, Values{z});
        EXPECT_EQ(r.caps.weakly_active, weakly);
        EXPECT_FALSE(read(p).caps.weakly_active);
    }
}

// min f + x - x^2 / 2 at 0 with both free and basic, over the working rows x >= 0 and x + f = 0
// with the multipliers y and 1. In the column of x the terms 1 and -1 cancel, and 1e-300 is less
// than their rounding: the row does not hold x for certain, and along f = -x the point is no strict
// minimizer without it. A column with equal sides, whose entry is large, says nothing of that.
TEST_F(TerminalCapsTest, ByColumnARowWithinTheRoundingIsNotStrictlyActive) {
    for (const auto &[y, weakly] : {std::pair{1e-300, true}, {1e-17, true}, {1e-10, false}}) {
        for (const auto side : {S::kAtLower, S::kAtUpper}) {
            SCOPED_TRACE(y);
            End p({1.0, 1.0 + (side == S::kAtLower ? y : -y), 0.0});
            p.h = {{0.0, 0.0, 0.0}, {0.0, -1.0, 0.0}, {0.0, 0.0, 0.0}};
            p.column(2, 0.0, 0.0, 0.0, S::kAtLower);
            if (side == S::kAtLower) {
                p.row({0.0, 1.0, 1e300}, 0.0, kInf, side, y);
            } else {
                p.row({0.0, 1.0, 1e300}, -kInf, 0.0, side, -y);
            }
            p.row({1.0, 1.0, 0.0}, 0.0, 0.0, S::kAtLower, 1.0);
            const Reading r = by_column(p);
            EXPECT_EQ(failed(r.caps), 0);
            EXPECT_EQ(r.caps.weakly_active, weakly);
            EXPECT_FALSE(read(p).caps.weakly_active);
        }
    }
}

// A row whose columns all have equal sides restricts no direction: it is not asked, whatever its
// multiplier is. Nor does an entry 0 make it one that is.
TEST_F(TerminalCapsTest, ByColumnARowOfFixedColumnsAloneIsNotAsked) {
    for (const double entry : {0.0, 1.0}) {
        SCOPED_TRACE(entry);
        End p({0.0, 0.0});
        p.stores_zeros = true;
        p.column(0, 0.0, 0.0, 0.0, S::kAtLower);
        p.row({1.0, entry}, 0.0, kInf, S::kAtLower, 0.0);
        EXPECT_EQ(by_column(p).caps.weakly_active, entry != 0.0);
        EXPECT_TRUE(read(p).caps.weakly_active);
    }
}

// |a| |y| is rounded down before it is compared. Here F_j is between the two doubles beside the
// product, so that it is not known which of the two is larger.
TEST_F(TerminalCapsTest, ByColumnADoubtMeansThatARowIsWeak) {
    int found = 0;
    for (int k = 1; k <= 200; ++k) {
        const double a = 1.0 / 3.0 + 1e-3 * k;
        End p({0.5});
        p.row({a}, 0.0, kInf, S::kAtLower, 0.0);
        const Hessian h(p.h);
        Values g(1);
        Values error(1);
        ASSERT_TRUE(gradient_with_bound(h.view(), p.c, p.x, g, error));
        const std::vector<Index> start{0, 1};
        const std::vector<Index> row{0};
        const Values value{a};
        const auto rounding = [&](double y) {
            return column_limit({1, start, row, value}, 0, g[0], error[0], Values{y},
                                p.dual_tolerance)
                .rounding;
        };
        double y = 0.0;
        for (int round = 0; round < 5; ++round) {
            y = rounding(y) / a;
        }
        const double f = rounding(y);
        if (mul_dn(a, y) <= f && f < mul_up(a, y)) {
            p.y[0] = y;
            EXPECT_TRUE(by_column(p).caps.weakly_active) << a;
            p.y[0] = 1.0001 * y;
            EXPECT_FALSE(by_column(p).caps.weakly_active) << a;
            ++found;
        }
    }
    EXPECT_GT(found, 20);
}

// Without a bound of the rounding nothing is known to be held.
TEST_F(TerminalCapsTest, ByColumnWithoutARoundingBoundARowIsWeak) {
    for (const double x : {0.0, 1e300}) {
        SCOPED_TRACE(x);
        End p({1.0, 0.0});
        p.h = {{0.0, 1e300}, {1e300, 0.0}};
        p.x[1] = x;
        p.row({1.0, 0.0}, 0.0, kInf, S::kAtLower, 1.0);
        EXPECT_EQ(by_column(p).caps.weakly_active, x != 0.0);
    }
}

// No limit can be formed: every column fails, and no dropped row is the reason, although two had 3
// each in column 0, which is off by 1.
TEST_F(TerminalCapsTest, ByColumnWithoutAGradientNothingPasses) {
    End p({-1.0, 1.0});
    p.h = {{0.0, 0.0}, {0.0, 1e300}};
    p.x[1] = 1e300;
    p.row({1.0, 0.0}, 0.0, 1.0, S::kAtLower, -3.0).row({1.0, 0.0}, 0.0, 1.0, S::kAtLower, -3.0);
    const Reading r = by_column(p);
    EXPECT_EQ(failed(r.caps), 3);
    EXPECT_EQ(r.caps.stationarity.label, 0);
    EXPECT_EQ(r.caps.stationarity.rho, 1.0);
    EXPECT_EQ(r.caps.by_column.failed, 2);
    EXPECT_EQ(r.caps.stationarity.largest, kInf);
    EXPECT_EQ(r.caps.stationarity.relative, kInf);
    // And a multiplier that is no number ends the reading, whatever its row.
    End q({0.0});
    q.row({1.0}, 0.0, 1.0, S::kTemporary, kNaN);
    const Reading s = by_column(q);
    EXPECT_EQ(s.caps.outcome, CapsOutcome::kNonfiniteMultiplier);
    EXPECT_EQ(s.caps.label, 1);
    EXPECT_EQ(s.y, Values{0.0});
    EXPECT_EQ(s.caps.by_column.rows_wrong_sign, 0);
    EXPECT_TRUE(s.caps.rows.holds);
}

// Row multipliers, distances and what passes, against exact arithmetic.
TEST_F(TerminalCapsTest, ByColumnRandomEndsAgainstExactArithmetic) {
    Draw draw(20261226);
    std::array<int, 5> ends{};
    int off = 0;
    int wrong = 0;
    int summed_exactly = 0;
    int explained = 0;
    int unexplained = 0;
    int decided = 0;
    for (int c = 0; c < 6000; ++c) {
        SCOPED_TRACE(c);
        const End p = random_end(draw, false);
        const Reading r = by_column(p);
        const TerminalCaps &caps = r.caps;
        ASSERT_TRUE(caps.outcome == CapsOutcome::kPassed || caps.outcome == CapsOutcome::kFailed);
        (void)failed(caps);
        ++ends[static_cast<std::size_t>(caps.failed.first())];
        off += caps.by_column.rows_off_side > 0 ? 1 : 0;
        wrong += caps.by_column.rows_wrong_sign > 0 ? 1 : 0;
        summed_exactly += caps.exact_columns > 0 ? 1 : 0;

        const std::size_t n = p.c.size();
        Dyadic gap = dy_zero();
        bool weakly = false;
        bool open = false;
        std::vector<Dyadic> by_sign(n, dy_zero());
        std::vector<Dyadic> by_distance(n, dy_zero());
        Index signs = 0;
        Index distances = 0;
        for (std::size_t i = 0; i < p.a.size(); ++i) {
            const S s = p.standing[n + i];
            const bool equal = p.side_lower[i] == p.side_upper[i];
            const bool working = s == S::kAtLower || s == S::kAtUpper;
            const double y = s == S::kBasic ? 0.0 : p.y[i];
            const bool right =
                y == 0.0 || equal || (s == S::kAtLower && y > 0.0) || (s == S::kAtUpper && y < 0.0);
            const double side = y > 0.0 ? p.side_lower[i] : p.side_upper[i];
            const Dyadic distance =
                right && y != 0.0 ? dy_abs(dy_sub(dot(p.a[i], p.x), exact(side))) : dy_zero();
            // The points are far from this limit: 3e-9, 1e-7, or a rounding.
            const bool far = dy_cmp(distance, exact(2e-9)) > 0;
            ASSERT_EQ(r.y[i], right && !far ? y : 0.0) << i;
            signs += right ? 0 : 1;
            distances += far ? 1 : 0;
            if (r.y[i] != 0.0) {
                gap = dy_add(gap, dy_mul(dy_abs(exact(y)), distance));
            }
            // A row holds something in the columns that have a test only. Between 0 and 1e-2 the
            // reading alone knows whether that is beyond the rounding.
            double held = -1.0;
            for (std::size_t j = 0; j < n; ++j) {
                if (p.lower[j] != p.upper[j] && p.a[i][j] != 0.0) {
                    held = std::max(held, std::fabs(p.a[i][j] * r.y[i]));
                }
            }
            if (working && !equal && held >= 0.0) {
                weakly = weakly || held == 0.0;
                open = open || (held > 0.0 && held < 1e-2);
            }
            for (std::size_t j = 0; j < n; ++j) {
                std::vector<Dyadic> &share = right ? by_distance : by_sign;
                if (!right || far) {
                    share[j] = dy_add(share[j], dy_abs(dy_mul(exact(p.a[i][j]), exact(y))));
                }
            }
        }
        ASSERT_EQ(caps.by_column.rows_wrong_sign, signs);
        ASSERT_EQ(caps.by_column.rows_off_side, distances);
        ASSERT_TRUE(close_above(caps.complementarity.size, gap));

        const ExactEnd e = exact_end(p, r.y);
        Index fail = 0;
        for (std::size_t j = 0; j < n; ++j) {
            // An empty column holds nothing that is weak.
            bool empty = p.c[j] == 0.0;
            for (std::size_t k = 0; k < n; ++k) {
                empty = empty && p.h[j][k] == 0.0;
            }
            for (std::size_t i = 0; i < p.a.size(); ++i) {
                empty = empty && p.a[i][j] == 0.0;
            }
            if (p.nonbasic(j) && p.lower[j] != p.upper[j] && !empty) {
                // Or within the rounding, which only the reading itself knows closely.
                const double z = p.standing[j] == S::kAtLower ? r.z[j] : -r.z[j];
                weakly = weakly || !(z > 0.0);
                open = open || (z > 0.0 && z < 1e-2 && !weakly);
            }
            if (p.lower[j] == p.upper[j]) {
                continue;
            }
            // g_j, its unit, and a bound of all rounding: at most 12 terms.
            const Dyadic g = dy_abs(dy_add(exact(p.c[j]), dot(p.h[j], p.x)));
            const Dyadic unit = times(0.1 * p.dual_tolerance, larger(exact(1.0), g));
            Dyadic size = dy_abs(exact(p.c[j]));
            for (std::size_t k = 0; k < n; ++k) {
                size = dy_add(size, dy_abs(dy_mul(exact(p.h[j][k]), exact(p.x[k]))));
            }
            for (std::size_t i = 0; i < p.a.size(); ++i) {
                size = dy_add(size, dy_abs(dy_mul(exact(p.a[i][j]), exact(r.y[i]))));
            }
            const Dyadic rounding = times(12 * 0x1p-52, size);
            const Dyadic limit = times(10.0, unit);
            const bool above = dy_cmp(e.rho[j], dy_add(limit, rounding)) > 0;
            const bool below = dy_cmp(dy_add(e.rho[j], rounding), limit) < 0;
            if (caps.stationarity.holds && caps.sign.holds && caps.complementarity.holds) {
                ASSERT_LE(dy_cmp(e.rho[j], limit), 0) << j; // nothing is allowed for rounding
            }
            fail += above ? 1 : 0;
            if (at(caps.stationarity.label) == j && above) {
                // The reason, but where the shares are about as large as what they have to explain.
                const Dyadic &by = by_sign[j];
                const Dyadic &off_side = by_distance[j];
                const Dyadic over = dy_sub(e.rho[j], limit);
                const Dyadic both = dy_add(by, off_side);
                const Cap named = dy_cmp(by, off_side) >= 0 ? Cap::kSign : Cap::kComplementarity;
                if (dy_cmp(both, dy_add(over, rounding)) > 0) {
                    ASSERT_TRUE(caps.failed.contains(named)) << static_cast<int>(named);
                    ++explained;
                } else if (dy_cmp(dy_add(both, rounding), over) < 0) {
                    ASSERT_TRUE(caps.failed.contains(Cap::kStationarity));
                    ++unexplained;
                }
            }
            if (at(caps.stationarity.label) == j && below) {
                ASSERT_FALSE(caps.failed.contains(Cap::kStationarity));
            }
        }
        ASSERT_GE(caps.by_column.failed, fail);
        ASSERT_TRUE(caps.weakly_active || !weakly);
        ASSERT_TRUE(open || weakly || !caps.weakly_active);
        decided += open ? 0 : 1;
    }
    for (const int count : ends) {
        EXPECT_GT(count, 50);
    }
    EXPECT_GT(explained, 200);
    EXPECT_GT(unexplained, 50);
    EXPECT_GT(decided, 5000);
    EXPECT_GT(off, 200);
    EXPECT_GT(wrong, 500);
    EXPECT_GT(summed_exactly, 300);
}

// A column is empty only without a cost, without an entry of H and without one of the rows, each
// compared with 0 exactly. A stored 0 is no entry.
TEST_F(TerminalCapsTest, AColumnIsEmptyWithoutAnyTerm) {
    const std::vector<Index> start{0, 1, 2};
    const std::vector<Index> rows{0, 0};
    for (const double v : {0.0, -0.0, 1e-300, -1.0, kNaN}) {
        for (int where = 0; where < 3; ++where) {
            SCOPED_TRACE(v);
            SCOPED_TRACE(where);
            const Values cost{where == 0 ? v : 0.0, 1.0};
            const Hessian h(Dense{{where == 1 ? v : 0.0, 0.0}, {0.0, 1.0}});
            const Values value{where == 2 ? v : 0.0, 1.0};
            const SparseColumns a{1, start, rows, value};
            EXPECT_EQ(empty_column(h.view(), cost, a, 0), v == 0.0);
            EXPECT_FALSE(empty_column(h.view(), cost, a, 1));
        }
    }
}

// ---- weak sides and the second order ----------------------------------------------------------

TEST_F(TerminalCapsTest, WeakSides) {
    struct Case {
        S where;
        double low, high, multiplier;
        Index weak;
        bool active;
    };
    // As a column and as a row. A row multiplier of the wrong sign is 0 by then.
    for (const Case &c :
         {Case{S::kAtLower, 0.0, 1.0, 1.0, 0, false}, Case{S::kAtLower, 0.0, 1.0, 0.0, 1, true},
          Case{S::kAtLower, 0.0, 1.0, 0.5 * kTau, 1, false},
          Case{S::kAtLower, 0.0, 1.0, -0.5 * kTau, 1, true},
          Case{S::kAtUpper, -1.0, 0.0, -1.0, 0, false},
          Case{S::kAtUpper, -1.0, 0.0, 0.5 * kTau, 1, true},
          Case{S::kAtUpper, -1.0, 0.0, -0.5 * kTau, 1, false},
          Case{S::kAtLower, 0.0, 0.0, 0.0, 0, false}, Case{S::kBasic, -1.0, 1.0, 0.0, 0, false}}) {
        SCOPED_TRACE(c.multiplier);
        End p({c.multiplier});
        p.column(0, c.low, c.high, 0.0, c.where);
        TerminalCaps caps = read(p).caps;
        EXPECT_EQ(failed(caps), 0);
        EXPECT_EQ(caps.weak_sides, c.weak);
        EXPECT_EQ(caps.weakly_active, c.active);
        End q({c.multiplier});
        q.row({1.0}, c.low, c.high, c.where, c.multiplier);
        caps = read(q).caps;
        EXPECT_EQ(failed(caps), 0);
        EXPECT_EQ(caps.weak_sides, c.weak);
        EXPECT_EQ(caps.weakly_active, c.active);
    }
}

TEST_F(TerminalCapsTest, ConvexityFromTheEntries) {
    const auto convex = [](const Dense &h) { return convex_by_entries(Hessian(h, true).view()); };
    EXPECT_TRUE(convex_by_entries(Hessian(Dense(2, Values(2, 0.0))).view())); // no entry stored
    EXPECT_TRUE(convex({{0.0, 0.0}, {0.0, 0.0}}));
    EXPECT_TRUE(convex({{2.0, -0.0}, {0.0, -0.0}}));
    EXPECT_FALSE(convex({{1.0, 0.5}, {0.5, 1.0}})); // convex, but the entries do not show it
    EXPECT_FALSE(convex({{1.0, 0.0}, {0.0, -kEta}}));
    EXPECT_FALSE(convex({{1.0, kEta}, {kEta, 1.0}}));
    EXPECT_FALSE(convex({{1.0, kNaN}, {kNaN, 1.0}}));
    EXPECT_FALSE(convex({{kNaN, 0.0}, {0.0, 1.0}}));
    EXPECT_FALSE(convex({{kInf, 0.0}, {0.0, 1.0}}));
    EXPECT_TRUE(convex_by_entries({0, nullptr, nullptr, nullptr}));
    const std::array<Index, 3> decreasing{0, 1, 0};
    EXPECT_THROW((void)convex_by_entries({2, decreasing.data(), nullptr, nullptr}),
                 std::invalid_argument);
    EXPECT_THROW((void)convex_by_entries({1, nullptr, nullptr, nullptr}), std::invalid_argument);
}

TEST_F(TerminalCapsTest, AProvenBoundThatIsTooSmallIsNoCertificate) {
    SecondOrderEvidence e;
    e.reduced_positive_definite = true;
    e.reduced_sigma_class = EvidenceClass::kCertified;
    e.reduced_sigma = 1e-3;
    e.basis = EvidenceClass::kCertified;
    e.sigma_indicated = 1e-3;
    e.sigma_certified = 1.85e-11;
    EXPECT_EQ(second_order(e), SecondOrder::kCertifiedStrict);
    for (const double sigma : {pred(1.85e-11), 7.07e-13, 0.0, kNaN}) {
        e.sigma_certified = sigma;
        EXPECT_EQ(second_order(e), SecondOrder::kIndicated) << sigma;
    }
    // The basis layer repairs a basis below the same number.
    EXPECT_EQ(hven::detail::basis::BasisTolerances{}.refuted, kCertifiedBasisSigma);
}

TEST_F(TerminalCapsTest, TheOrderOfTheReports) {
    using Order = SecondOrder;
    SecondOrderEvidence all;
    all.convex = all.declared = all.reduced_positive_definite = true;
    all.basis = all.reduced_sigma_class = EvidenceClass::kCertified;
    all.reduced_sigma = 1.0;
    all.sigma_certified = all.sigma_indicated = 1.0;
    const auto with = [&](auto &&change) {
        SecondOrderEvidence e = all;
        change(e);
        return second_order(e);
    };
    EXPECT_EQ(second_order(all), Order::kConvex);
    all.convex = false;
    EXPECT_EQ(second_order(all), Order::kDeclared); // whatever is proven besides
    SecondOrderEvidence word;
    word.declared = true;
    EXPECT_EQ(second_order(word), Order::kDeclared);
    word.temporary_left = word.weakly_active = true;
    EXPECT_EQ(second_order(word), Order::kDeclared);
    all.declared = false;
    EXPECT_EQ(second_order(all), Order::kCertifiedStrict);
    EXPECT_EQ(with([](auto &e) { e.weakly_active = true; }), Order::kIndicated);
    EXPECT_EQ(with([](auto &e) { e.temporary_left = true; }), Order::kUnverified);
    EXPECT_EQ(with([](auto &e) { e.basis = EvidenceClass::kIndicated; }), Order::kIndicated);
    EXPECT_EQ(with([](auto &e) { e.reduced_positive_definite = false; }), Order::kUnverified);
    EXPECT_EQ(with([](auto &e) { e.reduced_sigma_class = EvidenceClass::kIndicated; }),
              Order::kIndicated);
    for (const double sigma : {0.0, -1.0, kNaN}) {
        EXPECT_EQ(with([&](auto &e) { e.reduced_sigma = sigma; }), Order::kIndicated) << sigma;
    }
    EXPECT_EQ(with([](auto &e) { e.reduced_sigma = 1e-300; }), Order::kCertifiedStrict);
    all.weakly_active = true;
    EXPECT_EQ(second_order(all), Order::kIndicated);
    EXPECT_EQ(with([](auto &e) { e.temporary_left = true; }), Order::kUnverified);
    EXPECT_EQ(with([](auto &e) { e.reduced_positive_definite = false; }), Order::kUnverified);
    EXPECT_EQ(with([](auto &e) { e.sigma_indicated = 0.0; }), Order::kUnverified);
    EXPECT_EQ(with([](auto &e) { e.sigma_indicated = kNaN; }), Order::kUnverified);
    EXPECT_EQ(second_order({}), Order::kUnverified);
}

// Whether the bound of the reduced Hessian is defined, for one basic label in one row, or none
// without rows, and for columns of Z and second solutions that are given.
bool reduced_is_positive_definite(const SparseColumns &a, const Hessian &h,
                                  const std::vector<Index> &basic,
                                  const std::vector<Index> &reduced, const Dense &z,
                                  const Values &y, double sigma) {
    const std::size_t n = a.start.size() - 1;
    const std::size_t k = reduced.size();
    std::vector<std::uint8_t> marks(n, 0);
    for (const Index l : basic) {
        marks[at(l)] = 1;
    }
    const auto basis = [&](std::size_t count) {
        return ReducedBasis{a, basic, marks, {reduced.data(), count}, {}};
    };
    const double size = basic_negative_curvature(basis(k), h.view());
    ReducedColumnSums sums;
    sums.reset(a.rows);
    Values matrix(k * k);
    Values error;
    for (std::size_t j = 0; j < k; ++j) {
        Values h_z(n);
        Values h_z_error(n);
        EXPECT_TRUE(hessian_product_with_bound(h.view(), std::span<const double>(z[j]).first(n),
                                               h_z, h_z_error));
        const ReducedDirection d{z[j], h_z, h_z_error, y};
        DirectionResiduals r;
        direction_residuals(basis(j + 1), d, r);
        for (std::size_t i = 0; i <= j; ++i) {
            matrix[i + j * k] = matrix[j + i * k] = r.entry[i];
        }
        error.push_back(reduced_column_bound(basis(j + 1), d, r, sigma, size, sums));
    }
    Values work(k * (k + 1));
    return bound_smallest_eigenvalue(matrix, static_cast<Index>(k), reduced_error_bound(error),
                                     work)
        .bound.defined;
}

// A basic and a superbasic column with the entry 2^-35 in the only row, so sigma_min(B) = 2^-35,
// which is large enough for a certificate. The reduced Hessian is -a^2/2, a = 2^-20: a direction of
// descent. The solution for z_B is wrong by a, and the computed entry is +a^2/2. With the true
// sigma the error bound is above it. With an estimate that is 4 times too large it is not, and the
// matrix is called positive definite. That the basis is certified afterwards changes nothing.
TEST_F(TerminalCapsTest, ABoundFromAnEstimatedSigmaIsNoProof) {
    const double b = 0x1p-35;
    const double a = 0x1p-20;
    const std::vector<Index> start{0, 1, 2};
    const std::vector<Index> row{0, 0};
    const Values value{b, b};
    const Hessian h({{-1.0, -1.0 + a}, {-1.0 + a, -1.0 + 2.0 * a - 0.5 * a * a}});
    const auto positive_definite = [&](double sigma) {
        return reduced_is_positive_definite({1, start, row, value}, h, {0}, {1},
                                            {{-1.0 + a, 1.0, 0.0}}, {0.0}, sigma);
    };
    SecondOrderEvidence e;
    e.basis = EvidenceClass::kCertified;
    e.sigma_certified = e.sigma_indicated = b;
    ASSERT_GT(b, kCertifiedBasisSigma);

    e.reduced_sigma = 4.0 * b; // the estimate
    e.reduced_positive_definite = positive_definite(e.reduced_sigma);
    ASSERT_TRUE(e.reduced_positive_definite);
    EXPECT_EQ(second_order(e), SecondOrder::kIndicated);

    e.reduced_sigma = b;
    e.reduced_sigma_class = EvidenceClass::kCertified;
    e.reduced_positive_definite = positive_definite(e.reduced_sigma);
    EXPECT_FALSE(e.reduced_positive_definite);
    EXPECT_EQ(second_order(e), SecondOrder::kUnverified);
}

// Without rows there is no basis: its sigma is proven, and infinite.
TEST_F(TerminalCapsTest, AStrictMinimizerWithoutRows) {
    const Hessian h({{2.0, 1.0}, {1.0, 2.0}});
    ASSERT_FALSE(convex_by_entries(h.view()));
    const std::vector<Index> start{0, 0, 0};
    SecondOrderEvidence e;
    e.basis = e.reduced_sigma_class = EvidenceClass::kCertified;
    e.sigma_certified = e.sigma_indicated = e.reduced_sigma = kInf;
    e.reduced_positive_definite = reduced_is_positive_definite({0, start, {}, {}}, h, {}, {0, 1},
                                                               {{1.0, 0.0}, {0.0, 1.0}}, {}, kInf);
    ASSERT_TRUE(e.reduced_positive_definite);
    EXPECT_EQ(second_order(e), SecondOrder::kCertifiedStrict);
}

// ---- the caller's floating-point mode ---------------------------------------------------------

#if defined(__x86_64__) || defined(_M_X64) || defined(__aarch64__)
TEST_F(TerminalCapsTest, TheModeOfTheCallerDoesNotMatter) {
    Draw draw(20261225);
    const Hessian subnormal({{1.0, kEta}, {kEta, 1.0}});
    for (int c = 0; c < 200; ++c) {
        SCOPED_TRACE(c);
        const End p = random_end(draw, false);
        const Reading before = read(p);
        for (const unsigned mode : {0x8040U, 0x4000U, 0x2000U, 0x6000U}) {
            const unsigned saved = _mm_getcsr();
            _mm_setcsr(saved | mode);
            const Reading r = read(p); // what it prepares is exact in every mode
            const bool convex = convex_by_entries(subnormal.view());
            _mm_setcsr(saved);
            ASSERT_EQ(r.caps.outcome, before.caps.outcome);
            ASSERT_EQ(r.y, before.y);
            ASSERT_EQ(r.z, before.z);
            ASSERT_EQ(r.caps.scale, before.caps.scale);
            ASSERT_EQ(r.caps.tolerance, before.caps.tolerance);
            ASSERT_EQ(r.caps.objective.lo, before.caps.objective.lo);
            ASSERT_EQ(r.caps.objective.hi, before.caps.objective.hi);
            ASSERT_EQ(r.caps.curvature.lo, before.caps.curvature.lo);
            ASSERT_EQ(r.caps.rows.violation_of_scaled_row,
                      before.caps.rows.violation_of_scaled_row);
            ASSERT_EQ(r.caps.sign.size, before.caps.sign.size);
            ASSERT_EQ(r.caps.wrong_signed.rows, before.caps.wrong_signed.rows);
            ASSERT_EQ(r.caps.stationarity.largest, before.caps.stationarity.largest);
            ASSERT_EQ(r.caps.stationarity.floor, before.caps.stationarity.floor);
            ASSERT_EQ(r.caps.complementarity.size, before.caps.complementarity.size);
            ASSERT_EQ(r.caps.complementarity.limit, before.caps.complementarity.limit);
            ASSERT_FALSE(convex);
        }
    }
}
#endif

} // namespace
