// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The lower bound of the smallest eigenvalue of a reduced Hessian, against exact arithmetic: the
// answers of the solves are given and wrong, the inverse of the basis is known exactly.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numeric>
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
// For a stored direction z, with the first `count` superbasics as the factored ones.
Pass pass(const Problem &p, std::size_t count, const Row &z, const std::vector<Index> &moving,
          const Row &y) {
    Pass out;
    out.h_z.resize(at(p.n));
    out.h_z_error.resize(at(p.n));
    EXPECT_TRUE(hessian_product_with_bound(p.hessian(), std::span<const double>(z).first(at(p.n)),
                                           out.h_z, out.h_z_error));
    direction_residuals(p.basis(count), {z, moving, out.h_z, out.h_z_error, y}, out.r);
    return out;
}

struct Reduced {
    std::vector<double> matrix; // column-major, both triangles
    std::vector<double> column; // e_j
    double error = 0.0;
};
// From the values of each column at the basic positions and the second solutions.
Reduced reduce(const Problem &p, const Rows &z_basic, const Rows &y) {
    const std::size_t k = p.reduced.size();
    Reduced out;
    out.matrix.assign(k * k, 0.0);
    const ReducedNorms norms = reduced_norms(p.basis(k), p.hessian());
    ReducedColumnSums sums;
    sums.reset(p.m);
    for (std::size_t j = 0; j < k; ++j) {
        const Row z = p.direction(j, z_basic[j]);
        const std::vector<Index> moving{p.reduced[j]};
        const Pass q = pass(p, j + 1, z, moving, y[j]);
        for (std::size_t i = 0; i <= j; ++i) {
            out.matrix[i + j * k] = out.matrix[j + i * k] = q.r.entry[i];
        }
        out.column.push_back(reduced_column_bound(p.basis(j + 1),
                                                  {z, moving, q.h_z, q.h_z_error, y[j]}, q.r,
                                                  p.sigma, norms.basic_hessian, sums));
    }
    out.error = reduced_error_bound(out.column);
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
    for (const Problem *p : {&plain, static_cast<const Problem *>(&scaled)}) {
        const ReducedNorms norms = reduced_norms(p->basis(2), p->hessian());
        EXPECT_GE(norms.basic_hessian, 1.0);
        EXPECT_NEAR(norms.basic_hessian, 1.0, 1e-14);
        EXPECT_NEAR(norms.reduced_columns, std::sqrt(2.0), 1e-14);
        EXPECT_NEAR(norms.cross_hessian, std::sqrt(0.3125), 1e-14);
    }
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
    EXPECT_EQ(reduced_error_bound(std::vector<double>{1.0, kNaN}), kInf);
    EXPECT_EQ(reduced_error_bound(std::vector<double>{}), 0.0);
}

TEST(ReducedColumnBound, SizesAndLabelsAreChecked) {
    const Problem p = one_row(1.0, 0.0, 1.0, 4.0);
    const Row z{-1.0, 1.0, 0.0};
    const Row y{1.0};
    const std::vector<Index> moving(1, 1);
    const std::vector<Index> none(1, 3);
    const Pass q = pass(p, 1, z, moving, y);
    const ReducedDirection d{z, moving, q.h_z, q.h_z_error, y};
    DirectionResiduals r;
    ReducedBasis b = p.basis(1);
    b.basic = none;
    EXPECT_THROW(direction_residuals(b, d, r), std::invalid_argument);
    ReducedDirection e = d;
    e.moving = none;
    EXPECT_THROW(direction_residuals(p.basis(1), e, r), std::invalid_argument);
    e = d;
    e.y = {};
    EXPECT_THROW(direction_residuals(p.basis(1), e, r), std::invalid_argument);
    ReducedColumnSums sums; // not reset
    EXPECT_THROW((void)reduced_column_bound(p.basis(1), d, q.r, 1.0, 0.0, sums),
                 std::invalid_argument);
}

