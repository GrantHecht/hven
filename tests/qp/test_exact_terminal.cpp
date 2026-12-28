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

// At the corner (2, 0) the slope of x1 is 0, and x can move along the row; with the cost x1 / 2
// more it cannot. The row multiplier of the answer is read, the bound multipliers are not.
class ExactTerminalClaim : public ExactTerminal {
  protected:
    ExactTerminalClaim() { q.cost[1] = 1.5; }
    [[nodiscard]] std::string strict() const { return strict_defect(q.input(), a.result()); }
    const std::string flat = "a reduced Hessian that is not positive definite";
};

TEST_F(ExactTerminalClaim, ACornerIsStrictWithSlopesOfTheRightSign) {
    EXPECT_EQ(strict(), "");
    q.cost[1] = 1.0;
    EXPECT_EQ(strict(), flat);
    q.cost[1] = 0.5;
    EXPECT_EQ(strict(), "a slope of the wrong sign: label 1");
    q.upper[1] = 0.0; // equal sides: the sign is free
    EXPECT_EQ(strict(), "");
    q.upper[1] = 0x1p-30; // sides that differ, but x is at one of them only
    EXPECT_EQ(strict(), "a slope of the wrong sign: label 1");
    q.upper[1] = 10.0;
    q.cost = {-1.0, 1.5};
    a.y = {-1.0};
    EXPECT_EQ(strict(), "a slope of the wrong sign: label 2");
    q.cost = {0.0, 1.5};
    a.y = {0.0};
    EXPECT_EQ(strict(), flat);
    q.cost = {1.0, 1.5};
    EXPECT_EQ(strict(), "a free slope above the tolerance: label 0"); // y is no multiplier
    a.y = {1.0};
    for (const LabelState free : {LabelState::kSuperbasic, LabelState::kTemporary}) {
        a.state[1] = free;
        EXPECT_EQ(strict(), "a free slope above the tolerance: label 1");
    }
    a.state = {kN, kN, kN};
    q.lower[0] = 2.0;
    EXPECT_EQ(strict(), "not one basic label for each row");
}

// The same row as -x0 - x1 <= -2: the determinant of the basis is negative.
TEST_F(ExactTerminalClaim, TheSignOfASlopeIsNotThatOfTheBasis) {
    q = Qp{{{-1.0, -1.0}}, {{-kInf, -2.0}}, {{0.0, 10.0}, {0.0, 10.0}}};
    a.side[2] = kUp;
    a.y = {-1.0};
    q.cost = {1.0, 1.5};
    EXPECT_EQ(strict(), "");
    q.cost = {1.0, 0.5};
    EXPECT_EQ(strict(), "a slope of the wrong sign: label 1");
    q.cost = {-1.0, 1.5};
    a.y = {1.0};
    EXPECT_EQ(strict(), "a slope of the wrong sign: label 2");
}

// 2^-27 is within the limit of a slope and 2^-26 is not. Each cost changes by the slope of its own
// variable for the multipliers of the answer.
TEST_F(ExactTerminalClaim, TheReturnedMultiplierIsTheOneThatCounts) {
    a.y = {1.0 - 0x1p-27};
    EXPECT_EQ(strict(), "");
    a.y = {1.0 - 0x1p-26};
    EXPECT_EQ(strict(), "a free slope above the tolerance: label 0"); // a basic variable
    // 2^-30 x0 + x1 = 0 with x1 >= 0. With the cost of x0 at 0 the origin is strict. For the
    // multiplier that the basis would give, 2^2, the slope of x1 is -3.
    q = Qp{{{0x1p-30, 1.0}}, {{0.0, 0.0}}, {{-kInf, kInf}, {0.0, kInf}}};
    q.cost = {0x1p-28, 1.0};
    a = {{0.0, 0.0}, {0.0}, {0.0, 1.0}, {kB, kN, kN}, {kLo, kLo, kLo}, {}};
    EXPECT_EQ(strict(), "");
    a.y = {4.0};
    EXPECT_EQ(strict(), "a slope of the wrong sign: label 1");
}

