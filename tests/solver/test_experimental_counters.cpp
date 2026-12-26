// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// ExperimentalCounters against the PRODUCTION registry (empty at v0.2.0): the container's shape,
// the folds and every refusal it can reach. The registry probe (seam executable) covers the
// activation pass, written counters and the removal refusals.

#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/core/experimental_counter_registry.h>
#include <hven/experimental/counters.h>
#include <hven/hven.h>

namespace {

using hven::ExperimentalCounters;

std::string refusal(const std::function<void()> &call) {
    try {
        call();
    } catch (const std::invalid_argument &e) {
        return e.what();
    }
    return "<no throw>";
}

HVEN_DETAIL_EXPERIMENTAL_COUNTER_TAG(Unknown, 999999u, "qp.not_a_counter")

TEST(ExperimentalCounters, AnUnknownIdOrNameRefusesNamingIt) {
    const ExperimentalCounters c;
    for (const std::string &m :
         {refusal([&] { (void)c.get<Unknown>(); }), refusal([&] { (void)c.written<Unknown>(); })})
        EXPECT_NE(m.find("experimental counter id 999999 is not known to hven"), std::string::npos)
            << m;
    for (const std::string &m : {refusal([&] { (void)c.get("qp.not_a_counter"); }),
                                 refusal([&] { (void)c.written("qp.not_a_counter"); })})
        EXPECT_NE(m.find("experimental counter 'qp.not_a_counter' is not known to hven"),
                  std::string::npos)
            << m;
}

TEST(ExperimentalCounters, TheLiveCountersAreTheWitnessAndExactStepSetsAndNoneIsWrittenByDefault) {
    // v0.2.0's live counters: the 26 qp.witness_* (step 9a), owned by
    // qp.stationarity_witness_reading (id 1), then the six exact-face-step counters (step 9c),
    // owned by qp.converged_refinement (id 2); both owners default off. Then 0.2.1's eight
    // interior-point line-search counters (ids 33-40), the free-mode reset counter (41) and the
    // three curvature-test counters (42-44), the accepted second-order corrections (45) and the
    // step residual test's refinement solves and fresh analyses (46-47), and 0.2.2's four SQP
    // box-projection counters (48-51), below.
    EXPECT_EQ(hven::detail::kExperimentalCounterCount, 55U);
    const std::vector<std::string> exact_step = {"qp.dead_end_farkas_certificates",
                                                 "qp.dead_end_uncertified_violations",
                                                 "qp.probe_unverified_restores",
                                                 "qp.ascent_saddle_rides",
                                                 "qp.ascent_refusals",
                                                 "qp.row_accuracy_polish_opens"};
    for (std::uint32_t id = 1; id <= 32; ++id) {
        const auto *r = hven::detail::find_experimental_counter(id);
        ASSERT_NE(r, nullptr) << id;
        if (id <= 26) {
            EXPECT_EQ(r->name.rfind("qp.witness_", 0), 0U) << r->name;
            EXPECT_EQ(r->owner, 1u) << r->name;
        } else {
            EXPECT_EQ(r->name, exact_step[id - 27]);
            EXPECT_EQ(r->owner, 2u) << r->name;
        }
        EXPECT_EQ(r->slot, id - 1) << r->name;
    }
    // 0.2.1: the interior-point line search (ipm.line_search_alpha_min, id 7). The first three are
    // unowned -- written by every interior-point solve -- the last five owned by the key.
    const std::vector<std::pair<std::string, std::uint32_t>> ipm = {
        {"ipm.untested_step_commits", 0u},
        {"ipm.line_search_exhausted_ladders", 0u},
        {"ipm.line_search_rungs_tested", 0u},
        {"ipm.line_search_alpha_min_exits", 7u},
        {"ipm.line_search_failure_exits", 7u},
        {"ipm.line_search_tiny_steps", 7u},
        {"ipm.line_search_watchdog_steps", 7u},
        {"ipm.line_search_soft_steps", 7u},
        {"ipm.acceptance_free_mu_resets", 8u},
        {"ipm.curvature_tests", 9u},
        {"ipm.curvature_test_failures", 9u},
        {"ipm.curvature_tests_unknown_pivots", 9u},
        {"ipm.second_order_corrections_accepted", 7u},
        {"ipm.step_refinement_solves", 25u},
        {"ipm.step_reanalyses", 25u}};
    for (std::uint32_t id = 33; id <= 47; ++id) {
        const auto *r = hven::detail::find_experimental_counter(id);
        ASSERT_NE(r, nullptr) << id;
        EXPECT_EQ(r->name, ipm[id - 33].first);
        EXPECT_EQ(r->owner, ipm[id - 33].second) << r->name;
        EXPECT_EQ(r->layers, hven::detail::kCounterLayerIpm) << r->name;
        EXPECT_EQ(r->slot, id - 1) << r->name;
    }
    // 0.2.2: the SQP trial's box projection, unowned (written by every SQP solve).
    const std::vector<std::string> sqp = {
        "sqp.box_projected_steps", "sqp.box_projection_peak_change_eps",
        "sqp.box_projection_refused_steps", "sqp.box_projection_converged_steps"};
    for (std::uint32_t id = 48; id <= 51; ++id) {
        const auto *r = hven::detail::find_experimental_counter(id);
        ASSERT_NE(r, nullptr) << id;
        EXPECT_EQ(r->name, sqp[id - 48]);
        EXPECT_EQ(r->owner, 0u) << r->name;
        EXPECT_EQ(r->layers, hven::detail::kCounterLayerSqp) << r->name;
        EXPECT_EQ(r->slot, id - 1) << r->name;
    }
    // 0.2.3: written only by a solve that has something to write.
    const std::vector<std::string> on_use = {"sqp.repeated_qp_ends", "sqp.unjudged_qp_list_peak",
                                             "sqp.standing_price_fits",
                                             "sqp.standing_price_fit_adoptions"};
    for (std::uint32_t id = 52; id <= 55; ++id) {
        const auto *r = hven::detail::find_experimental_counter(id);
        ASSERT_NE(r, nullptr) << id;
        EXPECT_EQ(r->name, on_use[id - 52]);
        EXPECT_EQ(r->owner, 0u) << r->name;
        EXPECT_EQ(r->layers, hven::detail::kCounterLayerSqp | hven::detail::kCounterLayerOnUse)
            << r->name;
        EXPECT_EQ(r->slot, id - 1) << r->name;
    }
    EXPECT_EQ(hven::detail::kExperimentalCounterTombstoneCount, 0U);
    EXPECT_TRUE(ExperimentalCounters{}.written().empty());
    EXPECT_TRUE(hven::removed_experimental_counters().empty());
}

TEST(ExperimentalCounters, PlusEqualsSumsSlotsAndOrsWrittenBits) {
    using A = hven::detail::ExperimentalCounterAccess;
    ExperimentalCounters a, b;
    hven::detail::exp_slot(a, 3) = 2;
    A::mark_written(a, 3);
    hven::detail::exp_slot(b, 3) = 5;
    hven::detail::exp_slot(b, 70) = 1;
    A::mark_written(b, 70);
    a += b;
    EXPECT_EQ(A::slot(a, 3), 7);
    EXPECT_EQ(A::slot(a, 70), 1);
    EXPECT_TRUE(A::is_written(a, 3));
    EXPECT_TRUE(A::is_written(a, 70));
    EXPECT_FALSE(A::is_written(a, 4));
    EXPECT_NE(a, b);
    ExperimentalCounters c = a; // copy is whole-store equality
    EXPECT_EQ(c, a);
    A::mark_written(c, 127);
    EXPECT_NE(c, a) << "== compares the written bits too";
}

TEST(ExperimentalCounters, ClearSlotsAreZeroIsTheEmissionInvariant) {
    ExperimentalCounters a;
    EXPECT_TRUE(hven::detail::experimental_clear_slots_are_zero(a));
    hven::detail::exp_slot(a, 64) = 1;
    EXPECT_FALSE(hven::detail::experimental_clear_slots_are_zero(a));
    hven::detail::ExperimentalCounterAccess::mark_written(a, 64);
    EXPECT_TRUE(hven::detail::experimental_clear_slots_are_zero(a));
}

// The stable layout: 128 Index slots plus a 128-bit written bitmap (Linux x86-64, observed).
#if defined(__linux__) && defined(__x86_64__)
static_assert(sizeof(ExperimentalCounters) == 1040, "ExperimentalCounters' layout moved");
#endif
static_assert(hven::kExperimentalCounterSlots == 128);

} // namespace
