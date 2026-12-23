// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The lower bound of the smallest eigenvalue of a reduced Hessian, against exact arithmetic: the
// answers of the solves are given and wrong, the inverse of the basis is known exactly.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/reduced_hessian.h>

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
using Row = std::vector<double>;
using Rows = std::vector<Row>;
using Exact = std::vector<Dyadic>;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kEta = std::numeric_limits<double>::denorm_min();
constexpr double kA = 0x1p-20;

std::size_t at(Index i) { return static_cast<std::size_t>(i); }

// ---- exact ------------------------------------------------------------------------------------

Dyadic dot(const Exact &a, const Exact &b) {
    Dyadic s = dy_zero();
    for (std::size_t i = 0; i < a.size(); ++i) {
        s = dy_add(s, dy_mul(a[i], b[i]));
    }
    return s;
}
// bound >= sqrt(square)
bool covers(double bound, const Dyadic &square) {
    return bound >= 0.0 && dy_cmp(dy_mul(decode(bound), decode(bound)), square) >= 0;
}
// matrix - shift I is positive semidefinite
bool eigenvalues_from(std::vector<Exact> matrix, const Dyadic &shift) {
    std::int64_t scale = 0;
    for (std::size_t i = 0; i < matrix.size(); ++i) {
        matrix[i][i] = dy_sub(matrix[i][i], shift);
        for (const Dyadic &v : matrix[i]) {
            scale = v.mant.is_zero() ? scale : std::min(scale, v.exp);
        }
    }
    IntMatrix ints(matrix.size());
    for (std::size_t i = 0; i < matrix.size(); ++i) {
        for (const Dyadic &v : matrix[i]) {
            ints[i].push_back(v.mant.is_zero() ? BigInt() : v.mant.shl(v.exp - scale));
        }
    }
    return is_psd(ints);
}
Exact decoded(const Row &v) {
    Exact out;
    for (const double t : v) {
        out.push_back(decode(t));
    }
    return out;
}
// To within a few units in the last place: the sum of the leading powers of two.
double rounded(Dyadic v) {
    double out = 0.0;
    for (int t = 0; t < 60 && dy_sign(v) != 0; ++t) {
        const double part =
            std::ldexp(static_cast<double>(dy_sign(v)), static_cast<int>(dy_log2_floor(dy_abs(v))));
        out += part;
        v = dy_sub(v, decode(part));
    }
    return out;
}

// ---- a problem --------------------------------------------------------------------------------

// Label j < n is a column of A, n + i the slack of row i.
struct Problem {
    Index m;
    Index n;
    std::vector<Index> start{0};
    std::vector<Index> row;
    std::vector<double> value;
    std::vector<Index> outer{0};
    std::vector<Index> inner;
    std::vector<double> entries;
    Rows h;
    std::vector<Index> basic;
    std::vector<std::uint8_t> marks;
    std::vector<Index> reduced;
    std::vector<double> unit;
    double sigma = 1.0;

    Problem(Index rows, const Rows &columns, Rows hessian, std::vector<Index> basis,
            std::vector<Index> superbasic)
        : m(rows), n(static_cast<Index>(columns.size())), h(std::move(hessian)),
          basic(std::move(basis)), marks(columns.size(), 0), reduced(std::move(superbasic)) {
        for (const Row &c : columns) {
            for (std::size_t i = 0; i < c.size(); ++i) {
                if (c[i] != 0.0) {
                    row.push_back(static_cast<Index>(i));
                    value.push_back(c[i]);
                }
            }
            start.push_back(static_cast<Index>(row.size()));
        }
        for (const Row &r : h) {
            for (std::size_t j = 0; j < r.size(); ++j) {
                if (r[j] != 0.0) {
                    inner.push_back(static_cast<Index>(j));
                    entries.push_back(r[j]);
                }
            }
            outer.push_back(static_cast<Index>(inner.size()));
        }
        for (const Index l : basic) {
            if (l < n) {
                marks[at(l)] = 1;
            }
        }
    }
    [[nodiscard]] SymCsrView hessian() const {
        return {n, outer.data(), inner.data(), entries.data()};
    }
    // Of the first `count` superbasics.
    [[nodiscard]] ReducedBasis basis(std::size_t count) const {
        ReducedBasis b{{m, start, row, value}, basic, marks, {reduced.data(), count}, {}};
        if (!unit.empty()) {
            b.unit = {unit.data(), count};
        }
        return b;
    }
    // By label, from the values at the basic positions and one superbasic label.
    [[nodiscard]] Row direction(std::size_t j, const Row &by_position) const {
        Row z(at(n + m), 0.0);
        for (std::size_t k = 0; k < basic.size(); ++k) {
            z[at(basic[k])] = by_position[k];
        }
        z[at(reduced[j])] = unit.empty() ? 1.0 : unit[j];
        return z;
    }
    [[nodiscard]] Exact hessian_times(const Exact &z) const {
        Exact out(at(n), dy_zero());
        for (std::size_t i = 0; i < out.size(); ++i) {
            for (std::size_t j = 0; j < out.size(); ++j) {
                if (h[i][j] != 0.0) {
                    out[i] = dy_add(out[i], dy_mul(decode(h[i][j]), z[j]));
                }
            }
        }
        return out;
    }
};

struct Pass {
    Row h_z;
    Row h_z_error;
    DirectionResiduals r;
};
// For the stored direction z of the last of the first `count` superbasics.
Pass pass(const Problem &p, std::size_t count, const Row &z, const Row &y) {
    Pass out;
    out.h_z.resize(at(p.n));
    out.h_z_error.resize(at(p.n));
    EXPECT_TRUE(hessian_product_with_bound(p.hessian(), std::span<const double>(z).first(at(p.n)),
                                           out.h_z, out.h_z_error));
    direction_residuals(p.basis(count), {z, out.h_z, out.h_z_error, y}, out.r);
    return out;
}

struct Reduced {
    std::vector<double> matrix;     // column-major, both triangles
    std::vector<double> column;     // e_j
    std::vector<ColumnError> parts; // e_j and its parts
    double error = 0.0;
};
// h >= |H_BB|, the largest sum of magnitudes in a row of the basis' part of H. With it a bound of a
// column covers its error on both sides.
double basic_row_sum(const Problem &p) {
    double largest = 0.0;
    for (const Index i : p.basic) {
        double sum = 0.0;
        for (const Index j : p.basic) {
            sum = i < p.n && j < p.n ? add_up(sum, std::fabs(p.h[at(i)][at(j)])) : sum;
        }
        largest = std::max(largest, sum);
    }
    return largest;
}
// From the values of each column at the basic positions and the second solutions. `g` in the place
// of the row sum: then the matrix is covered from below alone.
Reduced reduce(const Problem &p, const Rows &z_basic, const Rows &y,
               std::optional<double> g = std::nullopt) {
    const std::size_t k = p.reduced.size();
    Reduced out;
    out.matrix.assign(k * k, 0.0);
    const double h = g.value_or(basic_row_sum(p));
    ReducedColumnSums sums;
    sums.reset(p.m);
    for (std::size_t j = 0; j < k; ++j) {
        const Row z = p.direction(j, z_basic[j]);
        const Pass q = pass(p, j + 1, z, y[j]);
        for (std::size_t i = 0; i <= j; ++i) {
            out.matrix[i + j * k] = out.matrix[j + i * k] = q.r.entry[i];
        }
        out.parts.push_back(reduced_column_error(p.basis(j + 1), {z, q.h_z, q.h_z_error, y[j]}, q.r,
                                                 p.sigma, h, sums));
        out.column.push_back(out.parts.back().bound);
    }
    out.error = reduced_error_bound(out.parts);
    return out;
}
// The structural part of a vector by label.
Exact structural(const Problem &p, const Exact &z) { return {z.begin(), z.begin() + p.n}; }
// The exact matrix from the exact columns by label.
std::vector<Exact> exact_matrix(const Problem &p, const std::vector<Exact> &z) {
    std::vector<Exact> out(z.size(), Exact(z.size()));
    for (std::size_t j = 0; j < z.size(); ++j) {
        const Exact hz = p.hessian_times(z[j]);
        for (std::size_t i = 0; i < z.size(); ++i) {
            out[i][j] = dot(structural(p, z[i]), hz);
        }
    }
    return out;
}
// Every column is within its bound, and the whole within the last one.
void expect_covered(const Reduced &got, const std::vector<Exact> &exact) {
    const std::size_t k = exact.size();
    std::vector<Exact> wrong(k, Exact(k));
    std::vector<Exact> negative(k, Exact(k));
    for (std::size_t j = 0; j < k; ++j) {
        Dyadic square = dy_zero();
        for (std::size_t i = 0; i < k; ++i) {
            wrong[i][j] = dy_sub(exact[i][j], decode(got.matrix[i + j * k]));
            negative[i][j] = dy_neg(wrong[i][j]);
            if (i <= j) {
                square = dy_add(square, dy_mul(wrong[i][j], wrong[i][j]));
            }
        }
        ASSERT_TRUE(std::isfinite(got.column[j])) << j;
        EXPECT_TRUE(covers(got.column[j], square)) << j << " " << got.column[j];
    }
    ASSERT_TRUE(std::isfinite(got.error));
    EXPECT_TRUE(eigenvalues_from(wrong, decode(-got.error))) << got.error;
    EXPECT_TRUE(eigenvalues_from(negative, decode(-got.error))) << got.error;
}

