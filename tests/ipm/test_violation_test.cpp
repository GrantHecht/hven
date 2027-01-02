// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_violation_test.cpp: the test behind the interior point's kInfeasible
// (detail/ipm/globalization/violation_test.h), by hand and against steps drawn at random. Whole
// solves are in test_restoration_verdict.cpp.

#include <algorithm>
#include <cmath>
#include <limits>
#include <random>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/types.h>
#include <hven/detail/ipm/globalization/violation_test.h>

namespace {

using hven::Index;
using hven::SpMatRM;
using hven::Vec;
using hven::detail::ViolationReference;
constexpr double kInf = std::numeric_limits<double>::infinity();

// Rows c with the Jacobian J at x, the first `equalities` of them equalities.
struct Point {
    Eigen::MatrixXd J;
    Vec c, x, below, above, y;
    Index equalities;
    ViolationReference seen;

    Point(Index equalities_, Eigen::MatrixXd J_, Vec c_)
        : J(std::move(J_)), c(std::move(c_)), x(Vec::Zero(J.cols())),
          below(Vec::Constant(J.cols(), kInf)), above(below), y(Vec::Ones(J.rows())),
          equalities(equalities_) {
        seen.record(kkt(J), x, true);
    }
    // The upper triangle of the KKT matrix: a Hessian entry per variable, one slack per row, then
    // the rows. The Hessian and slack entries must not count.
    SpMatRM kkt(const Eigen::MatrixXd &jacobian) const {
        const Index n = jacobian.cols(), m = jacobian.rows();
        std::vector<Eigen::Triplet<double>> t;
        for (Index j = 0; j < n; ++j) {
            t.emplace_back(j, j, 1e6);
            for (Index i = 0; i < m; ++i)
                t.emplace_back(j, n + m + i, jacobian(i, j));
        }
        for (Index i = 0; i < m; ++i)
            t.emplace_back(n + i, n + m + i, 1e6);
        SpMatRM k(n + 2 * m, n + 2 * m);
        k.setFromTriplets(t.begin(), t.end());
        return k;
    }
    void also_seen(const Eigen::MatrixXd &jacobian, const Vec &at) {
        seen.record(kkt(jacobian), at, false);
    }
    bool holds() const {
        const SpMatRM k = kkt(J);
        return hven::detail::violation_cannot_be_reduced({.kkt = k,
                                                          .first_row = J.cols() + J.rows(),
                                                          .equalities = equalities,
                                                          .rows = c,
                                                          .x = x,
                                                          .below = below,
                                                          .above = above,
                                                          .reference = seen},
                                                         y);
    }
};
Eigen::MatrixXd matrix(Index rows, std::vector<double> v) {
    const Index columns = static_cast<Index>(v.size()) / rows;
    return Eigen::Map<Eigen::Matrix<double, -1, -1, Eigen::RowMajor>>(v.data(), rows, columns);
}
Vec vec(std::vector<double> v) { return Eigen::Map<Vec>(v.data(), static_cast<Index>(v.size())); }

TEST(ViolationTest, TheShareIsOnePercent) {
    // One row with the value 1; an entry of size 1 was seen, so the length is 1.
    for (const double slope : {0.0099, -0.0099, 0.0101, -0.0101}) {
        Point p(1, matrix(1, {slope}), vec({1.0}));
        p.also_seen(matrix(1, {1.0}), vec({0.0}));
        EXPECT_EQ(p.holds(), std::abs(slope) < 0.01) << slope;
    }
}

TEST(ViolationTest, ARowInASmallUnitIsReadOverTheLengthThatCanSatisfyIt) {
    // 1 - 1e-6 x = 0, which x = 1e6 satisfies. Over the length 1 the slope takes off 1e-6.
    EXPECT_FALSE(Point(1, matrix(1, {-1e-6}), vec({1.0})).holds());
    // 1 + 1e-6 x^2 = 0 at x = 1e-4, a start at 1 seen: 2e-10 of the 2e-6 there.
    Point p(1, matrix(1, {2e-10}), vec({1.0}));
    EXPECT_FALSE(p.holds()) << "without the start the slope is as large as any seen";
    p.also_seen(matrix(1, {2e-6}), vec({1.0}));
    EXPECT_TRUE(p.holds());
}

TEST(ViolationTest, ALargeEntrySeenCountsOnlyWithTheWayBackToItsPoint) {
    // 1/(x + 400)^2 <= 1e-6 at x = 0; x = 600 satisfies it. At x = -399 the entry was -2.
    Point p(0, matrix(1, {-2.0 / 6.4e7}), vec({1.0 / 1.6e5 - 1e-6}));
    p.also_seen(matrix(1, {-2.0}), vec({-399.0}));
    EXPECT_FALSE(p.holds()); // over 399 the slope takes off 2.4 times the violation, over 1 0.6%
}

TEST(ViolationTest, EveryVariableHasItsOwnLength) {
    // The slope 0.005 is in x_0; x_1, in no row, was 1e5 at the start.
    Point p(1, matrix(1, {0.005, 0.0}), vec({1.0}));
    p.also_seen(matrix(1, {1.0, 0.0}), vec({0.0, 1e5}));
    EXPECT_TRUE(p.holds());
    p.x[0] = 3.0; // and the length is at least the variable's own size
    EXPECT_FALSE(p.holds());
}

TEST(ViolationTest, ABoundHoldsASlopeBack) {
    for (const bool lower : {false, true}) {
        // The violation 1 falls towards the bound that x is on.
        Point p(1, matrix(1, {lower ? 1.0 : -1.0}), vec({1.0}));
        (lower ? p.below : p.above)[0] = 0.0;
        EXPECT_TRUE(p.holds());
        std::swap(p.below, p.above); // now away from it
        EXPECT_FALSE(p.holds());
    }
}

// x^2 + v = 0 with x >= -1, read next to 0 by a solve that started at 0 and so never saw a slope:
// the slope here has no useful length. To the right of 0 the step that lowers the violation meets
// the bound; to the left nothing stops it.
TEST(ViolationTest, NextToAFlatStartTheSideOfTheBoundDecides) {
    Point p(1, matrix(1, {0.0}), vec({5e-7}));
    for (const double x : {-1e-15, 0.0, 1e-15}) {
        p.x[0] = x;
        p.c[0] = 5e-7 + x * x;
        p.J(0, 0) = 2.0 * x;
        p.below[0] = 1.0 + x;
        EXPECT_EQ(p.holds(), x >= 0.0) << x;
    }
}

TEST(ViolationTest, ASmallMultiplierOfASatisfiedRowIsDropped) {
    // Row 0 is violated and has no slope. Row 1 holds, alone has x_0, and has a multiplier that an
    // interior-point method leaves there.
    Point p(0, matrix(2, {0.0, 1.0}), vec({1.0, 0.0}));
    for (const double left : {1e-9, 1e-7, 1e-5, 1e-3}) {
        p.y[1] = left;
        EXPECT_TRUE(p.holds()) << left;
    }
    p.y[1] = 0.1;
    EXPECT_FALSE(p.holds());
}

TEST(ViolationTest, AMultiplierIsCutToItsLimits) {
    Point p(1, matrix(1, {0.5}), vec({1.0}));
    p.y[0] = 5.0;
    EXPECT_FALSE(p.holds());
    // An equality can have a negative one, an inequality cannot.
    Point e(1, matrix(1, {0.0}), vec({-1.0}));
    e.y[0] = -1.0;
    EXPECT_TRUE(e.holds());
    Point q(0, matrix(2, {0.0, 0.0}), vec({1.0, -1.0}));
    q.y = vec({0.0, -1.0});
    EXPECT_FALSE(q.holds());
}

TEST(ViolationTest, WithoutAViolationOrANumberThereIsNoVerdict) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    EXPECT_FALSE(Point(0, matrix(1, {0.0}), vec({-1.0})).holds());
    EXPECT_FALSE(Point(0, matrix(1, {0.0}), vec({0.0})).holds());
    EXPECT_TRUE(Point(0, matrix(1, {0.0}), vec({1.0})).holds());
    for (const double bad : {nan, kInf}) {
        EXPECT_FALSE(Point(0, matrix(1, {0.0}), vec({bad})).holds());
        EXPECT_FALSE(Point(0, matrix(1, {bad}), vec({1.0})).holds());
        Point p(0, matrix(1, {0.0}), vec({1.0}));
        p.x[0] = bad;
        EXPECT_FALSE(p.holds());
    }
    Point p(0, matrix(1, {0.0}), vec({1.0}));
    p.seen = {};
    EXPECT_FALSE(p.holds()) << "no reference";
}

