// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The exact test of an optimal end (support/exact_terminal.h) on answers written by hand. Each
// limit is met once from inside and once from outside.

#include <cmath>
#include <cstddef>
#include <limits>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "qp/support/exact_terminal.h"
#include "qp/support/kernel_test_support.h"

namespace {

using namespace hven::detail::kernel;
using hven::detail::basis::LabelState;
using hven::detail::basis::NonbasicSide;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
using hven::kernel_test::strict_defect;
using hven::kernel_test::terminal_defect;

constexpr LabelState kB = LabelState::kBasic;
constexpr LabelState kN = LabelState::kNonbasic;
constexpr NonbasicSide kLo = NonbasicSide::kLower;
constexpr NonbasicSide kUp = NonbasicSide::kUpper;

struct Answer {
    std::vector<double> x;
    std::vector<double> y;
    std::vector<double> z;
    std::vector<LabelState> state;
    std::vector<NonbasicSide> side;
    std::vector<SnappedPair> snapped;

    [[nodiscard]] KernelResult result() const {
        KernelResult r;
        r.x = x;
        r.row_multipliers = y;
        r.bound_multipliers = z;
        r.labels.state = state;
        r.labels.side = side;
        r.snapped = snapped;
        return r;
    }
};

// min x0 + x1 with x0 + x1 >= 2 in [0, 10]^2, at (2, 0): x0 is basic, y = 1 and z = 0.
class ExactTerminal : public ::testing::Test {
  protected:
    ExactTerminal() { q.cost = {1.0, 1.0}; }
    [[nodiscard]] std::string defect() const { return terminal_defect(q.input(), a.result()); }