// One row, B = 1, superbasics with the entry s.
Problem one_row(double s, double h_bb, double h_bs, double h_ss, std::size_t count = 1) {
    Rows columns(count + 1, Row(1, s));
    columns[0][0] = 1.0;
    Rows h(count + 1, Row(count + 1, h_ss));
    for (std::size_t j = 0; j <= count; ++j) {
        h[0][j] = h[j][0] = h_bs;
    }
    h[0][0] = h_bb;
    std::vector<Index> superbasic(count);
    std::iota(superbasic.begin(), superbasic.end(), Index{1});
    return {1, columns, h, std::vector<Index>(1, 0), superbasic};
}

// ---- the column bounds, one term each ---------------------------------------------------------

TEST(ReducedColumnBound, ARowResidualAgainstTheSecondSolution) {
    const Problem p = one_row(1.0, 0.0, 1.0, 4.0);
    const Reduced r = reduce(p, {{-1.0 + kA}}, {{1.0}});
    EXPECT_EQ(r.matrix[0], 2.0 + kA); // for 2
    expect_covered(r, exact_matrix(p, {decoded({-1.0, 1.0, 0.0})}));
    EXPECT_LT(r.column[0], 1.01 * kA);
}

TEST(ReducedColumnBound, AColumnResidualAgainstTheFirstSolutions) {
    const Problem p = one_row(1.0, 1.0, 0.0, 4.0, 3);
    const Reduced r = reduce(p, {{-1.0}, {-1.0}, {-1.0}}, {{-1.0 + kA}, {-1.0 + kA}, {-1.0 + kA}});
    for (const double v : r.matrix) {
        EXPECT_EQ(v, 5.0 - kA);
    }
    // All nine are wrong by a: the norm of the error is 3a.
    expect_covered(r, exact_matrix(p, {decoded({-1.0, 1.0, 0.0, 0.0, 0.0}),
                                       decoded({-1.0, 0.0, 1.0, 0.0, 0.0}),
                                       decoded({-1.0, 0.0, 0.0, 1.0, 0.0})}));
    EXPECT_GE(r.error, 3.0 * kA);
    EXPECT_LT(r.error, 3.47 * kA); // sqrt(12)
}

TEST(ReducedColumnBound, BothResidualsAgainstEachOther) {
    const Problem p = one_row(kA, 0.0, 1.0, 4.0);
    const Reduced r = reduce(p, {{0.0}}, {{0.0}});
    EXPECT_EQ(r.matrix[0], 4.0); // for 4 - 2a
    expect_covered(r, exact_matrix(p, {decoded({-kA, 1.0, 0.0})}));
    EXPECT_LT(r.column[0], 2.01 * kA);
}

TEST(ReducedColumnBound, ARowResidualAgainstItself) {
    const Problem p = one_row(1.0, 1.0, 1.0 - kA, 4.0);
    const Reduced r = reduce(p, {{-1.0 + kA}}, {{0.0}});
    expect_covered(r, exact_matrix(p, {decoded({-1.0, 1.0, 0.0})}));
    EXPECT_GE(r.column[0], kA * kA);
    EXPECT_LT(r.column[0], 1.01 * kA * kA);
}

TEST(ReducedColumnBound, TheRoundingOfTheHessianProduct) {
    constexpr double kBig = 0x1p54;
    const Problem p(3, {{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}, {1.0, 1.0, 1.0}},
                    {{1.0, kBig, -kBig, 0.0},
                     {kBig, -kBig, 0.0, 0.0},
                     {-kBig, 0.0, kBig, 0.0},
                     {0.0, 0.0, 0.0, 4.0}},
                    {0, 1, 2}, std::vector<Index>(1, 3));
    const Reduced r = reduce(p, {{-1.0, -1.0, -1.0}}, {{0.0, 0.0, 0.0}});
    EXPECT_EQ(r.matrix[0], 4.0); // for 5
    expect_covered(r, exact_matrix(p, {decoded({-1.0, -1.0, -1.0, 1.0, 0.0, 0.0, 0.0})}));
}

// Every sum is 1 and 2^-54 less 1, in this order: 0 as computed, and 2^-54 exactly.
TEST(ReducedColumnBound, ThePassBoundsItsOwnRounding) {
    const Problem p(2, {{1.0, 1.0}, {1.0, 0.0}, {-1.0, 1.0}}, Rows(3, Row(3, 0.0)), {0, 1},
                    std::vector<Index>(1, 2));
    const Row z{1.0, 0x1p-54, 1.0, 0.0, 0.0};
    const Row h_z{1.0, 0.0, 1.0};
    const Row no_error(3, 0.0);
    const Row y{-0x1p-54, 1.0};
    DirectionResiduals r;
    direction_residuals(p.basis(1), {z, h_z, no_error, y}, r);
    EXPECT_EQ(r.entry[0], 0.0);
    for (const double bound : {r.rho[0], r.w[0], r.entry_error[0]}) {
        EXPECT_GE(bound, 0x1p-54);
        EXPECT_LT(bound, 0x1p-49);
    }
    const Row error{0x1p-30, 0.0, 0x1p-20}; // of the product
    direction_residuals(p.basis(1), {z, h_z, error, y}, r);
    EXPECT_GE(r.w[0], 0x1p-30);
    EXPECT_GE(r.entry_error[0], 0x1p-20);
}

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

// Two parts of the basis with nothing in common: the small singular value belongs to one, the
// curvature of the first column to the other. A bound with |H| / sigma^2 at a residual gives 8.
TEST(ReducedColumnBound, ASmallSingularValueStandsAtProductsOfResidualsOnly) {
    constexpr double e = 0x1p-18;
    const Rows b{{e, 0.0, 0.0}, {0.0, 0.5, 0.5}, {0.0, 0.5, 0.5 + e}}; // symmetric
    const Rows s{{e, 0.0, 0.0}, {0.0, 0.5, 0.25}};
    Rows h(5, Row(5, 0.0));
    h[0][0] = h[4][4] = 1.0;
    Problem p(3, {b[0], b[1], b[2], s[0], s[1]}, h, {0, 1, 2}, {3, 4});
    p.sigma = 0.4 * e; // the inverse has the Frobenius norm sqrt(5) / e, and a little more
    Rows z;
    Rows y;
    for (std::size_t j = 0; j < 2; ++j) {
        z.push_back(solve(b, {-s[j][0], -s[j][1], -s[j][2]}, false));
        y.push_back(solve(b, {z[j][0], 0.0, 0.0}, true));
    }
    const Reduced r = reduce(p, z, y);
    const Dyadic one = decode(1.0);
    expect_covered(r, {{one, dy_zero()}, {dy_zero(), one}});
    EXPECT_LT(r.error, 1e-8);
}

