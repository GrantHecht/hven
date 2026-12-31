// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The sides that a direction approaches in exact arithmetic, and what is proved about its ray,
// against exact arithmetic. The solves for the corrections are dense ones of this file.

#include <algorithm>
#include <cfenv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/ray_certificate.h>

#include "qp/support/bad_basis_cases.h"
#include "qp/support/basis_test_support.h"
#include "qp/support/cert_exact_oracle.h"

namespace {

using namespace hven::detail::cert;
using namespace cert_oracle;
using hven::basis_test::Draw;
using Row = std::vector<double>;
using Rows = std::vector<Row>;
using Labels = std::vector<Index>;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kEta = std::numeric_limits<double>::denorm_min();
constexpr double kMax = std::numeric_limits<double>::max();
constexpr double kThird = 1.0 / 3.0; // (1 - 2^-54) / 3

std::size_t at(Index i) { return static_cast<std::size_t>(i); }

// Not above `exact`, and below it by the rounding of a few operations at most.
void expect_just_below(double got, double exact) {
    EXPECT_LE(got, exact);
    EXPECT_GE(got, exact * (1.0 - 0x1p-48));
}

// ---- a problem --------------------------------------------------------------------------------

// Rows in the caller's units; row i is stored times 2^exponent[i]. No side and no bound at first,
// and every label given.
struct Problem {
    Index m;
    Index n;
    Rows a;
    std::vector<int> exponent;
    Row lower;
    Row upper;
    Row row_lower;
    Row row_upper;
    Rows h;
    Labels basic;
    Labels reduced;
    std::vector<RayLabel> role;

    std::vector<std::int64_t> start{0};
    std::vector<std::int64_t> column;
    Row value;
    Row stored_lower;
    Row stored_upper;
    Labels column_start{0};
    Labels row;
    Row entry;
    bool has_low_rank = false;
    Index lr_vars = 0;
    Index lr_p = 0;
    Index lr_q = 0;
    Row lr_u, lr_theta, lr_v;
    Labels outer{0};
    Labels inner;
    Row hessian_entry;

