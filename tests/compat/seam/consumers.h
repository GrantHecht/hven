// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// The old-object simulation's two consumer TUs (old_consumer.cpp, new_consumer.cpp) hand options
// to each other through these functions: an SqpOptions built against one header's tag list is
// read, validated and resolved against the other's, in one executable.

#include <string>

#include <hven/core/experimental_counters.h>
#include <hven/sqp/sqp_options.h>

namespace compat {

/// Built in the OLD-header TU: `test.probe_default` set to false through the old tag.
hven::SqpOptions old_consumer_options();
/// Read in the OLD-header TU: the value of `test.probe_retyped` by name (the old TU has no tag for
/// the double key), after validate().
std::string old_consumer_reads_retyped(const hven::SqpOptions &o);

/// Built in the NEW-header TU: `test.probe_retyped` set to 0.5 through the new tag.
hven::SqpOptions new_consumer_options();
/// Read in the NEW-header TU through the shared tag.
bool new_consumer_reads_default(const hven::SqpOptions &o);

/// Filled on the NEW side (playing the library's solve): `test.probe_counter_live` activated and
/// counted to 4.
hven::ExperimentalCounters new_consumer_counters();
/// Read in the OLD-header TU through its own tag for the shared live counter.
hven::Index old_consumer_reads_live_counter(const hven::ExperimentalCounters &c);

} // namespace compat