// Two rows on x0 with multipliers within the limit hold nothing and count as 0. What they would
// take from the cost together, 2^-26, is beyond it.
TEST_F(ExactTerminalClaim, SmallMultipliersDoNotAddUp) {
    q = Qp{{{1.0, 1.0}, {1.0, -1.0}}, {{0.0, kInf}, {0.0, kInf}}, {{-kInf, kInf}, {-kInf, kInf}}};
    const std::vector<hven::detail::cert::Index> outer{0, 1, 2};
    const std::vector<hven::detail::cert::Index> inner{0, 1};
    const std::vector<double> one{1.0, 1.0};
    a = {{0.0, 0.0}, {0x1p-27, 0x1p-27}, {0.0, 0.0}, {kB, kB, kN, kN}, {kLo, kLo, kLo, kLo}, {}};
    const auto with = [&](double cost) {
        q.cost = {cost, 0.0};
        KernelInput in = q.input();
        in.hessian = {2, outer.data(), inner.data(), one.data()};
        return strict_defect(in, a.result());
    };
    EXPECT_EQ(with(0x1p-27), "");
    EXPECT_EQ(with(0x1p-26), "a free slope above the tolerance: label 0");
}

// A row whose sides cross within the tolerance is an equation, also with a superbasic slack: its
// multiplier counts, and its activity does not move.
TEST_F(ExactTerminalClaim, ACrossedRowKeepsItsMultiplier) {
    q = Qp{{{1.0}}, {{0x1p-31, 0.0}}, {{-kInf, kInf}}};
    q.cost = {1.0};
    a = {{0x1p-32}, {1.0}, {0.0}, {kB, LabelState::kSuperbasic}, {kLo, kLo}, {}};
    EXPECT_EQ(strict(), "");
    q.row_upper = {kInf};
    EXPECT_EQ(strict(), "a free slope above the tolerance: label 0");
}

// The multiplier 2^-13 of x0 + 2^-15 x1 >= 1 at (1, 0) is above the limit in x0 and within it in
// x1. Where x0 cannot move, the row holds nothing.
TEST_F(ExactTerminalClaim, AVariableThatIsFixedByTheRadiusOrACrossedPairDoesNotMove) {
    q = Qp{{{1.0, 0x1p-15}}, {{1.0, kInf}}, {{1.0, 2.0}, {-kInf, kInf}}};
    q.cost = {1.0, 0.0};
    a = {{1.0, 0.0}, {0x1p-13}, {1.0, 0.0}, {kN, kB, kN}, {kLo, kLo, kLo}, {}};
    EXPECT_EQ(strict(), "");
    KernelInput in = q.input();
    in.trust_radius = 0x1p-60; // no other double is so close to 1
    EXPECT_EQ(strict_defect(in, a.result()), flat);
    q.lower[0] = 1.0 + 0x1p-31;
    q.upper[0] = 1.0;
    a.x[0] = 1.0 + 0x1p-32;
    EXPECT_EQ(strict(), flat);
}