// A column and its entries in H stored times 8.
TEST(ReducedColumnBound, AScaledColumnIsReadInItsUnit) {
    const Problem plain(1, {{1.0}, {1.0}, {1.0}},
                        {{1.0, 0.5, 0.25}, {0.5, 4.0, 1.0}, {0.25, 1.0, 3.0}},
                        std::vector<Index>(1, 0), {1, 2});
    Problem scaled(1, {{1.0}, {8.0}, {1.0}},
                   {{1.0, 4.0, 0.25}, {4.0, 256.0, 8.0}, {0.25, 8.0, 3.0}},
                   std::vector<Index>(1, 0), {1, 2});
    scaled.unit = {0.125, 1.0};
    const Rows z{{-1.0 + kA}, {-1.0}};
    const Rows y{{-0.5}, {-0.75 + kA}};
    const Reduced a = reduce(plain, z, y);
    const Reduced b = reduce(scaled, z, y);
    EXPECT_EQ(a.matrix, b.matrix);
    const std::vector<Exact> exact =
        exact_matrix(plain, {decoded({-1.0, 1.0, 0.0, 0.0}), decoded({-1.0, 0.0, 1.0, 0.0})});
    expect_covered(a, exact);
    expect_covered(b, exact);
}

TEST(ReducedColumnBound, WithoutRowsThereIsNoSigma) {
    Problem p(0, Rows(2), {{2.0, 1.0}, {1.0, 3.0}}, {}, {0, 1});
    p.sigma = kNaN;
    const Reduced r = reduce(p, Rows(2), Rows(2));
    EXPECT_EQ(r.matrix, (std::vector<double>{2.0, 1.0, 1.0, 3.0}));
    expect_covered(r, exact_matrix(p, {decoded({1.0, 0.0}), decoded({0.0, 1.0})}));
    EXPECT_LT(r.error, 1e-14);
}

// x0 basic at 2 x0 - r = 0: moving the slack r by 1 moves x0 by 1/2.
TEST(ReducedColumnBound, ASuperbasicSlack) {
    const Problem p(1, {{2.0}}, {{4.0}}, std::vector<Index>(1, 0), std::vector<Index>(1, 1));
    const Reduced r = reduce(p, {{0.5 + kA}}, {{1.0 - kA}});
    EXPECT_EQ(r.matrix[0], 1.0 - kA);
    expect_covered(r, exact_matrix(p, {decoded({0.5, 1.0})}));
    EXPECT_LT(r.column[0], 6.0 * kA); // the residuals are 2 kA and 6 kA
}

TEST(ReducedColumnBound, UndefinedIsInfinite) {
    for (const double sigma : {0.0, -1.0, kNaN, kInf}) {
        Problem p = one_row(1.0, 0.0, 1.0, 4.0);
        p.sigma = sigma;
        const Reduced r = reduce(p, {{-1.0}}, {{1.0}});
        EXPECT_EQ(r.column[0], kInf) << sigma;
        EXPECT_EQ(r.error, kInf) << sigma;
    }
    const Problem p = one_row(1.0, 0.0, 1.0, 4.0);
    EXPECT_EQ(reduce(p, {{-1.0}}, {{kNaN}}).column[0], kInf);
    EXPECT_EQ(reduce(p, {{-1.0}}, {{kInf}}).error, kInf);
    EXPECT_EQ(reduced_error_bound(std::vector<ColumnError>{{1.0, 1.0}, {kNaN, 1.0}}), kInf);
    EXPECT_EQ(reduced_error_bound(std::vector<ColumnError>{}), 0.0);
}

// Three columns, every one with an error of its own in z and in y, so that no term is 0.
TEST(ReducedColumnBound, FormedAnewFromItsParts) {
    const Problem p = one_row(1.0, -1.0, 0.5, 4.0, 3);
    const Reduced r = reduce(p, {{-1.0 + kA}, {-1.0 + 2.0 * kA}, {-1.0 - kA}},
                             {{1.5 + kA}, {1.5}, {1.5 - 3.0 * kA}}, 1.0);
    std::vector<double> t;
    for (const ColumnError &e : r.parts) {
        EXPECT_GT(e.t, 0.0);
        EXPECT_GT(e.w, 0.0);
        EXPECT_GT(e.first, 0.0);
        EXPECT_GT(e.bound, e.first);
        t.push_back(e.t);
    }
    EXPECT_EQ(reduced_error_bound(r.parts, t, 1.0), r.error);
    const std::vector<double> none(3, 0.0);
    const double least = reduced_error_bound(r.parts, none, 1.0);
    const double by_hand =
        std::sqrt(2.0) * std::hypot(r.parts[0].first, r.parts[1].first, r.parts[2].first);
    EXPECT_NEAR(least, by_hand, 1e-12 * by_hand);
    double before = r.error;
    for (double &v : t) {
        v = 0.0;
        const double now = reduced_error_bound(r.parts, t, 1.0);
        EXPECT_LT(now, before);
        before = now;
    }
    EXPECT_EQ(before, least);
}

// The t of the first column is in the T of the second one:
//   e_1 = g 3 3 = 4.5,   e_2 = T w + W t + g T t = 5 2 + 2 4 + 5 4 / 2 = 28.
TEST(ReducedColumnBound, TheOtherBoundsAreInTheSumsToo) {
    const std::vector<ColumnError> parts{{0.0, 0.0, 0.0, 0.0}, {0.0, 0.0, 2.0, 0.0}};
    const auto with = [&](const std::vector<double> &t) {
        return reduced_error_bound(parts, t, 0.5);
    };
    EXPECT_NEAR(with({3.0, 4.0}), std::sqrt(2.0) * std::hypot(4.5, 28.0), 1e-12);
    EXPECT_THROW((void)with({3.0}), std::invalid_argument);
    EXPECT_EQ(with({3.0, kNaN}), kInf);
    EXPECT_EQ(with({kInf, 4.0}), kInf);
}

// ---- the exact residual of a solution ----------------------------------------------------------

// B has the slack of row 0, which is label 2, and the column (0, 2).
TEST(SolutionErrorBound, TheRowsOfTheBasis) {
    const Problem p(2, {{1.0, 5.0}, {0.0, 2.0}}, Rows(2, Row(2, 0.0)), {2, 1}, {0});
    const BasisRows rows = basis_rows(p.basis(1));
    EXPECT_EQ(rows.start, (std::vector<Index>{0, 1, 2}));
    EXPECT_EQ(rows.position, (std::vector<Index>{0, 1}));
    EXPECT_EQ(rows.value, (Row{-1.0, 2.0}));
    Row residual(2);
    const Row a{1.0, 5.0};
    // -z0 + 1/2 and 2 z1 + 5/2
    const double one = solution_error_bound(rows, Row{0.5 + kA, -1.25}, a, 0.5, 0.25, residual);
    EXPECT_EQ(residual, (Row{-kA, 0.0}));
    EXPECT_GE(one, 4.0 * kA);
    EXPECT_LE(one, 4.0 * kA * (1.0 + 0x1p-48));
    const Row z{0.5 + 3.0 * kA, -1.25 + 2.0 * kA};
    const double both = solution_error_bound(rows, z, a, 0.5, 1.0, residual);
    EXPECT_EQ(residual, (Row{-3.0 * kA, 4.0 * kA}));
    EXPECT_GE(both, 5.0 * kA); // the length
    EXPECT_LE(both, 5.0 * kA * (1.0 + 0x1p-48));
}

