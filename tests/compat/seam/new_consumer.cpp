// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// THE OLD-OBJECT SIMULATION, new half: this TU plays an object compiled against the CURRENT
// release's <hven/experimental/options.h> (the retyped key under its new tag ProbeRetypedV2),
// linked into one executable with the old half. The mixed old-header / new-header link-and-run
// case: the shared tag has one identical definition in both TUs, the retyped key has two distinct
// tag names, and the library defines no tag type, so the program has one definition of every type.

#include <string>

#include <gtest/gtest.h>

#include <hven/detail/core/experimental_counter_registry.h>
#include <hven/detail/solver/experimental_resolved.h>
#include <hven/experimental/counters.h>
#include <hven/experimental/options.h>
#include <hven/hven.h>

#include "consumers.h"

#ifndef HVEN_TESTING
#error "the old-object simulation needs the HVEN_TESTING registry's probe rows"
#endif

namespace compat_tags {
// The "new header": the shared key (identical to the old TU's) and the retyped key's successor.
HVEN_DETAIL_EXPERIMENTAL_TAG(ProbeDefault, 4294967280u, "test.probe_default", bool)
HVEN_DETAIL_EXPERIMENTAL_TAG(ProbeRetypedV2, 4294967282u, "test.probe_retyped", double)
// The shared live counter (identical to the old TU's); the removed one is not in this header.
HVEN_DETAIL_EXPERIMENTAL_COUNTER_TAG(ProbeCounterLive, 4294967270u, "test.probe_counter_live")
} // namespace compat_tags

namespace {

TEST(NewConsumer, TheRetypedKeyRoundTripsUnderItsNewTag) {
    hven::ExperimentalOptions o;
    o.set<compat_tags::ProbeRetypedV2>(0.5);
    EXPECT_EQ(o.get<compat_tags::ProbeRetypedV2>(), 0.5);
    EXPECT_EQ(o.get("test.probe_retyped"), "0.5");
    EXPECT_TRUE(o.get<compat_tags::ProbeDefault>());
}

TEST(MixedLink, OptionsCrossBetweenTheOldAndTheNewObject) {
    // Old -> new: the shared key set through the old tag reads through the new one.
    const hven::SqpOptions from_old = compat::old_consumer_options();
    EXPECT_FALSE(compat::new_consumer_reads_default(from_old));
    // New -> old: the double key set through the new tag is read, validated and copied by the old
    // object, which has no tag for it.
    const hven::SqpOptions from_new = compat::new_consumer_options();
    EXPECT_EQ(compat::old_consumer_reads_retyped(from_new), "0.5");
    EXPECT_EQ(hven::detail::resolve_sqp_experimental(from_new.experimental).probe_retyped, 0.5);
}

TEST(MixedLink, CountersCrossBetweenTheOldAndTheNewObject) {
    const hven::ExperimentalCounters c = compat::new_consumer_counters();
    EXPECT_TRUE(c.written<compat_tags::ProbeCounterLive>());
    EXPECT_EQ(c.get<compat_tags::ProbeCounterLive>(), 4);
    EXPECT_EQ(compat::old_consumer_reads_live_counter(c), 4);
}

} // namespace

namespace compat {

hven::SqpOptions new_consumer_options() {
    hven::SqpOptions o;
    o.experimental.set<compat_tags::ProbeRetypedV2>(0.5);
    return o;
}

bool new_consumer_reads_default(const hven::SqpOptions &o) {
    return o.experimental.get<compat_tags::ProbeDefault>();
}

hven::ExperimentalCounters new_consumer_counters() {
    hven::ExperimentalCounters c;
    hven::detail::activate_experimental_counter_layer(c, hven::detail::kCounterLayerTest,
                                                      [](std::uint32_t) { return false; });
    hven::detail::exp_slot(
        c, hven::detail::experimental_counter_slot(compat_tags::ProbeCounterLive::id)) += 4;
    return c;
}

} // namespace compat