// With wrong marks the norms of H are too small, and with another entry the matrix is another one.
TEST(ReducedColumnBound, MarksAndTheOwnEntryAreChecked) {
    const Problem p = one_row(1.0, 0.0, 1.0, 4.0);
    ReducedBasis b = p.basis(1);
    ASSERT_NO_THROW((void)reduced_norms(b, p.hessian()));
    const std::vector<std::vector<std::uint8_t>> wrong{{0, 0}, {1, 1}, {0, 1}};
    for (const std::vector<std::uint8_t> &marks : wrong) {
        b.is_basic = marks;
        EXPECT_THROW((void)reduced_norms(b, p.hessian()), std::invalid_argument);
    }
    const std::vector<Index> moving(1, 1);
    const Row y{1.0};
    for (const double own : {1.0, 1.0 + 0x1p-52, -1.0, 0.0, kNaN}) {
        const Row z{-1.0, own, 0.0};
        const Row h_z(2, 0.0);
        const ReducedDirection d{z, moving, h_z, h_z, y};
        DirectionResiduals r;
        direction_residuals(p.basis(1), d, r); // also for a direction that is appended
        ReducedColumnSums sums;
        sums.reset(1);
        const auto bound = [&] { return reduced_column_bound(p.basis(1), d, r, 1.0, 0.0, sums); };
        if (own == 1.0) {
            EXPECT_TRUE(std::isfinite(bound()));
        } else {
            EXPECT_THROW((void)bound(), std::invalid_argument) << own;
        }
    }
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
            const std::vector<Index> moving(1, p.reduced[j]);
            y.push_back(second_solution(
                c, pass(p, 0, p.direction(j, c.z[j]), moving, Row(at(p.m), 0.0)).h_z));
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

// ---- a direction that is appended -------------------------------------------------------------

// Without rows: H = (1, 100; 100, c), R = {0}, d = (-100, 1).
CurvatureBound append_second(double c, double kappa) {
    const Problem p(0, Rows(2), {{1.0, 100.0}, {100.0, c}}, {}, std::vector<Index>(1, 0));
    const Row d{-100.0, 1.0};
    const std::vector<Index> moving{0, 1};
    const Pass q = pass(p, 1, d, moving, {});
    const ReducedBasis b = p.basis(1);
    const AppendBounds a = append_bounds(b, {d, moving, q.h_z, q.h_z_error, {}}, q.r, kappa, kNaN,
                                         reduced_norms(b, p.hessian()));
    EXPECT_NEAR(a.size_hi, 100.0, 1e-12);
    EXPECT_LT(a.coupling_hi, 1e-11);
    return tracked_curvature({true, 1.0}, false, a, 1.0);
}

TEST(TrackedCurvature, IsMeasuredInTheCoordinatesOfTheSuperbasics) {
    const CurvatureBound one = append_second(10001.0, 1.0);
    ASSERT_TRUE(one.defined);
    EXPECT_GT(one.value, 9.997e-5); // 1 in the coordinates of the direction
    EXPECT_LE(one.value, 9.99801e-5);
    const CurvatureBound two = append_second(20000.0, 1e4);
    ASSERT_TRUE(two.defined);
    EXPECT_GT(two.value, 0.4999);
    EXPECT_LT(two.value, 0.499988);
}

TEST(TrackedCurvature, TheFirstColumn) {
    for (const double u : {1.0, -1.0}) {
        const CurvatureBound c = tracked_curvature({}, true, {3.0, 0.0, 0.0}, u);
        ASSERT_TRUE(c.defined);
        EXPECT_LE(c.value, 3.0);
        EXPECT_GE(c.value, 3.0 * (1.0 - 0x1p-50));
    }
    EXPECT_NEAR(tracked_curvature({}, true, {3.0, 0.0, 0.0}, 2.0).value, 0.75, 1e-14);
}

TEST(TrackedCurvature, UndefinedStaysUndefined) {
    const AppendBounds good{2.0, 0.5, 1.0};
    ASSERT_TRUE(tracked_curvature({true, 1.0}, false, good, 1.0).defined);
    EXPECT_FALSE(tracked_curvature({false, 1.0}, false, good, 1.0).defined);
    EXPECT_FALSE(tracked_curvature({true, 0.0}, false, good, 1.0).defined);
    EXPECT_FALSE(tracked_curvature({true, 1.0}, false, good, 0.0).defined);
    EXPECT_FALSE(tracked_curvature({true, 1.0}, false, {2.0, 1.5, 1.0}, 1.0).defined); // C < 0
    EXPECT_FALSE(tracked_curvature({}, true, {-1.0, 0.0, 0.0}, 1.0).defined);
    for (const double bad : {kNaN, kInf}) {
        EXPECT_FALSE(tracked_curvature({true, bad}, false, good, 1.0).defined);
        EXPECT_FALSE(tracked_curvature({true, 1.0}, false, {bad, 0.5, 1.0}, 1.0).defined);
        EXPECT_FALSE(tracked_curvature({true, 1.0}, false, {2.0, bad, 1.0}, 1.0).defined);
        EXPECT_FALSE(tracked_curvature({true, 1.0}, false, {2.0, 0.5, bad}, 1.0).defined);
        EXPECT_FALSE(tracked_curvature({true, 1.0}, false, good, bad).defined);
    }
}

// H times 2^e, or the direction times 2^e: the bound follows H and does not see the direction's
// length, bit for bit, also where the squares of its parts are no doubles.
TEST(TrackedCurvature, HasTheRangeOfItsResult) {
    const double base = tracked_curvature({true, 1.0}, false, {2.0, 0.5, 1.25}, 0.75).value;
    ASSERT_GT(base, 0.0);
    for (const int e : {500, 1000, -500}) {
        const double f = std::ldexp(1.0, e);
        const CurvatureBound c =
            tracked_curvature({true, f}, false, {2.0 * f, 0.5 * f, 1.25}, 0.75);
        EXPECT_TRUE(c.defined) << e;
        EXPECT_EQ(c.value, base * f) << e;
    }
    for (const int e : {500, -500}) {
        const double f = std::ldexp(1.0, e);
        const CurvatureBound c =
            tracked_curvature({true, 1.0}, false, {2.0 * f * f, 0.5 * f, 1.25 * f}, 0.75 * f);
        EXPECT_TRUE(c.defined) << e;
        EXPECT_EQ(c.value, base) << e;
    }
}

// A direction whose curvature is far above lambda: the root is (K - 1) / (K + 4), nearly.
TEST(TrackedCurvature, ALargeCurvatureDoesNotCostTheBound) {
    for (const int e : {520, 1000}) {
        const CurvatureBound c =
            tracked_curvature({true, 1.0}, false, {std::ldexp(1.0, e), 1.0, 1.0}, 1.0);
        ASSERT_TRUE(c.defined) << e;
        EXPECT_LT(c.value, 1.0) << e;
        EXPECT_GT(c.value, 1.0 - 0x1p-40) << e;
    }
}

// The problem of AScaledColumnIsReadInItsUnit: the first superbasic is stored times 8. The bounds
// are those of the plain problem but for the rounding.
TEST(TrackedCurvature, ADirectionIsReadInTheUnitsOfTheFactoredColumns) {
    const Problem plain(1, {{1.0}, {1.0}, {1.0}},
                        {{1.0, 0.5, 0.25}, {0.5, 4.0, 1.0}, {0.25, 1.0, 3.0}},
                        std::vector<Index>(1, 0), {1, 2});
    Problem scaled(1, {{1.0}, {8.0}, {1.0}},
                   {{1.0, 4.0, 0.25}, {4.0, 256.0, 8.0}, {0.25, 8.0, 3.0}},
                   std::vector<Index>(1, 0), {1, 2});
    scaled.unit = {0.125, 1.0};
    const auto bounds = [](const Problem &p, double own) {
        const Row d{-1.5 + kA, own, 1.0, 0.0};
        const Row y{-1.0 + kA};
        const Pass q = pass(p, 1, d, p.reduced, y);
        const ReducedBasis b = p.basis(1);
        return append_bounds(b, {d, p.reduced, q.h_z, q.h_z_error, y}, q.r, 5.75, p.sigma,
                             reduced_norms(b, p.hessian()));
    };
    const AppendBounds a = bounds(plain, 0.5);
    const AppendBounds b = bounds(scaled, 0.0625);
    EXPECT_NEAR(a.size_hi, 0.5, 1e-14);
    EXPECT_NEAR(a.coupling_hi, 3.25, 1e-4);
    EXPECT_NEAR(a.curvature_lo, 5.75, 1e-4);
    EXPECT_NEAR(b.size_hi, a.size_hi, 1e-13);
    EXPECT_NEAR(b.coupling_hi, a.coupling_hi, 1e-13);
    EXPECT_NEAR(b.curvature_lo, a.curvature_lo, 1e-13);
}

TEST(TrackedCurvature, RandomDirections) {
    Draw draw(163);
    int defined = 0;
    int appended = 0;
    for (int trial = 0; trial < 1500; ++trial) {
        SCOPED_TRACE(trial);
        const Index count = 2 + draw.below(3);
        Case c = random_case(draw, count);
        const Problem &whole = c.problem;
        const std::size_t r = whole.reduced.size() - 1; // factored; the last label joins
        const double by = trial % 3 == 0 ? 0.0 : power(draw, -20, 20);
        const Row no_y(at(whole.m), 0.0);

        Problem p = whole;
        p.reduced.pop_back();
        Rows y;
        for (std::size_t j = 0; j < r; ++j) {
            const std::vector<Index> moving(1, p.reduced[j]);
            y.push_back(second_solution(c, pass(p, 0, p.direction(j, c.z[j]), moving, no_y).h_z));
        }
        const Reduced factored = reduce(p, c.z, y);
        const EigenvalueBound lambda =
            smallest(factored.matrix, static_cast<Index>(r), factored.error);
        if (!lambda.bound.defined) {
            continue;
        }
        ++defined;

        // Superbasic entries near those that make the direction conjugate to R.
        const std::vector<Exact> exact = exact_matrix(whole, c.exact);
        Rows matrix(r, Row(r));
        Row right(r);
        for (std::size_t i = 0; i < r; ++i) {
            for (std::size_t j = 0; j < r; ++j) {
                matrix[i][j] = rounded(exact[i][j]);
            }
            right[i] = -rounded(exact[i][r]);
        }
        Row u = solve(matrix, right, false);
        disturb(draw, u, by);
        u.push_back(1.0);
        const double sign = draw.below(2) == 0 ? 1.0 : -1.0;
        for (double &v : u) {
            v *= sign;
        }
        Row basic(at(p.m), 0.0);
        Exact null(at(p.n + p.m), dy_zero()); // the exact one with the same superbasic part
        for (std::size_t j = 0; j <= r; ++j) {
            for (std::size_t k = 0; k < basic.size(); ++k) {
                basic[k] += u[j] * c.z[j][k];
            }
            for (std::size_t l = 0; l < null.size(); ++l) {
                null[l] = dy_add(null[l], dy_mul(decode(u[j]), c.exact[j][l]));
            }
        }
        disturb(draw, basic, by);
        Row d = whole.direction(r, basic);
        for (std::size_t j = 0; j <= r; ++j) {
            d[at(whole.reduced[j])] = u[j];
        }
        Row y_d = second_solution(c, pass(p, 0, d, whole.reduced, no_y).h_z);
        disturb(draw, y_d, by);
        const Pass q = pass(p, r, d, whole.reduced, y_d);
        const Row zero(at(p.n), 0.0);
        const LineModel line = bound_line_model(
            p.hessian(), zero, zero, std::span<const double>(d).first(at(p.n)), q.h_z, q.h_z_error);
        ASSERT_TRUE(line.valid);
        const ReducedBasis b = p.basis(r);
        const AppendBounds a = append_bounds(b, {d, whole.reduced, q.h_z, q.h_z_error, y_d}, q.r,
                                             line.kappa_lo, p.sigma, reduced_norms(b, p.hessian()));

        const Exact h_null = p.hessian_times(null);
        ASSERT_TRUE(std::isfinite(a.curvature_lo));
        EXPECT_LE(dy_cmp(decode(a.curvature_lo), dot(structural(p, null), h_null)), 0)
            << a.curvature_lo;
        Dyadic coupling = dy_zero();
        for (std::size_t j = 0; j < r; ++j) {
            const Dyadic v = dot(structural(p, c.exact[j]), h_null);
            coupling = dy_add(coupling, dy_mul(v, v));
        }
        EXPECT_TRUE(covers(a.coupling_hi, coupling)) << a.coupling_hi;
        const Exact head = decoded({u.begin(), u.end() - 1});
        EXPECT_TRUE(covers(a.size_hi, dot(head, head))) << a.size_hi;

        const CurvatureBound next = tracked_curvature(lambda.bound, false, a, u[r]);
        if (next.defined) {
            ++appended;
            EXPECT_TRUE(eigenvalues_from(exact, decode(next.value))) << next.value;
        }
    }
    EXPECT_GT(defined, 700);
    EXPECT_GT(appended, 300);
}

} // namespace