// 2^60 + 2^-30 - 2^60: in doubles nothing is left.
TEST(SolutionErrorBound, TheSumIsExactAndRoundedUp) {
    const Problem p(3, {{0x1p60, 1.0, 0.0}, {1.0, 0.0, 1.0}, {-0x1p60, 0.0, 0.0}, Row(3, 0.0)},
                    Rows(4, Row(4, 0.0)), {0, 1, 2}, {3});
    const BasisRows rows = basis_rows(p.basis(1));
    Row residual(3);
    double t = solution_error_bound(rows, Row{1.0, 0x1p-30, 1.0}, Row{0.0, -1.0, -0x1p-30}, 1.0,
                                    1.0, residual);
    EXPECT_EQ(residual, (Row{0x1p-30, 0.0, 0.0}));
    EXPECT_GE(t, 0x1p-30);
    EXPECT_LT(t, 0x1.0001p-30);
    // 1 + 2^-60 is 1 to nearest, and the bound has to be above it.
    t = solution_error_bound(rows, Row{0.0, 0x1p-60, 0.0}, Row{1.0, 0.0, 0.0}, 1.0, 1.0, residual);
    EXPECT_EQ(residual[0], 1.0);
    EXPECT_GT(t, 1.0);
}

// 2^-1100 is 0 in double, and divided by the sigma 2^-60 it is not.
TEST(SolutionErrorBound, WhatIsTooSmallForADoubleCounts) {
    const Problem p(1, {{0x1p-1000}, {0.0}}, Rows(2, Row(2, 0.0)), {0}, {1});
    const BasisRows rows = basis_rows(p.basis(1));
    Row residual(1);
    const double t = solution_error_bound(rows, Row{0x1p-100}, Row{0.0}, 1.0, 0x1p-60, residual);
    EXPECT_EQ(residual[0], 0.0);
    EXPECT_GE(t, 0x1p-1040);
    EXPECT_LE(t, 0x1p-1012);
}

TEST(SolutionErrorBound, UndefinedIsInfiniteAndSizesAreChecked) {
    const Problem p = one_row(1.0, 0.0, 1.0, 4.0);
    const BasisRows rows = basis_rows(p.basis(1));
    Row residual(1);
    const auto bound = [&](double z, double a, double sigma) {
        return solution_error_bound(rows, Row{z}, Row{a}, 1.0, sigma, residual);
    };
    EXPECT_LE(bound(-1.0, 1.0, 1.0), kEta); // nothing is left
    for (const double bad : {kNaN, kInf, -kInf}) {
        EXPECT_EQ(bound(bad, 1.0, 1.0), kInf) << bad;
        EXPECT_EQ(bound(-1.0, bad, 1.0), kInf) << bad;
    }
    for (const double sigma : {0.0, -1.0, kNaN, kInf}) {
        EXPECT_EQ(bound(-1.0, 1.0, sigma), kInf) << sigma;
    }
    const auto sizes = [&](const Row &z, const Row &a, std::span<double> r) {
        return solution_error_bound(rows, z, a, 1.0, 1.0, r);
    };
    EXPECT_THROW((void)sizes({}, {1.0}, residual), std::invalid_argument);
    EXPECT_THROW((void)sizes({1.0}, {}, residual), std::invalid_argument);
    EXPECT_THROW((void)sizes({1.0}, {1.0}, {}), std::invalid_argument);
}

TEST(SmallestEigenvalue, TheShiftIsKeptWhereTheErrorIsTooLarge) {
    const std::vector<double> matrix{1.0};
    std::vector<double> work(2);
    const EigenvalueBound good = bound_smallest_eigenvalue(matrix, 1, 0.0, work);
    ASSERT_TRUE(good.bound.defined);
    EXPECT_GE(good.shift, good.bound.value);
    const EigenvalueBound large = bound_smallest_eigenvalue(matrix, 1, 0.75, work);
    EXPECT_FALSE(large.bound.defined);
    EXPECT_EQ(large.shift, good.shift);
    EXPECT_EQ(large.factorizations, good.factorizations);
    const std::vector<double> negative{-1.0};
    EXPECT_EQ(bound_smallest_eigenvalue(negative, 1, 0.0, work).shift, 0.0);
    EXPECT_EQ(shift_less_error(good.shift, 0.0).value, good.bound.value);
    EXPECT_LT(shift_less_error(0.5, 0x1p-80).value, 0.5); // rounded down
    EXPECT_FALSE(shift_less_error(0.5, 0.5).defined);
    EXPECT_FALSE(shift_less_error(kEta, 0.0).defined); // rounded down it is 0, no proof of more
    EXPECT_FALSE(shift_less_error(0.5, kInf).defined);
    EXPECT_FALSE(shift_less_error(0.5, kNaN).defined);
}

TEST(ReducedColumnBound, SizesAndLabelsAreChecked) {
    const Problem p = one_row(1.0, 0.0, 1.0, 4.0);
    const Row z{-1.0, 1.0, 0.0};
    const Row y{1.0};
    const std::vector<Index> none(1, 3);
    const Pass q = pass(p, 1, z, y);
    const ReducedDirection d{z, q.h_z, q.h_z_error, y};
    DirectionResiduals r;
    ReducedBasis b = p.basis(1);
    b.basic = none;
    EXPECT_THROW(direction_residuals(b, d, r), std::invalid_argument);
    b = p.basis(1);
    b.reduced = none;
    EXPECT_THROW(direction_residuals(b, d, r), std::invalid_argument);
    EXPECT_THROW(direction_residuals(p.basis(0), d, r), std::invalid_argument); // no column
    const std::vector<Index> basic(1, 0); // a basic label is not superbasic
    const Row own{1.0, 0.0, 0.0};
    b.reduced = basic;
    EXPECT_THROW(direction_residuals(b, {own, q.h_z, q.h_z_error, y}, r), std::invalid_argument);
    ReducedDirection e = d;
    e.y = {};
    EXPECT_THROW(direction_residuals(p.basis(1), e, r), std::invalid_argument);
    ReducedColumnSums sums; // not reset
    EXPECT_THROW((void)reduced_column_error(p.basis(1), d, q.r, 1.0, 0.0, sums),
                 std::invalid_argument);
}

// With wrong marks a part of H is not read, and with another direction the matrix is another
// one.
TEST(ReducedColumnBound, MarksAndTheDirectionAreChecked) {
    const Problem p = one_row(1.0, 0.0, 1.0, 4.0, 2); // labels: basic, two superbasics, the slack
    ReducedBasis b = p.basis(2);
    ASSERT_NO_THROW((void)basic_negative_curvature(b, p.hessian()));
    const std::vector<std::vector<std::uint8_t>> wrong{{0, 0, 0}, {1, 0, 1}, {0, 0, 1}};
    for (const std::vector<std::uint8_t> &marks : wrong) {
        b.is_basic = marks;
        EXPECT_THROW((void)basic_negative_curvature(b, p.hessian()), std::invalid_argument);
    }
    const Row y{1.0};
    const Row h_z(3, 0.0);
    const Row good{-1.0, 0.0, 1.0, 0.0};
    DirectionResiduals good_residuals;
    direction_residuals(p.basis(2), {good, h_z, h_z, y}, good_residuals);
    const auto expect_refused = [&](const Row &z) {
        const ReducedDirection d{z, h_z, h_z, y};
        DirectionResiduals r;
        EXPECT_THROW(direction_residuals(p.basis(2), d, r), std::invalid_argument);
        ReducedColumnSums sums;
        sums.reset(1);
        EXPECT_THROW((void)reduced_column_error(p.basis(2), d, good_residuals, 1.0, 0.0, sums),
                     std::invalid_argument);
    };
    for (const double own : {1.0 + 0x1p-52, -1.0, 0.0, kNaN}) {
        expect_refused({-1.0, 0.0, own, 0.0});
    }
    for (const double other : {1.0, -1.0, kEta, kNaN}) {
        expect_refused({-1.0, other, 1.0, 0.0}); // the other superbasic
        expect_refused({-1.0, 0.0, 1.0, other}); // the slack
    }
}

// ---- from below alone --------------------------------------------------------------------------