TEST(ViolationTest, ANumberThatIsNotFinitePreventsAPass) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    Point p(0, matrix(2, {0.0, 0.0}), vec({1.0, -kInf}));
    p.y[1] = 0.0;
    EXPECT_FALSE(p.holds());
    p.c[1] = -1.0;
    p.y[1] = nan;
    EXPECT_FALSE(p.holds());
    p.y[1] = 0.0;
    p.J(1, 0) = nan;
    EXPECT_FALSE(p.holds()) << "also in a satisfied row without a multiplier";
    p.J(1, 0) = 0.0;
    EXPECT_TRUE(p.holds()) << "PREMISE: nothing else speaks against it";
}

TEST(ViolationTest, AnOverflowingViolationHasNoVerdict) {
    const double largest = std::numeric_limits<double>::max();
    Point p(2, matrix(2, {0.0, 0.0}), vec({largest, largest}));
    p.y.setZero();
    EXPECT_FALSE(p.holds());
    Point q(1, matrix(1, {0.0}), vec({1e300}));
    EXPECT_TRUE(q.holds()) << "a large number is no overflow";
}

TEST(ViolationTest, AReductionJustAboveOnePercentCannotRoundToAPass) {
    // The exact residual sum is 100 + 2^-52. A step removes the entire second residual.
    Point p(2, matrix(2, {0.0, 1.0}), vec({99.0, 1.0 + 0x1p-52}));
    p.y[1] = 0.0;
    EXPECT_FALSE(p.holds());
}

