// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// A workspace keeps memory from solve to solve and nothing else: with one that other problems have
// used, larger and smaller ones, some without an answer and some left by an exception, a solve does
// what it does with a new one, to the bit and in every event of its trace.

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "qp/support/kernel_repeat_support.h"

namespace {

using namespace hven::kernel_test::repeat;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;

// A solve on `work` that ends early: by the iteration limit, or by a stop request that is made
// from the trace at its `events`-th event. The result goes back, as a caller's does.
KernelReason end_early(const Problem &p, KernelWorkspace &work, int max_iterations, int events,
                       basis::BasisLayer &layer) {
    std::atomic<bool> stop{false};
    KernelOptions o;
    o.max_iterations = max_iterations;
    o.stop = &stop;
    o.trace = [&](const TraceEvent &) { stop = stop || --events == 0; };
    KernelResult r = minimize(p.input(), {}, o, layer, work);
    const KernelReason reason = r.reason;
    work.take_back(std::move(r));
    return reason;
}

// How often each of the two has ended a solve.
struct EndedEarly {
    int by_limit = 0;
    int by_stop = 0;

    // Both on `b`, each before a solve of `a` that `then` makes and compares.
    template <class Layer, class Then>
    void before(const Problem &b, KernelWorkspace &work, Layer &&layer, Then &&then) {
        constexpr int kNever = 1 << 20;
        // With a limit of 1, phase 1's half of it can be what ends the solve.
        const KernelReason limited = end_early(b, work, 1, kNever, layer());
        by_limit += limited == KernelReason::kIterationCap || limited == KernelReason::kPhase1Budget
                        ? 1
                        : 0;
        then();
        by_stop += end_early(b, work, kNever, 3, layer()) == KernelReason::kStopRequested ? 1 : 0;
        then();
    }
};

TEST(KernelWorkspace, NoResultDependsOnWhatItHeldBefore) {
    KernelWorkspace work;
    EndedEarly early;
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
        basis::BasisLayer own;
        const auto fresh = [&own]() -> basis::BasisLayer & {
            own.restart({});
            return own;
        };
        early.before(b, work, fresh, [&] { expect_same(a_alone, solve(a, {}, &work)); });
        if (!seeded.labels.state.empty()) {
            expect_same(solve(a, seeded, nullptr), solve(a, seeded, &work));
            expect_same(solve(a, warm, nullptr), solve(a, warm, &work));
        }
        ++(a_alone.r.status == KernelStatus::kOptimal ? answers : others);
    }
    // Both kinds of end have been before another solve.
    EXPECT_GT(answers, 10);
    EXPECT_GT(others, 0);
    EXPECT_GT(early.by_limit, 10);
    EXPECT_GT(early.by_stop, 10);
}

// At x = 0 every side of the box holds with the multiplier 0, and H is indefinite as a rule: the
// end passes the four tests without a verified second order, and the search for a way down works in
// the vectors that are kept.
TEST(KernelWorkspace, ASearchForAWayDownLeavesNothing) {
    const auto saddle = [](std::uint64_t seed, int n, int m) {
        Problem p = make(seed, n, m);
        std::fill(p.qp.cost.begin(), p.qp.cost.end(), 0.0);
        std::fill(p.qp.lower.begin(), p.qp.lower.end(), 0.0);
        std::fill(p.qp.row_lower.begin(), p.qp.row_lower.end(), -1.0);
        std::fill(p.qp.row_upper.begin(), p.qp.row_upper.end(), 1.0);
        return p;
    };
    KernelWorkspace work;
    Index searches = 0;
    Index kept = 0;
    Index left = 0;
    for (std::uint64_t seed = 1; seed <= 60; ++seed) {
        SCOPED_TRACE(seed);
        const int n = 2 + static_cast<int>(seed * 7 % 9);
        const Problem a = saddle(seed, n, static_cast<int>(seed * 5 % 7));
        const Problem b = saddle(seed + 1000, 12 - n, static_cast<int>(seed * 3 % 6));
        const Solved a_alone = solve(a, {}, nullptr);
        const Solved b_alone = solve(b, {}, nullptr);
        Solved first = solve(a, {}, &work);
        expect_same(a_alone, first);
        work.take_back(std::move(first.r));
        expect_same(b_alone, solve(b, {}, &work));
        expect_same(a_alone, solve(a, {}, &work));
        for (const Solved *s : {&a_alone, &b_alone}) {
            searches += s->r.search.searches;
            kept += s->r.search.kept;
            left += s->r.left_end.has_value() ? 1 : 0;
        }
    }
    EXPECT_GT(searches, 20);
    EXPECT_GT(kept, 0);
    EXPECT_GT(left, 0);
}

