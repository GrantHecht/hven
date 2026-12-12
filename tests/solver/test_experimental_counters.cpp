// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// ExperimentalCounters against the PRODUCTION registry (empty at v0.2.0): the container's shape,
// the folds and every refusal it can reach. The registry probe (seam executable) covers the
// activation pass, written counters and the removal refusals.

#include <functional>
#include <stdexcept>
#include <string>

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

TEST(ExperimentalCounters, OnlyTheWitnessCountersAreLiveAndNoneIsWrittenByDefault) {
    // v0.2.0's live counters: the 26 qp.witness_* (step 9a), owned by a key whose default is off.
    EXPECT_EQ(hven::detail::kExperimentalCounterCount, 26U);
    for (std::size_t k = 1; k <= hven::detail::kExperimentalCounterCount; ++k)
        EXPECT_EQ(hven::detail::kExperimentalCounterRows[k].name.rfind("qp.witness_", 0), 0U)
            << hven::detail::kExperimentalCounterRows[k].name;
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
