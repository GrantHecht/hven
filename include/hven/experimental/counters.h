// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The experimental counter tags: the explicit opt-in to unstable counters.
///
/// EXPERIMENTAL SURFACE. The umbrella `<hven/hven.h>` does not include this header; including it
/// is the opt-in. Every counter may change or be removed in any release, a patch included
/// (docs/stability.md); a removed counter's tag stops compiling, and an object built against an
/// older header is refused by name at run time. A tag carries only its immutable identity. Counter
/// tags share `hven::experimental` with the option tags; a tag name is never used by both lists.
///
/// @code
/// const hven::SqpResult r = solver.solve(problem, x0);
/// if (r.counters.diagnostics.experimental.written<hven::experimental::SomeCounter>())
///     use(r.counters.diagnostics.experimental.get<hven::experimental::SomeCounter>());
/// @endcode

#include <cstdint>
#include <string_view>

#include <hven/core/experimental_counters.h>
#include <hven/experimental/counter_list.h>

/// Defines one counter tag: identity only. Kept defined so a test can declare a counter list with
/// the production tag shape.
#define HVEN_DETAIL_EXPERIMENTAL_COUNTER_TAG(T, i, n)                                              \
    struct T {                                                                                     \
        static constexpr std::uint32_t id = i;                                                     \
        static constexpr std::string_view name = n;                                                \
    };

namespace hven::experimental {
HVEN_EXPERIMENTAL_COUNTER_KEYS(HVEN_DETAIL_EXPERIMENTAL_COUNTER_TAG)
} // namespace hven::experimental
