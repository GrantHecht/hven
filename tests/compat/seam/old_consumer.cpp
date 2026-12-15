// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// THE OLD-OBJECT SIMULATION, old half (docs/testing.md; design: patch compatibility, the object
// rule). This TU plays an object compiled against an OLDER release's <hven/experimental/options.h>:
// its tag list is written with the production tag macro, and the library it runs against (the
// HVEN_TESTING recompile, whose registry probe rows describe a LATER release) has since flipped
// `test.probe_default` to true, retyped `test.probe_retyped` bool -> double (new id, new tag
// ProbeRetypedV2) and removed `test.probe_removed`. The object rule: this object sees the later
// release's default, and a refusal naming the change for every typed call on a retyped or removed
// key. The same for experimental COUNTERS: the shared live counter (`test.probe_counter_live`)
// reads the value the library wrote, and the counter the later release removed
// (`test.probe_counter_removed`) refuses every typed read with the removal.

#include <functional>
#include <stdexcept>
#include <string>

#include <gtest/gtest.h>

#include <hven/detail/solver/experimental_resolved.h>
#include <hven/experimental/counters.h>
#include <hven/experimental/options.h>
#include <hven/hven.h>

#include "consumers.h"

#ifndef HVEN_TESTING
#error "the old-object simulation needs the HVEN_TESTING registry's probe rows"
#endif

namespace compat_tags {
// The "old header": the key list of the earlier release. ProbeDefault's definition is identical
// in the new TU (one definition of every type in the program).
HVEN_DETAIL_EXPERIMENTAL_TAG(ProbeDefault, 4294967280u, "test.probe_default", bool)
HVEN_DETAIL_EXPERIMENTAL_TAG(ProbeRetyped, 4294967281u, "test.probe_retyped", bool)
HVEN_DETAIL_EXPERIMENTAL_TAG(ProbeRemoved, 4294967283u, "test.probe_removed", bool)
HVEN_DETAIL_EXPERIMENTAL_COUNTER_TAG(ProbeCounterLive, 4294967270u, "test.probe_counter_live")
HVEN_DETAIL_EXPERIMENTAL_COUNTER_TAG(ProbeCounterRemoved, 4294967273u, "test.probe_counter_removed")
} // namespace compat_tags

namespace {

std::string refusal(const std::function<void()> &call) {
    try {
        call();
    } catch (const std::invalid_argument &e) {
        return e.what();
    }
    return "<no throw>";
}

bool has(const std::string &text, const std::string &part) {
    return text.find(part) != std::string::npos;
}

TEST(OldConsumer, SeesTheLibrarysDefaultNotItsHeaders) {
    // The old header carries no default: get<> reads the running library's (flipped) one.
    hven::ExperimentalOptions o;
    EXPECT_TRUE(o.get<compat_tags::ProbeDefault>());
    EXPECT_FALSE(o.is_set<compat_tags::ProbeDefault>());
    o.set<compat_tags::ProbeDefault>(false);
    EXPECT_FALSE(o.get<compat_tags::ProbeDefault>());
    o.reset<compat_tags::ProbeDefault>();
    EXPECT_TRUE(o.get<compat_tags::ProbeDefault>());
}

TEST(OldConsumer, EveryTypedCallOnARetypedKeyRefusesNamingTheNewType) {
    hven::ExperimentalOptions o;
    using K = compat_tags::ProbeRetyped;
    for (const std::string &m :
         {refusal([&] { o.set<K>(true); }), refusal([&] { (void)o.get<K>(); }),
          refusal([&] { (void)o.is_set<K>(); }), refusal([&] { o.reset<K>(); })}) {
        EXPECT_TRUE(has(m, "'test.probe_retyped'") && has(m, "retyped") && has(m, "double")) << m;
    }
}

TEST(OldConsumer, EveryTypedCallOnARemovedKeyRefusesWithTheRemoval) {
    hven::ExperimentalOptions o;
    using K = compat_tags::ProbeRemoved;
    for (const std::string &m :
         {refusal([&] { o.set<K>(true); }), refusal([&] { (void)o.get<K>(); }),
          refusal([&] { (void)o.is_set<K>(); }), refusal([&] { o.reset<K>(); })}) {
        EXPECT_TRUE(has(m, "'test.probe_removed' was removed in 0.2.1")) << m;
    }
}

TEST(OldConsumer, OptionsBuiltHereValidateResolveAndDestroyInTheLibrary) {
    auto *o = new hven::SqpOptions(compat::old_consumer_options());
    const hven::SqpOptions copy = *o;
    EXPECT_NO_THROW(hven::validate(copy));
    EXPECT_FALSE(hven::detail::resolve_sqp_experimental(copy.experimental).probe_default);
    {
        hven::SqpSolver solver(copy); // validates and resolves in the library's TUs
        EXPECT_FALSE(solver.options().experimental.get<compat_tags::ProbeDefault>());
    }
    delete o;
}

TEST(OldConsumer, EveryTypedReadOfARemovedCounterRefusesWithTheRemoval) {
    const hven::ExperimentalCounters c = compat::new_consumer_counters();
    using K = compat_tags::ProbeCounterRemoved;
    for (const std::string &m :
         {refusal([&] { (void)c.get<K>(); }), refusal([&] { (void)c.written<K>(); })}) {
        EXPECT_TRUE(has(m, "'test.probe_counter_removed' was removed in 0.2.1")) << m;
    }
}

TEST(OldConsumer, ASharedLiveCounterReadsTheValueTheLibraryWrote) {
    const hven::ExperimentalCounters c = compat::new_consumer_counters();
    EXPECT_TRUE(c.written<compat_tags::ProbeCounterLive>());
    EXPECT_EQ(c.get<compat_tags::ProbeCounterLive>(), 4);
}

} // namespace

namespace compat {

hven::SqpOptions old_consumer_options() {
    hven::SqpOptions o;
    o.experimental.set<compat_tags::ProbeDefault>(false);
    return o;
}

std::string old_consumer_reads_retyped(const hven::SqpOptions &o) {
    const hven::SqpOptions copy = o;
    hven::validate(copy);
    return copy.experimental.get("test.probe_retyped");
}

hven::Index old_consumer_reads_live_counter(const hven::ExperimentalCounters &c) {
    return c.get<compat_tags::ProbeCounterLive>();
}

} // namespace compat