TEST(ViolationTest, AnUnderflowingWeightedDerivativeCannotDisappear) {
    constexpr double theta = 0x1p-100;
    const double tiny = std::numeric_limits<double>::denorm_min();
    // The step -2^968 removes the second residual, or 1/64 of the violation.
    Point p(2, matrix(2, {0.0, tiny}), vec({63.0 * theta / 64.0, theta / 64.0}));
    p.y[1] = 0.5;
    EXPECT_FALSE(p.holds());
    p.J(1, 0) = 0x1p-1073;
    EXPECT_FALSE(p.holds()) << "a nonzero subnormal weighted derivative must also refuse";
}

TEST(ViolationTest, ADifferenceFromABoundIsNeverFlushedToZero) {
    // A subnormal operand or difference may read or flush as zero: the room is at least the
    // true one, and for ordinary sizes the guard changes nothing.
    using hven::detail::bound_room;
    EXPECT_GE(bound_room(0x1p-1022, 0x1.8p-1022), 0x1p-1022);
    EXPECT_GE(bound_room(-0x1p-1023, 0x1p-1022), 0x1.8p-1022);
    EXPECT_EQ(bound_room(1.0, 1.0), 0.0);
    EXPECT_EQ(bound_room(1.0, 3.0), 2.0);
}