// min x with 3x >= 2^25 and H = 0, from the double nearest to the answer. It misses the row by more
// than the tolerance, so the multiplier 1/3 is that of the second reading of the columns.
TEST(KernelWorkspace, TheSecondReadingOfARowLeavesNothing) {
    Problem a{Qp{{{3.0}}, {{0x1p25, kInf}}, {{-kInf, kInf}}}, {0, 1}, {0}, {0.0}};
    a.qp.cost = {1.0};
    KernelStart start{StartKind::kWarm, {0x1p25 / 3.0}, {}};
    start.labels.state = {LabelState::kBasic, LabelState::kNonbasic};
    start.labels.side.assign(2, NonbasicSide::kLower);
    const Solved a_alone = solve(a, start, nullptr);
    ASSERT_TRUE(a_alone.r.finished.has_value());
    EXPECT_EQ(a_alone.r.finished->caps.by_column.rows_off_side, 1);
    EXPECT_EQ(a_alone.r.row_multipliers, std::vector<double>{1.0 / 3.0});
    KernelWorkspace work;
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        SCOPED_TRACE(seed);
        const Problem b =
            make(seed, 2 + static_cast<int>(seed % 8), 1 + static_cast<int>(seed % 6));
        expect_same(solve(b, {}, nullptr), solve(b, {}, &work));
        expect_same(a_alone, solve(a, start, &work));
    }
}

// A variable in no term is left aside where the second order is read, also with the label of a
// temporary.
TEST(KernelWorkspace, AnEmptyColumnLeavesNothing) {
    KernelWorkspace work;
    int left_aside = 0;
    for (std::uint64_t seed = 1; seed <= 60; ++seed) {
        SCOPED_TRACE(seed);
        const int n = 2 + static_cast<int>(seed * 7 % 8);
        const Problem a = with_an_empty_column(make(seed, n, static_cast<int>(seed * 5 % 7)));
        const Problem b = make(seed + 1000, 11 - n, static_cast<int>(seed * 3 % 6));
        const Solved a_alone = solve(a, {}, nullptr);
        expect_same(solve(b, {}, nullptr), solve(b, {}, &work));
        expect_same(a_alone, solve(a, {}, &work));
        left_aside += a_alone.r.finished.has_value() &&
                      a_alone.r.labels.state[0] == LabelState::kTemporary &&
                      a_alone.r.finished->evidence.columns_aside > 0;
    }
    EXPECT_GT(left_aside, 0);
}

// A, B, A on one layer that is started anew each time.
TEST(KernelWorkspace, ARestartedLayerIsANewOne) {
    KernelWorkspace work;
    EndedEarly early;
    basis::BasisLayer layer;
    const auto restarted = [&layer]() -> basis::BasisLayer & {
        layer.restart({});
        EXPECT_FALSE(layer.condition_record().has_value());
        EXPECT_TRUE(layer.labels().empty());
        EXPECT_TRUE(layer.states().empty());
        EXPECT_FALSE(layer.factor().usable());
        EXPECT_EQ(layer.factor().counters().working_factorizations, 0);
        EXPECT_EQ(layer.factor().counters().solves, 0);
        return layer;
    };
    for (std::uint64_t seed = 1; seed <= 60; ++seed) {
        SCOPED_TRACE(seed);
        const int n = seed % 6 == 0 ? 24 : 1 + static_cast<int>(seed * 7 % 9);
        const Problem a = make(seed, n, seed % 6 == 0 ? 15 : static_cast<int>(seed * 5 % 7));
        const Problem b = make(seed + 1000, 25 - n, static_cast<int>(seed * 3 % 6));
        const Solved a_alone = solve(a, {}, nullptr);
        const Solved b_alone = solve(b, {}, nullptr);
        expect_same(a_alone, solve_on(restarted(), a, {}, nullptr));
        expect_same(b_alone, solve_on(restarted(), b, {}, nullptr));
        expect_same(a_alone, solve_on(restarted(), a, {}, nullptr));
        for (const int events : {1, 5, 17, 60}) {
            (void)leave_by_exception(b, work, events, restarted());
            expect_same(a_alone, solve_on(restarted(), a, {}, &work));
        }
        early.before(b, work, restarted,
                     [&] { expect_same(a_alone, solve_on(restarted(), a, {}, &work)); });
        if (!a_alone.r.labels.state.empty()) {
            const KernelStart seeded{StartKind::kSeeded, a_alone.r.x, a_alone.r.labels};
            const KernelStart warm{StartKind::kWarm, a_alone.r.x, a_alone.r.labels};
            expect_same(solve(a, seeded, nullptr), solve_on(restarted(), a, seeded, &work));
            expect_same(solve(a, warm, nullptr), solve_on(restarted(), a, warm, &work));
        }
    }
    EXPECT_GT(early.by_limit, 10);
    EXPECT_GT(early.by_stop, 10);
}

