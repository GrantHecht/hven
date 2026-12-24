// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// A workspace keeps memory from solve to solve and nothing else: with one that other problems have
// used, larger and smaller ones, some without an answer and some left by an exception, a solve does
// what it does with a new one, to the bit and in every event of its trace.

#include <cstdint>
#include <limits>
#include <stdexcept>
#include <utility>

#include <gtest/gtest.h>

#include "qp/support/kernel_repeat_support.h"

namespace {

using namespace hven::kernel_test::repeat;
using hven::kernel_test::kInf;

TEST(KernelWorkspace, NoResultDependsOnWhatItHeldBefore) {
    KernelWorkspace work;
    int answers = 0;
    int others = 0;
    for (std::uint64_t seed = 1; seed <= 60; ++seed) {
        const int n = 1 + static_cast<int>(seed * 7 % 9);
        const Problem a = make(seed, n, static_cast<int>(seed * 5 % 7));
        const Problem b = make(seed + 1000, 10 - n, static_cast<int>(seed * 3 % 6));
        SCOPED_TRACE(seed);

        const Solved a_alone = solve(a, {}, nullptr);
        const Solved b_alone = solve(b, {}, nullptr);
        Solved first = solve(a, {}, &work);
        expect_same(a_alone, first);
        KernelStart seeded{StartKind::kSeeded, first.r.x, first.r.labels};
        KernelStart warm{StartKind::kWarm, first.r.x, first.r.labels};
        work.take_back(std::move(first.r));
        expect_same(b_alone, solve(b, {}, &work));
        expect_same(a_alone, solve(a, {}, &work));
        // Left at an event of the start, of the loop or of the end.
        for (const int events : {1, 5, 17, 60}) {
            (void)leave_by_exception(b, work, events);
            expect_same(a_alone, solve(a, {}, &work));
        }
        if (!seeded.labels.state.empty()) {
            expect_same(solve(a, seeded, nullptr), solve(a, seeded, &work));
            expect_same(solve(a, warm, nullptr), solve(a, warm, &work));
        }
        ++(a_alone.r.status == KernelStatus::kOptimal ? answers : others);
    }
    // Both kinds of end have been before another solve.
    EXPECT_GT(answers, 10);
    EXPECT_GT(others, 0);
}

TEST(KernelWorkspace, AnInputThatIsRefusedLeavesNothing) {
    KernelWorkspace work;
    const Problem a = make(3, 5, 4);
    const Solved alone = solve(a, {}, nullptr);
    Problem bad = make(4, 8, 6);
    bad.values.back() = std::numeric_limits<double>::quiet_NaN(); // found after the matrix
    for (int k = 0; k < 2; ++k) {
        EXPECT_THROW((void)solve(bad, {}, &work), std::invalid_argument);
        expect_same(alone, solve(a, {}, &work));
    }
    Problem worse = make(5, 8, 6);
    worse.qp.row_lower.back() = kInf;
    EXPECT_THROW((void)solve(worse, {}, &work), std::invalid_argument);
    expect_same(alone, solve(a, {}, &work));
}

TEST(KernelWorkspace, AnExceptionInTheTraceLeavesTheSolve) {
    KernelWorkspace work;
    EXPECT_TRUE(leave_by_exception(make(3, 5, 4), work, 1));
}

} // namespace