    Qp q{{{1.0, 1.0}}, {{2.0, kInf}}, {{0.0, 10.0}, {0.0, 10.0}}};
    Answer a{{2.0, 0.0}, {1.0}, {0.0, 0.0}, {kB, kN, kN}, {kLo, kLo, kLo}, {}};
};

TEST_F(ExactTerminal, AnOptimumPasses) { EXPECT_EQ(defect(), ""); }

TEST_F(ExactTerminal, WhatIsReturnedIsFiniteAndComplete) {
    a.y = {std::numeric_limits<double>::quiet_NaN()};
    EXPECT_EQ(defect(), "a value that is not finite");
    a.y = {};
    EXPECT_EQ(defect(), "a size that does not fit the problem");
}

TEST_F(ExactTerminal, TheBoxHoldsExactly) {
    a.x[1] = -0x1p-1000;
    EXPECT_EQ(defect(), "outside its box: variable 1");
    a.x[1] = 0x1p-1000;
    EXPECT_EQ(defect(), "nonbasic and not on its side: variable 1");
}

// The corner (2, 0) with the multipliers 1 and 0: with the cost x1 / 2 more it is strict.
TEST_F(ExactTerminal, ACornerIsStrictWithMultipliersThatAreNotZero) {
    const auto strict = [&] { return strict_defect(q.input(), a.result()); };
    EXPECT_EQ(strict(), "no multiplier of the right sign: label 1");
    q.cost[1] = 1.5;
    a.z[1] = 0.5;
    EXPECT_EQ(strict(), "");
    a.z[1] = -0.5;
    EXPECT_EQ(strict(), "no multiplier of the right sign: label 1");
    q.upper[1] = 0.0; // equal sides: the sign is free
    EXPECT_EQ(strict(), "");
    q.upper[1] = 10.0;
    a.z[1] = 0.5;
    a.y = {0.0};
    EXPECT_EQ(strict(), "no multiplier of the right sign: label 2");
    a.y = {1.0};
    for (const LabelState s : {LabelState::kTemporary, LabelState::kSuperbasic}) {
        a.state[1] = s;
        EXPECT_EQ(strict(), "neither basic nor on a side: label 1");
    }
    a.state = {kN, kN, kN};
    a.z = {1.0, 0.5};
    EXPECT_EQ(strict(), "not one basic label for each row");
}

// Two rows on x0 and x1. The columns (1, 2) and (2^-40, 2^-39) are dependent; one place more in the
// last entry and they are not.
TEST(ExactTerminalBasis, ASingularBasisHoldsNoCorner) {
    Qp q{
        {{1.0, 0x1p-40}, {2.0, 0x1p-39}}, {{0.0, 0.0}, {0.0, 0.0}}, {{-kInf, kInf}, {-kInf, kInf}}};
    const Answer a{{0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}, {kB, kB, kN, kN}, {kLo, kLo, kLo, kLo}, {}};
    EXPECT_EQ(strict_defect(q.input(), a.result()), "a singular basis");
    const Qp regular{{{1.0, 0x1p-40}, {2.0, std::nextafter(0x1p-39, 1.0)}},
                     {{0.0, 0.0}, {0.0, 0.0}},
                     {{-kInf, kInf}, {-kInf, kInf}}};
    EXPECT_EQ(strict_defect(regular.input(), a.result()), "");
}

// The limit of the row is 1e-9 and 3 u / (1 - 3 u) times about 4, so 2^-30 = 9.3e-10 is within it
// and 2^-29 is not.
TEST_F(ExactTerminal, ARowHasAnAbsoluteLimit) {
    a.x[0] = 2.0 - 0x1p-30;
    EXPECT_EQ(defect(), "");
    a.x[0] = 2.0 - 0x1p-29;
    EXPECT_EQ(defect(), "beyond its limit: row 0");
}

TEST_F(ExactTerminal, ARowMultiplierHasTheSignOfItsSide) {
    q.cost = {-1.0, 0.0};
    a.y = {-1.0};
    a.z = {0.0, 1.0};
    EXPECT_EQ(defect(), "a multiplier of the wrong sign: row 0");
    q.row_upper = {2.0}; // equal sides: the sign is free
    EXPECT_EQ(defect(), "");
    q.row_lower = {-kInf};
    a.side[2] = kUp;
    EXPECT_EQ(defect(), "");
    a.side[2] = kLo;
    EXPECT_EQ(defect(), "working at a side that does not exist: row 0");
}

TEST_F(ExactTerminal, ARowThatDoesNotWorkHasNoMultiplier) {
    a.state[2] = LabelState::kTemporary;
    EXPECT_EQ(defect(), "a multiplier without a working side: row 0");
}

// tau s is 1e-8 (1 for s, up to the change of c). A sum that is left at a basic variable may be
// twice that.
TEST_F(ExactTerminal, TheReducedGradientOfABasicVariable) {
    q.cost[0] = 1.0 + 1.9e-8;
    EXPECT_EQ(defect(), "");
    q.cost[0] = 1.0 + 2.1e-8;
    EXPECT_EQ(defect(), "a reduced gradient that is not 0: variable 0");
    a.z[0] = 2.1e-8;
    EXPECT_EQ(defect(), "a multiplier without a bound: variable 0");
}

TEST_F(ExactTerminal, TheMultiplierOfABound) {
    q.cost[1] = 1.0 - 0x1p-27; // 7.5e-9
    a.z[1] = -0x1p-27;
    EXPECT_EQ(defect(), "");
    q.cost[1] = 1.0 - 0x1p-26; // 1.5e-8
    a.z[1] = -0x1p-26;
    EXPECT_EQ(defect(), "a multiplier of the wrong sign: variable 1");
    a.z[1] = -0x1p-27; // as far from the sum as may be, and with a sign that passes
    EXPECT_EQ(defect(), "");
    a.z[1] = 0.0;
    EXPECT_EQ(defect(), "a multiplier that is not the reduced gradient: variable 1");
    q.upper[1] = 0.0; // fixed: the sign is free, the value is not
    EXPECT_EQ(defect(), "a multiplier that is not the reduced gradient: variable 1");
    a.z[1] = -0x1p-26;
    EXPECT_EQ(defect(), "");
}

// With c_1 = 2^60 + 1 as a sum of two terms no double is within tau of w_1; the nearest one is
// right and its neighbour is not. s stays 1, because the large term is y a.
TEST_F(ExactTerminal, AMultiplierIsRoundedOnce) {
    q = Qp({{1.0, -0x1p60}}, {{2.0, kInf}}, {{0.0, 10.0}, {0.0, 10.0}});
    q.cost = {1.0, 1.0};
    a.z[1] = 0x1p60; // w_1 = 1 + 2^60
    EXPECT_EQ(defect(), "");
    a.z[1] = std::nextafter(0x1p60, kInf);
    EXPECT_EQ(defect(), "a multiplier that is not the reduced gradient: variable 1");
}

// The same row twice, x + z = 0, and the multipliers K and -K. At (0, 0) w_x = -1 for every K; at
// (1, -1) nothing is left. The plain sum loses the 1 at K = 1e17.
TEST_F(ExactTerminal, LargeMultipliersThatCancel) {
    q = Qp({{1.0, 1.0}, {1.0, 1.0}}, {{0.0, 0.0}, {0.0, 0.0}}, {{-1.0, 1.0}, {-1.0, 1.0}});
    q.cost = {-1.0, 0.0};
    for (const double k : {1.0, 5e7, 1e17}) {
        a = {{0.0, 0.0}, {k, -k}, {0.0, 0.0}, {kB, kB, kN, kN}, {kLo, kLo, kLo, kLo}, {}};
        EXPECT_EQ(defect(), "a reduced gradient that is not 0: variable 0") << k;
        a = {{1.0, -1.0}, {k, -k}, {-1.0, 0.0}, {kN, kN, kN, kN}, {kUp, kLo, kLo, kLo}, {}};
        EXPECT_EQ(defect(), "") << k;
    }
}

// c = (1000, 1000), y = 1000, objective about 2000, limit 100 * 1e-9 * 2000 = 2e-4. The row is
// 2^-23 = 1.2e-7 or 2^-22 above its side, the product 1.2e-4 or 2.4e-4.
TEST_F(ExactTerminal, ARowAwayFromItsSide) {
    q.cost = {1000.0, 1000.0};
    a.y = {1000.0};
    a.x[0] = 2.0 + 0x1p-23;
    EXPECT_EQ(defect(), "");
    a.x[0] = 2.0 + 0x1p-22;
    EXPECT_EQ(defect(), "a working row too far from its side for its multiplier");
}

// min x0^2 + x1^2 with the row, at (1, 1): Hx = (2, 2) = y (1, 1).
TEST_F(ExactTerminal, TheHessianCounts) {
    const std::vector<hven::detail::cert::Index> outer{0, 1, 2};
    const std::vector<hven::detail::cert::Index> inner{0, 1};
    const std::vector<double> values{2.0, 2.0};
    q.cost = {0.0, 0.0};
    KernelInput in = q.input();
    in.hessian = {2, outer.data(), inner.data(), values.data()};
    a = {{1.0, 1.0}, {2.0}, {0.0, 0.0}, {kB, LabelState::kSuperbasic, kN}, {kLo, kLo, kLo}, {}};
    EXPECT_EQ(terminal_defect(in, a.result()), "");
    a.y = {1.0};
    EXPECT_EQ(terminal_defect(in, a.result()), "a reduced gradient that is not 0: variable 0");
}

// A row whose sides cross by 2^-30 is held at the middle, 1 + 2^-31, with a free sign. Once it is
// opened its sides are 1 and 1 + 2^-30. The caller's two sides are read in both cases.
TEST_F(ExactTerminal, ACrossedRow) {
    q.row_lower = {1.0 + 0x1p-30};
    q.row_upper = {1.0};
    q.cost = {-1.0, 0.0};
    a.x[0] = 1.0 + 0x1p-31;
    a.y = {-1.0};
    a.z = {0.0, 1.0};
    a.snapped = {{2, 1.0 + 0x1p-31, 0x1p-31, 0x1p-31, false}};
    EXPECT_EQ(defect(), "");
    a.snapped[0].opened = true;
    EXPECT_EQ(defect(), "a multiplier of the wrong sign: row 0");
    a.side[2] = kUp;
    EXPECT_EQ(defect(), "");
    a.x[0] = 1.0 - 0x1p-31; // 3 * 2^-31 = 1.4e-9 below the caller's lower side
    EXPECT_EQ(defect(), "beyond its limit: row 0");
}

TEST_F(ExactTerminal, ACrossedVariable) {
    q.lower[1] = 0x1p-30;
    q.upper[1] = 0.0;
    q.cost[1] = -4.0;
    a.x[1] = 0x1p-31;
    a.z[1] = -5.0;
    a.snapped = {{1, 0x1p-31, 0x1p-31, 0x1p-31, false}};
    EXPECT_EQ(defect(), "");
    a.snapped[0].opened = true;
    EXPECT_EQ(defect(), "nonbasic and not on its side: variable 1");
    a.x[1] = 0x1p-30;
    a.side[1] = kUp;
    EXPECT_EQ(defect(), "");
}

// Within 1.5 of 0 the best point of min x1 is (1.5, 0.5); x0 is on the edge of the region.
TEST_F(ExactTerminal, TheTrustRegionIsPartOfTheBox) {
    q.cost = {0.0, 1.0};
    KernelInput in = q.input();
    in.trust_radius = 1.5;
    a = {{1.5, 0.5}, {1.0}, {-1.0, 0.0}, {kN, kB, kN}, {kUp, kLo, kLo}, {}};
    EXPECT_EQ(terminal_defect(in, a.result()), "");
    in.trust_radius = 1.25;
    EXPECT_EQ(terminal_defect(in, a.result()), "outside its box: variable 0");
    in.trust_radius = 1.75;
    EXPECT_EQ(terminal_defect(in, a.result()), "nonbasic and not on its side: variable 0");
}

} // namespace
