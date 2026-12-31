// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The engines' resolved experimental options and the one pass that produces them.
///
/// Each engine resolves its `ExperimentalOptions` at construction and at `set_options()` (the SQP
/// engine also when a solve chooses its QP engine). Nothing is resolved per iteration: that code
/// reads a plain member, as it does for any option.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <hven/detail/core/options_registry.h>
#include <hven/detail/qp/qp_experimental.h>
#include <hven/solver/experimental_options.h>
#include <hven/solver/options_reference.h>

namespace hven::detail {

/// The SQP engine's resolved experimental options; `qp` is handed to every `QpEngine` it builds.
struct SqpExperimental {
    QpExperimental qp;
    HVEN_EXPERIMENTAL_SQP_OPTIONS(HVEN_DETAIL_EXPERIMENTAL_MEMBER)
    HVEN_DETAIL_EXPERIMENTAL_TEST_OPTIONS(HVEN_DETAIL_EXPERIMENTAL_MEMBER)
    bool operator==(const SqpExperimental &) const = default;
};

/// The interior-point engine's resolved experimental options.
struct IpmExperimental {
    HVEN_EXPERIMENTAL_IPM_OPTIONS(HVEN_DETAIL_EXPERIMENTAL_MEMBER)
    bool operator==(const IpmExperimental &) const = default;
};

/// The effective value of the SQP-scope `bool` key @p id: a QP-layer key through `r.qp`.
inline bool experimental_owner_on(const SqpExperimental &r, std::uint32_t id) {
    if (experimental_owner_on(r.qp, id))
        return true;
    HVEN_EXPERIMENTAL_SQP_OPTIONS(HVEN_DETAIL_EXPERIMENTAL_OWNER_CASE)
    HVEN_DETAIL_EXPERIMENTAL_TEST_OPTIONS(HVEN_DETAIL_EXPERIMENTAL_OWNER_CASE)
    return false;
}

/// The effective value of the interior-point `bool` key @p id.
inline bool experimental_owner_on([[maybe_unused]] const IpmExperimental &r,
                                  [[maybe_unused]] std::uint32_t id) {
    HVEN_EXPERIMENTAL_IPM_OPTIONS(HVEN_DETAIL_EXPERIMENTAL_OWNER_CASE)
    return false;
}

/// The activation pass of one SQP solve (`SqpSolver::solve`, the restoration sub-solve) on its
/// `SqpCounters` store.
inline void activate_experimental_counters(ExperimentalCounters &store, const SqpExperimental &r) {
    activate_experimental_counter_layer(
        store, kCounterLayerSqp, [&](std::uint32_t id) { return experimental_owner_on(r, id); });
}

/// The activation pass of one interior-point solve (`IpmSolver::solve`) on its `IpmCounters`
/// store.
inline void activate_experimental_counters(ExperimentalCounters &store, const IpmExperimental &r) {
    activate_experimental_counter_layer(
        store, kCounterLayerIpm, [&](std::uint32_t id) { return experimental_owner_on(r, id); });
}

/// One pass over the stored entries into the resolved struct. The caller has validated the
/// container for this engine (`validate(SqpOptions)` / `validate(IpmOptions)`).
SqpExperimental resolve_sqp_experimental(const ExperimentalOptions &o);
IpmExperimental resolve_ipm_experimental(const ExperimentalOptions &o);

/// `validate()`'s experimental half: re-checks every stored entry against the registry (live,
/// type, range) and refuses a key of the other engine's scope. @p solver prefixes the message
/// (`"SqpSolver"`, `"IpmSolver"`).
void validate_experimental(const ExperimentalOptions &o, OptionEngine engine,
                           std::string_view solver);

/// The dump lines of the set entries, in id order: `experimental.<name> = <value>\n`.
std::string experimental_dump_lines(const ExperimentalOptions &o);

/// One live QP-layer key (`qp.`, `ipqp.`, `ssn.`) as the QP dump records it
/// (docs/qp-dump-format.md, version 2): its name and its immutable `absent` value in dump
/// spelling, the value a dump that predates the key replays at (`has_absent` false: `kNoAbsent`,
/// and such a dump refuses).
struct QpDumpKey {
    std::string name;
    bool has_absent = false;
    std::string absent;
};

/// The live QP-layer keys of THIS library, ascending by name (the dump readers' key list).
std::vector<QpDumpKey> qp_dump_keys();

/// One `OptionInfo` row per live key of @p engine's scope, in id order (tier kExperimental).
std::vector<OptionInfo> experimental_option_info(OptionEngine engine);

/// The range test every experimental value passes, in the negated-acceptance form (`!(v > lo)`
/// refuses NaN). A `kText` range admits every value: its rule is a hand-written cross-field check
/// in the engine's `validate()`.
bool range_admits(const OptionRange &r, double v);

/// Library access to the container's private entries (resolution, tests of the stored form).
struct ExperimentalOptionsAccess {
    static std::size_t size(const ExperimentalOptions &o) { return o.entries_.size(); }
    static std::uint32_t id(const ExperimentalOptions &o, std::size_t k) {
        return o.entries_[k].id;
    }
    static const ExperimentalValue &value(const ExperimentalOptions &o, std::size_t k) {
        return o.entries_[k].value;
    }
};

} // namespace hven::detail