// H_BB over `diagonal` and the entries beside it, with a slack in the basis after them.
double negative_curvature_of(const Rows &h_bb, const Row &unit = {}) {
    const std::size_t k = h_bb.size();
    Rows columns(k + 1, Row(k + 1, 0.0));
    Rows h(k + 1, Row(k + 1, 7.0)); // the last one is not basic, and nothing of it is read
    std::vector<Index> basic(k + 1);
    for (std::size_t j = 0; j < k; ++j) {
        columns[j][j] = 1.0;
        basic[j] = static_cast<Index>(j);
        std::copy(h_bb[j].begin(), h_bb[j].end(), h[j].begin());
    }
    columns[k][0] = 1.0;
    basic[k] = static_cast<Index>(k + 1 + k); // the slack of the last row
    Problem p(static_cast<Index>(k + 1), columns, h, basic,
              std::vector<Index>(1, static_cast<Index>(k)));
    p.unit = unit;
    return basic_negative_curvature(p.basis(1), p.hessian());
}

TEST(NegativeCurvature, WhereTheDiagonalOutweighsItsRowThereIsNone) {
    EXPECT_EQ(negative_curvature_of({}), 0.0); // a slack alone
    EXPECT_EQ(negative_curvature_of({{2.0}}), 0.0);
    EXPECT_EQ(negative_curvature_of({{4.0, -1.0, 2.0}, {-1.0, 3.0, 1.0}, {2.0, 1.0, 5.0}}), 0.0);
    // As large as its row: (1, -1; -1, 1) and more of the same. The rounding may leave a little.
    const double equal =
        negative_curvature_of({{2.0, -1.0, -1.0}, {-1.0, 1.0, 0.0}, {-1.0, 0.0, 1.0}});
    EXPECT_GE(equal, 0.0);
    EXPECT_LE(equal, 4.0 * 3.0 * 0x1p-53 * 4.0);
}

TEST(NegativeCurvature, OtherwiseItIsWhatIsMissing) {
    const auto expect_about = [](double got, double v) {
        EXPECT_GE(got, v);
        EXPECT_LE(got, v * (1.0 + 0x1p-48));
    };
    expect_about(negative_curvature_of({{0.0, 3.0}, {3.0, 0.0}}), 3.0);
    expect_about(negative_curvature_of({{-2.0}}), 2.0);
    expect_about(negative_curvature_of({{-2.0, 3.0}, {3.0, 9.0}}), 5.0);
    expect_about(negative_curvature_of({{9.0, 3.0}, {3.0, -2.0}}), 5.0);
    expect_about(negative_curvature_of({{1.0, 3.0}, {3.0, 2.0}}), 2.0);
    // The sign beside the diagonal does not matter: the eigenvalues of both are 3 and -3.
    expect_about(negative_curvature_of({{0.0, -3.0}, {-3.0, 0.0}}), 3.0);
    expect_about(negative_curvature_of({{1.0, -3.0, 2.0}, {-3.0, 9.0, 0.0}, {2.0, 0.0, 9.0}}), 4.0);
    // Of the basic labels alone, and without regard to the unit of another one.
    expect_about(negative_curvature_of({{-2.0}}, {0.125}), 2.0);
}

// A slack is basic beside x0. Behind the last row of H stands one more that would be the slack's.
TEST(NegativeCurvature, ASlackHasNone) {
    const std::vector<Index> outer{0, 1, 3};
    const std::vector<Index> inner{0, 0, 0};
    const std::vector<double> values{1.0, 5.0, 5.0};
    const std::vector<Index> start{0, 0};
    const std::vector<Index> basic{0, 1};
    const std::vector<std::uint8_t> marks{1};
    const ReducedBasis b{{2, start, {}, {}}, basic, marks, {}, {}};
    EXPECT_EQ(basic_negative_curvature(b, {1, outer.data(), inner.data(), values.data()}), 0.0);
}

TEST(NegativeCurvature, WhatIsNotFiniteHasNoBound) {
    for (const double v : {kNaN, kInf, -kInf}) {
        EXPECT_EQ(negative_curvature_of({{v}}), kInf) << v;
        EXPECT_EQ(negative_curvature_of({{1.0, v}, {v, 1.0}}), kInf) << v;
    }
    const double large = 0x1.8p1023;
    EXPECT_EQ(negative_curvature_of({{-large, large}, {large, 0.0}}), kInf);
}

// B = S = 1 and z = -1 + a in the place of -1: M_hat is wrong by a^2 h_BB, and nothing but the last
// term says so. Downwards it is covered. Upwards it is not, and need not be.
TEST(ReducedColumnBound, TheLastTermCoversWhatIsBelow) {
    const std::vector<Exact> z{decoded({-1.0, 1.0, 0.0})};
    const Problem below = one_row(1.0, -1.0, -1.0 + kA, 4.0);
    const double g = basic_negative_curvature(below.basis(1), below.hessian());
    EXPECT_GE(g, 1.0);
    EXPECT_LT(g, 1.0 + 0x1p-48);
    Reduced r = reduce(below, {{-1.0 + kA}}, {{0.0}}, g);
    expect_covered(r, exact_matrix(below, z));
    EXPECT_GE(r.column[0], kA * kA);
    EXPECT_LT(r.column[0], 1.01 * kA * kA);

    const Problem above = one_row(1.0, 1.0, 1.0 - kA, 4.0);
    EXPECT_EQ(basic_negative_curvature(above.basis(1), above.hessian()), 0.0);
    r = reduce(above, {{-1.0 + kA}}, {{0.0}}, 0.0);
    const Dyadic wrong = dy_sub(exact_matrix(above, z)[0][0], decode(r.matrix[0]));
    EXPECT_EQ(dy_sign(dy_sub(wrong, decode(kA * kA))), 0); // that much above
    EXPECT_LT(r.error, 0x1p-8 * kA * kA);
}

// ---- random bases -----------------------------------------------------------------------------

// Integer column operations on a diagonal of 1 and -1 (the slacks), then rows times powers of two:
// the inverse is known exactly.
struct Case {
    Problem problem;
    Rows inverse;             // by position and row
    std::vector<Exact> exact; // the exact column of Z by label, for every superbasic
    Rows z;                   // its values at the basic positions as doubles
};
Case random_case(Draw &draw, Index count) {
    const Index m = 1 + draw.below(5);
    const auto size = at(m);
    Rows b(size, Row(size, 0.0));
    Rows inverse(size, Row(size, 0.0));
    std::vector<bool> slack(size);
    for (std::size_t k = 0; k < size; ++k) {
        slack[k] = draw.below(4) == 0;
        b[k][k] = inverse[k][k] = slack[k] ? -1.0 : 1.0;
    }
    for (Index t = 0; m > 1 && t < 3 * m; ++t) {
        const Index j = draw.below(m);
        const Index step = draw.below(m - 1);
        const Index i = (j + 1 + step) % m;
        const Index c = draw.below(5);
        const auto f = static_cast<double>(c - 2);
        for (std::size_t l = 0; !slack[at(j)] && l < size; ++l) { // column j += f column i
            b[l][at(j)] += f * b[l][at(i)];
            inverse[at(i)][l] -= f * inverse[at(j)][l];
        }
    }
    for (std::size_t i = 0; i < size; ++i) { // the row of a slack keeps its -1
        const Index e = draw.below(12);
        const double s = slack[i] ? 1.0 : std::ldexp(1.0, -static_cast<int>(e));
        for (std::size_t l = 0; l < size; ++l) {
            b[i][l] *= s;
            inverse[l][i] /= s;
        }
    }
    Rows columns;
    std::vector<Index> basic(size);
    for (std::size_t k = 0; k < size; ++k) {
        if (!slack[k]) {
            basic[k] = static_cast<Index>(columns.size());
            columns.emplace_back();
            for (std::size_t i = 0; i < size; ++i) {
                columns.back().push_back(b[i][k]);
            }
        }
    }
    std::vector<Index> superbasic;
    for (Index j = 0; j < count; ++j) {
        superbasic.push_back(static_cast<Index>(columns.size()));
        columns.emplace_back();
        for (std::size_t i = 0; i < size; ++i) {
            const Index v = draw.below(9);
            const Index e = draw.below(6);
            columns.back().push_back(std::ldexp(static_cast<double>(v - 4), -static_cast<int>(e)));
        }
    }
    const std::size_t n = columns.size();
    for (std::size_t k = 0; k < size; ++k) {
        basic[k] = slack[k] ? static_cast<Index>(n + k) : basic[k];
    }
    // H = G'G, exactly: convex, and the reduced matrix is mostly definite.
    Rows g(n + 1, Row(n));
    for (Row &r : g) {
        for (double &v : r) {
            const Index c = draw.below(7);
            v = static_cast<double>(c - 3) * 0.25;
        }
    }
    Rows h(n, Row(n, 0.0));
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = 0; j < n; ++j) {
            for (const Row &r : g) {
                h[i][j] += r[i] * r[j];
            }
        }
    }
    Case out{Problem(m, columns, h, basic, superbasic), inverse, {}, {}};
    double frobenius = 0.0;
    for (const Row &r : inverse) {
        for (const double v : r) {
            frobenius += v * v;
        }
    }
    out.problem.sigma = 0.999999 / std::sqrt(frobenius);
    for (const Index label : superbasic) {
        const Exact column = decoded(columns[at(label)]);
        Exact z(n + size, dy_zero());
        Row values;
        for (std::size_t k = 0; k < size; ++k) {
            z[at(basic[k])] = dy_neg(dot(decoded(inverse[k]), column));
            values.push_back(rounded(z[at(basic[k])]));
        }
        z[at(label)] = decode(1.0);
        out.exact.push_back(z);
        out.z.push_back(values);
    }
    return out;
}
// B'y = (h_z)_B with the exact inverse, but for the rounding of the sums.
Row second_solution(const Case &c, const Row &h_z) {
    const Problem &p = c.problem;
    Row y(at(p.m), 0.0);
    for (std::size_t i = 0; i < y.size(); ++i) {
        for (std::size_t k = 0; k < p.basic.size(); ++k) {
            y[i] += p.basic[k] < p.n ? c.inverse[k][i] * h_z[at(p.basic[k])] : 0.0;
        }
    }
    return y;
}
void disturb(Draw &draw, Row &v, double by) {
    for (double &t : v) {
        const Index c = draw.below(2001);
        t += by * static_cast<double>(c - 1000) / 1000.0;
    }
}
double power(Draw &draw, int from, Index range) {
    const Index e = draw.below(range);
    return std::ldexp(1.0, from - static_cast<int>(e));
}

