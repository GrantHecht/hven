// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The Cholesky factor of the reduced Hessian through its changes, against the matrix it stands for
// (summed exactly) and against the factor made anew.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numeric>
#include <span>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/reduced_factor.h>
#include <hven/detail/qp/walk/exact_sum.h>

#include "qp/support/basis_test_support.h"

#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#elif defined(__aarch64__)
#include "qp/support/fp_control_aarch64.h"
#endif

namespace {

using namespace hven::detail::cert;
using hven::basis_test::Draw;
using hven::detail::ExactAccumulator;
using Values = std::vector<double>;
using Labels = std::vector<Index>;
using Stop = PartialCholesky::Stop;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kU = 0x1p-53;

std::size_t at(Index i) { return static_cast<std::size_t>(i); }

// Symmetric, by columns.
struct Matrix {
    std::size_t n = 0;
    Values v;
    explicit Matrix(std::size_t order) : n(order), v(order * order, 0.0) {}
    Matrix(std::initializer_list<Values> rows) : Matrix(rows.size()) {
        std::size_t i = 0;
        for (const Values &row : rows) {
            for (std::size_t j = 0; j < n; ++j) {
                (*this)(i, j) = row[j];
            }
            ++i;
        }
    }
    double &operator()(std::size_t i, std::size_t j) { return v[i + j * n]; }
    double operator()(std::size_t i, std::size_t j) const { return v[i + j * n]; }
    [[nodiscard]] Values column(std::size_t j, std::size_t count) const {
        const auto from = v.begin() + static_cast<std::ptrdiff_t>(j * n);
        return {from, from + static_cast<std::ptrdiff_t>(count)};
    }
    [[nodiscard]] Values diagonal() const {
        Values d(n);
        for (std::size_t j = 0; j < n; ++j) {
            d[j] = (*this)(j, j);
        }
        return d;
    }
    [[nodiscard]] Matrix of(const Labels &order) const {
        Matrix out(order.size());
        for (std::size_t j = 0; j < order.size(); ++j) {
            for (std::size_t i = 0; i < order.size(); ++i) {
                out(i, j) = (*this)(at(order[i]), at(order[j]));
            }
        }
        return out;
    }
};

// F'F for a matrix F of whole numbers with `rank` rows, exact; the labels scaled by powers of two.
Matrix random_matrix(Draw &draw, std::size_t n, std::size_t rank) {
    std::vector<Values> f(rank, Values(n));
    for (Values &row : f) {
        for (double &v : row) {
            v = static_cast<double>(draw.below(19) - 9);
        }
    }
    std::vector<int> power(n);
    for (int &e : power) {
        e = static_cast<int>(draw.below(13)) - 6;
    }
    Matrix m(n);
    for (std::size_t j = 0; j < n; ++j) {
        for (std::size_t i = 0; i < n; ++i) {
            double s = i == j && rank >= n ? 1.0 : 0.0;
            for (const Values &row : f) {
                s += row[i] * row[j];
            }
            m(i, j) = std::ldexp(s, power[i] + power[j]);
        }
    }
    return m;
}

Labels label_order(std::size_t n) {
    Labels l(n);
    std::iota(l.begin(), l.end(), Index{0});
    return l;
}
Labels labels(const ReducedFactor &f) { return {f.labels().begin(), f.labels().end()}; }

ReducedFactor made(const Matrix &m, const Labels &order) {
    ReducedFactor f(static_cast<Index>(order.size()));
    for (const Index label : order) {
        f.join(label);
    }
    (void)f.make(m.of(order).v);
    return f;
}

void expect_same(const ReducedFactor &a, const ReducedFactor &b) {
    ASSERT_EQ(labels(a), labels(b));
    ASSERT_TRUE(a.stands() && b.stands());
    for (Index j = 0; j < a.size(); ++j) {
        for (Index i = 0; i <= j; ++i) {
            ASSERT_EQ(a.entry(i, j), b.entry(i, j)) << i << ' ' << j;
        }
    }
}

// The largest |R'R - M|_ij over sqrt(M_ii M_jj), M in the order of the labels.
double defect(const ReducedFactor &f, const Matrix &all) {
    const Matrix m = all.of(labels(f));
    double worst = 0.0;
    ExactAccumulator sum;
    for (std::size_t j = 0; j < m.n; ++j) {
        for (std::size_t i = 0; i <= j; ++i) {
            sum.clear();
            sum.add_product({m(i, j)}, true);
            for (std::size_t t = 0; t <= i; ++t) {
                sum.add_product({f.entry(static_cast<Index>(t), static_cast<Index>(i)),
                                 f.entry(static_cast<Index>(t), static_cast<Index>(j))});
            }
            worst = std::max(worst, std::abs(sum.value()) / std::sqrt(m(i, i) * m(j, j)));
        }
    }
    return worst;
}

// Gives every column that is asked for.
int run(PartialCholesky &p, const Matrix &m) {
    int asked = 0;
    while (p.next() >= 0) {
        (void)p.take(m.column(at(p.next()), m.n));
        ++asked;
    }
    return asked;
}
Labels taken(const PartialCholesky &p) { return {p.taken().begin(), p.taken().end()}; }

class ReducedFactorTest : public ::testing::Test {
  protected:
    void SetUp() override {
        if (!FpEnvGuard::supported()) {
            GTEST_SKIP() << "no guard for this environment";
        }
    }
};

// ---- the factor -------------------------------------------------------------------------------

TEST_F(ReducedFactorTest, AFactorOfWholeNumbersIsExact) {
    // R = (2 1 -3; 0 4 5; 0 0 7)
    const Matrix m{{4.0, 2.0, -6.0}, {2.0, 17.0, 17.0}, {-6.0, 17.0, 83.0}};
    ReducedFactor f = made(m, {0, 1, 2});
    ASSERT_TRUE(f.stands());
    const std::array<std::array<double, 3>, 3> r{
        {{2.0, 1.0, -3.0}, {0.0, 4.0, 5.0}, {0.0, 0.0, 7.0}}};
    for (Index j = 0; j < 3; ++j) {
        for (Index i = 0; i <= j; ++i) {
            EXPECT_EQ(f.entry(i, j), r[at(i)][at(j)]);
        }
    }
    // M (1, 2, -1) = (14, 19, -55); every division on the way is exact.
    Values b{14.0, 19.0, -55.0};
    f.solve(b);
    EXPECT_EQ(b, (Values{1.0, 2.0, -1.0}));
}

TEST_F(ReducedFactorTest, OnlyTheEntriesAboveTheDiagonalAreRead) {
    Matrix m{{4.0, 2.0}, {2.0, 17.0}};
    m(1, 0) = kNaN;
    EXPECT_TRUE(made(m, {0, 1}).stands());
}

TEST_F(ReducedFactorTest, WithoutALabel) {
    ReducedFactor f(0);
    EXPECT_TRUE(f.stands() && f.full());
    EXPECT_EQ(f.size(), 0);
    EXPECT_EQ(f.position(0), -1);
    Values none;
    f.solve(none);
    f.lose();
    EXPECT_FALSE(f.stands());
    EXPECT_TRUE(f.make({}));
    f.lose();
    f.clear();
    EXPECT_TRUE(f.stands());
}

// Label by label it is the factor made at once, bit by bit. So it is on the storage of the factors
// before, which are left in whatever state.
TEST_F(ReducedFactorTest, AppendGivesTheFactorOfMake) {
    Draw draw(1);
    ReducedFactor restarted(0);
    for (int c = 0; c < 200; ++c) {
        SCOPED_TRACE(c);
        const std::size_t n = at(1 + draw.below(12));
        const Matrix m = random_matrix(draw, n, n);
        ReducedFactor f(static_cast<Index>(n));
        for (std::size_t j = 0; j < n; ++j) {
            ASSERT_TRUE(f.append(static_cast<Index>(j), m.column(j, j + 1)));
        }
        EXPECT_TRUE(f.full());
        expect_same(f, made(m, label_order(n)));
        ASSERT_LE(defect(f, m), 4.0 * static_cast<double>(n) * kU);
        restarted.restart(static_cast<Index>(n));
        ASSERT_TRUE(restarted.stands());
        ASSERT_EQ(restarted.size(), 0);
        for (std::size_t j = 0; j < n; ++j) {
            ASSERT_TRUE(restarted.append(static_cast<Index>(j), m.column(j, j + 1)));
        }
        EXPECT_TRUE(restarted.full());
        expect_same(f, restarted);
        if (n > 1 && c % 2 == 0) {
            restarted.remove(0);
        }
        if (c % 3 == 0) {
            restarted.lose();
        }
    }
}

// A bound for the labels of the factor, with every unit 1.
KeptBound kept(double lambda_lo, const ReducedFactor &f) {
    return {{true, lambda_lo}, Values(at(f.size()), 1.0)};
}

// The limit is 100 u tr. In units each diagonal entry is between 1/2 and 2, so that the size of a
// column is no reason, only what is left of it: x with the entry 2^-60 joins as one with 1 does.
TEST_F(ReducedFactorTest, WhatMayJoinWithoutAMove) {
    ReducedFactor f(3);
    EXPECT_TRUE(f.accepts(0x1p-50, kept(kNaN, f), 0x1p-50)); // alone: nothing to compare it with
    EXPECT_FALSE(f.accepts(0x1p-50, kept(kNaN, f), 1.0));    // but not beside what was lost of it
    EXPECT_FALSE(f.accepts(0.0, kept(kNaN, f), 0.0));
    EXPECT_FALSE(f.accepts(-1.0, kept(kNaN, f), 1.0));
    EXPECT_FALSE(f.accepts(1.0, kept(kNaN, f), -1.0));
    ASSERT_TRUE(f.append(0, Values{1.0}));
    for (const double d : {1.0, 0x1p-46, 0x1p-47, 0x1p-60, 0x1p-500, 0x1p60}) {
        SCOPED_TRACE(d);
        EXPECT_TRUE(f.accepts(d, kept(1.0, f), d));
        // In units d is 1 or 1/2: the limit is 200 u or 150 u, and the pivots are 512 u or 256 u
        // and 128 u or 64 u.
        EXPECT_TRUE(f.accepts(d * 0x1p-44, kept(1.0, f), d));
        EXPECT_FALSE(f.accepts(d * 0x1p-46, kept(1.0, f), d));
    }
    ReducedFactor of_large(2); // the same for the label that is here already
    ASSERT_TRUE(of_large.append(0, Values{0x1p60}));
    EXPECT_TRUE(of_large.accepts(0x1p-45, {{true, 1.0}, {0x1p-30}}, 1.0));
    EXPECT_FALSE(of_large.accepts(0x1p-46, {{true, 1.0}, {0x1p-30}}, 1.0));
    // The bound of the labels here, with a large pivot: tr = 2, the limit is 200 u.
    EXPECT_TRUE(f.accepts(1.0, kept(0x1p-45, f), 1.0));
    EXPECT_FALSE(f.accepts(1.0, kept(0x1p-46, f), 1.0));
    EXPECT_FALSE(f.accepts(1.0, kept(200.0 * 0x1p-53, f), 1.0)); // the limit itself
    EXPECT_TRUE(f.accepts(1.0, kept(201.0 * 0x1p-53, f), 1.0));
    EXPECT_FALSE(f.accepts(200.0 * 0x1p-53, kept(1.0, f), 1.0));
    EXPECT_TRUE(f.accepts(201.0 * 0x1p-53, kept(1.0, f), 1.0));
    // Diagonal entries 1, 9 + 16 and 5 with the units 1, 1/4 and 1/2: tr = 61/16, the limit is
    // 381.25 u, and a quarter of the pivot has to be above it. The bound is in units already.
    ASSERT_TRUE(f.append(1, Values{3.0, 25.0}));
    const auto in_units = [](double lambda_lo) {
        return KeptBound{{true, lambda_lo}, {1.0, 0.25}};
    };
    EXPECT_FALSE(f.accepts(1525.0 * 0x1p-53, in_units(1.0), 5.0));
    EXPECT_TRUE(f.accepts(1526.0 * 0x1p-53, in_units(1.0), 5.0));
    EXPECT_FALSE(f.accepts(5.0, in_units(381.25 * 0x1p-53), 5.0));
    EXPECT_TRUE(f.accepts(5.0, in_units(382.0 * 0x1p-53), 5.0));
    for (const double bad : {kInf, kNaN, -kInf}) {
        EXPECT_FALSE(f.accepts(bad, kept(1.0, f), 1.0));
        EXPECT_FALSE(f.accepts(1.0, kept(bad, f), 1.0));
        EXPECT_FALSE(f.accepts(1.0, kept(1.0, f), bad));
    }
    ReducedFactor large(1);
    ASSERT_TRUE(large.append(0, Values{0x1.fffffffffffffp1023}));
    EXPECT_FALSE(large.accepts(1.0, kept(1.0, large), 0x1.fffffffffffffp1023));
    // With units that do not belong to the labels the sum overflows, and nothing is above it.
    EXPECT_FALSE(large.accepts(1.0, {{true, 0x1.fffffffffffffp1023}, {0x1p10}}, 1.0));
    f.lose();
    EXPECT_THROW((void)f.accepts(1.0, kept(1.0, f), 1.0), std::invalid_argument);
}

TEST_F(ReducedFactorTest, NothingJoinsWithoutABoundWithItsUnits) {
    ReducedFactor f(3);
    EXPECT_TRUE(f.accepts(1.0, {}, 1.0));                   // alone: nothing to compare it with
    EXPECT_TRUE(f.accepts(1.0, {{true, 1.0}, {1.0}}, 1.0)); // and nothing is read
    ASSERT_TRUE(f.append(0, Values{1.0}));
    ASSERT_TRUE(f.append(1, Values{0.0, 1.0}));
    EXPECT_TRUE(f.accepts(1.0, {{true, 1.0}, {1.0, 1.0}}, 1.0));
    EXPECT_FALSE(f.accepts(1.0, {}, 1.0));
    EXPECT_FALSE(f.accepts(1.0, {{false, 1.0}, {1.0, 1.0}}, 1.0));
    for (const Values &unit : {Values{}, Values{1.0}, Values(3, 1.0)}) {
        EXPECT_THROW((void)f.accepts(1.0, {{true, 1.0}, unit}, 1.0), std::invalid_argument);
    }
}

// The bound stands for the labels that are left, each with the unit it had.
TEST_F(ReducedFactorTest, ALabelLeavesWithItsUnit) {
    const auto made_of_three = [] {
        ReducedFactor f(3);
        f.join(5);
        f.join(3);
        f.join(9);
        EXPECT_TRUE(f.make(Values{1.0, 0.0, 0.0, 0.0, 4.0, 0.0, 0.0, 0.0, 16.0}));
        return f;
    };
    const std::vector<std::pair<std::vector<Index>, Values>> left{
        {{3, 9}, {4.0, 8.0}}, {{5, 9}, {2.0, 8.0}}, {{5, 3}, {2.0, 4.0}}};
    for (Index k = 0; k < 3; ++k) {
        SCOPED_TRACE(k);
        ReducedFactor f = made_of_three();
        KeptBound bound{{true, 0.5}, {2.0, 4.0, 8.0}};
        EXPECT_TRUE(remove_label(f, bound, k));
        EXPECT_EQ(std::vector<Index>(f.labels().begin(), f.labels().end()), left[at(k)].first);
        EXPECT_EQ(bound.unit, left[at(k)].second);
        EXPECT_TRUE(bound.lambda.defined);
        EXPECT_EQ(bound.lambda.value, 0.5);

        // Without a bound there is no unit to take out. A lost factor stays lost.
        f = made_of_three();
        f.lose();
        KeptBound none;
        EXPECT_FALSE(remove_label(f, none, k));
        EXPECT_EQ(f.size(), 2);
        EXPECT_TRUE(none.unit.empty());
        EXPECT_FALSE(none.lambda.defined);
    }
    ReducedFactor f = made_of_three();
    KeptBound bound{{true, 0.5}, {2.0, 4.0, 8.0}};
    EXPECT_THROW(remove_label(f, bound, 3), std::invalid_argument);
    EXPECT_THROW(remove_label(f, bound, -1), std::invalid_argument);
    bound.unit.pop_back();
    EXPECT_THROW(remove_label(f, bound, 0), std::invalid_argument);
    EXPECT_EQ(f.size(), 3);
    EXPECT_EQ(bound.unit.size(), 2U);
}

// M after the label at k of `m` has entered the basis: column j of Z becomes z_j + t_j z_k. The
// rows and the columns keep their numbers; those of k are not read. Exact for the numbers used
// here.
Matrix after_entering(const Matrix &m, std::size_t k, const Values &entry) {
    Matrix out(m.n);
    for (std::size_t j = 0; j < m.n; ++j) {
        for (std::size_t i = 0; i < m.n; ++i) {
            const double ti = -entry[i] / entry[k];
            const double tj = -entry[j] / entry[k];
            out(i, j) = m(i, j) + ti * m(k, j) + tj * m(i, k) + ti * tj * m(k, k);
        }
    }
    return out;
}

// By hand: R = (3 3; 0 4), and the first label enters with the entry 1 beside the 2 of the second:
// t = -2 and M = 25 - 36 + 36 = 25. With the other sign of t it would be 97.
TEST_F(ReducedFactorTest, ALabelEntersTheBasisByHand) {
    ReducedFactor f = made(Matrix{{9.0, 9.0}, {9.0, 25.0}}, {0, 1});
    EXPECT_FALSE(f.updated());
    ASSERT_TRUE(f.enter_basis(0, Values{1.0, 2.0}));
    EXPECT_NEAR(f.entry(0, 0), 5.0, 1e-15);
    EXPECT_EQ(labels(f), Labels{1});
    EXPECT_TRUE(f.updated());
    ASSERT_TRUE(f.enter_basis(0, Values{1.0})); // the last one: nothing is left to be updated
    EXPECT_EQ(f.size(), 0);
    EXPECT_FALSE(f.updated());
}

// Any label of any number, one after the other until none is left. The matrix is that of whole
// numbers times powers of two, and so are the entries, with a power of two for the label that
// enters.
TEST_F(ReducedFactorTest, LabelsEnterTheBasisOneAfterTheOther) {
    Draw draw(3);
    double worst = 0.0;
    int inside = 0;
    for (int c = 0; c < 400; ++c) {
        SCOPED_TRACE(c);
        const std::size_t n = at(1 + draw.below(8));
        Matrix m = random_matrix(draw, n, n);
        ReducedFactor f = made(m, label_order(n));
        // What the entries of M have been on the way, for the rounding: the diagonal only grows.
        Values size = m.diagonal();
        for (int step = 0; step < 3 && f.size() > 1; ++step) {
            const Index k = draw.below(f.size());
            const std::size_t gone = at(f.labels()[at(k)]);
            inside += k > 0 && k + 1 < f.size() ? 1 : 0;
            Values of_all(n);
            for (double &v : of_all) {
                v = static_cast<double>(draw.below(5) - 2);
            }
            of_all[gone] = draw.below(2) == 0 ? 2.0 : -1.0;
            Values entry;
            for (const Index l : f.labels()) {
                entry.push_back(of_all[at(l)]);
            }
            for (std::size_t j = 0; j < n; ++j) {
                const double t = of_all[j] / of_all[gone];
                size[j] += t * t * size[gone];
            }
            m = after_entering(m, gone, of_all);
            ASSERT_TRUE(f.enter_basis(k, entry));
            EXPECT_TRUE(f.updated());
            const Labels here = labels(f);
            for (std::size_t j = 0; j < here.size(); ++j) {
                for (std::size_t i = 0; i <= j; ++i) {
                    double sum = -m(at(here[i]), at(here[j]));
                    for (std::size_t t = 0; t <= i; ++t) {
                        sum += f.entry(static_cast<Index>(t), static_cast<Index>(i)) *
                               f.entry(static_cast<Index>(t), static_cast<Index>(j));
                    }
                    worst = std::max(worst, std::abs(sum) /
                                                std::sqrt(size[at(here[i])] * size[at(here[j])]));
                }
                ASSERT_GT(f.entry(static_cast<Index>(j), static_cast<Index>(j)), 0.0);
            }
        }
    }
    EXPECT_LT(worst, 100.0 * kU);
    EXPECT_GT(inside, 200);
}

// What ends the mark of an update, and what does not.
TEST_F(ReducedFactorTest, AnUpdatedFactorIsMarkedUntilItIsMadeAnew) {
    const Matrix m{{4.0, 2.0, -6.0}, {2.0, 17.0, 17.0}, {-6.0, 17.0, 83.0}};
    const auto updated = [&] {
        ReducedFactor f = made(Matrix{{4.0, 2.0, -6.0, 0.0},
                                      {2.0, 17.0, 17.0, 0.0},
                                      {-6.0, 17.0, 83.0, 0.0},
                                      {0.0, 0.0, 0.0, 1.0}},
                               {0, 1, 2, 3});
        EXPECT_TRUE(f.enter_basis(3, Values{0.0, 0.0, 0.0, 1.0}));
        EXPECT_TRUE(f.updated());
        return f;
    };
    ReducedFactor f = updated();
    ASSERT_TRUE(f.remove(2));
    EXPECT_TRUE(f.updated()); // a label that leaves without an exchange takes no error with it
    ASSERT_TRUE(f.append(2, Values{-6.0, 17.0, 83.0}));
    EXPECT_TRUE(f.updated());
    f.lose();
    EXPECT_FALSE(f.updated());
    ASSERT_TRUE(f.make(m.v));
    EXPECT_FALSE(f.updated());
    f = updated();
    f.clear();
    ASSERT_TRUE(f.append(0, Values{4.0}));
    EXPECT_FALSE(f.updated());
    f = updated();
    f.restart(1);
    ASSERT_TRUE(f.append(0, Values{4.0}));
    EXPECT_FALSE(f.updated());
    f = updated();
    PartialCholesky p(m.diagonal(), 3);
    EXPECT_EQ(run(p, m), 3);
    f.start(p, label_order(3));
    EXPECT_EQ(f.size(), 3);
    EXPECT_FALSE(f.updated());
}

// A size that is no double, or an entry 0 of the label that enters, loses the factor. The labels
// stay right, and make() is the way back.
TEST_F(ReducedFactorTest, AnUpdateThatFailsLosesTheFactor) {
    const Matrix m{{4.0, 2.0, -6.0}, {2.0, 17.0, 17.0}, {-6.0, 17.0, 83.0}};
    const double most = std::numeric_limits<double>::max();
    for (const Values &entry : {Values{1.0, most, 0.0}, Values{0.0, 1.0, 1.0},
                                Values{0.0, 0.0, 0.0}, Values{1.0, kNaN, 0.0}}) {
        ReducedFactor f = made(m, {0, 1, 2});
        EXPECT_FALSE(f.enter_basis(0, entry));
        EXPECT_EQ(labels(f), (Labels{1, 2}));
        EXPECT_FALSE(f.updated());
        EXPECT_TRUE(f.make(m.of({1, 2}).v));
    }
    ReducedFactor f = made(m, {0, 1, 2});
    EXPECT_THROW(f.enter_basis(3, Values(3, 1.0)), std::invalid_argument);
    EXPECT_THROW(f.enter_basis(-1, Values(3, 1.0)), std::invalid_argument);
    EXPECT_THROW(f.enter_basis(0, Values(2, 1.0)), std::invalid_argument);
    EXPECT_EQ(labels(f), (Labels{0, 1, 2}));
    EXPECT_FALSE(f.updated());
}

// An entry above the pivot can overflow while the pivot stays finite. The factor is lost then too.
TEST_F(ReducedFactorTest, AnEntryThatOverflowsLosesTheFactor) {
    const double most = std::numeric_limits<double>::max();
    Matrix identity(4);
    for (std::size_t i = 0; i < 4; ++i) {
        identity(i, i) = 1.0;
    }
    ReducedFactor f = made(identity, {0, 1, 2, 3});
    ASSERT_TRUE(f.enter_basis(0, Values{1.0, 0.0, -0.6 * most, -0.6 * most}));
    EXPECT_FALSE(f.enter_basis(0, Values{1.0, -0.6 * most, -0.95 * most}));
    EXPECT_EQ(labels(f), (Labels{2, 3}));
    EXPECT_FALSE(f.stands());
}

// The bound beside it. A label of the factor takes its own unit with it, whatever the others have.
// One from elsewhere leaves both as they are where no column changes, and takes both away where one
// does, however little.
TEST_F(ReducedFactorTest, AnExchangeAndTheBoundThatIsKept) {
    const Matrix m{{4.0, 2.0, -6.0}, {2.0, 17.0, 17.0}, {-6.0, 17.0, 83.0}};
    const KeptBound bound{{true, 0.5}, {2.0, 4.0, 8.0}};
    const std::vector<Values> left{{4.0, 8.0}, {2.0, 8.0}, {2.0, 4.0}};
    for (Index k = 0; k < 3; ++k) {
        SCOPED_TRACE(k);
        ReducedFactor f = made(m, {0, 1, 2});
        KeptBound b = bound;
        EXPECT_TRUE(exchange_label(f, b, k, Values{1.0, 1.0, 1.0}));
        EXPECT_EQ(f.size(), 2);
        EXPECT_TRUE(b.lambda.defined);
        EXPECT_EQ(b.lambda.value, 0.5);
        EXPECT_EQ(b.unit, left[at(k)]);
        KeptBound none;
        f = made(m, {0, 1, 2});
        EXPECT_TRUE(exchange_label(f, none, k, Values{1.0, 1.0, 1.0}));
        EXPECT_FALSE(none.lambda.defined);
    }
    ReducedFactor f = made(m, {0, 1, 2});
    KeptBound b = bound;
    EXPECT_TRUE(exchange_label(f, b, -1, Values{0.0, -0.0, 0.0}));
    EXPECT_TRUE(f.updated());
    EXPECT_EQ(b.unit, bound.unit);
    ReducedFactor as_before = made(m, {0, 1, 2});
    expect_same(f, as_before);
    for (std::size_t j = 0; j < 3; ++j) {
        f = made(m, {0, 1, 2});
        b = bound;
        Values entry(3, 0.0);
        entry[j] = 0x1p-1074;
        EXPECT_FALSE(exchange_label(f, b, -1, entry));
        EXPECT_EQ(f.size(), 3);
        EXPECT_FALSE(b.lambda.defined);
        EXPECT_TRUE(b.unit.empty());
    }
    f = made(m, {0, 1, 2});
    b = bound;
    EXPECT_THROW(exchange_label(f, b, 3, Values(3, 1.0)), std::invalid_argument);
    EXPECT_THROW(exchange_label(f, b, 0, Values(2, 1.0)), std::invalid_argument);
    EXPECT_THROW(exchange_label(f, b, -1, Values(2, 0.0)), std::invalid_argument);
    EXPECT_EQ(b.unit, bound.unit);
    b.unit.pop_back();
    EXPECT_THROW(exchange_label(f, b, 0, Values(3, 1.0)), std::invalid_argument);
    expect_same(f, as_before);
}

// Beside 99 labels or more their number counts.
TEST_F(ReducedFactorTest, WhatMayJoinManyLabels) {
    for (const Index here : {98, 99, 199}) {
        SCOPED_TRACE(here);
        ReducedFactor f(here);
        for (Index k = 0; k < here; ++k) {
            Values column(at(k) + 1, 0.0);
            column.back() = 1.0;
            ASSERT_TRUE(f.append(k, column));
        }
        const double limit = (here == 98 ? 100.0 : static_cast<double>(here) + 2.0) *
                             (static_cast<double>(here) + 1.0) * 0x1p-53;
        EXPECT_FALSE(f.accepts(limit, kept(1.0, f), 1.0));
        EXPECT_TRUE(f.accepts(std::nextafter(limit, 1.0), kept(1.0, f), 1.0));
        EXPECT_FALSE(f.accepts(1.0, kept(limit, f), 1.0));
    }
}

// A label without its column: the others stay in their order, and make() is the way back.
TEST_F(ReducedFactorTest, ALabelThatJoinsWithoutItsColumn) {
    const Matrix m{{4.0, 2.0, 0.0}, {2.0, 17.0, 4.0}, {0.0, 4.0, 5.0}};
    ReducedFactor f(3);
    f.join(1); // the first one too
    EXPECT_FALSE(f.stands());
    EXPECT_EQ(labels(f), Labels{1});
    ASSERT_TRUE(f.make(m.of({1}).v));
    EXPECT_THROW(f.join(1), std::invalid_argument);
    EXPECT_TRUE(f.stands()); // a call that is refused changes nothing
    f.join(0);
    EXPECT_FALSE(f.stands());
    EXPECT_FALSE(f.append(2, Values{0.0, 0.0, 5.0})); // goes on with the labels alone
    EXPECT_EQ(labels(f), (Labels{1, 0, 2}));
    ASSERT_TRUE(f.make(m.of({1, 0, 2}).v));
    expect_same(f, made(m, {1, 0, 2}));
    EXPECT_THROW(f.join(3), std::invalid_argument); // full
    EXPECT_TRUE(f.stands());
    EXPECT_EQ(f.size(), 3);
}

// Labels leave and join; the factor stays that of the labels that are there.
TEST_F(ReducedFactorTest, RemoveAndAppendInTurn) {
    Draw draw(2);
    int removed_inside = 0;
    for (int c = 0; c < 200; ++c) {
        SCOPED_TRACE(c);
        const std::size_t n = at(2 + draw.below(12));
        const Matrix m = random_matrix(draw, n, n);
        ReducedFactor f = made(m, label_order(n));
        Labels here = label_order(n);
        for (int step = 0; step < 20; ++step) {
            const Index label = draw.below(static_cast<Index>(n));
            const auto found = std::find(here.begin(), here.end(), label);
            if (found != here.end()) {
                const auto k = static_cast<Index>(found - here.begin());
                ASSERT_EQ(f.position(label), k);
                removed_inside += k > 0 && k + 1 < f.size() ? 1 : 0;
                ASSERT_TRUE(f.remove(k));
                here.erase(found);
            } else {
                here.push_back(label);
                ASSERT_TRUE(f.append(label, m.of(here).column(here.size() - 1, here.size())));
            }
            ASSERT_EQ(labels(f), here);
            ASSERT_LE(defect(f, m), 40.0 * static_cast<double>(n) * kU);
            for (Index j = 0; j < f.size(); ++j) {
                ASSERT_GT(f.entry(j, j), 0.0);
            }
        }
    }
    EXPECT_GT(removed_inside, 500);
}

TEST_F(ReducedFactorTest, RemoveByHand) {
    const Matrix m{{4.0, 2.0, -6.0}, {2.0, 17.0, 17.0}, {-6.0, 17.0, 83.0}};
    ReducedFactor f = made(m, {0, 1, 2});
    ASSERT_TRUE(f.remove(2)); // the last one: nothing is rotated
    EXPECT_EQ(f.entry(0, 0), 2.0);
    EXPECT_EQ(f.entry(0, 1), 1.0);
    EXPECT_EQ(f.entry(1, 1), 4.0);
    // R = (3 0; 4 . ): without the first label the second one has the length 5.
    f = made(Matrix{{9.0, 9.0}, {9.0, 25.0}}, {0, 1}); // R = (3 3; 0 4)
    ASSERT_TRUE(f.remove(0));
    EXPECT_NEAR(f.entry(0, 0), 5.0, 1e-15);
    EXPECT_EQ(labels(f), (Labels{1}));
}

// Entries whose squares are no doubles: nothing overflows and nothing is lost.
TEST_F(ReducedFactorTest, RemoveWithLargeAndSmallEntries) {
    for (const int e : {500, -500}) {
        SCOPED_TRACE(e);
        const double s = std::ldexp(1.0, 2 * e);
        ReducedFactor f = made(Matrix{{9.0 * s, 9.0 * s}, {9.0 * s, 25.0 * s}}, {0, 1});
        ASSERT_TRUE(f.stands());
        ASSERT_TRUE(f.remove(0));
        EXPECT_NEAR(std::ldexp(f.entry(0, 0), -e), 5.0, 1e-15);
    }
}

// The new diagonal of R is about 2^512, and its square, summed from two rounded parts, can be
// beyond the largest double although the entry of M is not.
TEST_F(ReducedFactorTest, RemoveBesideTheLargestDouble) {
    const double most = std::numeric_limits<double>::max();
    int beyond = 0;
    for (int i = 1; i < 64; ++i) {
        SCOPED_TRACE(i);
        const double a = 0x1p505 * static_cast<double>(i);
        ReducedFactor f = made(Matrix{{1.0, a}, {a, most}}, {0, 1});
        ASSERT_TRUE(f.stands());
        const double b = f.entry(1, 1);
        beyond += std::isinf(a * a + b * b) ? 1 : 0;
        ASSERT_TRUE(f.remove(0));
        EXPECT_NEAR(f.entry(0, 0), 0x1p512, 0x1p462);
    }
    EXPECT_GT(beyond, 5);
}

TEST_F(ReducedFactorTest, SolveAgainstTheMatrix) {
    Draw draw(3);
    for (int c = 0; c < 200; ++c) {
        SCOPED_TRACE(c);
        const std::size_t n = at(1 + draw.below(10));
        const Matrix m = random_matrix(draw, n, n);
        const ReducedFactor f = made(m, label_order(n));
        ASSERT_TRUE(f.stands());
        Values b(n);
        for (double &v : b) {
            v = static_cast<double>(draw.below(9) - 4);
        }
        Values u = b;
        f.solve(u);
        // |M u - b| within the rounding of |M| |u| + |b|, M of any condition.
        ExactAccumulator sum;
        for (std::size_t i = 0; i < n; ++i) {
            sum.clear();
            sum.add_product({b[i]}, true);
            double size = std::abs(b[i]);
            for (std::size_t j = 0; j < n; ++j) {
                sum.add_product({m(i, j), u[j]});
                size += std::sqrt(m(i, i) * m(j, j)) * std::abs(u[j]);
            }
            ASSERT_LE(std::abs(sum.value()), 10.0 * static_cast<double>(n) * kU * size) << i;
        }
    }
}

// ---- a factor that is lost --------------------------------------------------------------------

TEST_F(ReducedFactorTest, APivotThatFailsLosesTheFactorAndKeepsTheLabel) {
    for (const double last : {1.0, 0.5, -1.0, kNaN, kInf, -kInf}) { // pivots 0, < 0 or not finite
        SCOPED_TRACE(last);
        ReducedFactor f(3);
        ASSERT_TRUE(f.append(7, Values{1.0}));
        EXPECT_FALSE(f.append(4, Values{1.0, last}));
        EXPECT_FALSE(f.stands());
        EXPECT_EQ(labels(f), (Labels{7, 4}));
        Values b(2);
        EXPECT_THROW(f.solve(b), std::invalid_argument);
        EXPECT_THROW((void)f.entry(0, 0), std::invalid_argument);
        // The labels go on.
        EXPECT_FALSE(f.append(9, Values{0.0, 0.0, 1.0}));
        EXPECT_FALSE(f.remove(0));
        EXPECT_EQ(labels(f), (Labels{4, 9}));
        EXPECT_FALSE(f.make(Values{1.0, 0.0, 1.0, last > 0.0 && last < kInf ? 1.0 : last}));
        EXPECT_TRUE(f.make(Values{4.0, 0.0, 2.0, 5.0}));
        EXPECT_EQ(f.entry(0, 0), 2.0);
        EXPECT_EQ(f.entry(0, 1), 1.0);
        EXPECT_EQ(f.entry(1, 1), 2.0);
    }
    ReducedFactor f(2);
    ASSERT_TRUE(f.append(0, Values{1.0}));
    EXPECT_FALSE(f.append(1, Values{kNaN, 1.0})); // beside the diagonal
    EXPECT_FALSE(f.make(Values{1.0, 0.0, kInf, 1.0}));
    EXPECT_TRUE(f.make(Values{1.0, 0.0, 0.0, 1.0}));
    f.lose();
    EXPECT_FALSE(f.stands());
    EXPECT_EQ(labels(f), (Labels{0, 1}));
    // Without a label nothing is missing.
    EXPECT_FALSE(f.remove(1));
    EXPECT_TRUE(f.remove(0));
    EXPECT_TRUE(f.stands());
    ASSERT_TRUE(f.append(5, Values{4.0}));
    EXPECT_EQ(f.entry(0, 0), 2.0);
}

TEST_F(ReducedFactorTest, WrongCallsAreRefused) {
    EXPECT_THROW(ReducedFactor(-1), std::invalid_argument);
    ReducedFactor f(2);
    ASSERT_TRUE(f.append(3, Values{4.0}));
    EXPECT_THROW((void)f.append(3, Values{0.0, 1.0}), std::invalid_argument);
    EXPECT_THROW((void)f.append(5, Values{1.0}), std::invalid_argument);
    EXPECT_THROW((void)f.make(Values(4, 1.0)), std::invalid_argument);
    EXPECT_THROW((void)f.remove(1), std::invalid_argument);
    EXPECT_THROW((void)f.remove(-1), std::invalid_argument);
    Values b(2);
    EXPECT_THROW(f.solve(b), std::invalid_argument);
    ASSERT_TRUE(f.append(5, Values{0.0, 1.0}));
    EXPECT_THROW((void)f.append(6, Values{0.0, 0.0, 1.0}), std::invalid_argument); // full
    EXPECT_THROW((void)f.entry(1, 0), std::invalid_argument);
    EXPECT_THROW((void)f.entry(0, 2), std::invalid_argument);
    EXPECT_TRUE(f.stands());
    EXPECT_EQ(labels(f), (Labels{3, 5}));

    EXPECT_THROW(PartialCholesky(b, -1), std::invalid_argument);
    PartialCholesky p(Values{1.0, 2.0}, 2);
    EXPECT_THROW((void)p.take(Values{1.0}), std::invalid_argument);
    ASSERT_TRUE(p.take(Values{0.0, 2.0}));
    ASSERT_TRUE(p.take(Values{1.0, 0.0}));
    EXPECT_THROW((void)p.take(Values{1.0, 0.0}), std::invalid_argument);
    EXPECT_THROW(f.start(p, Labels{0}), std::invalid_argument);
    ReducedFactor little(1);
    EXPECT_THROW(little.start(p, Labels{0, 1}), std::invalid_argument);
    EXPECT_THROW(f.start(p, Labels{4, 4}), std::invalid_argument);
    EXPECT_TRUE(f.stands()); // as it was
    EXPECT_EQ(labels(f), (Labels{3, 5}));
}

// ---- the start --------------------------------------------------------------------------------

TEST_F(ReducedFactorTest, TheStartTakesTheLargestPivotFirst) {
    // The Schur complement after label 1 is (3, 2; 2, 5) for the labels 0 and 2.
    const Matrix m{{4.0, 4.0, 3.0}, {4.0, 16.0, 4.0}, {3.0, 4.0, 6.0}};
    PartialCholesky p(m.diagonal(), 3);
    EXPECT_EQ(p.next(), 1);
    EXPECT_EQ(p.next(), 1);
    EXPECT_EQ(p.stop(), Stop::kNotYet);
    EXPECT_EQ(run(p, m), 3);
    EXPECT_EQ(taken(p), (Labels{1, 2, 0}));
    EXPECT_EQ(p.stop(), Stop::kNoCandidate);
    ReducedFactor f(5);
    ASSERT_TRUE(f.append(99, Values{1.0}));
    f.lose();
    f.start(p, Labels{10, 11, 12});
    EXPECT_EQ(labels(f), (Labels{11, 12, 10}));
    EXPECT_EQ(f.entry(0, 0), 4.0);
    EXPECT_EQ(f.entry(0, 1), 1.0);
    EXPECT_EQ(f.entry(0, 2), 1.0);
    EXPECT_EQ(f.entry(1, 1), std::sqrt(5.0));
    EXPECT_FALSE(f.full());
}

TEST_F(ReducedFactorTest, TheStartOnRandomMatrices) {
    Draw draw(4);
    int singular = 0;
    for (int c = 0; c < 300; ++c) {
        SCOPED_TRACE(c);
        const std::size_t n = at(1 + draw.below(12));
        const std::size_t rank = at(1 + draw.below(static_cast<Index>(n)));
        const Matrix m = random_matrix(draw, n, rank);
        PartialCholesky p(m.diagonal(), static_cast<Index>(n));
        const int asked = run(p, m);
        const Labels order = taken(p);
        // A column is asked for once, and only for what is taken, but for a last one or more
        // whose pivot is a rounding error.
        ASSERT_GE(asked, static_cast<int>(order.size()));
        ReducedFactor f(static_cast<Index>(n));
        f.start(p, label_order(n));
        if (rank < n) {
            ++singular;
            ASSERT_LE(order.size(), rank);
        } else {
            ASSERT_EQ(order.size(), n);
        }
        if (order.empty()) {
            continue; // every entry is 0
        }
        expect_same(f, made(m, order));
        ASSERT_LE(defect(f, m), 4.0 * static_cast<double>(n) * kU);
        // No label taken later has a larger pivot at the time.
        for (Index j = 0; j < f.size(); ++j) {
            double left = 0.0;
            for (Index t = j; t >= 0; --t) {
                left += f.entry(t, j) * f.entry(t, j);
                ASSERT_LE(left, f.entry(t, t) * f.entry(t, t) * (1.0 + 1e-9)) << t << ' ' << j;
            }
        }
    }
    EXPECT_GT(singular, 100);
}

TEST_F(ReducedFactorTest, TheLimitOfThePivot) {
    // Beside `ones` labels with 1: 100 u times their number, and from 99 on one more than the
    // number of all in place of the 100. What the small entry adds to the sum is far below u.
    const auto takes = [](std::size_t ones, double small) {
        Matrix m(ones + 1);
        for (std::size_t j = 0; j <= ones; ++j) {
            m(j, j) = j == 0 ? small : 1.0;
        }
        PartialCholesky p(m.diagonal(), static_cast<Index>(ones) + 1);
        const bool all = run(p, m) == static_cast<int>(ones) + 1;
        EXPECT_EQ(p.stop(), all ? Stop::kNoCandidate : Stop::kPivot);
        return all;
    };
    EXPECT_FALSE(takes(1, 100.0 * kU));
    EXPECT_TRUE(takes(1, 101.0 * kU));
    EXPECT_FALSE(takes(2, 200.0 * kU));
    EXPECT_TRUE(takes(2, 201.0 * kU));
    EXPECT_FALSE(takes(30, 0x1p-46));
    EXPECT_FALSE(takes(98, 9800.0 * kU));
    EXPECT_TRUE(takes(98, 9801.0 * kU));
    EXPECT_FALSE(takes(99, 9999.0 * kU));
    EXPECT_TRUE(takes(99, 10000.0 * kU));
    // The diagonal entry of the label itself counts, not what is left of it: 4 + p and 4 with the
    // pivot p, so 800 u.
    for (const double p : {640.0 * kU, 960.0 * kU}) {
        const Matrix m{{4.0, 4.0}, {4.0, 4.0 + p}};
        PartialCholesky two(m.diagonal(), 2);
        (void)run(two, m);
        EXPECT_EQ(taken(two), p > 800.0 * kU ? (Labels{1, 0}) : Labels{1});
    }
    // All that were taken count, not the one before: 1, then 2^-40, then 2^-47.
    const Matrix steps{{1.0, 0.0, 0.0}, {0.0, 0x1p-40, 0.0}, {0.0, 0.0, 0x1p-47}};
    PartialCholesky p(steps.diagonal(), 3);
    EXPECT_EQ(run(p, steps), 2);
    EXPECT_EQ(p.stop(), Stop::kPivot);
    // The first one needs to be > 0 only.
    for (const double first : {0.0, -1.0, 1e-300}) {
        PartialCholesky one(Values{first}, 1);
        EXPECT_EQ(one.next(), first > 0.0 ? 0 : -1);
        EXPECT_EQ(one.stop(), first > 0.0 ? Stop::kNotYet : Stop::kPivot);
    }
    PartialCholesky none(Values{}, 4);
    EXPECT_EQ(none.next(), -1);
    EXPECT_EQ(none.stop(), Stop::kNoCandidate);
}

// With its own diagonal entry as the measure a pivot does not depend on the others: neither where
// they are large nor on how many were taken, up to 99. Of 1 and 2^60 the trace refuses the 1.
TEST_F(ReducedFactorTest, APivotAgainstItsOwnDiagonalEntry) {
    const Values none(3, 0.0); // the error of each entry
    const std::span<const double> two = std::span(none).first(2);
    const Matrix units{{1.0, 0.0}, {0.0, 0x1p60}};
    for (const bool own : {false, true}) {
        PartialCholesky p(units.diagonal(), 2, own ? two : std::span<const double>{});
        (void)run(p, units);
        EXPECT_EQ(taken(p), own ? (Labels{0, 1}) : Labels{1});
        EXPECT_EQ(p.stop(), own ? Stop::kNoCandidate : Stop::kPivot);
    }
    // 1 + e with the pivot e, where 100 u (1 + e) is the limit. In any units of the second label.
    for (const auto &[e, passes] : {std::pair{100.0 * kU, false}, {102.0 * kU, true}}) {
        for (const double unit : {1.0, 0x1p30, 0x1p-30}) {
            SCOPED_TRACE(unit);
            const Matrix m{{1.0, unit}, {unit, (1.0 + e) * unit * unit}};
            PartialCholesky p(m.diagonal(), 2, two);
            EXPECT_EQ(run(p, m), passes ? 2 : 1);
            EXPECT_EQ(taken(p), passes ? (Labels{0, 1}) : Labels{0});
            EXPECT_EQ(p.stop(), passes ? Stop::kNoCandidate : Stop::kPivot);
        }
    }
    // The largest part is taken first: 3 of 4 is less than all of 1, and what is left of the label
    // that fails is not hidden behind the others.
    const Matrix parts{{4.0, 2.0, 0.0}, {2.0, 4.0, 0.0}, {0.0, 0.0, 1.0}};
    PartialCholesky p(parts.diagonal(), 3, none);
    EXPECT_EQ(run(p, parts), 3);
    EXPECT_EQ(taken(p), (Labels{0, 2, 1}));
    for (const double bad : {0.0, -1.0, -0x1p80}) {
        PartialCholesky one(Values{bad, 1.0}, 2, two);
        EXPECT_EQ(one.next(), 1);
        EXPECT_TRUE(one.take(Values{0.0, 1.0}));
        EXPECT_EQ(one.next(), -1);
        EXPECT_EQ(one.stop(), Stop::kPivot);
    }
}

// The error of a diagonal entry is a limit for the pivot, not for the entry: here both entries are
// 1 and the second pivot is 3/4. The larger of the two limits counts, and it is one limit: it stops
// at the entry of the label as well as in its column.
TEST_F(ReducedFactorTest, APivotAgainstTheErrorOfItsEntry) {
    const Matrix m{{1.0, 0.5}, {0.5, 1.0}};
    for (const auto &[error, passes] : {std::pair{0.0, true},
                                        {0.74, true},
                                        {0.75, false},
                                        {0.9, false},
                                        {kInf, false},
                                        {kNaN, false},
                                        {std::nextafter(0.75, 0.0), true}}) {
        SCOPED_TRACE(error);
        PartialCholesky p(m.diagonal(), 2, Values{0.0, error});
        EXPECT_EQ(run(p, m), passes ? 2 : 1);
        EXPECT_EQ(taken(p), passes ? (Labels{0, 1}) : Labels{0});
        EXPECT_EQ(p.stop(), passes ? Stop::kNoCandidate : Stop::kPivot);
    }
    // The column says less than the entry did.
    PartialCholesky p(Values{1.0}, 1, Values{0.5});
    ASSERT_EQ(p.next(), 0);
    EXPECT_FALSE(p.take(Values{0.5}));
    EXPECT_THROW(PartialCholesky(Values{1.0, 1.0}, 2, Values{0.0}), std::invalid_argument);
}

// What the choice alone refuses, before a column is asked for.
TEST_F(ReducedFactorTest, TheLimitOfThePivotWhenALabelIsNamed) {
    // Label 1 has 6 as diagonal and 4 in its column, so label 0 is left with the pivot p beside
    // the diagonal entry 4 + p. The limit is that of 4 + 4 + p: 800 u and not 400 u.
    for (const double p : {640.0 * kU, 960.0 * kU}) {
        SCOPED_TRACE(p / kU);
        PartialCholesky two(Values{4.0 + p, 6.0}, 2);
        ASSERT_EQ(two.next(), 1);
        ASSERT_TRUE(two.take(Values{4.0, 4.0}));
        const bool passes = p > 800.0 * kU;
        EXPECT_EQ(two.next(), passes ? 0 : -1);
        EXPECT_EQ(two.stop(), passes ? Stop::kNotYet : Stop::kPivot);
    }
    // A pivot at the limit itself: the sum of the two entries is 1, so the limit is 100 u.
    for (const double p : {100.0 * kU, std::nextafter(100.0 * kU, 1.0)}) {
        PartialCholesky two(Values{1.0 - 100.0 * kU, p}, 2);
        ASSERT_EQ(two.next(), 0);
        ASSERT_TRUE(two.take(Values{1.0 - 100.0 * kU, 0.0}));
        EXPECT_EQ(two.next(), p > 100.0 * kU ? 1 : -1);
        EXPECT_EQ(two.stop(), p > 100.0 * kU ? Stop::kNotYet : Stop::kPivot);
    }
}

// What the column alone refuses: the diagonal given is large enough, the entry of the column in
// its place is not.
TEST_F(ReducedFactorTest, TheLimitOfThePivotWhenTheColumnIsThere) {
    for (const double p : {100.0 * kU, 101.0 * kU}) {
        SCOPED_TRACE(p / kU);
        PartialCholesky two(Values{1.0, 1.0}, 2);
        ASSERT_TRUE(two.take(Values{1.0, 0.0}));
        ASSERT_EQ(two.next(), 1);
        EXPECT_EQ(two.take(Values{0.0, p}), p > 100.0 * kU);
        EXPECT_EQ(taken(two), p > 100.0 * kU ? (Labels{0, 1}) : Labels{0});
    }
    // As the hundredth label it is one of a hundred: 101 u times the 99 before it, not 100 u.
    for (const double p : {9950.0 * kU, 10050.0 * kU}) {
        SCOPED_TRACE(p / kU);
        const std::size_t ones = 99;
        PartialCholesky many(Values(ones + 1, 1.0), static_cast<Index>(ones) + 1);
        for (std::size_t j = 0; j < ones; ++j) {
            ASSERT_EQ(many.next(), static_cast<Index>(j));
            Values column(ones + 1, 0.0);
            column[j] = 1.0;
            ASSERT_TRUE(many.take(column));
        }
        ASSERT_EQ(many.next(), static_cast<Index>(ones));
        Values column(ones + 1, 0.0);
        column[ones] = p;
        EXPECT_EQ(many.take(column), p > 9999.0 * kU);
    }
    // The entry of the column counts in the sum, not what is left of it: 4 and 4 + p with the
    // pivot p, so 800 u and not 400 u.
    for (const double p : {640.0 * kU, 960.0 * kU}) {
        SCOPED_TRACE(p / kU);
        PartialCholesky two(Values{5.0, 6.0}, 2);
        ASSERT_EQ(two.next(), 1);
        ASSERT_TRUE(two.take(Values{4.0, 4.0}));
        ASSERT_EQ(two.next(), 0);
        EXPECT_EQ(two.take(Values{4.0 + p, 4.0}), p > 800.0 * kU);
    }
}

TEST_F(ReducedFactorTest, TheLimitOfTheNumber) {
    const Matrix m{{1.0, 0.0, 0.0}, {0.0, 3.0, 0.0}, {0.0, 0.0, 2.0}};
    PartialCholesky p(m.diagonal(), 2);
    EXPECT_EQ(run(p, m), 2);
    EXPECT_EQ(taken(p), (Labels{1, 2}));
    EXPECT_EQ(p.stop(), Stop::kLimit);
    PartialCholesky none(m.diagonal(), 0);
    EXPECT_EQ(none.next(), -1);
    EXPECT_EQ(none.stop(), Stop::kLimit);
    // None is left that would pass: the limit has cost nothing.
    const Matrix rank_one{{1.0, 1.0}, {1.0, 1.0}};
    PartialCholesky exact(rank_one.diagonal(), 1);
    EXPECT_EQ(run(exact, rank_one), 1);
    EXPECT_EQ(exact.stop(), Stop::kPivot);
}

TEST_F(ReducedFactorTest, OfEqualPivotsTheFirst) {
    const Matrix m{{1.0, 0.0, 0.0}, {0.0, 2.0, 0.0}, {0.0, 0.0, 2.0}};
    PartialCholesky p(m.diagonal(), 3);
    (void)run(p, m);
    EXPECT_EQ(taken(p), (Labels{1, 2, 0}));
}

TEST_F(ReducedFactorTest, ADiagonalEntryThatIsNotFinite) {
    for (const double v : {kNaN, kInf, -kInf}) {
        for (const std::size_t k : {std::size_t{0}, std::size_t{1}, std::size_t{2}}) {
            SCOPED_TRACE(k);
            Matrix m{{3.0, 0.0, 0.0}, {0.0, 3.0, 0.0}, {0.0, 0.0, 3.0}};
            m(k, k) = v;
            PartialCholesky p(m.diagonal(), 3);
            EXPECT_EQ(run(p, m), 2);
            Labels others{0, 1, 2};
            others.erase(others.begin() + static_cast<std::ptrdiff_t>(k));
            EXPECT_EQ(taken(p), others);
            EXPECT_EQ(p.stop(), Stop::kNoCandidate);
        }
        PartialCholesky all(Values{v, v}, 2);
        EXPECT_EQ(all.next(), -1);
        EXPECT_EQ(all.stop(), Stop::kNoCandidate);
    }
}

// The column's own entry counts, not the one that was given as diagonal.
TEST_F(ReducedFactorTest, AnEntryThatReplacesTheDiagonal) {
    for (const double v : {kNaN, kInf, -kInf, 0.0, -2.0}) {
        SCOPED_TRACE(v);
        PartialCholesky p(Values{2.0, 9.0, 1.0}, 3);
        ASSERT_EQ(p.next(), 1);
        EXPECT_FALSE(p.take(Values{1.0, v, 1.0}));
        ASSERT_EQ(p.next(), 0); // the others as if it had not been there
        EXPECT_TRUE(p.take(Values{2.0, 5.0, 0.0}));
        ASSERT_EQ(p.next(), 2);
        EXPECT_TRUE(p.take(Values{0.0, 5.0, 1.0}));
        EXPECT_EQ(p.stop(), Stop::kNoCandidate);
        ReducedFactor f(3);
        f.start(p, Labels{0, 1, 2});
        EXPECT_EQ(labels(f), (Labels{0, 2}));
        EXPECT_EQ(f.entry(0, 0), std::sqrt(2.0));
        EXPECT_EQ(f.entry(0, 1), 0.0);
        EXPECT_EQ(f.entry(1, 1), 1.0);
    }
    PartialCholesky p(Values{8.0}, 1);
    ASSERT_TRUE(p.take(Values{4.0}));
    ReducedFactor f(1);
    f.start(p, Labels{0});
    EXPECT_EQ(f.entry(0, 0), 2.0);
}

// Label 1 is taken, and its column makes the pivot of label 0 not finite: the square of the entry
// is no double.
TEST_F(ReducedFactorTest, APivotThatBecomesNotFinite) {
    for (const double v : {1e200, -1e200}) {
        SCOPED_TRACE(v);
        PartialCholesky p(Values{2.0, 9.0, 1.0, 1.0}, 4);
        ASSERT_EQ(p.next(), 1);
        EXPECT_TRUE(p.take(Values{v, 9.0, 0.0, 0.0}));
        ASSERT_EQ(p.next(), 2);
        EXPECT_TRUE(p.take(Values{0.0, 0.0, 1.0, 0.0}));
        ASSERT_EQ(p.next(), 3);
        EXPECT_TRUE(p.take(Values{0.0, 0.0, 0.0, 1.0}));
        EXPECT_EQ(p.stop(), Stop::kNoCandidate);
        ReducedFactor f(4);
        f.start(p, Labels{0, 1, 2, 3});
        EXPECT_EQ(labels(f), (Labels{1, 2, 3}));
        for (Index j = 0; j < 3; ++j) {
            for (Index i = 0; i <= j; ++i) {
                EXPECT_EQ(f.entry(i, j), i < j ? 0.0 : j == 0 ? 3.0 : 1.0);
            }
        }
    }
}

// Label 1 has entries that are not finite with one or with all of the others: it is refused, and
// they go on as if it had not been there.
TEST_F(ReducedFactorTest, AColumnThatIsNotFinite) {
    for (const double v : {kNaN, kInf, -kInf}) {
        for (const std::size_t bad : {std::size_t{0}, std::size_t{2}, std::size_t{3}}) {
            SCOPED_TRACE(bad);
            PartialCholesky p(Values{5.0, 9.0, 4.0}, 3);
            ASSERT_EQ(p.next(), 1);
            Values column{bad == 3 ? v : 1.0, 9.0, bad == 3 ? v : 1.0};
            if (bad < 3) {
                column[bad] = v;
            }
            EXPECT_FALSE(p.take(column));
            ASSERT_EQ(p.next(), 0);
            // The refused one is not finite here either, which is no matter any more.
            EXPECT_TRUE(p.take(Values{4.0, v, 2.0}));
            ASSERT_EQ(p.next(), 2);
            EXPECT_TRUE(p.take(Values{v, v, 5.0})); // nor is one that is taken
            EXPECT_EQ(p.stop(), Stop::kNoCandidate);
            ReducedFactor f(3);
            f.start(p, Labels{0, 1, 2});
            EXPECT_EQ(labels(f), (Labels{0, 2}));
            EXPECT_EQ(f.entry(0, 0), 2.0);
            EXPECT_EQ(f.entry(0, 1), 1.0);
            EXPECT_EQ(f.entry(1, 1), 2.0);
        }
    }
}

// ---- the caller's floating-point mode ---------------------------------------------------------

#if defined(__x86_64__) || defined(_M_X64) || defined(__aarch64__)
TEST_F(ReducedFactorTest, TheModeOfTheCallerDoesNotMatter) {
    Draw draw(5);
    for (int c = 0; c < 50; ++c) {
        SCOPED_TRACE(c);
        const Matrix m = random_matrix(draw, 8, 8);
        const auto work = [&](Values &u) {
            PartialCholesky p(m.diagonal(), 8);
            (void)run(p, m);
            ReducedFactor f(8);
            f.start(p, label_order(8));
            (void)f.remove(2);
            f.solve(u);
            Labels order = labels(f);
            order.push_back(p.taken()[2]);
            (void)f.append(order.back(), m.of(order).column(7, 8));
            return f;
        };
        Values before(7, 1.0);
        const ReducedFactor f = work(before);
        for (const unsigned mode : {0x8040U, 0x4000U, 0x2000U, 0x6000U}) {
            const unsigned saved = _mm_getcsr();
            _mm_setcsr(saved | mode);
            Values u(7, 1.0);
            const ReducedFactor g = work(u);
            _mm_setcsr(saved);
            expect_same(f, g);
            ASSERT_EQ(u, before);
        }
    }
}
#endif

} // namespace
