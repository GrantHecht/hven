// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The experimental counter store: a fixed-capacity container for counters added between
///        major revisions.
///
/// The container is stable (its layout changes only at a breaking release, never in a patch
/// release; docs/stability.md); the counters in it are
/// not. Every experimental counter may change or be removed in any release, a patch included
/// (docs/stability.md). Name a counter through the tags of <hven/experimental/counters.h> (the
/// opt-in) or by its name; the library maps either to its storage. Storage positions never leave
/// the library.

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <hven/core/types.h>

namespace hven {

/// The store's capacity. Raising it changes the layout: a breaking-release change.
inline constexpr std::size_t kExperimentalCounterSlots = 128;

/// A counter tag from <hven/experimental/counters.h>: identity only.
template <class K>
concept ExperimentalCounterKey = requires {
    { K::id } -> std::convertible_to<std::uint32_t>;
    { K::name } -> std::convertible_to<std::string_view>;
};

namespace detail {
struct ExperimentalCounterAccess;
} // namespace detail

/// Counters added between major revisions, one store per counters object
/// (`counters.diagnostics.experimental`). See docs/stability.md and the experimental tier of
/// docs/counters-reference.md.
///
/// A counter is WRITTEN when the solve that filled the store had it switched on: an unowned
/// counter of that solver layer always, an owned one when its owner option was effectively true.
/// Only written counters are emitted (`written()`, `dump_counters`, the trace). A live counter
/// that was not written reads 0; `written<K>()` tells the two apart. An unknown or removed counter
/// throws `std::invalid_argument` naming it.
class ExperimentalCounters {
  public:
    template <ExperimentalCounterKey K> Index get() const {
        return get_checked(static_cast<std::uint32_t>(K::id));
    }
    template <ExperimentalCounterKey K> bool written() const {
        return written_checked(static_cast<std::uint32_t>(K::id));
    }
    /// By name (`qp.witness_reads`).
    Index get(std::string_view name) const;
    bool written(std::string_view name) const;
    /// The written live counters, ascending by id: (name, value).
    std::vector<std::pair<std::string, Index>> written() const;
    /// Slot-wise sum and written-bit OR (the QP -> SQP folds).
    ExperimentalCounters &operator+=(const ExperimentalCounters &other);
    bool operator==(const ExperimentalCounters &) const = default;

  private:
    std::array<Index, kExperimentalCounterSlots> slots_{};
    std::array<std::uint64_t, kExperimentalCounterSlots / 64> written_bits_{};
    Index get_checked(std::uint32_t id) const;
    bool written_checked(std::uint32_t id) const;
    friend struct detail::ExperimentalCounterAccess;
};

} // namespace hven