EigenvalueBound smallest(const std::vector<double> &matrix, Index n, double error = 0.0) {
    std::vector<double> work(at(n * (n + 1)));
    return bound_smallest_eigenvalue(matrix, n, error, work);
}

TEST(ReducedColumnBound, RandomBases) {
    Draw draw(20261222);
    int defined = 0;
    for (int trial = 0; trial < 1500; ++trial) {
        SCOPED_TRACE(trial);
        const Index count = 1 + draw.below(4);
        Case c = random_case(draw, count);
        const Problem &p = c.problem;
        const double by = trial % 3 == 0 ? 0.0 : power(draw, 0, 45);
        Rows y;
        for (std::size_t j = 0; j < p.reduced.size(); ++j) {
            disturb(draw, c.z[j], by);
            y.push_back(
                second_solution(c, pass(p, j + 1, p.direction(j, c.z[j]), Row(at(p.m), 0.0)).h_z));
            disturb(draw, y.back(), by);
        }
        const Reduced r = reduce(p, c.z, y);
        const std::vector<Exact> exact = exact_matrix(p, c.exact);
        expect_covered(r, exact);
        const EigenvalueBound e = smallest(r.matrix, count, r.error);
        EXPECT_LE(e.factorizations, 4);
        if (e.bound.defined) {
            ++defined;
            EXPECT_GT(e.bound.value, 0.0);
            EXPECT_TRUE(eigenvalues_from(exact, decode(e.bound.value))) << e.bound.value;
        }
    }
    EXPECT_GT(defined, 600);
}

// ---- positive definiteness --------------------------------------------------------------------

std::vector<double> diagonal(Index n, double v) {
    std::vector<double> out(at(n * n), 0.0);
    for (Index i = 0; i < n; ++i) {
        out[at(i + i * n)] = v;
    }
    return out;
}

TEST(SmallestEigenvalue, HalfOfItIsProved) {
    const EigenvalueBound e = smallest(diagonal(3, 4.0), 3);
    ASSERT_TRUE(e.bound.defined);
    EXPECT_NEAR(e.estimate, 4.0, 1e-14);
    EXPECT_NEAR(e.bound.value, 2.0, 1e-14);
    EXPECT_LE(e.bound.value, 0.5 * e.estimate);
    EXPECT_EQ(e.factorizations, 2);
    const EigenvalueBound less = smallest(diagonal(3, 4.0), 3, 0.5);
    ASSERT_TRUE(less.bound.defined);
    EXPECT_NEAR(less.bound.value, 1.5, 1e-14);
    EXPECT_LT(less.bound.value, 0.5 * less.estimate - 0.5); // rounded down
}

// The vector of ones belongs to the other eigenvalue, 2 + a.
TEST(SmallestEigenvalue, TheEstimateDoesNotStartAcrossTheVectorSought) {
    const EigenvalueBound e = smallest({1.0 + kA, 1.0, 1.0, 1.0 + kA}, 2);
    ASSERT_TRUE(e.bound.defined);
    EXPECT_NEAR(e.bound.value, 0.5 * kA, 1e-4 * kA);
}

TEST(SmallestEigenvalue, WhatIsNotProvedIsUndefinedAndNotZero) {
    const auto refused = [](const std::vector<double> &matrix, Index n, double error = 0.0) {
        return !smallest(matrix, n, error).bound.defined;
    };
    EXPECT_TRUE(refused({1.0, 1.0, 1.0, 1.0}, 2)); // a pivot is exactly 0
    EXPECT_TRUE(refused({1.0, 2.0, 2.0, 1.0}, 2));
    EXPECT_TRUE(refused({0.0}, 1));
    EXPECT_TRUE(refused({-1.0}, 1));
    for (const double bad : {kNaN, kInf, -kInf}) {
        EXPECT_TRUE(refused({bad}, 1)) << bad;
        EXPECT_TRUE(refused({1.0, bad, bad, 1.0}, 2)) << bad;
        EXPECT_TRUE(refused({1.0, 0.0, 0.0, bad}, 2)) << bad;
        EXPECT_TRUE(refused({1.0}, 1, bad)) << bad;
    }
    EXPECT_TRUE(refused({1.0}, 1, -1.0));
    EXPECT_TRUE(refused({4.0}, 1, 2.0)); // the error is as large as what is proved
    EXPECT_FALSE(refused({4.0}, 1, 1.9));
    EXPECT_TRUE(refused({}, 0));
    EXPECT_TRUE(refused(diagonal(2, 1e308), 2)); // the trace is not finite
    // Definite, but by less than the rounding of a factorization.
    EXPECT_TRUE(refused({1.0, 1.0 - 0x1p-53, 1.0 - 0x1p-53, 1.0}, 2));
    std::vector<double> work(5);
    EXPECT_THROW((void)bound_smallest_eigenvalue(diagonal(2, 1.0), 2, 0.0, work),
                 std::invalid_argument);
}

// 100 eta on the diagonal, order 4. The bound of the rounding has 4 eta 1.5 (2 * 4 + largest
// entry) = 48 eta; without the 2 * 4 it would be nearly 0, and 50 eta would be proved.
TEST(SmallestEigenvalue, TheUnderflowOfTheFactorizationCounts) {
    const EigenvalueBound e = smallest(diagonal(4, 100.0 * kEta), 4);
    ASSERT_TRUE(e.bound.defined);
    EXPECT_LE(e.bound.value, 13.0 * kEta);
    EXPECT_GE(e.bound.value, 10.0 * kEta);
    EXPECT_EQ(e.factorizations, 2); // the first shift leaves a negative diagonal
}

