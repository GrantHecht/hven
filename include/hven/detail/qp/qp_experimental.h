// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The QP layer's resolved experimental options: one plain member per live QP-layer key
///        (`qp.`, `ipqp.`, `ssn.`), at its registry default unless the caller set it.
///
/// Generated from the registry's QP table (detail/core/experimental_registry.h). An internal
/// type: its layout may change in any release. Engines read it, never the
/// `ExperimentalOptions` container; `QpEngine` takes it with no default argument, so every
/// construction site passes the value it resolved.

#include <hven/core/experimental_counters.h>
#include <hven/detail/core/experimental_counter_registry.h>
#include <hven/detail/core/experimental_registry.h>

namespace hven::detail {

struct QpExperimental {
    HVEN_EXPERIMENTAL_QP_OPTIONS(HVEN_DETAIL_EXPERIMENTAL_MEMBER)
    HVEN_DETAIL_EXPERIMENTAL_TEST_QP_OPTIONS(HVEN_DETAIL_EXPERIMENTAL_MEMBER)
    bool operator==(const QpExperimental &) const = default;
};

/// The effective value of the QP-layer `bool` key @p id (false for any other id).
inline bool experimental_owner_on([[maybe_unused]] const QpExperimental &r,
                                  [[maybe_unused]] std::uint32_t id) {
    HVEN_EXPERIMENTAL_QP_OPTIONS(HVEN_DETAIL_EXPERIMENTAL_OWNER_CASE)
    HVEN_DETAIL_EXPERIMENTAL_TEST_QP_OPTIONS(HVEN_DETAIL_EXPERIMENTAL_OWNER_CASE)
    return false;
}

/// The activation pass of one QP engine solve (`QpEngine::run`) on its `QpCounters` store.
inline void activate_experimental_counters(ExperimentalCounters &store, const QpExperimental &r) {
    activate_experimental_counter_layer(
        store, kCounterLayerQp, [&](std::uint32_t id) { return experimental_owner_on(r, id); });
}

} // namespace hven::detail
