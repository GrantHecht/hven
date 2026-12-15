// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The experimental option key tags: the explicit opt-in to unstable keys.
///
/// EXPERIMENTAL SURFACE. The umbrella `<hven/hven.h>` does not include this header; including it
/// is the opt-in. Every key may change or be removed in any release, a patch included
/// (docs/stability.md); a removed key's tag stops compiling, and an object built against an older
/// header is refused by name at run time. A tag carries only its immutable identity; defaults,
/// ranges and liveness are the library's (see `ExperimentalOptions`).
///
/// @code
/// hven::SqpOptions o;
/// o.experimental.set<hven::experimental::SomeKey>(true);
/// o.experimental.set("qp.some_key", "true"); // the same registry, by name
/// @endcode

#include <cstdint>
#include <string_view>

#include <hven/experimental/option_list.h>
#include <hven/solver/experimental_options.h>

/// Defines one key tag: identity only. Kept defined so a test can declare a key list with the
/// production tag shape.
#define HVEN_DETAIL_EXPERIMENTAL_TAG(T, i, n, Ty)                                                  \
    struct T {                                                                                     \
        using value_type = Ty;                                                                     \
        static constexpr std::uint32_t id = i;                                                     \
        static constexpr std::string_view name = n;                                                \
    };

namespace hven::experimental {
HVEN_EXPERIMENTAL_OPTION_KEYS(HVEN_DETAIL_EXPERIMENTAL_TAG)
} // namespace hven::experimental
