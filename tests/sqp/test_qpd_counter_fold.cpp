// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// M8 QPD: the fold of the fourteen QPD counters into `SqpCounters::diagnostics.qpd`.
//
// `QpCounters` carries the QPD fields flat; `SqpCounters::diagnostics.qpd` is their sum over EVERY
// QP solve an SQP solve performs (primary, retry, SOC, elastic rungs, restoration). The table
// HVEN_QPD_COUNTERS_FIELDS names the fields in both structs, so a field added to one without the
// other fails to compile at the fold; the tests here pin the arithmetic (every field sums, none
// is dropped or swapped) and the off state (every field 0 with the QPD options off).

#include <cstdint>

#include <gtest/gtest.h>

#include <hven/core/ledger.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/sqp/sqp_solver_types.h>

#include "model/support/hs_problems.h"

namespace hven {
namespace {

TEST(QpdCounterFold, EveryFieldSumsFromQpCounters) {
    QpCounters one;
    Index next = 1;
#define HVEN_QPD_STAMP(f, absent, doc) one.diagnostics.f = next++;
    HVEN_QPD_COUNTERS_FIELDS(HVEN_QPD_STAMP)
#undef HVEN_QPD_STAMP
    QpdCounters total;
    detail::accumulate_qpd_counters(total, one);
    detail::accumulate_qpd_counters(total, one);
    Index expect = 1;
#define HVEN_QPD_CHECK(f, absent, doc)                                                             \
    EXPECT_EQ(total.f, 2 * expect) << #f;                                                          \
    ++expect;
    HVEN_QPD_COUNTERS_FIELDS(HVEN_QPD_CHECK)
#undef HVEN_QPD_CHECK
    EXPECT_EQ(static_cast<std::size_t>(expect - 1), kQpdCountersFieldCount);
}

TEST(QpdCounterFold, NestedFoldSumsEveryField) {
    QpdCounters a;
    QpdCounters b;
    Index next = 1;
#define HVEN_QPD_STAMP(f, absent, doc)                                                             \
    a.f = next;                                                                                    \
    b.f = 10 * next;                                                                               \
    ++next;
    HVEN_QPD_COUNTERS_FIELDS(HVEN_QPD_STAMP)
#undef HVEN_QPD_STAMP
    detail::accumulate_qpd_counters(a, b);
    Index k = 1;
#define HVEN_QPD_CHECK(f, absent, doc)                                                             \
    EXPECT_EQ(a.f, 11 * k) << #f;                                                                  \
    ++k;
    HVEN_QPD_COUNTERS_FIELDS(HVEN_QPD_CHECK)
#undef HVEN_QPD_CHECK
}

TEST(QpdCounterFold, OffIsZeroAndOnReachesTheTotal) {
    Index on_total = 0;
    for (int number : hven::test_support::hs_numbers()) {
        const auto p = hven::test_support::make_hs(number);
        SqpOptions off;
        off.common.max_iterations = 200;
        const SqpResult r_off =
            SqpSolver(off).solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
        // The fourteen option-gated fields are 0 with the options off; the cycle-proof three
        // (qp-degen D1) run on the default path and are not option-gated.
        QpdCounters gated = r_off.counters.diagnostics.qpd;
        gated.cycle_events = 0;
        gated.cycle_stops = 0;
        gated.point_memory_holds = 0;
        EXPECT_EQ(gated, QpdCounters{}) << "HS" << number;

        SqpOptions on = off;
        on.qp.degeneracy_repair_key = true;
        on.qp.degeneracy_drop_band = true;
        on.qp.degeneracy_ratio_band = true;
        on.qp.degeneracy_exchange_band = true;
        const SqpResult r_on =
            SqpSolver(on).solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
#define HVEN_QPD_SUM(f, absent, doc) on_total += r_on.counters.diagnostics.qpd.f;
        HVEN_QPD_COUNTERS_FIELDS(HVEN_QPD_SUM)
#undef HVEN_QPD_SUM
        // QPD-P is not in this arm: its three counters stay 0.
        EXPECT_EQ(r_on.counters.diagnostics.qpd.perturb_activations, 0) << "HS" << number;
    }
    EXPECT_GT(on_total, 0) << "no QPD counter moved over the whole battery";
}

// The fold is complete: the primary engine's per-subproblem ledger sees only the primary solves, so
// its QPD sum is a lower bound on the folded total (the difference is the SOC, elastic and
// restoration QPs the ledger does not see), and it never exceeds it, field by field.
TEST(QpdCounterFold, TotalIsAtLeastTheLedgerSumOnTheBattery) {
    Index strictly_more = 0;
    for (int number : hven::test_support::hs_numbers()) {
        const auto p = hven::test_support::make_hs(number);
        SqpOptions on;
        on.common.max_iterations = 200;
        on.qp.degeneracy_repair_key = true;
        on.qp.degeneracy_drop_band = true;
        on.qp.degeneracy_ratio_band = true;
        on.qp.degeneracy_exchange_band = true;
        SqpSolver solver(on);
        Ledger ledger;
        solver.attach_ledger(&ledger, "qpd");
        const SqpResult r =
            solver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
        QpdCounters led;
        for (const SolveRecord &rec : ledger.records()) {
            detail::accumulate_qpd_counters(led, rec.counters);
        }
#define HVEN_QPD_CMP(f, absent, doc)                                                               \
    EXPECT_GE(r.counters.diagnostics.qpd.f, led.f) << "HS" << number << " " #f;                    \
    strictly_more += r.counters.diagnostics.qpd.f > led.f ? 1 : 0;
        HVEN_QPD_COUNTERS_FIELDS(HVEN_QPD_CMP)
#undef HVEN_QPD_CMP
    }
    RecordProperty("fields_where_total_exceeds_ledger", static_cast<int>(strictly_more));
}

} // namespace
} // namespace hven
