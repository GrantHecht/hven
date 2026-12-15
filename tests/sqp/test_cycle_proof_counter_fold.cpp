// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The fold of the QPD-P perturbation and cycle-proof memory counters into
// `SqpCounters::diagnostics` (detail::accumulate_cycle_proof_counters). `QpCounters::diagnostics`
// carries the six per QP solve; the SQP fields of the same names are their sum over EVERY QP solve
// an SQP solve performs (primary, retry, SOC, elastic rungs, restoration). Until M8 step 9b they
// were the nested `qpd` group; the tests pin the arithmetic: every field sums, none is dropped or
// swapped, in both overloads.

#include <array>
#include <cstddef>

#include <gtest/gtest.h>

#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/sqp/sqp_solver_types.h>

namespace hven {
namespace {

#define HVEN_TEST_CYCLE_PROOF_FIELDS(X)                                                            \
    X(perturb_activations)                                                                         \
    X(perturb_resets)                                                                              \
    X(perturb_resumes)                                                                             \
    X(cycle_events)                                                                                \
    X(cycle_stops)                                                                                 \
    X(point_memory_holds)

TEST(CycleProofCounterFold, EveryFieldSumsFromQpCounters) {
    QpCounters one;
    Index next = 1;
#define HVEN_STAMP(f) one.diagnostics.f = next++;
    HVEN_TEST_CYCLE_PROOF_FIELDS(HVEN_STAMP)
#undef HVEN_STAMP
    SqpDiagnosticCounters total;
    detail::accumulate_cycle_proof_counters(total, one);
    detail::accumulate_cycle_proof_counters(total, one);
    Index expect = 1;
#define HVEN_CHECK(f)                                                                              \
    EXPECT_EQ(total.f, 2 * expect) << #f;                                                          \
    ++expect;
    HVEN_TEST_CYCLE_PROOF_FIELDS(HVEN_CHECK)
#undef HVEN_CHECK
    EXPECT_EQ(expect - 1, 6);
}

TEST(CycleProofCounterFold, RestorationFoldSumsEveryField) {
    SqpDiagnosticCounters a;
    SqpDiagnosticCounters b;
    Index next = 1;
#define HVEN_STAMP(f)                                                                              \
    a.f = next;                                                                                    \
    b.f = 10 * next;                                                                               \
    ++next;
    HVEN_TEST_CYCLE_PROOF_FIELDS(HVEN_STAMP)
#undef HVEN_STAMP
    detail::accumulate_cycle_proof_counters(a, b);
    Index k = 1;
#define HVEN_CHECK(f)                                                                              \
    EXPECT_EQ(a.f, 11 * k) << #f;                                                                  \
    ++k;
    HVEN_TEST_CYCLE_PROOF_FIELDS(HVEN_CHECK)
#undef HVEN_CHECK
}

#undef HVEN_TEST_CYCLE_PROOF_FIELDS

} // namespace
} // namespace hven