    Problem(Rows rows, Index columns, Labels basis = {}, Labels superbasic = {}, Rows hessian = {},
            std::vector<int> exponents = {})
        : m(static_cast<Index>(rows.size())), n(columns), a(std::move(rows)),
          exponent(std::move(exponents)), lower(at(n), -kInf), upper(at(n), kInf),
          row_lower(at(m), -kInf), row_upper(at(m), kInf), h(std::move(hessian)),
          basic(std::move(basis)), reduced(std::move(superbasic)),
          role(at(n + m), RayLabel::kGiven) {
        exponent.resize(at(m), 0);
        for (std::size_t i = 0; i < at(m); ++i) {
            for (std::size_t j = 0; j < at(n); ++j) {
                if (a[i][j] != 0.0) {
                    column.push_back(static_cast<std::int64_t>(j));
                    value.push_back(std::scalbn(a[i][j], exponent[i]));
                }
            }
            start.push_back(static_cast<std::int64_t>(value.size()));
        }
        for (std::size_t j = 0; j < at(n); ++j) {
            for (std::size_t i = 0; i < at(m); ++i) {
                if (a[i][j] != 0.0) {
                    row.push_back(static_cast<Index>(i));
                    entry.push_back(std::scalbn(a[i][j], exponent[i]));
                }
            }
            column_start.push_back(static_cast<Index>(row.size()));
        }
        for (std::size_t j = 0; j < h.size(); ++j) {
            for (std::size_t k = 0; k < h.size(); ++k) {
                if (h[j][k] != 0.0) {
                    inner.push_back(static_cast<Index>(k));
                    hessian_entry.push_back(h[j][k]);
                }
            }
            outer.push_back(static_cast<Index>(inner.size()));
        }
        for (const Index l : basic) {
            role[at(l)] = RayLabel::kBasic;
        }
        for (const Index l : reduced) {
            role[at(l)] = RayLabel::kReduced;
        }
        store_sides();
    }
    // After every change of row_lower and row_upper.
    void store_sides() {
        stored_lower.resize(at(m));
        stored_upper.resize(at(m));
        for (std::size_t i = 0; i < at(m); ++i) {
            stored_lower[i] = std::scalbn(row_lower[i], exponent[i]);
            stored_upper[i] = std::scalbn(row_upper[i], exponent[i]);
        }
    }
    void sides(std::size_t i, double lo, double up) {
        row_lower[i] = lo;
        row_upper[i] = up;
        store_sides();
    }
    void bounds(std::size_t j, double lo, double up) {
        lower[j] = lo;
        upper[j] = up;
    }
    [[nodiscard]] SymCsrView hessian() const {
        SymCsrView out{static_cast<Index>(h.size()), outer.data(), inner.data(),
                       hessian_entry.data()};
        if (has_low_rank) {
            out.low_rank = {lr_vars, lr_p, lr_q, lr_u.data(), lr_theta.data(), lr_v.data()};
        }
        return out;
    }
    [[nodiscard]] ScaledRows rows() const {
        return {start, column, value, stored_lower, stored_upper, exponent};
    }
    [[nodiscard]] RaySystem system() const {
        return {rows(),    lower, upper, {m, column_start, row, entry},
                hessian(), role,  basic, reduced};
    }
    [[nodiscard]] double side(std::size_t l, bool up) const {
        return l < at(n) ? (up ? upper[l] : lower[l])
                         : (up ? stored_upper[l - at(n)] : stored_lower[l - at(n)]);
    }
    // The column of a label in the stored rows.
    [[nodiscard]] Row column_of(Index label) const {
        Row c(at(m), 0.0);
        if (label >= n) {
            c[at(label - n)] = -1.0;
            return c;
        }
        for (std::size_t i = 0; i < at(m); ++i) {
            c[i] = std::scalbn(a[i][at(label)], exponent[i]);
        }
        return c;
    }
};

// ---- exact ------------------------------------------------------------------------------------

Dyadic exact_entry(const Row &v, std::size_t l) { return v.empty() ? dy_zero() : decode(v[l]); }

// The rate of label l along v.
Dyadic exact_rate(const Problem &p, const Row &v, std::size_t l) {
    if (l < at(p.n)) {
        return exact_entry(v, l);
    }
    Dyadic s = dy_zero();
    const std::size_t i = l - at(p.n);
    for (std::size_t j = 0; j < at(p.n); ++j) {
        const double a = std::scalbn(p.a[i][j], p.exponent[i]);
        s = dy_add(s, dy_mul(decode(a), exact_entry(v, j)));
    }
    return s;
}
Dyadic twice(const Dyadic &v) { return dy_add(v, v); }

// `got` is `exact` rounded to nearest.
bool is_rounded(double got, const Dyadic &exact) {
    const Dyadic miss = dy_sub(exact, decode(got));
    if (dy_sign(miss) == 0) {
        return true;
    }
    const double next = std::nextafter(got, dy_sign(miss) > 0 ? kInf : -kInf);
    return dy_cmp(twice(dy_abs(miss)), dy_abs(dy_sub(decode(next), decode(got)))) <= 0;
}

// ---- the pass ---------------------------------------------------------------------------------

// Dense solution of B x = b, or of B'x = b, with row interchanges.
Row solve(Rows b, Row x, bool transposed) {
    const std::size_t m = x.size();
    for (std::size_t i = 0; transposed && i < m; ++i) {
        for (std::size_t j = 0; j < i; ++j) {
            std::swap(b[i][j], b[j][i]);
        }
    }
    for (std::size_t c = 0; c < m; ++c) {
        std::size_t p = c;
        for (std::size_t i = c + 1; i < m; ++i) {
            p = std::abs(b[i][c]) > std::abs(b[p][c]) ? i : p;
        }
        std::swap(b[p], b[c]);
        std::swap(x[p], x[c]);
        for (std::size_t i = c + 1; i < m; ++i) {
            const double f = b[i][c] / b[c][c];
            for (std::size_t j = c; j < m; ++j) {
                b[i][j] -= f * b[c][j];
            }
            x[i] -= f * x[c];
        }
    }
    for (std::size_t i = m; i-- > 0;) {
        for (std::size_t j = i + 1; j < m; ++j) {
            x[i] -= b[i][j] * x[j];
        }
        x[i] /= b[i][i];
    }
    return x;
}

// hi + lo; both can be empty.
struct TwoRows {
    explicit TwoRows(std::size_t size) : hi(size, 0.0), lo(size, 0.0) {}
    void add(const Row &v) { add_correction(hi, lo, v); }
    [[nodiscard]] TwoPartVector view() const { return {hi, lo}; }
    Row hi;
    Row lo;
};

struct Correction {
    RayResidual found = RayResidual::kInvalid;
    Row e;
    Row dy;
};
// One correction at d + e; `reduced_hessian` has one row for each label of p.reduced.
Correction correct(const Problem &p, const Rows &reduced_hessian, const Row &d, const TwoRows &e,
                   const Row &y, const TwoRows &dy) {
    const std::size_t m = at(p.m);
    const std::size_t r = p.reduced.size();
    Row rho(m);
    Row omega_b(r > 0 ? m : 0);
    Row omega_r(r);
    Correction out;
    out.found = ray_residuals(p.system(), d, e.view(), y, dy.view(), {rho, omega_b, omega_r});
    out.e.assign(d.size(), 0.0);
    out.dy.assign(r > 0 ? m : 0, 0.0);
    if (out.found != RayResidual::kNonzero) {
        return out;
    }
    Rows b(m, Row(m));
    for (std::size_t k = 0; k < m; ++k) {
        const Row c = p.column_of(p.basic[k]);
        for (std::size_t i = 0; i < m; ++i) {
            b[i][k] = c[i];
        }
    }
    const auto times_hessian = [&](const Row &v) {
        Row hv(at(p.n + p.m), 0.0);
        for (std::size_t j = 0; j < p.h.size(); ++j) {
            for (std::size_t k = 0; k < p.h.size(); ++k) {
                hv[j] += p.h[j][k] * v[k];
            }
        }
        return hv;
    };
    const auto place = [&](Row &v, const Row &by_position) {
        for (std::size_t k = 0; k < m; ++k) {
            v[at(p.basic[k])] = by_position[k];
        }
    };
    Row right(m);
    for (std::size_t i = 0; i < m; ++i) {
        right[i] = -rho[i];
    }
    if (r == 0) {
        place(out.e, solve(b, right, false));
        return out;
    }
    Row w(d.size(), 0.0);
    place(w, solve(b, right, false));
    Row hw = times_hessian(w);
    Row v(m);
    for (std::size_t k = 0; k < m; ++k) {
        v[k] = omega_b[k] + hw[at(p.basic[k])];
    }
    v = solve(b, v, true);
    Row e_r(r);
    for (std::size_t k = 0; k < r; ++k) {
        const Row c = p.column_of(p.reduced[k]);
        e_r[k] = -(omega_r[k] + hw[at(p.reduced[k])]);
        for (std::size_t i = 0; i < m; ++i) {
            e_r[k] += c[i] * v[i];
        }
    }
    e_r = solve(reduced_hessian, e_r, false);
    for (std::size_t k = 0; k < r; ++k) {
        const Row c = p.column_of(p.reduced[k]);
        for (std::size_t i = 0; i < m; ++i) {
            right[i] -= c[i] * e_r[k];
        }
        out.e[at(p.reduced[k])] = e_r[k];
    }
    place(out.e, solve(b, right, false));
    const Row he = times_hessian(out.e);
    for (std::size_t k = 0; k < m; ++k) {
        v[k] = omega_b[k] + he[at(p.basic[k])];
    }
    out.dy = solve(b, v, true);
    return out;
}

struct Pass {
    Index approached = -1; // along d
    Index corrections = 0;
    CorrectionVerdict verdict = CorrectionVerdict::kInvalid;
    SideReading reading; // with kStop
    std::vector<RealSide> real;
    Row e; // the first correction
};
// With `read_with` > 0 the sides are read with that correction, whatever is said of it.
Pass pass(const Problem &p, const Row &d, const Row &y = {}, const Rows &reduced_hessian = {},
          Index read_with = 0) {
    Pass out;
    out.approached = approached_sides(p.system(), d);
    TwoRows made(d.size());
    TwoRows made_y(y.size());
    double size = 0.0;
    for (Index k = 1;; ++k) {
        const Correction c = correct(p, reduced_hessian, d, made, y, made_y);
        EXPECT_NE(c.found, RayResidual::kInvalid);
        const CorrectionJudgement j = judge_correction(d, c.e, size, k, p.n);
        size = j.size;
        out.corrections = k;
        out.verdict = j.verdict;
        if (k == 1) {
            out.e = c.e;
        }
        if (read_with > 0 ? k < read_with : j.verdict == CorrectionVerdict::kMore) {
            made.add(c.e);
            made_y.add(c.dy);
            continue;
        }
        if (read_with > 0 || j.verdict == CorrectionVerdict::kStop) {
            out.real.resize(p.basic.size() + p.reduced.size());
            out.reading = read_sides(p.system(), d, made.view(), c.e, out.real);
            EXPECT_TRUE(out.reading.valid);
        }
        out.real.resize(at(out.reading.real));
        return out;
    }
}

RayReport report(const Problem &p, const Row &x, const Row &d, double gamma_hi, double kappa_hi,
                 double tolerance) {
    return report_ray(p.rows(), p.row_lower, p.row_upper, p.lower, p.upper, p.hessian(), x, d,
                      gamma_hi, kappa_hi, tolerance);
}

void expect_nothing(const RayReport &r) {
    EXPECT_FALSE(r.exact);
    EXPECT_EQ(r.length, 0.0);
    EXPECT_EQ(r.fall, 0.0);
}

double small_integer(Draw &draw) { return static_cast<double>(draw.below(9)) - 4.0; }
// Of some bits and of different sizes.
double any_number(Draw &draw) {
    const double v = static_cast<double>(draw.below(Index{1} << 53)) - 0x1p52;
    return std::ldexp(v, static_cast<int>(draw.below(40)) - 80);
}

// ---- real, noise, not decided -----------------------------------------------------------------

// 3x - z = 0 and z - 3x <= limit; labels x, z, two slacks. x and the second slack are basic.
Problem noisy_row(double limit) {
    Problem p({{3.0, -1.0}, {-3.0, 1.0}}, 2, {0, 3});
    p.sides(0, 0.0, 0.0);
    p.sides(1, -kInf, limit);
    return p;
}
const Row kNoisy{kThird, 1.0, 0.0, 0.0};
const Row kNoisyStructurals{kThird, 1.0};

TEST(RayCertificate, ATrueRateOfZeroIsNoiseWhereverTheSideIs) {
    for (const double limit : {0.0, 1.0}) {
        const Problem p = noisy_row(limit);
        ASSERT_EQ(dy_cmp(exact_rate(p, kNoisy, 3), decode(0x1p-54)), 0);
        const Pass q = pass(p, kNoisy);
        EXPECT_EQ(q.approached, 2); // the lower side of the working row too
        EXPECT_EQ(q.verdict, CorrectionVerdict::kStop);
        EXPECT_EQ(q.corrections, 2);
        EXPECT_EQ(q.reading.real, 0);
        EXPECT_EQ(q.reading.undecided, 0);
        const RayReport r = report(p, {0.0, 0.0}, kNoisyStructurals, -1.0, 0.0, 1e-9);
        EXPECT_FALSE(r.exact);
        expect_just_below(r.length, std::ldexp(1e-9, 54));
        expect_just_below(r.fall, std::ldexp(1e-9, 54));
    }
}

// Without the second row only the working row is approached, by the same noise.
TEST(RayCertificate, AWorkingRowCountsInTheReport) {
    const Problem p = noisy_row(kInf);
    const Pass q = pass(p, kNoisy);
    EXPECT_EQ(q.approached, 1);
    EXPECT_EQ(q.verdict, CorrectionVerdict::kStop);
    EXPECT_EQ(q.reading.real, 0);
    const RayReport r = report(p, {0.0, 0.0}, kNoisyStructurals, -1.0, 0.0, 1e-9);
    EXPECT_FALSE(r.exact);
    expect_just_below(r.length, std::ldexp(1e-9, 54));
}

// 3x - z = 0, v + 2^-50 z <= 1 with v at a bound. The rate is of the size of the noise above.
TEST(RayCertificate, ASmallTrueRateIsReal) {
    Problem p({{3.0, -1.0, 0.0}, {0.0, 0x1p-50, 1.0}}, 3, {0, 4});
    p.sides(0, 0.0, 0.0);
    p.sides(1, -kInf, 1.0);
    p.bounds(2, 0.0, 1.0);
    const Pass q = pass(p, {kThird, 1.0, 0.0, 0.0, 0x1p-50});
    ASSERT_EQ(q.reading.real, 1);
    EXPECT_EQ(q.reading.not_met, 0);
    EXPECT_EQ(q.reading.undecided, 0);
    EXPECT_EQ(q.real[0].label, 4);
    EXPECT_TRUE(q.real[0].upper);
    EXPECT_TRUE(q.real[0].met);
    EXPECT_EQ(q.real[0].rate, 0x1p-50);
}

// 3y - w = 0, y in [0, 1], w moves.
TEST(RayCertificate, ABoundOfABasicVariableIsReal) {
    Problem p({{3.0, -1.0}}, 2, {0});
    p.sides(0, 0.0, 0.0);
    p.bounds(0, 0.0, 1.0);
    const Pass q = pass(p, {kThird, 1.0, 0.0});
    ASSERT_EQ(q.reading.real, 1);
    EXPECT_EQ(q.real[0].label, 0);
    EXPECT_TRUE(q.real[0].upper);
    EXPECT_EQ(q.real[0].rate, kThird);
    // The other way, the other side.
    const Pass back = pass(p, {-kThird, -1.0, 0.0});
    ASSERT_EQ(back.reading.real, 1);
    EXPECT_FALSE(back.real[0].upper);
    EXPECT_TRUE(back.real[0].met);
    EXPECT_EQ(back.real[0].rate, kThird);
}

// The same with an error of 2^-12 in the entry of y. The first correction is good to 2^-65 / 3,
// which is above the size asked for, and a sum of one double could not take up the second one.
TEST(RayCertificate, ALargeCorrectionIsKeptToTwoDoubles) {
    Problem p({{3.0, -1.0}}, 2, {0});
    p.sides(0, 0.0, 0.0);
    p.bounds(0, 0.0, 1.0);
    const Pass q = pass(p, {kThird + 0x1p-12, 1.0, 0.0});
    EXPECT_EQ(q.verdict, CorrectionVerdict::kStop);
    EXPECT_EQ(q.corrections, 3);
    ASSERT_EQ(q.reading.real, 1);
    EXPECT_EQ(q.real[0].rate, kThird + 0x1p-12); // that of the stored direction
}

// 3x - z = 0 and z - 3x <= 0 with x free: the same correction, and the second row is noise.
TEST(RayCertificate, NoiseIsToldFromASideAfterALargeCorrection) {
    Problem p({{3.0, -1.0}, {-3.0, 1.0}}, 2, {0, 3});
    p.sides(0, 0.0, 0.0);
    p.sides(1, -kInf, 0.0);
    const Pass q = pass(p, {kThird + 0x1p-12, 1.0, 0.0, 0.0});
    EXPECT_EQ(q.verdict, CorrectionVerdict::kStop);
    EXPECT_EQ(q.corrections, 3);
    EXPECT_EQ(q.reading.real, 0);
    EXPECT_EQ(q.reading.undecided, 0);
}

// The upper bound of y belongs to the direction unless its rate is 0, in every order.
TEST(RayCertificate, ASmallRateOnTwoNearlyEqualRowsIsFound) {
    for (const bool first : {true, false}) {
        Index most = 0;
        for (const hven::kernel_test::BadBasisCase &c : hven::kernel_test::bad_basis_cases()) {
            if (c.first != first) {
                continue;
            }
            SCOPED_TRACE(testing::Message()
                         << "rate " << c.rate << ", rows " << testing::PrintToString(c.row_order)
                         << ", columns " << testing::PrintToString(c.column_order));
            Problem p(c.rows, 4, {0, 1, 2});
            Rows b;
            Row right;
            for (std::size_t i = 0; i < 3; ++i) {
                p.sides(i, 0.0, 0.0);
                b.emplace_back(c.rows[i].begin(), c.rows[i].begin() + 3);
                right.push_back(-c.rows[i][3]);
            }
            p.bounds(c.y, 0.0, 1.0);
            Row d = solve(b, right, false);
            d.insert(d.end(), {1.0, 0.0, 0.0, 0.0});
            const Pass q = pass(p, d);
            most = std::max(most, q.corrections);
            EXPECT_EQ(q.verdict, CorrectionVerdict::kStop);
            EXPECT_EQ(q.reading.undecided, 0);
            if (c.rate == 0.0) {
                EXPECT_EQ(q.reading.real, 0);
                continue;
            }
            ASSERT_EQ(q.reading.real, 1);
            EXPECT_EQ(at(q.real[0].label), c.y);
            EXPECT_TRUE(q.real[0].upper);
        }
        EXPECT_GE(most, 5) << first; // or these bases show nothing
    }
}

// Besides, 3 * 2^-160 v - w = 0: the correction of v is larger than the whole rate of y.
TEST(RayCertificate, ACorrectionOfAnotherScaleHidesNoSide) {
    Problem p({{3.0, 0.0, -1.0}, {0.0, 0x3p-160, -1.0}}, 3, {0, 1});
    p.sides(0, 0.0, 0.0);
    p.sides(1, 0.0, 0.0);
    p.bounds(0, 0.0, 1.0);
    const Pass q = pass(p, {kThird, std::ldexp(kThird, 160), 1.0, 0.0, 0.0});
    EXPECT_EQ(q.verdict, CorrectionVerdict::kStop);
    EXPECT_GT(std::abs(q.e[1]), 1.0);
    ASSERT_EQ(q.reading.real, 1);
    EXPECT_EQ(q.real[0].label, 0);
    EXPECT_EQ(q.real[0].rate, kThird);
}

// 3x - z = 0, y - 2^-55 z = 0, 3x - z + y <= 1: the true rate of the third row is 2^-55, along
// the stored direction it is -2^-55.
TEST(RayCertificate, TheNoiseCanTurnTheSignOfARate) {
    Problem p({{3.0, 0.0, -1.0}, {0.0, 1.0, -0x1p-55}, {3.0, 1.0, -1.0}}, 3, {0, 1, 5});
    p.sides(0, 0.0, 0.0);
    p.sides(1, 0.0, 0.0);
    p.sides(2, -kInf, 1.0);
    const Row d{kThird, 0x1p-55, 1.0, 0.0, 0.0, 0.0};
    ASSERT_EQ(dy_cmp(exact_rate(p, d, 5), decode(-0x1p-55)), 0);
    const Pass q = pass(p, d);
    ASSERT_EQ(q.reading.real, 1);
    EXPECT_EQ(q.reading.not_met, 1);
    EXPECT_EQ(q.real[0].label, 5);
    EXPECT_TRUE(q.real[0].upper);
    EXPECT_FALSE(q.real[0].met);
    EXPECT_EQ(q.real[0].rate, -0x1p-55);
}

// u^2 / 2 + u (49x - z) - z^2 - z with 49x - z = 0 and u in [-1, 1]: the true entry of u is 0, and
// the stored one is the rounding of 49 fl(1/49). The correction of the rows alone leaves it.
TEST(RayCertificate, ASuperbasicEntryIsCorrectedToo) {
    Problem p({{0.0, 49.0, -1.0}}, 3, {1}, {0},
              {{1.0, 49.0, -1.0}, {49.0, 0.0, 0.0}, {-1.0, 0.0, -2.0}});
    p.sides(0, 0.0, 0.0);
    p.bounds(0, -1.0, 1.0);
    p.bounds(2, 0.0, kInf);
    const Row d{0x1p-53, 1.0 / 49.0, 1.0, 0.0};
    const Row y{0x1p-53}; // 49 y is the component of H d at x
    const Pass q = pass(p, d, y, {{1.0}});
    EXPECT_GE(q.approached, 1);
    EXPECT_NE(q.e[0], 0.0);
    EXPECT_LT(std::abs(d[0] + q.e[0]), 0x1p-100);
    EXPECT_EQ(q.reading.real, 0);
    EXPECT_EQ(q.reading.undecided, 0);

    p.reduced.clear();
    p.role[0] = RayLabel::kGiven;
    EXPECT_EQ(pass(p, d).e[0], 0.0);
}

// One variable whose rates are d + e and e_2 themselves.
SideReading read_one(double d, double e, double e_2) {
    Problem p({{1.0}}, 1, {0});
    p.bounds(0, -1.0, 1.0);
    std::vector<RealSide> list(1);
    return read_sides(p.system(), Row{d, 0.0}, {Row{e, 0.0}, Row{0.0, 0.0}}, Row{e_2, 0.0}, list);
}

// The rate -1 + (1 + 2^-60): what is left of it stands in the second part alone.
TEST(RayCertificate, TheSecondPartOfARateCounts) {
    Problem p({{1.0}}, 1, {0});
    p.bounds(0, -1.0, 1.0);
    std::vector<RealSide> list(1);
    const SideReading r = read_sides(p.system(), Row{-1.0, 0.0}, {Row{1.0, 0.0}, Row{0x1p-60, 0.0}},
                                     Row{0.0, 0.0}, list);
    ASSERT_TRUE(r.valid);
    ASSERT_EQ(r.real, 1);
    EXPECT_TRUE(list[0].upper);
    EXPECT_FALSE(list[0].met); // the stored direction leads the other way
}

TEST(RayCertificate, TheLimitsOfTheDecisionAreExact) {
    struct Case {
        double t;
        Index real;
        Index undecided;
    };
    // With s = 1: real for |t| <= 1/2, noise for -3/2 <= t < -1/2.
    const double above = 0x1p-60;
    for (const double way : {1.0, -1.0}) {
        for (const Case &c :
             {Case{0.5, 1, 0}, Case{std::nextafter(0.5, 1.0), 0, 1}, Case{-0.5, 1, 0},
              Case{std::nextafter(-0.5, -1.0), 0, 0}, Case{-1.0, 0, 0}, Case{-1.5, 0, 0},
              Case{std::nextafter(-1.5, -2.0), 0, 1}, Case{0.0, 1, 0}}) {
            const SideReading r = read_one(way, 0.0, way * c.t);
            ASSERT_TRUE(r.valid);
            EXPECT_EQ(r.real, c.real) << way << " " << c.t;
            EXPECT_EQ(r.undecided, c.undecided) << way << " " << c.t;
        }
        // s is a little more or less than 1, which its rounded value is not.
        EXPECT_EQ(read_one(way, way * above, way * 0.5).real, 1);
        EXPECT_EQ(read_one(way, -way * above, way * 0.5).undecided, 1);
        EXPECT_EQ(read_one(way, -way * above, -way * 0.5).real, 0);
        EXPECT_EQ(read_one(way, -way * above, -way * 1.5).undecided, 1);
        EXPECT_EQ(read_one(way, way * above, -way * 1.5).undecided, 0);
    }
    EXPECT_EQ(read_one(1.0, -1.0, 1.0).real, 0); // s = 0
    EXPECT_EQ(read_one(1.0, -1.0, 1.0).undecided, 0);
}

TEST(RayCertificate, AProductBelowTheRangeOfADoubleCounts) {
    Problem p({{0x1p-600}}, 1, {1});
    p.sides(0, -kInf, 1.0);
    const Row d{0x1p-600, 0.0};
    EXPECT_EQ(approached_sides(p.system(), d), 1);
    std::vector<RealSide> list(1);
    const SideReading r = read_sides(p.system(), d, {}, Row(d.size(), 0.0), list);
    ASSERT_TRUE(r.valid);
    ASSERT_EQ(r.real, 1);
    EXPECT_TRUE(list[0].met);
    EXPECT_EQ(list[0].rate, kEta);

    const Problem nonbasic({{0x1p-600}, {1.0}}, 1, {0, 2});
    Row rho{1.0, 1.0};
    EXPECT_EQ(
        ray_residuals(nonbasic.system(), Row{0x1p-600, 0.0, 0x1p-600}, {}, {}, {}, {rho, {}, {}}),
        RayResidual::kNonzero);
    EXPECT_EQ(rho, (Row{0.0, 0.0}));
}

TEST(RayCertificate, ADirectionThatFitsHasNothingToCorrect) {
    const Problem p({{2.0, -1.0}}, 2, {0});
    Row rho{1.0};
    EXPECT_EQ(ray_residuals(p.system(), Row{0.5, 1.0, 0.0}, {}, {}, {}, {rho, {}, {}}),
              RayResidual::kZero);
    EXPECT_EQ(rho[0], 0.0);
    // The slack of the row moves: its entry belongs to the row.
    EXPECT_EQ(ray_residuals(p.system(), Row{1.0, 1.0, 1.0}, {}, {}, {}, {rho, {}, {}}),
              RayResidual::kZero);
    EXPECT_EQ(ray_residuals(p.system(), Row{1.0, 1.0, 0.0}, {}, {}, {}, {rho, {}, {}}),
              RayResidual::kNonzero);
    EXPECT_EQ(rho[0], 1.0);
}

// Everything but the second parts, 2^-60, cancels: x with H = 1 is basic, the slack of x is
// reduced.
TEST(RayCertificate, TheSecondPartsOfTheCorrectionsCount) {
    constexpr double kLow = 0x1p-60;
    const Problem p({{1.0}}, 1, {0}, {1}, {{1.0}});
    Row rho(1);
    Row basic(1);
    Row reduced(1);
    const Row none{0.0, 0.0};
    const Row zero{0.0};
    // The entry of the slack.
    EXPECT_EQ(ray_residuals(p.system(), Row{0.0, 1.0}, {Row{0.0, -1.0}, Row{0.0, kLow}}, zero,
                            {zero, zero}, {rho, basic, reduced}),
              RayResidual::kNonzero);
    EXPECT_EQ(rho, Row{-kLow});
    EXPECT_EQ(basic, zero);
    EXPECT_EQ(reduced, zero);
    // The entry of x: in the row and in H d.
    EXPECT_EQ(ray_residuals(p.system(), Row{1.0, 0.0}, {Row{-1.0, 0.0}, Row{kLow, 0.0}}, zero,
                            {zero, zero}, {rho, basic, reduced}),
              RayResidual::kNonzero);
    EXPECT_EQ(rho, Row{kLow});
    EXPECT_EQ(basic, Row{kLow});
    EXPECT_EQ(reduced, zero);
    // The multiplier of the row: in the column of x and in that of the slack.
    EXPECT_EQ(ray_residuals(p.system(), none, {none, none}, Row{1.0}, {Row{-1.0}, Row{kLow}},
                            {rho, basic, reduced}),
              RayResidual::kNonzero);
    EXPECT_EQ(rho, zero);
    EXPECT_EQ(basic, Row{-kLow});
    EXPECT_EQ(reduced, Row{kLow});
}

// S = 2 I, V = (1, 1)', H = S - V V' = (1, -1; -1, 1), d = (1, 1): H d = 0.
TEST(RayCertificate, TheLowRankPartIsInTheResiduals) {
    Problem p({}, 2, {}, {0, 1}, {{2.0, 0.0}, {0.0, 2.0}});
    p.has_low_rank = true;
    p.lr_vars = 2;
    p.lr_q = 1;
    p.lr_v = {1.0, 1.0};
    Row rho;
    Row reduced(2);
    EXPECT_EQ(ray_residuals(p.system(), Row{1.0, 1.0}, {}, {}, {}, {rho, {}, reduced}),
              RayResidual::kZero);
    EXPECT_EQ(reduced, (Row{0.0, 0.0}));
}

// S = 0, U = (1, 1)', theta = 1, d = (1, 0): H d = (1, 1).
TEST(RayCertificate, APositiveLowRankColumnIsInTheResiduals) {
    Problem p({}, 2, {}, {0, 1}, Rows(2, Row(2, 0.0)));
    p.has_low_rank = true;
    p.lr_vars = 2;
    p.lr_p = 1;
    p.lr_u = {1.0, 1.0};
    p.lr_theta = {1.0};
    Row rho;
    Row reduced(2);
    EXPECT_EQ(ray_residuals(p.system(), Row{1.0, 0.0}, {}, {}, {}, {rho, {}, reduced}),
              RayResidual::kNonzero);
    EXPECT_EQ(reduced, (Row{1.0, 1.0}));
}

// S = 2 I, U = (1, 1)', theta = 1 on the first two variables; d + e = (1, 3/8, 1):
// H (d + e) = (27/8, 17/8, 2).
TEST(RayCertificate, TheLowRankPartReadsBothPartsOfTheCorrection) {
    Problem p({}, 3, {}, {0, 1, 2}, {{2.0, 0.0, 0.0}, {0.0, 2.0, 0.0}, {0.0, 0.0, 2.0}});
    p.has_low_rank = true;
    p.lr_vars = 2;
    p.lr_p = 1;
    p.lr_u = {1.0, 1.0};
    p.lr_theta = {1.0};
    const Row hi{0.0, 0.25, 0.0};
    const Row lo{0.0, 0.125, 0.0};
    Row rho;
    Row reduced(3);
    EXPECT_EQ(ray_residuals(p.system(), Row{1.0, 0.0, 1.0}, {hi, lo}, {}, {}, {rho, {}, reduced}),
              RayResidual::kNonzero);
    EXPECT_EQ(reduced, (Row{3.375, 2.125, 2.0}));
}

// d = (1, -4) and a slack whose entry is not looked at.
TEST(RayCertificate, WhatFollowsFromACorrection) {
    using V = CorrectionVerdict;
    const Row d{1.0, -4.0, 1e30};
    const auto first = [&](double e) {
        return judge_correction(d, Row{0.0, e, 1e30}, 0.0, 1, 2).verdict;
    };
    const auto next = [&](double before, double e, Index k) {
        return judge_correction(d, Row{0.0, e, 1e30}, before, k, 2).verdict;
    };
    const double limit = 0x1p-68; // 2^-70 |d|
    EXPECT_EQ(first(0x1p-8), V::kMore);
    EXPECT_EQ(first(-0x1p-8), V::kMore);
    EXPECT_EQ(first(std::nextafter(0x1p-8, 1.0)), V::kUndecided);
    EXPECT_EQ(first(0.0), V::kMore); // a second one is always asked for
    EXPECT_EQ(first(limit), V::kMore);

    EXPECT_EQ(next(0x1p-20, limit, 2), V::kStop);
    EXPECT_EQ(next(0x1p-20, -limit, 2), V::kStop);
    EXPECT_EQ(next(0x1p-20, std::nextafter(limit, 1.0), 2), V::kMore);
    EXPECT_EQ(next(0x1p-20, 0x1p-21, 2), V::kMore);
    EXPECT_EQ(next(0x1p-20, std::nextafter(0x1p-21, 1.0), 2), V::kUndecided);
    // The size is asked before the decrease and before the number.
    EXPECT_EQ(next(limit, limit, 2), V::kStop);
    EXPECT_EQ(next(0.0, limit, 3), V::kStop);
    // 2^-70 |d| = 1.5 2^-1074 is no double: the correction 2^-1073 is above it.
    EXPECT_EQ(judge_correction(Row{0x1.8p-1004}, Row{0x1p-1073}, 1.0, 2, 1).verdict, V::kMore);
    EXPECT_EQ(judge_correction(Row{0x1.8p-1004}, Row{0x1p-1074}, 1.0, 2, 1).verdict, V::kStop);
    EXPECT_EQ(next(0.0, 0.0, 2), V::kStop);
    EXPECT_EQ(next(0x1p-20, limit, 8), V::kStop);
    EXPECT_EQ(next(0x1p-20, 0x1p-40, 7), V::kMore);
    EXPECT_EQ(next(0x1p-20, 0x1p-40, 8), V::kUndecided);

    EXPECT_EQ(judge_correction(d, Row{-0.25, 0.125, 1e30}, 1.0, 2, 2).size, 0.25);
}

// d = 2^-1010: the limit 2^-1080 is below every positive double. For 2^-1005 it is 2^-1075, half
// the smallest one, and for 2^-1004 the smallest one itself.
TEST(RayCertificate, TheLimitsOfACorrectionAreExactWhereTheyAreSubnormal) {
    using V = CorrectionVerdict;
    const auto judge = [](double d, double before, double e, Index k) {
        return judge_correction(Row{d}, Row{e}, before, k, 1).verdict;
    };
    EXPECT_EQ(judge(0x1p-1010, 0x1p-1050, 0.0, 2), V::kStop);
    EXPECT_EQ(judge(0x1p-1010, 0x1p-1050, kEta, 2), V::kMore);
    EXPECT_EQ(judge(0x1p-1005, 0x1p-1050, kEta, 2), V::kMore);
    EXPECT_EQ(judge(0x1p-1004, 0x1p-1050, kEta, 2), V::kStop);
    EXPECT_EQ(judge(0x1p-1010, 3.0 * kEta, kEta, 2), V::kMore);
    EXPECT_EQ(judge(0x1p-1010, 3.0 * kEta, 2.0 * kEta, 2), V::kUndecided);
    EXPECT_EQ(judge(0x1p-1065, 0.0, kEta, 1), V::kUndecided);
    EXPECT_EQ(judge(0x1p-1064, 0.0, kEta, 1), V::kMore);
    // At the other end of the range.
    EXPECT_EQ(judge(kMax, 0.0, kMax, 1), V::kUndecided);
    EXPECT_EQ(judge(kMax, 0x1p1000, 0x1p999, 2), V::kMore);
    EXPECT_EQ(judge(kMax, kMax, kMax, 2), V::kUndecided);
}

// Of hi + lo + c only the sum of the two small parts is rounded.
TEST(RayCertificate, ASumOfCorrectionsKeepsWhatOneDoubleLoses) {
    TwoRows sum(3);
    sum.add({1.0, 0x1p-60, 0.0});
    sum.add({0x1p-60, 1.0, 0.0});
    sum.add({0x1p-100, -0x1p-100, 0.0});
    EXPECT_EQ(sum.hi, (Row{1.0, 1.0, 0.0}));
    EXPECT_EQ(sum.lo, (Row{0x1p-60 + 0x1p-100, 0x1p-60 - 0x1p-100, 0.0}));
    sum.add({-1.0, -1.0, 0.0});
    EXPECT_EQ(sum.hi, (Row{0x1p-60 + 0x1p-100, 0x1p-60 - 0x1p-100, 0.0}));
    EXPECT_EQ(sum.lo, (Row{0.0, 0.0, 0.0}));

    Draw draw(6);
    for (int round = 0; round < 1000; ++round) {
        const double hi = std::ldexp(any_number(draw), 40);
        const double lo = std::ldexp(hi, -54) * (static_cast<double>(draw.below(100)) / 100.0);
        const double c = std::ldexp(any_number(draw), 40 - static_cast<int>(draw.below(80)));
        Row h{hi};
        Row l{lo};
        add_correction(h, l, Row{c});
        const Dyadic exact = dy_add(dy_add(decode(hi), decode(lo)), decode(c));
        const Dyadic miss = dy_sub(exact, dy_add(decode(h[0]), decode(l[0])));
        // Half a unit of lo + z, each at most half a unit of hi or of the sum.
        const double size = std::max(std::abs(hi), std::abs(c));
        EXPECT_LE(dy_cmp(dy_abs(miss), decode(std::ldexp(size, -104))), 0) << round;
        EXPECT_EQ(h[0] + l[0], h[0]); // nothing of the second part belongs to the first
    }
    Row one{1.0};
    Row two{1.0, 1.0};
    // Also if the caller rounds up.
    Row up{1.0};
    Row up_low{0.0};
    std::fesetround(FE_UPWARD);
    add_correction(up, up_low, Row{0x1p-60});
    std::fesetround(FE_TONEAREST);
    EXPECT_EQ(up, one);
    EXPECT_EQ(up_low, Row{0x1p-60});
    EXPECT_THROW(add_correction(one, two, one), std::invalid_argument);
    EXPECT_THROW(add_correction(one, one, two), std::invalid_argument);
}

TEST(RayCertificate, ACorrectionThatIsNotFiniteIsRefused) {
    using V = CorrectionVerdict;
    const Row one{1.0};
    const Row zero{0.0};
    for (const double bad : {kNaN, kInf, -kInf}) {
        EXPECT_EQ(judge_correction(Row{bad}, zero, 0.0, 1, 1).verdict, V::kInvalid);
        EXPECT_EQ(judge_correction(one, Row{bad}, 0.0, 1, 1).verdict, V::kInvalid);
        EXPECT_EQ(judge_correction(one, zero, bad, 2, 1).verdict, V::kInvalid);
        EXPECT_EQ(judge_correction(one, zero, bad, 1, 1).verdict, V::kMore); // there is none
    }
    EXPECT_THROW((void)judge_correction(one, {}, 0.0, 2, 1), std::invalid_argument);
    EXPECT_THROW((void)judge_correction({}, one, 0.0, 2, 1), std::invalid_argument);
    EXPECT_THROW((void)judge_correction(one, one, 0.0, 0, 1), std::invalid_argument);
    EXPECT_THROW((void)judge_correction(one, one, 0.0, 9, 1), std::invalid_argument);
}

// ---- the report -------------------------------------------------------------------------------

// One variable and no row, with the rate 1 towards its bound.
RayReport one_bound(double distance, double gamma_hi, double kappa_hi) {
    Problem p({}, 1);
    p.bounds(0, -kInf, distance);
    return report(p, {0.0}, {1.0}, gamma_hi, kappa_hi, 1e-9);
}

TEST(RayReport, AFallIsNamedOnlyWhereThereIsOne) {
    // t^2 / 2 - t / 8: higher by 1/128 at t = 1/8, lower by 1/16 at t = 1/2.
    RayReport r = one_bound(0.125, 0.125, -1.0);
    EXPECT_FALSE(r.exact);
    expect_just_below(r.length, 0.125);
    EXPECT_EQ(r.fall, 0.0);
    r = one_bound(0.5, 0.125, -1.0);
    expect_just_below(r.length, 0.5);
    expect_just_below(r.fall, 0.0625);
    // Every operation goes one place down, u = 2^-53: the way, the time and the length give
    // 1 - 3 u; the end of the length, the slope and their product one place more each.
    r = one_bound(1.0, -1.0, 0.0);
    EXPECT_EQ(r.length, 1.0 - 3.0 * 0x1p-53);
    EXPECT_EQ(r.fall, 1.0 - 6.0 * 0x1p-53);
    // The bound itself has no tolerance.
    r = one_bound(0.0, -1.0, 0.0);
    EXPECT_FALSE(r.exact);
    EXPECT_EQ(r.length, 0.0);
    EXPECT_EQ(r.fall, 0.0);
}

// The objective falls at the rate 1. At t = 2^1000 the second variable would be at 2^1040; the
// length is the largest double, and that far it is only at t = 2^984.
TEST(RayReport, TheFallIsOneAtTheEndOfTheLength) {
    Problem p({}, 2);
    p.bounds(0, -kInf, 0x1p1000);
    const RayReport r = report(p, {0.0, 0.0}, {1.0, 0x1p40}, -1.0, 0.0, 0.0);
    EXPECT_EQ(r.length, kMax);
    expect_just_below(r.fall, 0x1p984);
}

// The bound is met at t = 2^1000, and there the objective has fallen by 2^1000. The length is the
// largest double, and that far the second variable is just before t = 2^924.
TEST(RayReport, TheFallAtTheEndOfAnOverflowingLength) {
    Problem p({}, 2);
    p.bounds(0, -kInf, 1.0);
    const RayReport r = report(p, {0.0, 0.0}, {0x1p-1000, 0x1p100}, -1.0, 0.0, 0.0);
    EXPECT_EQ(r.length, kMax);
    EXPECT_GE(r.fall, 0x1p923);
    EXPECT_LE(r.fall, 0x1p924);
}

TEST(RayReport, WithoutASideBothAreInfinite) {
    const Rows slope_and_curvature{{0.125, -1.0}, {-1.0, 0.0}, {-1.0, -1.0}};
    for (const Row &c : slope_and_curvature) {
        const RayReport r = one_bound(kInf, c[0], c[1]);
        EXPECT_TRUE(r.exact);
        EXPECT_EQ(r.length, kInf);
        EXPECT_EQ(r.fall, kInf);
    }
}

TEST(RayReport, NothingIsClaimedWithoutAFallOrWithBadNumbers) {
    expect_nothing(one_bound(kInf, 0.0, 0.0));
    expect_nothing(one_bound(kInf, -1.0, kEta));
    expect_nothing(one_bound(kInf, kNaN, -1.0));
    expect_nothing(one_bound(kInf, -1.0, kNaN));
    expect_nothing(one_bound(kInf, -kInf, 0.0));
    expect_nothing(one_bound(kNaN, -1.0, 0.0));
    Problem beside({}, 2); // also of a variable that does not move
    beside.bounds(1, kNaN, kInf);
    expect_nothing(report(beside, {0.0, 0.0}, {1.0, 0.0}, -1.0, 0.0, 0.0));
    const Problem p({}, 1);
    expect_nothing(report(p, {kNaN}, {1.0}, -1.0, 0.0, 0.0));
    expect_nothing(report(p, {0.0}, {kInf}, -1.0, 0.0, 0.0));
    expect_nothing(report(p, {0.0}, {1.0}, -1.0, 0.0, kNaN));
    expect_nothing(report(p, {0.0}, {1.0}, -1.0, 0.0, -1.0));
}

// 2x <= 4 with the tolerance 1/4, stored in other units.
TEST(RayReport, ToleranceAndDistanceAreTheCallers) {
    for (const int k : {-3, 0, 5}) {
        Problem p({{2.0}}, 1, {}, {}, {}, {k});
        p.sides(0, -kInf, 4.0);
        expect_just_below(report(p, {0.0}, {1.0}, -1.0, 0.0, 0.25).length, 2.125);
        // Beyond the side by 1/8: the rest of the tolerance.
        expect_just_below(report(p, {2.0625}, {1.0}, -1.0, 0.0, 0.25).length, 0.0625);
        // Beyond it by 2: no further.
        const RayReport r = report(p, {3.0}, {1.0}, -1.0, 0.0, 0.25);
        EXPECT_EQ(r.length, 0.0);
        EXPECT_EQ(r.fall, 0.0);
        // Away from it nothing stops.
        EXPECT_EQ(report(p, {3.0}, {-1.0}, -1.0, 0.0, 0.25).length, kInf);
        p.sides(0, -4.0, kInf);
        expect_just_below(report(p, {0.0}, {-1.0}, -1.0, 0.0, 0.25).length, 2.125);
    }
}

// u = 2^-53. The quotient and the length go one place down each, on top of the way to the side
// rounded down and the rate rounded up.
TEST(RayReport, TheWayToARowIsRoundedDown) {
    Problem p({{1.0, 0x1p-60}}, 2);
    p.sides(0, -kInf, 1.0);
    // The way is 1 + 1.5 u: down it is 1, to nearest 1 + 2 u.
    EXPECT_EQ(report(p, {0.0, 0.0}, {1.0, 0.0}, -1.0, 0.0, 0x1.8p-53).length, 1.0 - 2.0 * 0x1p-53);
    // The rate is 1 + 2^-60: up it is 1 + 2 u, and the quotient to nearest 1 - 2 u.
    EXPECT_EQ(report(p, {0.0, 0.0}, {1.0, 1.0}, -1.0, 0.0, 0.0).length, 1.0 - 4.0 * 0x1p-53);
}

TEST(RayReport, TheLengthIsThatOfTheVariableThatMovesMost) {
    Problem p({{1.0, 0.0}}, 2);
    p.sides(0, -kInf, 1.0);
    expect_just_below(report(p, {0.0, 0.0}, {0.5, -8.0}, -1.0, 0.0, 0.0).length, 16.0);
    expect_just_below(report(p, {0.0, 0.0}, {0.5, -8.0}, -1.0, 0.0, 0.0).fall, 2.0);
}

// x misses a row that no side of the ray belongs to; H d = (0, 1) for d = (1, 0).
TEST(RayReport, AMissedRowOrACoupledHessian) {
    Problem p({{0.0, 1.0}}, 2, {}, {}, {{0.0, 1.0}, {1.0, 0.0}});
    p.sides(0, 0.0, 0.0);
    const Row d{1.0, 0.0};
    EXPECT_TRUE(report(p, {0.0, 0.0}, d, -1.0, 0.0, 1e-9).exact); // no side is missed
    const RayReport missed = report(p, {0.0, -kEta}, d, -1.0, 0.0, 1e-9);
    EXPECT_FALSE(missed.exact);
    EXPECT_EQ(missed.length, kInf);
    EXPECT_EQ(missed.fall, kInf);
    EXPECT_FALSE(report(p, {0.0, kEta}, d, -1.0, 0.0, 1e-9).exact);
    EXPECT_TRUE(report(p, {0.0, -1.0}, d, -1.0, -1.0, 1e-9).exact); // the curvature is negative
    Problem linear({{0.0, 1.0}}, 2);
    linear.sides(0, 0.0, 0.0);
    EXPECT_TRUE(report(linear, {0.0, -1.0}, d, -1.0, 0.0, 1e-9).exact); // H d = 0
}

// H = u u' with u = (2^53, 1, -2^53, -1), so H d = 0 for d = (1, 1, 1, 1). The first row of it
// added up in double, 2^106 + 2^53 - 2^106 - 2^53, gives -2^53.
TEST(RayReport, TheProductWithTheHessianIsZeroOnlyExactly) {
    const Row u{0x1p53, 1.0, -0x1p53, -1.0};
    Rows h(4, Row(4));
    for (std::size_t j = 0; j < 4; ++j) {
        for (std::size_t k = 0; k < 4; ++k) {
            h[j][k] = u[j] * u[k];
        }
    }
    double rounded = 0.0;
    for (const double v : h[0]) {
        rounded += v;
    }
    ASSERT_NE(rounded, 0.0);
    Problem p({{0.0, 1.0, 0.0, 0.0}}, 4, {}, {}, h);
    p.sides(0, 0.0, kInf);
    const Row missed{0.0, -1.0, 0.0, 0.0};
    const RayReport zero = report(p, missed, {1.0, 1.0, 1.0, 1.0}, -1.0, 0.0, 1e-9);
    EXPECT_TRUE(zero.stands);
    EXPECT_TRUE(zero.exact);
    const Row other{1.0, 0.0, 0.0, 0.0};
    EXPECT_FALSE(report(p, missed, other, -1.0, 0.0, 1e-9).stands);
    // The same with a bound ahead: how far the ray is good does not matter.
    p.bounds(0, -kInf, 5.0);
    const RayReport ahead = report(p, missed, other, -1.0, 0.0, 1e-9);
    expect_just_below(ahead.length, 5.0);
    EXPECT_FALSE(ahead.stands);
    const RayReport met = report(p, Row(4, 0.0), other, -1.0, 0.0, 1e-9);
    EXPECT_TRUE(met.stands);
    EXPECT_FALSE(met.exact);
}

// ---- refusals ---------------------------------------------------------------------------------

TEST(RayCertificate, WhatIsNotFiniteIsRefused) {
    const Problem p = noisy_row(0.0);
    const Row zero(4, 0.0);
    std::vector<RealSide> list(2);
    Row rho(2);
    for (const double bad : {kNaN, kInf, -kInf}) {
        for (std::size_t l = 0; l < 4; ++l) {
            Row v = zero;
            v[l] = bad;
            EXPECT_EQ(approached_sides(p.system(), v), -1);
            EXPECT_FALSE(read_sides(p.system(), v, {}, zero, list).valid);
            EXPECT_FALSE(read_sides(p.system(), zero, {v, zero}, zero, list).valid);
            EXPECT_FALSE(read_sides(p.system(), zero, {zero, v}, zero, list).valid);
            EXPECT_FALSE(read_sides(p.system(), zero, {}, v, list).valid);
        }
        EXPECT_EQ(ray_residuals(p.system(), Row{bad, 0.0, 0.0, 0.0}, {}, {}, {}, {rho, {}, {}}),
                  RayResidual::kInvalid);
    }
    // A residual beyond the range of a double.
    EXPECT_EQ(ray_residuals(p.system(), Row{kMax, 0.0, 0.0, 0.0}, {}, {}, {}, {rho, {}, {}}),
              RayResidual::kInvalid);
}

TEST(RayCertificate, ARealSideNeedsRoom) {
    Problem p({{1.0, 1.0}}, 2, {2});
    p.sides(0, -kInf, 1.0);
    EXPECT_FALSE(read_sides(p.system(), Row{1.0, 1.0, 2.0}, {}, Row(3, 0.0), {}).valid);
}

TEST(RayCertificate, WhatDoesNotFitIsAnError) {
    const Problem good = noisy_row(0.0);
    const Row d(4, 0.0);
    Row rho(2);
    EXPECT_THROW((void)approached_sides(good.system(), Row(3, 0.0)), std::invalid_argument);
    EXPECT_THROW((void)read_sides(good.system(), d, {Row(3, 0.0), Row(3, 0.0)}, d, {}),
                 std::invalid_argument);
    EXPECT_THROW((void)read_sides(good.system(), d, {}, {}, {}), std::invalid_argument);
    EXPECT_THROW((void)read_sides(good.system(), d, {}, Row(5, 0.0), {}), std::invalid_argument);
    EXPECT_THROW(
        (void)ray_residuals(good.system(), d, {}, {}, {}, {std::span(rho).first(1), {}, {}}),
        std::invalid_argument);
    // Label 1 is given: its entry is not corrected.
    EXPECT_THROW(
        (void)ray_residuals(good.system(), d, {Row{0.0, 1.0, 0.0, 0.0}, d}, {}, {}, {rho, {}, {}}),
        std::invalid_argument);
    EXPECT_THROW(
        (void)ray_residuals(good.system(), d, {d, Row{0.0, 1.0, 0.0, 0.0}}, {}, {}, {rho, {}, {}}),
        std::invalid_argument);
    EXPECT_THROW((void)read_sides(good.system(), d, {d, {}}, d, {}), std::invalid_argument);
    EXPECT_THROW((void)report_ray(good.rows(), good.row_lower, good.row_upper, good.lower,
                                  good.upper, good.hessian(), Row(3, 0.0), Row(3, 0.0), -1.0, 0.0,
                                  0.0),
                 std::invalid_argument);
    Problem p = good;
    p.role[0] = RayLabel::kReduced; // still in the list of the basis
    EXPECT_THROW((void)approached_sides(p.system(), d), std::invalid_argument);
    p = good;
    p.role[1] = RayLabel::kReduced; // in no list
    EXPECT_THROW((void)approached_sides(p.system(), d), std::invalid_argument);
    p = good;
    std::swap(p.role[0], p.role[1]); // as many basic labels as the list has, but not those
    EXPECT_THROW((void)approached_sides(p.system(), d), std::invalid_argument);
    p = good;
    p.basic[1] = 4;
    EXPECT_THROW((void)approached_sides(p.system(), d), std::invalid_argument);
    p = good;
    p.column[0] = 2;
    EXPECT_THROW((void)approached_sides(p.system(), d), std::invalid_argument);
}

// ---- random -----------------------------------------------------------------------------------

// Three rows, four columns; the first `superbasic` columns outside the basis are superbasic.
Problem random_problem(Draw &draw, std::size_t superbasic) {
    Rows a(3, Row(4));
    for (Row &r : a) {
        for (double &v : r) {
            v = small_integer(draw);
        }
    }
    Labels labels{0, 1, 2, 3, 4, 5, 6};
    for (std::size_t i = labels.size(); i-- > 1;) {
        std::swap(labels[i], labels[at(draw.below(static_cast<Index>(i) + 1))]);
    }
    Rows h(4, Row(4));
    for (std::size_t i = 0; i < 4; ++i) {
        for (std::size_t j = 0; j <= i; ++j) {
            h[i][j] = h[j][i] = small_integer(draw);
        }
    }
    const auto split = labels.begin() + 3;
    Problem p(a, 4, {labels.begin(), split},
              {split, split + static_cast<std::ptrdiff_t>(superbasic)}, h,
              {static_cast<int>(draw.below(7)) - 3, 0, static_cast<int>(draw.below(7)) - 3});
    for (std::size_t l = 0; l < 4; ++l) {
        const double lo = draw.below(2) == 0 ? -kInf : -1.0;
        p.bounds(l, lo, draw.below(2) == 0 ? kInf : 1.0);
    }
    for (std::size_t i = 0; i < 3; ++i) {
        const double lo = draw.below(2) == 0 ? -kInf : -1.0;
        p.sides(i, lo, draw.below(2) == 0 ? kInf : 1.0);
    }
    return p;
}

TEST(RayCertificateRandom, TheResidualsAreTheExactOnesRoundedOnce) {
    Draw draw(1);
    for (int round = 0; round < 400; ++round) {
        const Problem p = random_problem(draw, at(draw.below(3)));
        const std::size_t r = p.reduced.size();
        Row d(7);
        Row e(7);
        Row y(3);
        Row dy(3);
        Row e_low(7);
        Row dy_low(3);
        for (std::size_t l = 0; l < 7; ++l) {
            d[l] = any_number(draw);
            e_low[l] = p.role[l] == RayLabel::kGiven ? 0.0 : std::ldexp(any_number(draw), -95);
            e[l] = p.role[l] == RayLabel::kGiven ? 0.0 : std::ldexp(any_number(draw), -40);
        }
        for (std::size_t i = 0; i < 3; ++i) {
            y[i] = any_number(draw);
            dy[i] = std::ldexp(any_number(draw), -40);
            dy_low[i] = std::ldexp(any_number(draw), -95);
        }
        Row rho(3, kNaN);
        Row omega_b(3, kNaN);
        Row omega_r(r, kNaN);
        const RayResidual found =
            ray_residuals(p.system(), d, {e, e_low}, y, {dy, dy_low}, {rho, omega_b, omega_r});
        bool nonzero = false; // the exact ones
        const auto whole_d = [&](std::size_t l) {
            return dy_add(dy_add(decode(d[l]), decode(e[l])), decode(e_low[l]));
        };
        const auto whole_y = [&](std::size_t i) {
            return dy_add(dy_add(decode(y[i]), decode(dy[i])), decode(dy_low[i]));
        };
        for (std::size_t i = 0; i < 3; ++i) {
            if (p.role[4 + i] == RayLabel::kBasic) {
                EXPECT_EQ(rho[i], 0.0);
                continue;
            }
            const Dyadic rate = dy_add(dy_add(exact_rate(p, d, 4 + i), exact_rate(p, e, 4 + i)),
                                       exact_rate(p, e_low, 4 + i));
            const Dyadic exact = dy_sub(rate, whole_d(4 + i));
            EXPECT_TRUE(is_rounded(rho[i], exact));
            nonzero = nonzero || dy_sign(exact) != 0;
        }
        if (r == 0) {
            EXPECT_TRUE(std::isnan(omega_b[0])); // not looked at
            EXPECT_EQ(found, nonzero ? RayResidual::kNonzero : RayResidual::kZero) << round;
            continue;
        }
        const auto omega = [&](Index label) {
            const Row column = p.column_of(label);
            Dyadic s = dy_zero();
            for (std::size_t i = 0; i < 3; ++i) {
                s = dy_sub(s, dy_mul(decode(column[i]), whole_y(i)));
            }
            for (std::size_t k = 0; k < 4 && label < 4; ++k) {
                s = dy_add(s, dy_mul(decode(p.h[at(label)][k]), whole_d(k)));
            }
            return s;
        };
        for (std::size_t k = 0; k < 3; ++k) {
            const Dyadic exact = omega(p.basic[k]);
            EXPECT_TRUE(is_rounded(omega_b[k], exact));
            nonzero = nonzero || dy_sign(exact) != 0;
        }
        for (std::size_t k = 0; k < r; ++k) {
            const Dyadic exact = omega(p.reduced[k]);
            EXPECT_TRUE(is_rounded(omega_r[k], exact));
            nonzero = nonzero || dy_sign(exact) != 0;
        }
        EXPECT_EQ(found, nonzero ? RayResidual::kNonzero : RayResidual::kZero) << round;
    }
}

// Entries of few values, so that the limits of the decision are met.
TEST(RayCertificateRandom, TheDecisionIsTheExactOne) {
    Draw draw(2);
    int reals = 0;
    int not_met = 0;
    int undecided = 0;
    int limits = 0;
    for (int round = 0; round < 2000; ++round) {
        const Problem p = random_problem(draw, at(draw.below(3)));
        Row d(7);
        Row e(7);
        Row e_low(7);
        Row e_2(7);
        for (std::size_t l = 0; l < 7; ++l) {
            d[l] = small_integer(draw);
            e[l] = 0.5 * small_integer(draw);
            e_low[l] = draw.below(4) == 0 ? 0x1p-60 * small_integer(draw) : 0.0;
            e_2[l] = 0.5 * small_integer(draw);
        }
        std::vector<RealSide> list(5);
        const SideReading got = read_sides(p.system(), d, {e, e_low}, e_2, list);
        ASSERT_TRUE(got.valid);
        Index count = 0;
        Index all = 0;
        Index wrong_way = 0;
        Index open = 0;
        for (std::size_t l = 0; l < 7; ++l) {
            for (const bool up : {false, true}) {
                if (std::isinf(p.side(l, up))) {
                    continue;
                }
                const auto towards = [&](const Dyadic &v) { return up ? v : dy_neg(v); };
                const Dyadic r = towards(exact_rate(p, d, l));
                const Dyadic s = dy_add(dy_add(r, towards(exact_rate(p, e, l))),
                                        towards(exact_rate(p, e_low, l)));
                const Dyadic t = towards(exact_rate(p, e_2, l));
                all += dy_sign(r) > 0 ? 1 : 0;
                if (p.role[l] == RayLabel::kGiven || dy_sign(s) <= 0) {
                    continue;
                }
                const int first = dy_cmp(twice(dy_abs(t)), s);
                const int second = dy_cmp(twice(dy_abs(dy_add(s, t))), s);
                limits += first == 0 || second == 0 ? 1 : 0;
                if (first <= 0) {
                    ASSERT_LT(count, got.real);
                    const RealSide &c = list[at(count++)];
                    EXPECT_EQ(c.label, static_cast<Index>(l));
                    EXPECT_EQ(c.upper, up);
                    EXPECT_EQ(c.met, dy_sign(r) > 0);
                    EXPECT_EQ(dy_cmp(decode(c.rate), r), 0);
                    wrong_way += dy_sign(r) > 0 ? 0 : 1;
                } else if (second > 0) {
                    ++open;
                }
            }
        }
        EXPECT_EQ(got.real, count);
        EXPECT_EQ(got.not_met, wrong_way);
        EXPECT_EQ(got.undecided, open);
        EXPECT_EQ(approached_sides(p.system(), d), all);
        reals += static_cast<int>(count);
        not_met += static_cast<int>(wrong_way);
        undecided += static_cast<int>(open);
    }
    EXPECT_GT(reals, 200);
    EXPECT_GT(not_met, 50);
    EXPECT_GT(undecided, 200);
    EXPECT_GT(limits, 50);
}

// Row 3 is a combination of the two working rows, so its true rate is 0; row 4 is the same plus
// 2^-40 z. Every number of the direction is rounded.
TEST(RayCertificateRandom, ACombinationOfWorkingRowsIsNoiseAndASmallTermIsNot) {
    Draw draw(3);
    int rounded = 0;
    int called_real = 0;
    for (int round = 0; round < 500; ++round) {
        Rows a(4, Row(3));
        for (std::size_t j = 0; j < 3; ++j) {
            a[0][j] = small_integer(draw);
            a[1][j] = small_integer(draw);
        }
        const double determinant = a[0][0] * a[1][1] - a[0][1] * a[1][0];
        if (determinant == 0.0) {
            continue;
        }
        const double c_0 = small_integer(draw);
        const double c_1 = small_integer(draw);
        for (std::size_t j = 0; j < 3; ++j) {
            a[2][j] = a[3][j] = c_0 * a[0][j] + c_1 * a[1][j];
        }
        a[3][2] += 0x1p-40;
        Problem p(a, 3, {0, 1, 5, 6});
        p.sides(0, 0.0, 0.0);
        p.sides(1, 0.0, 0.0);
        p.sides(2, -1.0, 1.0);
        p.sides(3, -1.0, 1.0);
        const Row d{(a[0][1] * a[1][2] - a[1][1] * a[0][2]) / determinant,
                    (a[1][0] * a[0][2] - a[0][0] * a[1][2]) / determinant,
                    1.0,
                    0.0,
                    0.0,
                    0.0,
                    0x1p-40};
        const Pass q = pass(p, d);
        EXPECT_EQ(q.verdict, CorrectionVerdict::kStop);
        rounded += dy_sign(exact_rate(p, d, 5)) != 0 ? 1 : 0;
        bool found = false;
        for (const RealSide &c : q.real) {
            called_real += c.label == 5 ? 1 : 0;
            if (c.label == 6) {
                found = c.upper && c.met;
                EXPECT_TRUE(is_rounded(c.rate, exact_rate(p, d, 6)));
            }
        }
        EXPECT_TRUE(found) << round;
    }
    EXPECT_GT(rounded, 100);
    EXPECT_LT(called_real, rounded / 10);
}

// The columns a, b and c = p a + q b + 2^-36 g are close to dependent, and z has the column
// -(b + c + 2^-44 a): along z the variable of a moves at the rate 2^-44, exactly, and its stored
// rate is the rounding of the solve, some 2^-17. One correction leaves an error above the true
// rate, which is then taken for noise.
TEST(RayCertificateRandom, ASmallRateOnABadlyConditionedBasisIsNotTakenForNoise) {
    Draw draw(5);
    int real = 0;
    int real_not_met = 0;
    int noise_after_one = 0;
    Index most = 0;
    for (int round = 0; round < 300; ++round) {
        const auto entry = [&](Index low, Index high) {
            return static_cast<double>(low + draw.below(high - low + 1));
        };
        const double p_1 = entry(1, 3);
        const double p_2 = entry(1, 3);
        Rows rows(3, Row(4));
        Row g(3);
        for (std::size_t i = 0; i < 3; ++i) {
            Row &r = rows[i];
            r[0] = entry(3, 30);
            r[1] = entry(3, 30);
            g[i] = entry(1, 7);
            r[2] = p_1 * r[0] + p_2 * r[1] + 0x1p-36 * g[i];
            r[3] = -(r[1] + r[2] + 0x1p-44 * r[0]); // no more than 53 bits
        }
        const auto minor = [&](std::size_t i, std::size_t k) {
            return rows[i][0] * rows[k][1] - rows[k][0] * rows[i][1];
        };
        if (g[0] * minor(1, 2) - g[1] * minor(0, 2) + g[2] * minor(0, 1) == 0.0) {
            continue;
        }
        Problem p(rows, 4, {0, 1, 2});
        for (std::size_t i = 0; i < 3; ++i) {
            p.sides(i, 0.0, 0.0);
        }
        p.bounds(0, -kInf, 1.0);
        Rows b(3, Row(3));
        Row right(3);
        for (std::size_t i = 0; i < 3; ++i) {
            std::copy_n(rows[i].begin(), 3, b[i].begin());
            right[i] = -rows[i][3];
        }
        Row d = solve(b, right, false);
        d.insert(d.end(), {1.0, 0.0, 0.0, 0.0});
        const Pass q = pass(p, d);
        most = std::max(most, q.corrections);
        if (q.verdict != CorrectionVerdict::kStop) {
            EXPECT_EQ(q.verdict, CorrectionVerdict::kUndecided);
            continue;
        }
        ASSERT_EQ(q.reading.real, 1) << round;
        EXPECT_EQ(q.reading.undecided, 0);
        EXPECT_EQ(q.real[0].label, 0);
        EXPECT_TRUE(q.real[0].upper);
        ++real;
        real_not_met += q.real[0].met ? 0 : 1;
        const Pass one = pass(p, d, {}, {}, 2);
        noise_after_one += one.reading.real == 0 && one.reading.undecided == 0 ? 1 : 0;
    }
    // Every operation here is one of IEEE arithmetic, so the numbers are fixed. Computed
    // separately: 260 real, 96 of them not met, 185 noise after one correction, at most 8
    // corrections.
    EXPECT_GT(real, 200);
    EXPECT_GT(real_not_met, 50);
    EXPECT_GT(noise_after_one, 100);
    EXPECT_GE(most, 5);
}

// The statement itself, at the end of the length and a little beyond it.
TEST(RayReportRandom, ThePointsUpToTheLengthAreGoodAndNoLongerOnesAreLeftOut) {
    Draw draw(4);
    int finite = 0;
    int infinite = 0;
    int falls = 0;
    for (int round = 0; round < 2000; ++round) {
        const Problem p = random_problem(draw, 0);
        Row x(4);
        Row d(4);
        for (std::size_t j = 0; j < 4; ++j) {
            x[j] = std::ldexp(small_integer(draw), -2);
            d[j] = small_integer(draw) * (draw.below(3) == 0 ? kThird : 1.0);
        }
        d[0] = 8.0; // the largest, a power of two: length / 8 is exact
        const double gamma = 0.25 * small_integer(draw);
        const double kappa = -0.5 * static_cast<double>(draw.below(3));
        const double tolerance = std::ldexp(1.0, -static_cast<int>(draw.below(6)));
        const RayReport r = report(p, x, d, gamma, kappa, tolerance);
        if (gamma >= 0.0 && kappa == 0.0) {
            expect_nothing(r);
            continue;
        }
        const auto good = [&](const Dyadic &t) {
            const auto point = [&](std::size_t j) {
                return dy_add(decode(x[j]), dy_mul(t, decode(d[j])));
            };
            for (std::size_t j = 0; j < 4; ++j) {
                if ((!std::isinf(p.upper[j]) && dy_cmp(point(j), decode(p.upper[j])) > 0) ||
                    (!std::isinf(p.lower[j]) && dy_cmp(point(j), decode(p.lower[j])) < 0)) {
                    return false;
                }
            }
            for (std::size_t i = 0; i < 3; ++i) {
                Dyadic now = dy_zero();
                Dyadic then = dy_zero();
                for (std::size_t j = 0; j < 4; ++j) {
                    now = dy_add(now, dy_mul(decode(p.a[i][j]), decode(x[j])));
                    then = dy_add(then, dy_mul(decode(p.a[i][j]), point(j)));
                }
                for (const bool up : {false, true}) {
                    const double side = up ? p.row_upper[i] : p.row_lower[i];
                    if (std::isinf(side)) {
                        continue;
                    }
                    const auto beyond = [&](const Dyadic &v) {
                        return up ? dy_sub(v, decode(side)) : dy_sub(decode(side), v);
                    };
                    const Dyadic limit = dy_cmp(beyond(now), decode(tolerance)) > 0
                                             ? beyond(now)
                                             : decode(tolerance);
                    if (dy_cmp(beyond(then), limit) > 0) {
                        return false;
                    }
                }
            }
            return true;
        };
        if (r.length == kInf) {
            ++infinite;
            EXPECT_EQ(r.fall, kInf);
            EXPECT_TRUE(good(decode(0x1p100)));
            continue;
        }
        EXPECT_FALSE(r.exact);
        const Dyadic t = decode(r.length / 8.0);
        EXPECT_TRUE(good(t)) << round;
        EXPECT_FALSE(good(dy_add(dy_mul(t, decode(1.0 + 0x1p-45)), decode(kEta)))) << round;
        finite += r.length > 0.0 ? 1 : 0;
        // t (|kappa| t / 2 - gamma)
        const Dyadic fall = dy_mul(t, dy_sub(dy_mul(decode(-0.5 * kappa), t), decode(gamma)));
        if (r.fall > 0.0) {
            ++falls;
            EXPECT_LE(dy_cmp(decode(r.fall), fall), 0) << round;
        } else {
            EXPECT_LE(dy_cmp(fall, decode(0x1p-40)), 0) << round;
        }
    }
    EXPECT_GT(finite, 200);
    EXPECT_GT(infinite, 10);
    EXPECT_GT(falls, 100);
}

// A ray on variables outside the low-rank part has H d = 0 exactly, since every inner product is
// 0; a ray on them has not. In the second case the product with H is not zero and the missed row
// leaves the report without a proof.
TEST(RayReport, ALowRankProductIsProvedOnlyWhereItsInnerProductsVanish) {
    Problem p({{0.0, 0.0, 1.0}}, 3, {}, {}, Rows(3, Row(3, 0.0)));
    p.sides(0, 0.0, kInf);
    p.has_low_rank = true;
    p.lr_vars = 1;
    p.lr_p = 1;
    p.lr_q = 0;
    p.lr_u = {1.0};
    p.lr_theta = {1.0};
    const Row missed{0.0, 0.0, -1.0};
    const Row outside{0.0, 0.0, 1.0};
    const RayReport clear = report(p, missed, outside, -1.0, 0.0, 1e-9);
    EXPECT_TRUE(clear.stands);
    const Row on_it{1.0, 0.0, 1.0};
    const RayReport coupled = report(p, missed, on_it, -1.0, 0.0, 1e-9);
    EXPECT_FALSE(coupled.stands);
}

// A nonzero inner product with the negative low-rank column also prevents the zero-product proof.
TEST(RayReport, ANegativeLowRankColumnCanPreventAZeroProductProof) {
    Problem p({{0.0, 0.0, 1.0}}, 3, {}, {}, Rows(3, Row(3, 0.0)));
    p.sides(0, 0.0, kInf);
    p.has_low_rank = true;
    p.lr_vars = 1;
    p.lr_p = 0;
    p.lr_q = 1;
    p.lr_v = {1.0};
    const Row missed{0.0, 0.0, -1.0};
    const Row outside{0.0, 0.0, 1.0};
    const RayReport clear = report(p, missed, outside, -1.0, 0.0, 1e-9);
    EXPECT_TRUE(clear.stands);
    const Row on_it{1.0, 0.0, 1.0};
    const RayReport coupled = report(p, missed, on_it, -1.0, 0.0, 1e-9);
    EXPECT_FALSE(coupled.stands);
}

// The low-rank product u theta u' - v v' can vanish with nonzero inner products: that is not
// necessary for H d = 0, and the report does not claim it.
TEST(RayReport, AZeroLowRankProductWithNonzeroInnerProductsIsNotProved) {
    Problem p({{0.0, 0.0, 1.0}}, 3, {}, {}, Rows(3, Row(3, 0.0)));
    p.sides(0, 0.0, kInf);
    p.has_low_rank = true;
    p.lr_vars = 1;
    p.lr_p = 1;
    p.lr_q = 1;
    p.lr_u = {1.0};
    p.lr_theta = {1.0};
    p.lr_v = {1.0};
    const Row missed{0.0, 0.0, -1.0};
    const RayReport r = report(p, missed, Row{1.0, 0.0, 1.0}, -1.0, 0.0, 1e-9);
    EXPECT_FALSE(r.stands);
}

} // namespace