// The smallest eigenvalue is 1.24e-18. The factorization of the matrix less the shift alone
// completes with 1.16e-17: without the bound of its rounding that would be the answer.
TEST(SmallestEigenvalue, TheRoundingOfTheFactorizationCounts) {
    const Rows upper{
        {0x1.4e6c851d4cb3fp-1, 0x1.2407408a7e82ep-3, 0x1.e02b760d65545p-3, -0x1.95094b106cb1cp-3},
        {0x1.52e08be3620aep-1, 0x1.1320d5451a94ep+0, -0x1.4a02e8008d656p-2},
        {0x1.ca29fcaf125c6p+0, -0x1.02621667d5f7ep-1},
        {0x1.8896570d6407cp-3}};
    std::vector<double> matrix(16);
    std::vector<Exact> exact(4, Exact(4));
    for (std::size_t i = 0; i < 4; ++i) {
        for (std::size_t j = i; j < 4; ++j) {
            matrix[i + 4 * j] = matrix[j + 4 * i] = upper[i][j - i];
            exact[i][j] = exact[j][i] = decode(upper[i][j - i]);
        }
    }
    ASSERT_FALSE(eigenvalues_from(exact, decode(0x1.ad0b296540bc5p-57)));
    EXPECT_FALSE(smallest(matrix, 4).bound.defined);
}

// One entry 1, the others x: the bound of the rounding is (n + 1) 2^-53 times the trace, which is 1
// but for a few units of its last place. The smallest shift is x / 64, so x is proved positive if
// 63/64 x is above that bound and not if it is below.
TEST(SmallestEigenvalue, TheRoundingIsThatOfOneTermMoreThanTheOrder) {
    for (Index n = 2; n <= 6; ++n) {
        const double bound = static_cast<double>(n + 1) * 0x1p-53;
        std::vector<double> matrix = diagonal(n, 0.99 * bound);
        matrix[0] = 1.0;
        EXPECT_FALSE(smallest(matrix, n).bound.defined) << n;
        matrix = diagonal(n, 1.05 * bound);
        matrix[0] = 1.0;
        const EigenvalueBound e = smallest(matrix, n);
        ASSERT_TRUE(e.bound.defined) << n;
        EXPECT_NEAR(e.bound.value, 1.05 * bound / 64.0, 1e-3 * bound) << n;
    }
}

// ---- the units ---------------------------------------------------------------------------------

TEST(ReducedUnit, BringsTheEntryBetweenOneHalfAndTwo) {
    const std::vector<std::pair<double, double>> by_hand{
        {0.5, 1.0},           {1.0, 1.0},        {2.0 - 0x1p-52, 1.0}, {2.0, 0.5},
        {8.0 - 0x1p-50, 0.5}, {8.0, 0.25},       {0.5 - 0x1p-54, 2.0}, {0.125, 2.0},
        {0x1p-60, 0x1p30},    {0x1p-61, 0x1p30}, {kEta, 0x1p256},      {0x1p1000, 0x1p-256},
        {0.0, 1.0},           {-4.0, 1.0},       {kNaN, 1.0},          {kInf, 1.0}};
    for (const auto &[entry, unit] : by_hand) {
        EXPECT_EQ(reduced_unit(entry), unit) << entry;
    }
    Draw draw(20261225);
    for (int trial = 0; trial < 2000; ++trial) {
        const double f = 0.5 + std::ldexp(static_cast<double>(draw.below(Index{1} << 52)), -53);
        const auto e = static_cast<int>(draw.below(1025)) - 512;
        const double entry = std::ldexp(f, e);
        const double unit = reduced_unit(entry);
        EXPECT_GE(entry * unit * unit, 0.5) << entry;
        EXPECT_LT(entry * unit * unit, 2.0) << entry;
        EXPECT_EQ(unit == 1.0, entry >= 0.5 && entry < 2.0);
    }
}

// Two rows. The structural label 0 has the column (1, 2) and the entry h_z - a'y = 2^-51.
struct UnitColumn {
    std::vector<Index> start{0, 2, 3};
    std::vector<Index> row{0, 1, 0};
    Row value{1.0, 2.0, 1.0};
    Row z{1.0, 0.3, -0.7, 0.0};
    Row h_z{3.0 + 0x1p-51, 0.1};
    Row h_z_error{0x1p-60, 0.0};
    Row y{1.0, 1.0};
    [[nodiscard]] ColumnUnit put(Index label) {
        return put_in_units({2, start, row, value}, label, z, h_z, h_z_error, y);
    }
};

TEST(ReducedUnit, TheWholeColumnIsMultiplied) {
    UnitColumn c;
    const ColumnUnit u = c.put(0);
    EXPECT_FALSE(u.refused);
    ASSERT_EQ(u.unit, 0x1p25);
    EXPECT_EQ(c.z, (Row{0x1p25, 0.3 * 0x1p25, -0.7 * 0x1p25, 0.0}));
    EXPECT_EQ(c.h_z, (Row{(3.0 + 0x1p-51) * 0x1p25, 0.1 * 0x1p25}));
    EXPECT_EQ(c.y, (Row{0x1p25, 0x1p25}));
    EXPECT_GT(c.h_z_error[0], 0x1p-35); // rounded up
    EXPECT_LT(c.h_z_error[0], 0x1.0000001p-35);
    EXPECT_EQ(c.h_z_error[1], 0.0);

    // A slack has its entry of y, and no other.
    UnitColumn slack;
    slack.z = {0.3, 0.1, 0.0, 1.0};
    slack.y = {5.0, 0x1p-60};
    EXPECT_EQ(slack.put(3).unit, 0x1p30);
    EXPECT_EQ(slack.z[3], 0x1p30);
    EXPECT_EQ(slack.y, (Row{5.0 * 0x1p30, 0x1p-30}));
}

TEST(ReducedUnit, TheUnitOneTouchesNothing) {
    for (const double top : {4.0, 3.0, 0.0, kNaN}) { // the entries 1, 0, -3 and none
        UnitColumn c;
        c.h_z = {top, 0x1p-1060};
        const Row before = c.h_z_error;
        const ColumnUnit u = c.put(0);
        EXPECT_EQ(u.unit, 1.0);
        EXPECT_FALSE(u.refused);
        EXPECT_EQ(c.z[0], 1.0);
        EXPECT_EQ(c.h_z[1], 0x1p-1060);
        EXPECT_EQ(c.h_z_error, before);
        EXPECT_EQ(c.y, (Row{1.0, 1.0}));
    }
}

// The entry 2^60 asks for the unit 2^-30, and 2^-60 for 2^30.
TEST(ReducedUnit, AColumnThatCannotBeMultipliedExactlyKeepsTheUnitOne) {
    const auto put = [](double entry, const auto &change) {
        UnitColumn c;
        c.y = {0.0, 0.0};
        c.h_z = {entry, 0.0};
        change(c);
        const UnitColumn before = c;
        const ColumnUnit u = c.put(0);
        if (u.refused) {
            EXPECT_EQ(u.unit, 1.0);
            EXPECT_EQ(c.z, before.z);
            EXPECT_EQ(c.h_z, before.h_z);
            EXPECT_EQ(c.h_z_error, before.h_z_error);
            EXPECT_EQ(c.y, before.y);
        } else {
            EXPECT_EQ(u.unit, entry > 1.0 ? 0x1p-30 : 0x1p30);
        }
        return u.refused;
    };
    EXPECT_TRUE(put(0x1p60, [](UnitColumn &c) { c.z[1] = 0x1p-1000; }));
    EXPECT_FALSE(put(0x1p60, [](UnitColumn &c) { c.z[1] = 0x1p-992; })); // the smallest that may
    EXPECT_TRUE(put(0x1p60, [](UnitColumn &c) { c.z[1] = -0x1.8p-993; }));
    EXPECT_TRUE(put(0x1p60, [](UnitColumn &c) { c.h_z[1] = 0x1p-1000; }));
    EXPECT_FALSE(put(0x1p60, [](UnitColumn &c) { c.y[1] = 0x1p-1060; }));    // y may lose digits,
    EXPECT_FALSE(put(0x1p60, [](UnitColumn &c) { c.h_z_error[1] = kEta; })); // and the bound
    EXPECT_FALSE(put(0x1p60, [](UnitColumn &) {}));
    EXPECT_TRUE(put(0x1p-60, [](UnitColumn &c) { c.z[1] = 0x1p1000; }));
    EXPECT_TRUE(put(0x1p-60, [](UnitColumn &c) { c.h_z[1] = -0x1p1000; }));
    EXPECT_FALSE(put(0x1p-60, [](UnitColumn &c) { c.z[2] = 0x1p-1052; })); // normal afterwards
    EXPECT_TRUE(put(0x1p-60, [](UnitColumn &c) { c.z[2] = 0x1p-1053; }));

    UnitColumn c;
    c.y = {0.0, 0.0};
    c.h_z = {0x1p60, 0.0};
    c.h_z_error = {kEta, 0.0};
    EXPECT_EQ(c.put(0).unit, 0x1p-30);
    EXPECT_EQ(c.h_z_error, (Row{kEta, 0.0})); // not 0

    // The label 1 does not meet the second row, but its y is multiplied all the same.
    for (const double bad : {0x1p1000, kInf, kNaN}) {
        UnitColumn other;
        other.z = {0.3, 1.0, 0.0, 0.0};
        other.h_z = {0.1, 0x1p-60};
        other.y = {0.0, bad};
        EXPECT_TRUE(other.put(1).refused) << bad;
        EXPECT_EQ(other.z[1], 1.0);
        other.y = {0.0, 0.0};
        other.z[2] = bad == 0x1p1000 ? -bad : bad;
        EXPECT_TRUE(other.put(1).refused) << bad;
        EXPECT_EQ(other.h_z[1], 0x1p-60);
    }
}