// 2^-30 is within the tolerance 1e-9 of a side, 2^-29 is not.
TEST_F(ExactTerminalClaim, SidesAreMovedWithinTheTolerance) {
    const std::string beyond = "beyond the tolerance of a side: label ";
    // The row that holds x, missed from outside and from inside.
    a.x[0] = 2.0 - 0x1p-30;
    EXPECT_EQ(strict(), "");
    a.x[0] = 2.0 - 0x1p-29;
    EXPECT_EQ(strict(), beyond + "2");
    a.x[0] = 2.0 + 0x1p-30;
    EXPECT_EQ(strict(), "");
    a.x[0] = 2.0 + 0x1p-29;
    EXPECT_EQ(strict(), "not at its side: label 2");
    // A side that does not hold x and is overstepped: the upper bound of the basic x0.
    a.x[0] = 2.0;
    q.upper[0] = 2.0 - 0x1p-30;
    EXPECT_EQ(strict(), "");
    q.upper[0] = 2.0 - 0x1p-29;
    EXPECT_EQ(strict(), beyond + "0");
    // The same with equal sides, whichever is named.
    for (const NonbasicSide side : {kLo, kUp}) {
        a.side[0] = side;
        q.lower[0] = q.upper[0] = 2.0 - 0x1p-29;
        EXPECT_EQ(strict(), beyond + "0");
        q.lower[0] = q.upper[0] = 2.0 + 0x1p-29;
        EXPECT_EQ(strict(), beyond + "0");
        q.lower[0] = q.upper[0] = 2.0 + 0x1p-30;
        EXPECT_EQ(strict(), "");
    }
    q.lower[0] = 0.0;
    q.upper[0] = 10.0;
    // Both sides of the row are moved onto x: then it is an equation, and the sign is free.
    q.cost = {-1.0, 0.0};
    a.y = {-1.0};
    q.row_lower = {2.0 + 0x1p-31};
    q.row_upper = {2.0};
    EXPECT_EQ(strict(), "");
    q.row_upper = {2.0 + 0x1p-32}; // x does not reach the upper one if this is no crossed pair
    q.row_lower = {2.0};
    EXPECT_EQ(strict(), "a slope of the wrong sign: label 2");
    // Nor does it at the side that is named, but it oversteps the other one.
    a.x[0] = 2.0 + 0x1p-31;
    EXPECT_EQ(strict(), "");
    a.x[0] = 2.0;
    // Sides that cross are moved both, also where x is not between them.
    q.row_lower = {2.0 + 0x1p-31};
    EXPECT_EQ(strict(), "");
    // Equal sides that x misses are one side all the same.
    q.row_lower = q.row_upper = {2.0 + 0x1p-30};
    EXPECT_EQ(strict(), "");
    q.row_upper = {kInf};
    // At a side that does not exist nothing is held.
    q.row_lower = {-kInf};
    EXPECT_EQ(strict(), "not at its side: label 2");
}

// The limit of a slope is 1e-8 max(1, |g_j|): between 2^-27 and 2^-26 for a gradient of at most 1.
TEST_F(ExactTerminalClaim, AHeldSlopeIsAboveItsLimitAndAFreeOneWithin) {
    q.cost[1] = 1.0 + 0x1p-27;
    EXPECT_EQ(strict(), flat);
    q.cost[1] = 1.0 + 0x1p-26;
    EXPECT_EQ(strict(), "");
    q.cost = {1024.0, 1024.0 + 0x1p-17};
    a.y = {1024.0};
    EXPECT_EQ(strict(), flat);
    q.cost[1] = 1024.0 + 0x1p-16;
    EXPECT_EQ(strict(), "");
    // The slope of a row counts in the units of its columns: here it is 2^-46 and 2^-47.
    q = Qp{{{0x1p20}}, {{0.0, kInf}}, {{-kInf, kInf}}};
    a = {{0.0}, {0.0}, {0.0}, {kB, kN}, {kLo, kLo}, {}};
    q.cost = {0x1p-26};
    a.y = {0x1p-46};
    EXPECT_EQ(strict(), "");
    q.cost = {0x1p-27};
    a.y = {0x1p-47};
    EXPECT_EQ(strict(), flat);
    // x^2 / 2 beside its minimizer.
    const std::vector<hven::detail::cert::Index> outer{0, 1};
    const std::vector<hven::detail::cert::Index> inner{0};
    const std::vector<double> one{1.0};
    q = Qp{{}, {}, {{-kInf, kInf}}};
    a = {{0x1p-27}, {}, {0.0}, {LabelState::kSuperbasic}, {kLo}, {}};
    const auto near = [&] {
        KernelInput in = q.input();
        in.hessian = {1, outer.data(), inner.data(), one.data()};
        return strict_defect(in, a.result());
    };
    EXPECT_EQ(near(), "");
    a.x = {0x1p-26};
    EXPECT_EQ(near(), "a free slope above the tolerance: label 0");
}

