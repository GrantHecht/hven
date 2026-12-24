// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The first basis of the QP kernel: the triangular crash and the crash from a guess.

#include <limits>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/crash.h>

#include "qp/support/basis_layer_test_support.h"
#include "qp/support/basis_test_support.h"

namespace {

using namespace hven::detail::kernel;
using hven::basis_test::Problem;
using hven::basis_test::Scene;
using S = LabelState;
using Side = NonbasicSide;

std::vector<Index> basic_labels(const StartingLabels &s) {
    std::vector<Index> out;
    for (std::size_t l = 0; l < s.state.size(); ++l) {
        if (s.state[l] == S::kBasic) {
            out.push_back(static_cast<Index>(l));
        }
    }
    return out;
}

// Column 0 has entries in both equality rows, columns 1 and 2 in one each. Column 1 comes first;
// that makes column 0 a candidate, and it goes before column 2.
TEST(KernelCrash, CandidatesAreDeterminedAnewAfterEveryChoice) {
    Scene t(Problem::from_rows({{1.0, 1.0, 0.0}, {1.0, 0.0, 1.0}}));
    t.fix(3, 0.0);
    t.fix(4, 0.0);
    const StartingLabels s = cold_crash(t.p.view(), t.box(), t.x);
    EXPECT_EQ(basic_labels(s), (std::vector<Index>{0, 1}));
    EXPECT_EQ(s.state[3], S::kNonbasic);
    EXPECT_EQ(s.state[4], S::kNonbasic);
    const StartingLabels again = cold_crash(t.p.view(), t.box(), t.x);
    EXPECT_EQ(again.state, s.state);
}

TEST(KernelCrash, InequalityRowsStartWithTheirSlack) {
    const Scene t(Problem::from_rows({{1.0, 2.0}, {3.0, 0.0}}));
    EXPECT_EQ(basic_labels(cold_crash(t.p.view(), t.box(), t.x)), (std::vector<Index>{2, 3}));
}

// The entry in the equality row is compared with the whole column.
TEST(KernelCrash, ASmallEntryIsNoPivot) {
    Scene t(Problem::from_rows({{0.0625, 0.125}, {1.0, 1.0}}));
    t.fix(2, 0.0);
    EXPECT_EQ(basic_labels(cold_crash(t.p.view(), t.box(), t.x)), (std::vector<Index>{1, 3}));
}

TEST(KernelCrash, AFixedVariableIsNeverBasic) {
    Scene t(Problem::from_rows({{1.0, 1.0}}));
    t.fix(0, 0.0);
    t.fix(2, 0.0);
    const StartingLabels s = cold_crash(t.p.view(), t.box(), t.x);
    EXPECT_EQ(basic_labels(s), (std::vector<Index>{1}));
    EXPECT_EQ(s.state[0], S::kNonbasic);
}

// An equality row without a candidate keeps its slack.
TEST(KernelCrash, AnUncoveredRowKeepsItsSlack) {
    Scene t(Problem::from_rows({{1.0, 1.0}, {1.0, 1.0}}));
    t.fix(2, 0.0);
    t.fix(3, 0.0);
    EXPECT_EQ(basic_labels(cold_crash(t.p.view(), t.box(), t.x)), (std::vector<Index>{2, 3}));
}

TEST(KernelCrash, OnlyAValueExactlyOnABoundIsNonbasic) {
    Scene t(Problem::from_rows({{1.0, 1.0, 1.0, 1.0}}));
    t.x = {-10.0, 10.0, 0.0, 9.999999999999998};
    const StartingLabels s = cold_crash(t.p.view(), t.box(), t.x);
    EXPECT_EQ(s.state[0], S::kNonbasic);
    EXPECT_EQ(s.side[0], Side::kLower);
    EXPECT_EQ(s.state[1], S::kNonbasic);
    EXPECT_EQ(s.side[1], Side::kUpper);
    EXPECT_EQ(s.state[2], S::kSuperbasic);
    EXPECT_EQ(s.state[3], S::kSuperbasic);
}

TEST(KernelCrash, SeededRowsThatDependReleaseOne) {
    const Scene t(Problem::from_rows({{1.0, 2.0}, {2.0, 4.0}, {1.0, 0.0}}));
    const StartingLabels seed{
        {S::kSuperbasic, S::kSuperbasic, S::kNonbasic, S::kNonbasic, S::kBasic},
        std::vector<Side>(5, Side::kUpper)};
    hven::detail::basis::BasisFactor factor;
    const SeededCrash c = seeded_crash(t.p.view(), t.box(), t.x, seed, {}, factor);
    ASSERT_EQ(c.reason, hven::detail::basis::BasisReason::kNone);
    EXPECT_FALSE(c.failed);
    EXPECT_EQ(c.rows_released, 1);
    EXPECT_EQ(basic_labels(c.labels).size(), 3U);
    EXPECT_EQ(c.labels.state[4], S::kBasic);
    // One row of the pair works, at the side of the guess, and one structural is basic.
    const std::size_t works = c.labels.state[2] == S::kNonbasic ? 2 : 3;
    EXPECT_EQ(c.labels.state[works], S::kNonbasic);
    EXPECT_EQ(c.labels.side[works], Side::kUpper);
    EXPECT_NE(c.labels.state[0] == S::kBasic, c.labels.state[1] == S::kBasic);
}

// A held structural is not offered as a basic one, even if the row then keeps its slack.
TEST(KernelCrash, AHeldBoundStays) {
    const Scene t(Problem::from_rows({{1.0, 0.0}}));
    const StartingLabels seed{{S::kNonbasic, S::kSuperbasic, S::kNonbasic},
                              {Side::kUpper, Side::kLower, Side::kLower}};
    hven::detail::basis::BasisFactor factor;
    const SeededCrash c = seeded_crash(t.p.view(), t.box(), t.x, seed, {}, factor);
    EXPECT_EQ(c.labels.state[0], S::kNonbasic);
    EXPECT_EQ(c.labels.side[0], Side::kUpper);
    EXPECT_EQ(c.labels.state[2], S::kBasic);
    EXPECT_EQ(c.rows_released, 1);
}

TEST(KernelCrash, RefusesInconsistentSizes) {
    const Scene t(Problem::from_rows({{1.0, 1.0}}));
    EXPECT_THROW((void)cold_crash(t.p.view(), t.box(), std::vector<double>{0.0}),
                 std::invalid_argument);
    const StartingLabels seed{{S::kBasic}, {Side::kLower}};
    hven::detail::basis::BasisFactor factor;
    EXPECT_THROW((void)seeded_crash(t.p.view(), t.box(), t.x, seed, {}, factor),
                 std::invalid_argument);
}

} // namespace