TEST(ReducedUnit, SizesAndTheLabelAreChecked) {
    const auto put = [](Index label, const auto &change) {
        UnitColumn c;
        change(c);
        return [c, label]() mutable { (void)c.put(label); };
    };
    const auto none = [](UnitColumn &) {};
    EXPECT_THROW(put(-1, none)(), std::invalid_argument);
    EXPECT_THROW(put(4, none)(), std::invalid_argument);
    EXPECT_THROW(put(0, [](UnitColumn &c) { c.z.pop_back(); })(), std::invalid_argument);
    EXPECT_THROW(put(0, [](UnitColumn &c) { c.h_z.pop_back(); })(), std::invalid_argument);
    EXPECT_THROW(put(0, [](UnitColumn &c) { c.h_z_error.pop_back(); })(), std::invalid_argument);
    EXPECT_THROW(put(0, [](UnitColumn &c) { c.y.pop_back(); })(), std::invalid_argument);
}

TEST(ReducedUnit, TheCallersFlushingDoesNotReachIt) {
    UnitColumn expected;
    expected.y = {0.0, 0.0};
    expected.h_z = {4.0 * kEta, kEta};
    expected.h_z_error = {kEta, 0.0};
    UnitColumn got = expected;
    ASSERT_EQ(expected.put(0).unit, 0x1p256);
    const unsigned before = _mm_getcsr();
    _mm_setcsr(before | 0x8040U);
    const double alone = reduced_unit(4.0 * kEta);
    const ColumnUnit u = got.put(0);
    _mm_setcsr(before);
    EXPECT_EQ(alone, 0x1p256);
    EXPECT_EQ(u.unit, 0x1p256);
    EXPECT_EQ(got.z, expected.z);
    EXPECT_EQ(got.h_z, expected.h_z);
    EXPECT_EQ(got.h_z_error, expected.h_z_error);
    EXPECT_GT(got.h_z[1], 0.0);
}

// Subnormal numbers only.
TEST(ReducedColumnBound, TheCallersFlushingDoesNotReachIt) {
    const Problem p(1, {{1.0}, {100.0 * kEta}}, {{40.0 * kEta, 0.0}, {0.0, 0.0}},
                    std::vector<Index>(1, 0), std::vector<Index>(1, 1));
    const Row z{8.0 * kEta, 1.0, 0.0};
    const Row h_z{16.0 * kEta, 32.0 * kEta};
    const Row h_z_error{kEta, kEta};
    const Row y{4.0 * kEta};
    const ReducedDirection d{z, h_z, h_z_error, y};
    struct Result {
        DirectionResiduals r;
        ReducedColumnSums sums;
        double g = 0.0;
        ColumnError column;
        double error = 0.0;
        double anew = 0.0;
        double t = 0.0;
        Row residual{0.0};
    };
    const auto compute = [&](Result &out) {
        out.g = basic_negative_curvature(p.basis(1), p.hessian());
        direction_residuals(p.basis(1), d, out.r);
        out.sums.reset(1);
        out.column = reduced_column_error(p.basis(1), d, out.r, 1.0, out.g, out.sums);
        out.error = reduced_error_bound({&out.column, 1});
        out.anew = reduced_error_bound({&out.column, 1}, {&out.column.t, 1}, out.g);
        out.t = solution_error_bound(basis_rows(p.basis(1)), {z.data(), 1}, {&p.value[1], 1}, 1.0,
                                     1.0, out.residual);
    };
    Result expected;
    compute(expected);
    Result got;
    const unsigned before = _mm_getcsr();
    _mm_setcsr(before | 0x8040U);
    compute(got);
    _mm_setcsr(before);
    EXPECT_GT(expected.column.bound, 0.0);
    EXPECT_EQ(expected.residual, (Row{108.0 * kEta}));
    EXPECT_EQ(got.r.entry, expected.r.entry);
    EXPECT_EQ(got.r.entry_error, expected.r.entry_error);
    EXPECT_EQ(got.r.rho, expected.r.rho);
    EXPECT_EQ(got.r.w, expected.r.w);
    EXPECT_EQ(got.g, expected.g);
    EXPECT_EQ(got.column.bound, expected.column.bound);
    EXPECT_EQ(got.error, expected.error);
    EXPECT_EQ(got.anew, expected.anew);
    EXPECT_EQ(got.t, expected.t);
    EXPECT_EQ(got.residual, expected.residual);
}

TEST(SmallestEigenvalue, TheCallersFlushingDoesNotReachIt) {
    const std::vector<double> matrix = diagonal(4, 100.0 * kEta);
    const EigenvalueBound expected = smallest(matrix, 4);
    std::vector<double> work(20);
    const unsigned before = _mm_getcsr();
    _mm_setcsr(before | 0x8040U);
    const EigenvalueBound e = bound_smallest_eigenvalue(matrix, 4, 0.0, work);
    _mm_setcsr(before);
    EXPECT_TRUE(e.bound.defined);
    EXPECT_EQ(e.bound.value, expected.bound.value);
    EXPECT_EQ(e.estimate, expected.estimate);
}

TEST(SmallestEigenvalue, RandomMatrices) {
    Draw draw(4711);
    int defined = 0;
    int refused = 0;
    for (int trial = 0; trial < 1500; ++trial) {
        SCOPED_TRACE(trial);
        const Index n = 1 + draw.below(7);
        const Index less = draw.below(3);
        const Index rank = std::max<Index>(1, n + 1 - less);
        Rows g(at(rank), Row(at(n)));
        for (Row &r : g) {
            const double scale = power(draw, 0, 16);
            for (double &v : r) {
                const Index c = draw.below(9);
                v = static_cast<double>(c - 4) * scale;
            }
        }
        std::vector<double> matrix(at(n * n), 0.0);
        std::vector<Exact> exact(at(n), Exact(at(n)));
        for (std::size_t i = 0; i < at(n); ++i) {
            for (std::size_t j = 0; j < at(n); ++j) {
                for (const Row &r : g) {
                    matrix[i + j * at(n)] += r[i] * r[j]; // exact
                }
                exact[i][j] = decode(matrix[i + j * at(n)]);
            }
        }
        const EigenvalueBound e = smallest(matrix, n);
        if (e.bound.defined) {
            ++defined;
            EXPECT_TRUE(eigenvalues_from(exact, decode(e.bound.value)));
            EXPECT_FALSE(eigenvalues_from(exact, decode(80.0 * e.bound.value))); // nor far below
        } else {
            ++refused;
        }
    }
    EXPECT_GT(defined, 800);
    EXPECT_GT(refused, 100); // the singular ones
}

} // namespace
