// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The Cholesky factor of the reduced Hessian through its changes, against the matrix it stands for
// (summed exactly) and against the factor started anew.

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

// Label by label, in this order.
ReducedFactor made(const Matrix &m, const Labels &order) {
    const Matrix here = m.of(order);
    ReducedFactor f(static_cast<Index>(order.size()));
    for (std::size_t j = 0; j < order.size(); ++j) {
        EXPECT_TRUE(f.append(order[j], here.column(j, j + 1)));
    }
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

TEST_F(ReducedFactorTest, WithoutALabel) {
    ReducedFactor f(0);
    EXPECT_TRUE(f.stands() && f.full());
    EXPECT_EQ(f.size(), 0);
    EXPECT_EQ(f.position(0), -1);
    Values none;
    f.solve(none);
    f.lose();
    EXPECT_FALSE(f.stands());
    f.clear();
    EXPECT_TRUE(f.stands());
}

// A diagonal M of 4s has R = 2 I. Room for the packed triangle grows in steps of labels:
// 65, 130, 195, 260, 325, 390, 455, 520, 586, 660 and 700 at the labels 1, 66, 131, 196, 261,
// 326, 391, 456, 521, 587 and 661, never beyond the bound, and packed(700) = 245350 at the end.
TEST_F(ReducedFactorTest, TheRoomOfTheTriangleGrowsInStepsOfLabels) {
    constexpr Index kCapacity = 700;
    constexpr std::size_t kEnd = 245350; // packed(700)
    ReducedFactor f(kCapacity);
    std::vector<std::size_t> grown;
    for (Index k = 1; k <= kCapacity; ++k) {
        const std::size_t before = f.room();
        Values column(static_cast<std::size_t>(k), 0.0);
        column.back() = 4.0;
        ASSERT_TRUE(f.append(k - 1, column));
        const Index labels = std::min(kCapacity, k + std::max(Index{64}, k / 8));
        const std::size_t limit =
            static_cast<std::size_t>(labels) * static_cast<std::size_t>(labels + 1) / 2;
        EXPECT_LE(f.room(), limit) << k;
        if (f.room() != before) {
            EXPECT_EQ(f.room(), limit) << k;
            grown.push_back(f.room());
        }
    }
    EXPECT_EQ(grown, (std::vector<std::size_t>{2145, 8515, 19110, 33930, 52975, 76245, 103740,
                                               135460, 171991, 218130, kEnd}));
    EXPECT_EQ(f.room(), kEnd);
    ASSERT_EQ(f.size(), kCapacity);
    for (Index j = 0; j < kCapacity; ++j) {
        for (Index i = 0; i <= j; ++i) {
            EXPECT_EQ(f.entry(i, j), i == j ? 2.0 : 0.0) << i << ' ' << j;
        }
    }
}

// A start needs none of the numbers before it: where the room is too small it is given back first,
// and the new one is exact.
TEST_F(ReducedFactorTest, TheRoomOfAStartIsExact) {
    ReducedFactor grown(100);
    for (Index k = 1; k <= 66; ++k) {
        Values column(static_cast<std::size_t>(k), 0.0);
        column.back() = 4.0;
        ASSERT_TRUE(grown.append(k - 1, column));
    }
    ASSERT_EQ(grown.size(), 66);
    EXPECT_EQ(grown.room(), 5050); // packed(100)

    const auto start_over = [&](ReducedFactor &f, std::size_t n) {
        Matrix m(n);
        for (std::size_t j = 0; j < n; ++j) {
            m(j, j) = 4.0;
        }
        PartialCholesky p(m.diagonal(), static_cast<Index>(n));
        EXPECT_EQ(run(p, m), static_cast<int>(n));
        f.start(p, label_order(n));
    };
    ReducedFactor f(200);
    start_over(f, 10);
    EXPECT_EQ(f.room(), 55); // packed(10)
    start_over(f, 12);
    EXPECT_EQ(f.room(), 78); // packed(12), not the doubled 110
    start_over(f, 5);
    EXPECT_EQ(f.room(), 78); // kept

    const auto start_whole_over = [&](ReducedFactor &f, std::size_t n) {
        Values r(n * n, 0.0);
        Values d(n, 4.0);
        for (std::size_t j = 0; j < n; ++j) {
            r[j + j * n] = 2.0;
        }
        ASSERT_TRUE(f.start_whole(r, d, label_order(n)));
    };
    ReducedFactor whole(200);
    start_whole_over(whole, 10);
    EXPECT_EQ(whole.room(), 55); // packed(10)
    start_whole_over(whole, 12);
    EXPECT_EQ(whole.room(), 78); // packed(12), not the doubled 110
    start_whole_over(whole, 5);
    EXPECT_EQ(whole.room(), 78); // kept
}

// Dense numbers survive a start onto storage that is larger and onto storage that is smaller.
TEST_F(ReducedFactorTest, TheEntriesOfAStartOnOtherStorage) {
    Draw draw(7);
    const auto dense = [&](std::size_t n) {
        Matrix m = random_matrix(draw, n, n);
        double largest = 0.0;
        for (std::size_t j = 0; j < n; ++j) {
            largest = std::max(largest, m(j, j));
        }
        for (std::size_t j = 0; j < n; ++j) {
            m(j, j) += largest;
        }
        return m;
    };
    constexpr std::size_t kSmall = 12;
    constexpr std::size_t kLarge = 40;
    const Matrix m40 = dense(kLarge);
    const Matrix m12 = dense(kSmall);
    const Labels l40 = label_order(kLarge);
    Labels l12(kSmall);
    for (std::size_t j = 0; j < kSmall; ++j) {
        l12[j] = static_cast<Index>(100 + j);
    }
    const auto start_from = [&](ReducedFactor &f, const Matrix &m, const Labels &label) {
        PartialCholesky p(m.diagonal(), static_cast<Index>(m.n));
        EXPECT_EQ(run(p, m), static_cast<int>(m.n));
        f.start(p, label);
        ASSERT_TRUE(f.stands());
    };
    // R has 2 on the diagonal and i + 1 beside it in the row i: (2 1 1 ...; 0 2 2 ...; 0 0 2 3
    // ...).
    const auto whole_from = [&](ReducedFactor &f, std::size_t n, const Labels &label) {
        Values r(n * n, 0.0);
        Values d(n, 0.0);
        for (std::size_t j = 0; j < n; ++j) {
            double sum = 0.0;
            for (std::size_t i = 0; i <= j; ++i) {
                const double value = i == j ? 2.0 : static_cast<double>(i) + 1.0;
                r[i + j * n] = value;
                sum += value * value;
            }
            d[j] = sum;
        }
        ASSERT_TRUE(f.start_whole(r, d, label));
    };
    ReducedFactor held_large(static_cast<Index>(kLarge));
    start_from(held_large, m40, l40);
    start_from(held_large, m12, l12);
    ReducedFactor fresh12(static_cast<Index>(kSmall));
    start_from(fresh12, m12, l12);
    expect_same(fresh12, held_large);

    ReducedFactor held_small(static_cast<Index>(kLarge));
    start_from(held_small, m12, l12);
    start_from(held_small, m40, l40);
    ReducedFactor fresh40(static_cast<Index>(kLarge));
    start_from(fresh40, m40, l40);
    expect_same(fresh40, held_small);

    ReducedFactor whole_large(static_cast<Index>(kLarge));
    whole_from(whole_large, kLarge, l40);
    whole_from(whole_large, kSmall, l12);
    ReducedFactor whole_fresh12(static_cast<Index>(kSmall));
    whole_from(whole_fresh12, kSmall, l12);
    expect_same(whole_fresh12, whole_large);

    ReducedFactor whole_small(static_cast<Index>(kLarge));
    whole_from(whole_small, kSmall, l12);
    whole_from(whole_small, kLarge, l40);
    ReducedFactor whole_fresh40(static_cast<Index>(kLarge));
    whole_from(whole_fresh40, kLarge, l40);
    expect_same(whole_fresh40, whole_small);
}

// Label by label it is the factor that start() gives for the same order, bit by bit. So it is on
// the storage of the factors before, which are left in whatever state.
TEST_F(ReducedFactorTest, AppendGivesTheFactorOfTheStart) {
    Draw draw(1);
    ReducedFactor restarted(0);
    for (int c = 0; c < 200; ++c) {
        SCOPED_TRACE(c);
        const std::size_t n = at(1 + draw.below(12));
        const Matrix m = random_matrix(draw, n, n);
        PartialCholesky p(m.diagonal(), static_cast<Index>(n));
        (void)run(p, m);
        const Labels order = taken(p);
        ASSERT_EQ(order.size(), n);
        ReducedFactor f(static_cast<Index>(n));
        f.start(p, label_order(n));
        ASSERT_LE(defect(f, m), 4.0 * static_cast<double>(n) * kU);
        const Matrix here = m.of(order);
        restarted.restart(static_cast<Index>(n));
        ASSERT_TRUE(restarted.stands());
        ASSERT_EQ(restarted.size(), 0);
        for (std::size_t j = 0; j < n; ++j) {
            ASSERT_TRUE(restarted.append(order[j], here.column(j, j + 1)));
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

// As the `order`-th label beside others that have nothing to do with it but the first: 1 + e with
// the pivot e, in the unit of the label. By itself, and by the choice of a start where the unit
// lets it come last.
bool joins(std::size_t order, double e, double unit) {
    Matrix m(order);
    for (std::size_t j = 0; j + 1 < order; ++j) {
        m(j, j) = 4.0;
    }
    m(0, order - 1) = m(order - 1, 0) = 2.0 * unit;
    m(order - 1, order - 1) = (1.0 + e) * unit * unit;
    Labels others = label_order(order);
    others.pop_back();
    ReducedFactor f(static_cast<Index>(order));
    for (std::size_t j = 0; j + 1 < order; ++j) {
        EXPECT_TRUE(f.append(static_cast<Index>(j), m.column(j, j + 1)));
    }
    const ReducedFactor before = f;
    const bool joined = f.append(static_cast<Index>(order) - 1, m.column(order - 1, order));
    if (unit <= 1.0) {
        PartialCholesky p(m.diagonal(), static_cast<Index>(order));
        (void)run(p, m);
        EXPECT_EQ(taken(p), joined ? label_order(order) : others);
        EXPECT_EQ(p.stop(), joined ? Stop::kNoCandidate : Stop::kPivot);
    }
    if (!joined) { // nothing has changed
        EXPECT_FALSE(f.updated());
        expect_same(f, before);
        EXPECT_EQ(labels(f), others);
        Values b(others.size(), 1.0);
        Values c = b;
        f.solve(b);
        before.solve(c);
        EXPECT_EQ(b, c);
    }
    return joined;
}

// The limit is max(100, k + 1) u times the label's own entry, for the k-th label. Doubles above 1
// are 2 u apart.
TEST_F(ReducedFactorTest, TheLimitOfAPivot) {
    for (const double unit : {1.0, 0x1p30, 0x1p-30, 0x1p400, 0x1p-400}) {
        SCOPED_TRACE(unit);
        for (const std::size_t order : {2, 3, 99}) {
            SCOPED_TRACE(order);
            EXPECT_FALSE(joins(order, 100.0 * kU, unit));
            EXPECT_TRUE(joins(order, 102.0 * kU, unit));
        }
        EXPECT_TRUE(joins(100, 102.0 * kU, unit));
        EXPECT_FALSE(joins(101, 102.0 * kU, unit));
        EXPECT_FALSE(joins(200, 200.0 * kU, unit));
        EXPECT_TRUE(joins(200, 202.0 * kU, unit));
    }
    // Alone a label needs an entry > 0, however small.
    for (const double first : {0.0, -1.0, kNaN, kInf, 0x1p-1000}) {
        SCOPED_TRACE(first);
        PartialCholesky one(Values{first}, 1);
        EXPECT_EQ(one.next(), first == 0x1p-1000 ? 0 : -1);
        ReducedFactor f(1);
        EXPECT_EQ(f.append(0, Values{first}), first == 0x1p-1000);
        EXPECT_TRUE(f.stands());
        EXPECT_EQ(f.size(), first == 0x1p-1000 ? 1 : 0);
    }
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

// Growth of the triangle keeps every entry of a dense matrix, bit for bit, against a fresh factor.
TEST_F(ReducedFactorTest, GrowthKeepsTheNumbersOfADenseFactor) {
    constexpr std::size_t n = 150;
    Draw draw(6);
    Matrix m = random_matrix(draw, n, n);
    double largest = 0.0;
    for (std::size_t j = 0; j < n; ++j) {
        largest = std::max(largest, m(j, j));
    }
    for (std::size_t j = 0; j < n; ++j) {
        m(j, j) += largest;
    }
    PartialCholesky whole(m.diagonal(), static_cast<Index>(n));
    (void)run(whole, m);
    const Labels order = taken(whole);
    ASSERT_EQ(order.size(), n);
    const Matrix here = m.of(order);
    ReducedFactor grown(static_cast<Index>(n));
    const std::array<std::size_t, 7> checks{65, 66, 67, 130, 131, 132, 150};
    for (std::size_t j = 0; j < n; ++j) {
        ASSERT_TRUE(grown.append(order[j], here.column(j, j + 1)));
        const std::size_t count = j + 1;
        if (std::find(checks.begin(), checks.end(), count) == checks.end()) {
            continue;
        }
        SCOPED_TRACE(count);
        ASSERT_EQ(grown.size(), static_cast<Index>(count));
        PartialCholesky p(m.diagonal(), static_cast<Index>(count));
        (void)run(p, m);
        ASSERT_EQ(taken(p).size(), count);
        ReducedFactor fresh(static_cast<Index>(n));
        fresh.start(p, label_order(n));
        expect_same(fresh, grown);
    }
    ASSERT_TRUE(grown.remove(75));
    EXPECT_LE(defect(grown, m), 40.0 * static_cast<double>(n) * kU);

    const std::size_t k = 60;
    const Index gone = grown.labels()[k];
    Values of_all(n);
    for (std::size_t j = 0; j < n; ++j) {
        of_all[j] = static_cast<double>(j % 3) - 1.0;
    }
    of_all[at(gone)] = 2.0;
    Values entry;
    for (const Index l : grown.labels()) {
        entry.push_back(of_all[at(l)]);
    }
    const Matrix changed = after_entering(m, at(gone), of_all);
    ASSERT_TRUE(grown.enter_basis(static_cast<Index>(k), entry));
    EXPECT_LE(defect(grown, changed), 100.0 * static_cast<double>(n) * kU);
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

// An exchange that works on the entries is marked apart from one that only changes labels.
TEST_F(ReducedFactorTest, ATurnedFactorIsMarkedOnlyByAChangeOfEntries) {
    const Matrix m{{4.0, 2.0, -6.0}, {2.0, 17.0, 17.0}, {-6.0, 17.0, 83.0}};
    PartialCholesky p(m.diagonal(), 3);
    EXPECT_EQ(run(p, m), 3);
    ReducedFactor f(3);
    f.start(p, label_order(3));
    EXPECT_FALSE(f.turned());

    // Zeros change no column of Z: updated, not turned.
    ReducedFactor zeros = made(m, {0, 1, 2});
    EXPECT_TRUE(zeros.enter_from_outside(Values{0.0, -0.0, 0.0}));
    EXPECT_TRUE(zeros.updated());
    EXPECT_FALSE(zeros.turned());

    // Two labels: the exchange works on the entries.
    ReducedFactor two = made(Matrix{{9.0, 9.0}, {9.0, 25.0}}, {0, 1});
    ASSERT_TRUE(two.enter_basis(0, Values{1.0, 2.0}));
    EXPECT_TRUE(two.updated());
    EXPECT_TRUE(two.turned());

    // One label: there are no entries left for an exchange to change.
    ReducedFactor one(1);
    ASSERT_TRUE(one.append(0, Values{4.0}));
    EXPECT_TRUE(one.enter_basis(0, Values{1.0}));
    EXPECT_FALSE(one.turned());
}

// The carried label is appended while the old basis stands, enters the basis and is taken out
// again: the factor is that of M - v m' - m v' + mu v v' formed anew, v_j = entry_j / entry_k.
TEST_F(ReducedFactorTest, TheLastLabelLeavesTheFactorAfterTheExchange) {
    struct Case {
        Matrix m;
        Values entry;
    };
    const std::vector<Case> cases{
        {Matrix{{4.0, 1.0, 0.5}, {1.0, 3.0, 0.2}, {0.5, 0.2, 2.5}}, Values{1.25, -0.75, 0.5}},
        {Matrix{{5.0, 0.0, 0.5, 0.0},
                {0.0, 4.0, 1.0, 0.5},
                {0.5, 1.0, 6.0, 0.5},
                {0.0, 0.5, 0.5, 3.0}},
         Values{0.5, -1.25, 0.75, 1.5}},
        {Matrix{{9.0, 3.0, 0.0, 1.0},
                {3.0, 5.0, 1.0, 0.0},
                {0.0, 1.0, 4.0, 1.0},
                {1.0, 0.0, 1.0, 7.0}},
         Values{-0.75, 0.5, 1.25, -0.5}},
    };
    for (std::size_t c = 0; c < cases.size(); ++c) {
        SCOPED_TRACE(c);
        const Matrix &m = cases[c].m;
        const Values &entry = cases[c].entry;
        const std::size_t q = m.n - 1;
        const Labels order = label_order(m.n);
        ReducedFactor f(static_cast<Index>(m.n));
        for (std::size_t j = 0; j < m.n; ++j) {
            ASSERT_TRUE(f.append(order[j], m.column(j, j + 1)));
        }
        ASSERT_TRUE(f.enter_basis(static_cast<Index>(q), entry));
        const Labels left_order(order.begin(), order.end() - 1);
        EXPECT_EQ(labels(f), left_order);
        const ReducedFactor fresh = made(after_entering(m, q, entry), left_order);
        for (Index j = 0; j < f.size(); ++j) {
            for (Index i = 0; i <= j; ++i) {
                const double got = f.entry(i, j);
                const double want = fresh.entry(i, j);
                EXPECT_LE(std::abs(got - want), 1e-12 * std::max(std::abs(got), std::abs(want)))
                    << i << ' ' << j;
            }
        }
    }
}

// Its pivot fails the test: the last label does not join, and the factor is unchanged.
TEST_F(ReducedFactorTest, AnAppendOfTheLastLabelCanRefuse) {
    const Matrix m{{1.0, 0.0, 1.0}, {0.0, 1.0, 1.0}, {1.0, 1.0, 2.0}};
    ReducedFactor f(3);
    ASSERT_TRUE(f.append(0, m.column(0, 1)));
    ASSERT_TRUE(f.append(1, m.column(1, 2)));
    const ReducedFactor before = f;
    EXPECT_FALSE(f.append(2, m.column(2, 3)));
    expect_same(f, before);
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

// The exchange and the first half of a solve take several columns at once where there are enough,
// and the others one by one. Orders and positions around the width, against the matrix of the new
// columns.
TEST_F(ReducedFactorTest, ExchangesAndSolvesInBlocksOfColumnsAgainstTheMatrix) {
    Draw draw(11);
    double worst = 0.0;
    double residual = 0.0;
    for (const std::size_t n : std::array<std::size_t, 7>{23, 24, 25, 32, 33, 41, 50}) {
        const Matrix start = random_matrix(draw, n, n);
        const ReducedFactor first = made(start, label_order(n));
        for (std::size_t k = 0; k < n; ++k) {
            SCOPED_TRACE(testing::Message() << n << ' ' << k);
            Values of_all(n);
            for (double &v : of_all) {
                v = static_cast<double>(draw.below(5) - 2);
            }
            of_all[k] = draw.below(2) == 0 ? 2.0 : -1.0;
            Values size = start.diagonal();
            for (std::size_t j = 0; j < n; ++j) {
                const double t = of_all[j] / of_all[k];
                size[j] += t * t * size[k];
            }
            const Matrix m = after_entering(start, k, of_all);
            ReducedFactor f = first;
            ASSERT_TRUE(f.enter_basis(static_cast<Index>(k), of_all));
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
            }
            // A right side with zeros at both ends and here and there: M u = b.
            Values b(here.size(), 0.0);
            for (std::size_t i = k % 3; i + k % 2 < b.size(); ++i) {
                b[i] = draw.below(8) == 0 ? 0.0 : static_cast<double>(draw.below(9) - 4);
            }
            Values u = b;
            f.solve(u);
            double weight = 0.0;
            for (std::size_t j = 0; j < here.size(); ++j) {
                weight += std::sqrt(size[at(here[j])]) * std::abs(u[j]);
            }
            for (std::size_t i = 0; i < here.size(); ++i) {
                double sum = -b[i];
                for (std::size_t j = 0; j < here.size(); ++j) {
                    sum += m(at(here[i]), at(here[j])) * u[j];
                }
                if (weight > 0.0) {
                    residual =
                        std::max(residual, std::abs(sum) / (std::sqrt(size[at(here[i])]) * weight));
                }
            }
        }
    }
    EXPECT_LT(worst, 100.0 * kU);
    EXPECT_LT(residual, 100.0 * kU);
}

// A column that is lost loses the factor, wherever it stands among those taken at once.
TEST_F(ReducedFactorTest, ALostColumnAmongThoseTakenAtOnce) {
    constexpr std::size_t n = 40;
    Matrix identity(n);
    for (std::size_t i = 0; i < n; ++i) {
        identity(i, i) = 1.0;
    }
    const ReducedFactor first = made(identity, label_order(n));
    for (const std::size_t k : std::array<std::size_t, 3>{0, 19, n - 1}) {
        for (std::size_t j = 0; j < n; ++j) {
            if (j == k) {
                continue;
            }
            SCOPED_TRACE(testing::Message() << k << ' ' << j);
            // entry_j / entry_k overflows.
            Values entry(n, 0.0);
            entry[k] = 0x1p-600;
            entry[j] = 0x1p600;
            ReducedFactor f = first;
            EXPECT_FALSE(f.enter_basis(static_cast<Index>(k), entry));
            EXPECT_FALSE(f.stands());
        }
    }
}

// What ends the mark of an update, and what does not.
TEST_F(ReducedFactorTest, AnUpdatedFactorIsMarkedUntilItIsStartedAnew) {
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
// stay right, and start() is the way back.
TEST_F(ReducedFactorTest, AnUpdateThatFailsLosesTheFactor) {
    const Matrix m{{4.0, 2.0, -6.0}, {2.0, 17.0, 17.0}, {-6.0, 17.0, 83.0}};
    const double most = std::numeric_limits<double>::max();
    for (const Values &entry : {Values{1.0, most, 0.0}, Values{0.0, 1.0, 1.0},
                                Values{0.0, 0.0, 0.0}, Values{1.0, kNaN, 0.0}}) {
        ReducedFactor f = made(m, {0, 1, 2});
        EXPECT_FALSE(f.enter_basis(0, entry));
        EXPECT_EQ(labels(f), (Labels{1, 2}));
        EXPECT_FALSE(f.updated());
        const Matrix left = m.of({1, 2});
        PartialCholesky p(left.diagonal(), 2);
        (void)run(p, left);
        f.start(p, Labels{1, 2});
        EXPECT_TRUE(f.stands());
        EXPECT_EQ(f.size(), 2);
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

// The same in every column of those taken at once. The first exchange leaves 0.6 * most in one row
// of two columns; the second turns that row, by 45 degrees, with one of 0.95 * most above it.
TEST_F(ReducedFactorTest, AnEntryThatOverflowsAmongThoseTakenAtOnce) {
    constexpr std::size_t n = 34;
    const double most = std::numeric_limits<double>::max();
    Matrix identity(n);
    for (std::size_t i = 0; i < n; ++i) {
        identity(i, i) = 1.0;
    }
    const ReducedFactor first = made(identity, label_order(n));
    for (std::size_t j = 3; j < n; ++j) {
        SCOPED_TRACE(j);
        Values entry(n, 0.0);
        entry[0] = 1.0;
        entry[2] = entry[j] = -0.6 * most;
        ReducedFactor f = first;
        ASSERT_TRUE(f.enter_basis(0, entry));
        Values next(n - 1, 0.0);
        next[0] = 1.0;
        next[1] = -0.6 * most;
        ReducedFactor alone = f;
        ASSERT_TRUE(alone.enter_basis(0, next));
        next[j - 1] = -0.95 * most;
        EXPECT_FALSE(f.enter_basis(0, next));
        EXPECT_FALSE(f.stands());
    }
}

// A label from elsewhere enters the basis: where no column changes the factor stays, and where one
// does, however little, it is lost.
TEST_F(ReducedFactorTest, ALabelFromOutsideEntersTheBasis) {
    const Matrix m{{4.0, 2.0, -6.0}, {2.0, 17.0, 17.0}, {-6.0, 17.0, 83.0}};
    const ReducedFactor before = made(m, {0, 1, 2});
    ReducedFactor f = before;
    EXPECT_TRUE(f.enter_from_outside(Values{0.0, -0.0, 0.0}));
    EXPECT_TRUE(f.updated());
    expect_same(f, before);
    for (const double v : {0x1p-1074, -1.0, kNaN}) {
        for (std::size_t j = 0; j < 3; ++j) {
            f = before;
            Values entry(3, 0.0);
            entry[j] = v;
            EXPECT_FALSE(f.enter_from_outside(entry));
            EXPECT_FALSE(f.stands() || f.updated());
            EXPECT_EQ(labels(f), (Labels{0, 1, 2}));
        }
    }
    f = before;
    EXPECT_THROW(f.enter_from_outside(Values(2, 0.0)), std::invalid_argument);
    expect_same(f, before);
    EXPECT_FALSE(f.updated());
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

// R = (1 1 1.5e308; 0 1 1.5e308; 0 0 1). Removing its first label rotates rows 0 and 1 by
// c = s = 1/sqrt(2): the last column becomes 1.5e308 * sqrt(2), which overflows. The factor is
// lost.
TEST_F(ReducedFactorTest, RemoveThatOverflowsLosesTheFactor) {
    const double large = 1.5e308;
    const Values r{1.0, 0.0, 0.0, 1.0, 1.0, 0.0, large, large, 1.0};
    ReducedFactor f(3);
    ASSERT_TRUE(f.start_whole(r, Values{1.0, 1.0, 1.0}, Labels{0, 1, 2}));
    EXPECT_FALSE(f.remove(0));
    EXPECT_FALSE(f.stands());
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

// Against the unspecialized loops, the solve leaves out products with zeros of b and gives the
// same numbers, but for the sign of a zero.
TEST_F(ReducedFactorTest, SolvePassesOverZeros) {
    Draw draw(8);
    constexpr std::size_t n = 40;
    Matrix m = random_matrix(draw, n, n);
    double largest = 0.0;
    for (std::size_t j = 0; j < n; ++j) {
        largest = std::max(largest, m(j, j));
    }
    for (std::size_t j = 0; j < n; ++j) {
        m(j, j) += largest;
    }
    const Labels order = label_order(n);
    ReducedFactor f = made(m, order);
    ASSERT_TRUE(f.stands());

    const auto plain = [&](const Values &rhs) {
        Values u = rhs;
        for (std::size_t j = 0; j < n; ++j) {
            double s = u[j];
            for (std::size_t t = 0; t < j; ++t) {
                s = s - f.entry(static_cast<Index>(t), static_cast<Index>(j)) * u[t];
            }
            u[j] = s / f.entry(static_cast<Index>(j), static_cast<Index>(j));
        }
        for (std::size_t j = n; j-- > 0;) {
            const double uj = u[j] / f.entry(static_cast<Index>(j), static_cast<Index>(j));
            u[j] = uj;
            for (std::size_t t = 0; t < j; ++t) {
                u[t] = u[t] - f.entry(static_cast<Index>(t), static_cast<Index>(j)) * uj;
            }
        }
        return u;
    };

    Values dense_first(n, 0.0);
    for (std::size_t i = 20; i < n; ++i) {
        dense_first[i] = static_cast<double>(i) + 1.0;
    }
    Values dense_sparse(n);
    for (std::size_t i = 0; i < n; ++i) {
        dense_sparse[i] = i % 5 == 2 ? 0.0 : static_cast<double>(i % 7) + 1.0;
    }
    Values e0(n, 0.0);
    Values e17(n, 0.0);
    Values e39(n, 0.0);
    e0[0] = 1.0;
    e17[17] = 1.0;
    e39[39] = 1.0;
    const std::vector<Values> sides{Values(n, 0.0), e0, e17, e39, dense_first, dense_sparse};
    for (const Values &rhs : sides) {
        const Values want = plain(rhs);
        Values got = rhs;
        f.solve(got);
        for (std::size_t i = 0; i < n; ++i) {
            EXPECT_EQ(got[i], want[i]) << i;
        }
    }

    // 4 I has R = 2 I. A zero right side stays zero; a NaN or an infinity is not skipped.
    Matrix four(3);
    for (std::size_t i = 0; i < 3; ++i) {
        four(i, i) = 4.0;
    }
    const ReducedFactor scaled = made(four, {0, 1, 2});
    Values zero(3, 0.0);
    scaled.solve(zero);
    EXPECT_EQ(zero, (Values{0.0, 0.0, 0.0}));
    for (const double v : {kNaN, kInf}) {
        Values b{0.0, v, 0.0};
        scaled.solve(b);
        EXPECT_TRUE(std::isnan(b[0])) << v;
        EXPECT_TRUE(std::isnan(b[1])) << v;
        EXPECT_TRUE(std::isnan(b[2])) << v;
    }
}

// ---- a factor that is lost --------------------------------------------------------------------

TEST_F(ReducedFactorTest, ALabelWhosePivotFailsDoesNotJoin) {
    for (const double last : {1.0, 0.5, -1.0, kNaN, kInf, -kInf}) { // pivots 0, < 0 or not finite
        SCOPED_TRACE(last);
        ReducedFactor f(3);
        ASSERT_TRUE(f.append(7, Values{1.0}));
        EXPECT_FALSE(f.append(4, Values{1.0, last}));
        EXPECT_TRUE(f.stands());
        EXPECT_EQ(labels(f), Labels{7});
        ASSERT_TRUE(f.append(9, Values{0.0, 4.0})); // the others go on
        EXPECT_EQ(labels(f), (Labels{7, 9}));
        EXPECT_EQ(f.entry(0, 0), 1.0);
        EXPECT_EQ(f.entry(0, 1), 0.0);
        EXPECT_EQ(f.entry(1, 1), 2.0);
    }
    for (const double bad : {kNaN, kInf}) { // beside the diagonal
        ReducedFactor f(2);
        ASSERT_TRUE(f.append(0, Values{1.0}));
        EXPECT_FALSE(f.append(1, Values{bad, 1.0}));
        EXPECT_EQ(labels(f), Labels{0});
    }
}

TEST_F(ReducedFactorTest, WithoutTheFactorTheLabelsGoOn) {
    ReducedFactor f(3);
    ASSERT_TRUE(f.append(0, Values{1.0}));
    ASSERT_TRUE(f.append(1, Values{0.0, 1.0}));
    f.lose();
    EXPECT_FALSE(f.stands());
    EXPECT_FALSE(f.append(2, Values{0.0, 0.0, 1.0})); // but none joins
    EXPECT_EQ(labels(f), (Labels{0, 1}));
    Values b(2);
    EXPECT_THROW(f.solve(b), std::invalid_argument);
    EXPECT_THROW((void)f.entry(0, 0), std::invalid_argument);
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

// The whole factor is taken over only if every upper entry is finite and every pivot passes its
// test; a refusal leaves what was there.
TEST_F(ReducedFactorTest, StartWholeRefusesWhatFailsTheTests) {
    const Matrix m{{4.0, 2.0}, {2.0, 10.0}}; // R = (2, 1; 0, 3)
    ReducedFactor f = made(m, {0, 1});
    const ReducedFactor before = f;
    const Values d{4.0, 10.0};
    const Values good{2.0, 0.0, 1.0, 3.0};
    const Labels l01{0, 1};
    ReducedFactor taken(2);
    ASSERT_TRUE(taken.start_whole(good, d, l01));
    EXPECT_EQ(labels(taken), l01);
    EXPECT_EQ(taken.entry(0, 0), 2.0);
    EXPECT_EQ(taken.entry(0, 1), 1.0);
    EXPECT_EQ(taken.entry(1, 1), 3.0);

    // A pivot below its limit: 0, and a tiny positive one beside a diagonal entry of 1.
    EXPECT_FALSE(f.start_whole(Values{0.0}, Values{1.0}, Labels{0}));
    EXPECT_FALSE(f.start_whole(Values{1e-8}, Values{1.0}, Labels{0}));
    EXPECT_FALSE(f.start_whole(Values{2.0, 0.0, 1.0, 1e-8}, d, l01));
    // A NaN and an infinity above the diagonal.
    for (const double bad : {kNaN, kInf, -kInf}) {
        EXPECT_FALSE(f.start_whole(Values{2.0, 0.0, bad, 3.0}, d, l01));
        EXPECT_FALSE(f.start_whole(Values{2.0, 0.0, 1.0, bad}, d, l01));
    }
    expect_same(f, before);

    EXPECT_THROW((void)f.start_whole(good, d, Labels{1, 0}), std::invalid_argument);
    EXPECT_THROW((void)f.start_whole(good, d, Labels{0, 0}), std::invalid_argument);
    EXPECT_THROW((void)f.start_whole(Values{2.0, 0.0, 1.0}, d, l01), std::invalid_argument);
    EXPECT_THROW((void)f.start_whole(good, Values{4.0}, l01), std::invalid_argument);
    ReducedFactor little(1);
    EXPECT_THROW((void)little.start_whole(good, d, l01), std::invalid_argument);
    expect_same(f, before);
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
        // No label taken later has a larger part of its entry left at the time.
        for (Index j = 0; j < f.size(); ++j) {
            const auto own = [&](Index k) {
                return m(at(f.labels()[at(k)]), at(f.labels()[at(k)]));
            };
            double left = 0.0;
            for (Index t = j; t >= 0; --t) {
                left += f.entry(t, j) * f.entry(t, j);
                ASSERT_LE(left / own(j), f.entry(t, t) * f.entry(t, t) / own(t) * (1.0 + 1e-9))
                    << t << ' ' << j;
            }
        }
    }
    EXPECT_GT(singular, 100);
}

// A pivot does not depend on how large the other entries are.
TEST_F(ReducedFactorTest, APivotAgainstItsOwnDiagonalEntry) {
    const Matrix units{{1.0, 0.0}, {0.0, 0x1p60}};
    PartialCholesky two(units.diagonal(), 2);
    EXPECT_EQ(run(two, units), 2);
    EXPECT_EQ(taken(two), (Labels{1, 0}));
    PartialCholesky in_order(units.diagonal(), 2, {}, PartialCholesky::EqualParts::kFirst);
    EXPECT_EQ(run(in_order, units), 2);
    EXPECT_EQ(taken(in_order), (Labels{0, 1}));
    // Of equal parts the largest pivot comes first, and then the largest part: 3 of 4 is less than
    // all of 1.
    const Matrix parts{{4.0, 2.0, 0.0}, {2.0, 4.0, 0.0}, {0.0, 0.0, 1.0}};
    PartialCholesky largest(parts.diagonal(), 3);
    EXPECT_EQ(run(largest, parts), 3);
    EXPECT_EQ(taken(largest), (Labels{0, 2, 1}));
    // After label 0 the largest pivot left is 2^-48 of 1, which fails. It does not end the choice:
    // label 2 has all of its entry left.
    const Matrix hidden{{4.0, 2.0, 0.0}, {2.0, 1.0 + 0x1p-48, 0.0}, {0.0, 0.0, 0x1p-52}};
    PartialCholesky p(hidden.diagonal(), 3);
    EXPECT_EQ(run(p, hidden), 2);
    EXPECT_EQ(taken(p), (Labels{0, 2}));
    EXPECT_EQ(p.stop(), Stop::kPivot);
    for (const double bad : {0.0, -1.0, -0x1p80}) {
        PartialCholesky one(Values{bad, 1.0}, 2);
        EXPECT_EQ(one.next(), 1);
        EXPECT_TRUE(one.take(Values{0.0, 1.0}));
        EXPECT_EQ(one.next(), -1);
        EXPECT_EQ(one.stop(), Stop::kPivot);
    }
    PartialCholesky none(Values{}, 4);
    EXPECT_EQ(none.next(), -1);
    EXPECT_EQ(none.stop(), Stop::kNoCandidate);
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

// What the column alone refuses: the diagonal given is large enough, the entry of the column in
// its place is not. Label 1 has 1 + e there and the pivot e.
TEST_F(ReducedFactorTest, TheLimitOfThePivotWhenTheColumnIsThere) {
    for (const double e : {100.0 * kU, 102.0 * kU}) {
        SCOPED_TRACE(e / kU);
        PartialCholesky two(Values{4.0, 3.0}, 2);
        ASSERT_EQ(two.next(), 0);
        ASSERT_TRUE(two.take(Values{4.0, 2.0}));
        ASSERT_EQ(two.next(), 1);
        EXPECT_EQ(two.take(Values{2.0, 1.0 + e}), e > 100.0 * kU);
        EXPECT_EQ(taken(two), e > 100.0 * kU ? (Labels{0, 1}) : Labels{0});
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