// min x0 + 3 x1 / 2 with x0 + x1 >= 2, and x2 with the cost `cost`, the entry `row` of the row and
// the entry `h` of H on the diagonal, both stored. In no term x2 is left aside; in one, however
// small, the point has to be strict in it too.
TEST_F(ExactTerminalClaim, OnlyAVariableInNoTermIsLeftAside) {
    using hven::detail::cert::Index;
    q = Qp{{{1.0, 1.0, 0.0}}, {{2.0, kInf}}, {{0.0, 10.0}, {0.0, 10.0}, {0.0, 1.0}}};
    a = {{2.0, 0.0, 0.0}, {1.0}, {0.0, 0.5, 0.0}, {kB, kN, kN, kN}, {kLo, kLo, kLo, kLo}, {}};
    const std::vector<Index> col_start{0, 1, 2, 3};
    const std::vector<Index> row_index{0, 0, 0};
    const std::vector<Index> outer{0, 0, 0, 1};
    const std::vector<Index> inner{2};
    const auto with = [&](double cost, double row, double h) {
        q.cost = {1.0, 1.5, cost};
        const std::vector<double> entries{1.0, 1.0, row};
        const std::vector<double> diagonal{h};
        KernelInput in = q.input();
        in.a.col_start = col_start;
        in.a.row_index = row_index;
        in.a.values = entries;
        in.hessian = {3, outer.data(), inner.data(), diagonal.data()};
        return strict_defect(in, a.result());
    };
    for (const LabelState state : {kN, LabelState::kSuperbasic, LabelState::kTemporary}) {
        a.state[2] = state;
        EXPECT_EQ(with(0.0, 0.0, 0.0), "");
        EXPECT_EQ(with(0x1p-60, 0.0, 0.0), flat);
        EXPECT_EQ(with(0.0, 0x1p-60, 0.0), flat);
        EXPECT_EQ(with(0.0, 0.0, -0x1p-60), flat);
        EXPECT_EQ(with(0.0, 0.0, 0x1p-60), ""); // strict in x2 as well
    }
    a.x[2] = 0.5;
    EXPECT_EQ(with(0.0, 0.0, 0.0), "");
    a.x[2] = -0.5;
    EXPECT_EQ(with(0.0, 0.0, 0.0), "beyond the tolerance of a side: label 2");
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

// strict_defect() at 0 without a cost, with the Hessian h and the labels `state`, every working one
// of a row with equal sides or of a fixed variable.
class ExactTerminalCurvature : public ::testing::Test {
  protected:
    using Dense = std::vector<std::vector<double>>;
    static std::string defect(const Dense &rows, const Dense &h,
                              const std::vector<LabelState> &state) {
        std::vector<Qp::Sides> sides(rows.size(), {-kInf, kInf});
        for (std::size_t i = 0; i < rows.size(); ++i) {
            sides[i] = state[h.size() + i] == kN ? Qp::Sides{0.0, 0.0} : sides[i];
        }
        std::vector<Qp::Sides> box(h.size(), {-kInf, kInf});
        for (std::size_t j = 0; j < h.size(); ++j) {
            box[j] = state[j] == kN ? Qp::Sides{0.0, 0.0} : box[j];
        }
        const Qp q(rows, sides, box);
        std::vector<hven::detail::cert::Index> outer{0};
        std::vector<hven::detail::cert::Index> inner;
        std::vector<double> values;
        for (const std::vector<double> &row : h) {
            for (std::size_t k = 0; k < row.size(); ++k) {
                if (row[k] != 0.0) {
                    inner.push_back(static_cast<hven::detail::cert::Index>(k));
                    values.push_back(row[k]);
                }
            }
            outer.push_back(static_cast<hven::detail::cert::Index>(values.size()));
        }
        KernelInput in = q.input();
        in.hessian = {static_cast<hven::detail::cert::Index>(h.size()), outer.data(), inner.data(),
                      values.data()};
        const std::vector<double> x(h.size(), 0.0);
        const std::vector<double> y(rows.size(), 0.0);
        return strict_defect(
            in, Answer{x, y, x, state, std::vector<NonbasicSide>(state.size(), kLo), {}}.result());
    }
    static constexpr LabelState kS = LabelState::kSuperbasic;
    static constexpr LabelState kT = LabelState::kTemporary;
    const std::string wrong = "a reduced Hessian that is not positive definite";
};

TEST_F(ExactTerminalCurvature, WithoutARow) {
    const auto two = [&](double a, double b, double c) {
        return defect({}, {{a, b}, {b, c}}, {kS, kS});
    };
    EXPECT_EQ(two(2.0, 1.0, 2.0), "");
    EXPECT_EQ(two(1.0, 2.0, 1.0), wrong); // indefinite, with positive entries
    EXPECT_EQ(two(-1.0, 0.0, 1.0), wrong);
    EXPECT_EQ(two(1.0, 0.0, -1.0), wrong);
    EXPECT_EQ(two(-2.0, 1.0, -2.0), wrong); // the determinant is positive
    EXPECT_EQ(two(1.0, 1.0, 1.0), wrong);   // singular, and one unit in the last place beside it
    EXPECT_EQ(two(1.0, 1.0, std::nextafter(1.0, 2.0)), "");
    EXPECT_EQ(two(1.0, 1.0, std::nextafter(1.0, 0.0)), wrong);
    EXPECT_EQ(two(0x1p-500, 0.0, 0x1p500), "");
    // (4, 2, 2; 2, 5, 3; 2, 3, c) has the determinant 16 c - 32.
    const auto three = [&](double c) {
        return defect({}, {{4.0, 2.0, 2.0}, {2.0, 5.0, 3.0}, {2.0, 3.0, c}}, {kS, kS, kS});
    };
    EXPECT_EQ(three(std::nextafter(2.0, 3.0)), "");
    EXPECT_EQ(three(2.0), wrong);
}

// (1, 2; 2, 1) at 0 is a saddle. A temporary label is as free as a superbasic one.
TEST_F(ExactTerminalCurvature, ATemporaryLabelIsFree) {
    const Dense saddle{{1.0, 2.0}, {2.0, 1.0}};
    EXPECT_EQ(defect({}, saddle, {kT, kT}), wrong);
    EXPECT_EQ(defect({}, saddle, {kS, kT}), wrong);
    EXPECT_EQ(defect({}, saddle, {kS, kN}), ""); // x1 is fixed
}

// x0^2 / 2 - x1^2 / 2 at 0, both superbasic, only x0 in a factor of the kernel: the labels returned
// decide, and the certificate for x0 alone is worth nothing.
TEST_F(ExactTerminalCurvature, EverySuperbasicLabelCounts) {
    const Dense h{{1.0, 0.0}, {0.0, -1.0}};
    EXPECT_EQ(defect({}, h, {kS, kS}), wrong);
    EXPECT_EQ(defect({}, h, {kS, kN}), ""); // x1 is fixed
    // One label with a certificate, and a saddle in the other two, each with the curvature 1.
    const Dense three{{1.0, 0.0, 0.0}, {0.0, 1.0, 2.0}, {0.0, 2.0, 1.0}};
    EXPECT_EQ(defect({}, three, {kS, kS, kS}), wrong);
    EXPECT_EQ(defect({}, three, {kS, kT, kT}), wrong);
    EXPECT_EQ(defect({}, three, {kS, kS, kN}), "");
}

TEST_F(ExactTerminalCurvature, OneRow) {
    // x0 + x1 = 0, Z = (-1, 1): h00 - 2 h01 + h11.
    const auto sum = [&](double a, double b, double c) {
        return defect({{1.0, 1.0}}, {{a, b}, {b, c}}, {kB, kS, kN});
    };
    EXPECT_EQ(sum(1.0, -1.0, 0.0), ""); // H itself is indefinite
    EXPECT_EQ(sum(0.0, 1.0, 1.0), wrong);
    EXPECT_EQ(sum(1.0, 1.0, 1.0), wrong); // 0
    // -x0 + x1 = 0: the determinant of the basis is negative, Z = (1, 1), and the value is 3.
    EXPECT_EQ(defect({{-1.0, 1.0}}, {{1.0, 1.0}, {1.0, 0.0}}, {kB, kS, kN}), "");
    // x0 + x1 + 2 x2 = 0, two columns: (h + 1, 2 h; 2 h, 4 h + 1) has the determinant 5 h + 1.
    const auto two = [&](double first) {
        return defect({{1.0, 1.0, 2.0}}, {{first, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}},
                      {kB, kS, kS, kN});
    };
    EXPECT_EQ(two(-0.1875), "");
    EXPECT_EQ(two(-0.25), wrong);
    // The slack of 2 x0 is superbasic: x0 = s / 2, and x1 is fixed.
    EXPECT_EQ(defect({{2.0, 1.0}}, {{3.0, 0.0}, {0.0, -1.0}}, {kB, kN, kS}), "");
    EXPECT_EQ(defect({{2.0, 1.0}}, {{-3.0, 0.0}, {0.0, 1.0}}, {kB, kN, kS}), wrong);
    // The slack is basic, and the row does not matter.
    EXPECT_EQ(defect({{2.0, 1.0}}, {{1.0, 0.0}, {0.0, 1.0}}, {kS, kS, kB}), "");
    EXPECT_EQ(defect({{2.0, 1.0}}, {{1.0, 0.0}, {0.0, -1.0}}, {kS, kS, kB}), wrong);
}

TEST_F(ExactTerminalCurvature, TwoRows) {
    const auto with = [&](const Dense &rows, double a, double b, double c) {
        return defect(rows, {{a, 0.0, 0.0}, {0.0, b, 0.0}, {0.0, 0.0, c}}, {kB, kB, kS, kN, kN});
    };
    // The rows have to change places: x1 = -x2 and x0 = -2 x2.
    const Dense crossed{{0.0, 1.0, 1.0}, {1.0, 0.0, 2.0}};
    EXPECT_EQ(with(crossed, 1.0, -3.0, 0.0), "");
    EXPECT_EQ(with(crossed, -1.0, 3.0, 0.0), wrong);
    EXPECT_EQ(with(crossed, 1.0, -4.0, 0.0), wrong); // 0
    // det B = 5 and Z = (-2/5, -1/5, 1): 0.16 is no double.
    const Dense fifths{{2.0, 1.0, 1.0}, {1.0, 3.0, 1.0}};
    EXPECT_EQ(with(fifths, -1.0, 0.0, 0.25), "");
    EXPECT_EQ(with(fifths, -1.0, 0.0, 0.125), wrong);
    EXPECT_EQ(with(fifths, -25.0, 0.0, 4.0), wrong); // 0
    EXPECT_EQ(with(fifths, -25.0, 1.0, 4.0), "");
    EXPECT_EQ(with({{1.0, 2.0, 1.0}, {2.0, 4.0, 1.0}}, 1.0, 1.0, 1.0), "a singular basis");
}

// The limit of the row is 1e-9, to the last bit, and nothing is added for the rounding of x.
TEST_F(ExactTerminal, ARowHasAnAbsoluteLimit) {
    a.x[0] = 2.0 - 0x1p-30;
    EXPECT_EQ(defect(), "");
    a.x[0] = std::nextafter(2.0 - 1e-9, 2.0);
    EXPECT_EQ(defect(), "");
    a.x[0] = 2.0 - 1e-9; // the double is further away than 1e-9, by 8e-17
    EXPECT_EQ(defect(), "beyond the tolerance: row 0");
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

// 10 m_0 is 1e-8 (1 for |g_0|, up to the change of c). A gradient of 1000 in another column does
// not make it larger.
TEST_F(ExactTerminal, TheReducedGradientOfABasicVariable) {
    for (const double other : {1.0, 1000.0}) {
        SCOPED_TRACE(other);
        q.cost[1] = other;
        a.z = {0.0, other - 1.0};
        q.cost[0] = 1.0 + 0.9e-8;
        EXPECT_EQ(defect(), "");
        q.cost[0] = 1.0 + 1.1e-8;
        EXPECT_EQ(defect(), "a reduced gradient that is not 0: variable 0");
    }
    a.z[0] = 1.1e-8;
    EXPECT_EQ(defect(), "a multiplier without a bound: variable 0");
}

TEST_F(ExactTerminal, TheMultiplierOfABound) {
    q.cost[1] = 1.0 - 0x1p-27; // 7.5e-9
    a.z[1] = -0x1p-27;
    EXPECT_EQ(defect(), "");
    a.z[1] = -0x1p-27 + 0x1p-31; // m_1 is 1e-9, about 2^-30
    EXPECT_EQ(defect(), "");
    a.z[1] = -0x1p-27 + 0x1p-29;
    EXPECT_EQ(defect(), "a multiplier that is not the reduced gradient: variable 1");
    q.cost[1] = 1.0 - 0x1p-26; // 1.5e-8
    a.z[1] = -0x1p-26;
    EXPECT_EQ(defect(), "a reduced gradient of the wrong sign: variable 1");
    a.z[1] = 0.0;
    EXPECT_EQ(defect(), "a multiplier that is not the reduced gradient: variable 1");
    q.upper[1] = 0.0; // fixed: the sign is free, the value is not
    EXPECT_EQ(defect(), "a multiplier that is not the reduced gradient: variable 1");
    a.z[1] = -0x1p-26;
    EXPECT_EQ(defect(), "");
}

// With c_1 = 2^60 + 1 as a sum of two terms no double is within m_1 of w_1; the nearest one is
// right and its neighbour is not. m_1 stays that of 1, because the large term is y a.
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

// The row is 2^-30 or 2^-29 above its side. Only the second is more than the tolerance 1e-9, and
// the size of its multiplier does not count.
TEST_F(ExactTerminal, ARowAwayFromItsSide) {
    for (const double y : {1e-12, 1.0, 1e17}) {
        SCOPED_TRACE(y);
        q.cost = {y, y};
        a.y = {y};
        a.x[0] = 2.0 + 0x1p-30;
        EXPECT_EQ(defect(), "");
        a.x[0] = 2.0 + 0x1p-29;
        EXPECT_EQ(defect(), "a multiplier and too far from its side: row 0");
    }
}

// Two equal sides hold the row wherever its slack stands, but a basic slack has the multiplier 0.
// Sides that cross within the tolerance are such a pair.
TEST_F(ExactTerminal, ARowWithEqualSidesHasAMultiplierWithoutWorking) {
    for (const double upper : {2.0, 2.0 - 0x1p-31}) {
        q = Qp({{1.0, 1.0}}, {{2.0, upper}}, {{0.0, 10.0}, {0.0, 10.0}});
        q.cost = {-1.0, -1.0};
        a = {{2.0, 0.0},      {-1.0}, {0.0, 0.0}, {kB, kN, LabelState::kSuperbasic},
             {kLo, kLo, kLo}, {}};
        EXPECT_EQ(defect(), "");
        a.state = {LabelState::kSuperbasic, kN, kB};
        EXPECT_EQ(defect(), "a multiplier without a working side: row 0");
    }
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
    EXPECT_EQ(defect(), "beyond the tolerance: row 0");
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