TEST(ViolationTest, TheSignsOfTheViolatedRows) {
    const Vec rows = vec({-2.0, 0.0, 3.0, -4.0, 0.0, 5.0});
    EXPECT_EQ(hven::detail::violated_row_signs(rows, 3), vec({-1.0, 0.0, 1.0, 0.0, 0.0, 1.0}));
}

TEST(ViolationTest, TheReferenceKeepsTheLargestFiniteEntriesAndLengths) {
    Point p(1, matrix(1, {1.0, -3.0}), vec({1.0}));
    p.also_seen(matrix(1, {-2.0, kInf}), vec({-5.0, 1.0}));
    p.also_seen(matrix(1, {0.5, 0.5}), vec({4.0, 0.5}));
    const SpMatRM k = p.kkt(p.seen.lengths.transpose()); // any matrix of this structure
    ASSERT_EQ(p.seen.entries.size(), k.nonZeros());
    EXPECT_EQ(p.seen.entries[1], 2.0); // column order within row 0: the Hessian entry, the row
    EXPECT_EQ(p.seen.entries[3], 3.0);
    EXPECT_EQ(p.seen.lengths, vec({5.0, 1.0}));
    p.seen.record(k, vec({1.0, 1.0}), true);
    EXPECT_EQ(p.seen.lengths, vec({1.0, 1.0})) << "a restart forgets";
}

// Where the test holds, no step inside the bounds and the lengths takes more than 1% off the
// linearized violation. The best step is drawn at the corners and inside.
TEST(ViolationTest, NoStepDrawnAtRandomContradictsAPass) {
    std::mt19937 random(7);
    std::uniform_real_distribution<double> u(-1.0, 1.0);
    int passes = 0, refusals = 0;
    for (int trial = 0; trial < 4000; ++trial) {
        const Index n = 2, m = 3, equalities = trial % 4;
        Eigen::MatrixXd J(m, n);
        Vec c(m), lengths(n);
        for (Index i = 0; i < m; ++i) {
            c[i] = u(random);
            for (Index j = 0; j < n; ++j)
                J(i, j) = u(random) * std::pow(10.0, -3.0 * (trial % 3));
        }
        Point p(equalities, J, c);
        for (Index j = 0; j < n; ++j) {
            p.x[j] = 3.0 * u(random);
            lengths[j] = std::max(1.0, std::abs(p.x[j]));
            if (trial % 5 < 3)
                p.below[j] = trial % 2 == 0 ? 0.0 : 1e-3;
            if (trial % 7 < 4)
                p.above[j] = trial % 2 == 1 ? 0.0 : 1e-3;
        }
        p.also_seen(Eigen::MatrixXd::Ones(m, n), Vec::Zero(n));
        // The violation's own signs, which are the multipliers of a least violation off the kinks.
        for (Index i = 0; i < m; ++i)
            p.y[i] = c[i] > 0.0 ? 1.0 : (i < equalities ? -1.0 : 0.0);
        const auto violation = [&](const Vec &r) {
            double v = 0.0;
            for (Index i = 0; i < m; ++i)
                v += i < equalities ? std::abs(r[i]) : std::max(r[i], 0.0);
            return v;
        };
        const double theta = violation(c);
        if (!(theta > 0.0))
            continue;
        double least = theta;
        for (int k = 0; k < 64; ++k) {
            Vec d(n);
            for (Index j = 0; j < n; ++j) {
                const double s = k < 4 ? ((k >> j) & 1 ? 1.0 : -1.0) : u(random);
                d[j] = std::clamp(s * lengths[j], -p.below[j], p.above[j]);
            }
            least = std::min(least, violation(c + J * d));
        }
        if (p.holds()) {
            ++passes;
            EXPECT_GE(least, 0.99 * theta * (1.0 - 1e-12)) << trial;
        } else {
            ++refusals;
        }
    }
    EXPECT_GT(passes, 200) << "vacuous";
    EXPECT_GT(refusals, 200) << "vacuous";
}

} // namespace