// With the certificate asked for and without: the word may be the stronger one, and nothing else is
// different, in the solve itself, in the next one from its labels on the layer and the workspace
// that it leaves, and in one of another problem after them.
TEST(KernelWorkspace, TheCertificateChangesTheWordAlone) {
    using Report = hc::SecondOrder;
    KernelOptions with;
    with.certify_second_order = true;
    int certified = 0;
    const auto compare = [&](const Solved &plain, Solved asked) {
        if (asked.r.finished && asked.r.finished->report == Report::kCertified) {
            asked.r.finished->report = Report::kIndicated;
            ++certified;
        }
        expect_same(plain, asked);
    };
    for (std::uint64_t seed = 1; seed <= 60; ++seed) {
        SCOPED_TRACE(seed);
        const int n = 1 + static_cast<int>(seed * 7 % 9);
        const int m = static_cast<int>(seed * 5 % 7);
        const Problem a = make(seed, n, m);
        Problem next = a; // the next subproblem of a caller
        for (double &c : next.qp.cost) {
            c += 0.0625;
        }
        basis::BasisLayer layers[2];
        KernelWorkspace work[2];
        const Solved plain = solve_on(layers[0], a, {}, &work[0]);
        const Solved asked = solve_on(layers[1], a, {}, &work[1], with);
        compare(plain, asked);
        if (plain.r.labels.state.empty()) {
            continue;
        }
        const KernelStart warm{StartKind::kWarm, plain.r.x, plain.r.labels};
        compare(solve_on(layers[0], next, warm, &work[0]),
                solve_on(layers[1], next, warm, &work[1], with));
        layers[0].restart({});
        layers[1].restart({});
        const Problem b = make(seed + 1000, 10 - n, static_cast<int>(seed * 3 % 6));
        compare(solve_on(layers[0], b, {}, &work[0]), solve_on(layers[1], b, {}, &work[1], with));
    }
    EXPECT_GT(certified, 40);
}

// Options that the LU library refuses are refused here too, and the layer goes on as it was.
TEST(KernelWorkspace, ARefusedRestartChangesNothing) {
    const Problem a = make(12, 24, 15);
    basis::BasisLayer layer;
    const Solved first = solve_on(layer, a, {}, nullptr);
    const std::vector<basis::Index> labels(layer.labels().begin(), layer.labels().end());
    basis::BasisOptions bad;
    bad.max_updates = -1;
    EXPECT_THROW(basis::BasisLayer{bad}, std::invalid_argument);
    EXPECT_THROW(layer.restart(bad), std::invalid_argument);
    EXPECT_TRUE(
        std::equal(labels.begin(), labels.end(), layer.labels().begin(), layer.labels().end()));
    const KernelStart warm{StartKind::kWarm, first.r.x, first.r.labels};
    basis::BasisLayer other;
    (void)solve_on(other, a, {}, nullptr);
    expect_same(solve_on(other, a, warm, nullptr), solve_on(layer, a, warm, nullptr));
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
