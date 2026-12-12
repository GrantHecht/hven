// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// witness_view.h -- the 26 `qp.witness_*` experimental counters (owned by the experimental key
// `qp.stationarity_witness_reading`) read back as one plain struct with the field names the
// tests used before the counters moved behind the experimental interface, so a test compares a
// whole set at once. Test support only: the library has no such struct.

#include <hven/core/experimental_counters.h>
#include <hven/core/types.h>
#include <hven/detail/core/experimental_counter_registry.h>
#include <hven/detail/qp/qp_experimental.h>
#include <hven/detail/qp/walk/stationarity_witness.h>
#include <hven/experimental/counters.h>

// X(field, Tag, 0): every live witness counter, in id order (three columns, so a test's
// `(f, absent, doc)` field macro expands over it; only `f` is meaningful).
#define HVEN_TEST_WITNESS_VIEW(X)                                                                  \
    X(witness_column_local_passes, QpWitnessColumnLocalPasses, 0)                                  \
    X(witness_exact_passes, QpWitnessExactPasses, 0)                                               \
    X(witness_floor_passes, QpWitnessFloorPasses, 0)                                               \
    X(witness_component_only_k4, QpWitnessComponentOnlyK4, 0)                                      \
    X(witness_component_only_k8, QpWitnessComponentOnlyK8, 0)                                      \
    X(witness_component_only_k16, QpWitnessComponentOnlyK16, 0)                                    \
    X(witness_component_only_kinf, QpWitnessComponentOnlyKinf, 0)                                  \
    X(witness_rowless_refusals, QpWitnessRowlessRefusals, 0)                                       \
    X(witness_refusals, QpWitnessRefusals, 0)                                                      \
    X(witness_size_skips, QpWitnessSizeSkips, 0)                                                   \
    X(witness_numerical_skips, QpWitnessNumericalSkips, 0)                                         \
    X(witness_sign_refusals, QpWitnessSignRefusals, 0)                                             \
    X(witness_bound_sign_flips, QpWitnessBoundSignFlips, 0)                                        \
    X(witness_data_half_refusals, QpWitnessDataHalfRefusals, 0)                                    \
    X(witness_scale_floor_binds, QpWitnessScaleFloorBinds, 0)                                      \
    X(witness_scale_relative_stationarity_refusals, QpWitnessScaleRelativeStationarityRefusals, 0) \
    X(witness_scale_relative_sign_refusals, QpWitnessScaleRelativeSignRefusals, 0)                 \
    X(witness_scale_relative_witnessed, QpWitnessScaleRelativeWitnessed, 0)                        \
    X(witness_factorizations, QpWitnessFactorizations, 0)                                          \
    X(witness_factorization_work, QpWitnessFactorizationWork, 0)                                   \
    X(witness_reads, QpWitnessReads, 0)                                                            \
    X(witness_rounding_excused_passes, QpWitnessRoundingExcusedPasses, 0)                          \
    X(witness_magnitude_dependent_passes, QpWitnessMagnitudeDependentPasses, 0)                    \
    X(witness_clean_passes, QpWitnessCleanPasses, 0)                                               \
    X(witness_contract_errors, QpWitnessContractErrors, 0)                                         \
    X(witness_exit_data_half_refusals, QpWitnessExitDataHalfRefusals, 0)

namespace hven::test {

struct WitnessView {
#define HVEN_TEST_WITNESS_MEMBER(f, T, u) Index f = 0;
    HVEN_TEST_WITNESS_VIEW(HVEN_TEST_WITNESS_MEMBER)
#undef HVEN_TEST_WITNESS_MEMBER
    bool operator==(const WitnessView &) const = default;
};

/// The witness counters of one store (0 for a counter the store did not write).
inline WitnessView witness_view(const ExperimentalCounters &s) {
    WitnessView w;
#define HVEN_TEST_WITNESS_READ(f, T, u) w.f = s.get<::hven::experimental::T>();
    HVEN_TEST_WITNESS_VIEW(HVEN_TEST_WITNESS_READ)
#undef HVEN_TEST_WITNESS_READ
    return w;
}

/// How many of the 26 witness counters the store wrote: kWitnessCounterCount when the owner key
/// was on (or a stamp wrote them), 0 when it was off.
inline Index witness_written_count(const ExperimentalCounters &s) {
    Index n = 0;
#define HVEN_TEST_WITNESS_WRITTEN(f, T, u) n += s.written<::hven::experimental::T>() ? 1 : 0;
    HVEN_TEST_WITNESS_VIEW(HVEN_TEST_WITNESS_WRITTEN)
#undef HVEN_TEST_WITNESS_WRITTEN
    return n;
}
inline constexpr Index kWitnessCounterCount = 26;

/// Folds one reading into a view through the library's own fold on an activated store.
inline void fold_witness_reading(WitnessView &w, const detail::StationarityWitnessReading &r) {
    ExperimentalCounters s;
    detail::QpExperimental on;
    on.stationarity_witness_reading = true;
    detail::activate_experimental_counters(s, on);
    detail::fold_witness_reading(s, r);
    const WitnessView one = witness_view(s);
#define HVEN_TEST_WITNESS_ADD(f, T, u) w.f += one.f;
    HVEN_TEST_WITNESS_VIEW(HVEN_TEST_WITNESS_ADD)
#undef HVEN_TEST_WITNESS_ADD
}

} // namespace hven::test
