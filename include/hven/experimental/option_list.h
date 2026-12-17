// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The experimental option keys' identities: one X-macro row per live key.
///
/// EXPERIMENTAL SURFACE: every key listed here may change or be removed in any release, a patch
/// included (docs/stability.md). This header defines nothing but the macro, so library code can
/// expand it without defining a tag type; callers name keys through <hven/experimental/options.h>.
///
/// `X(Tag, id, "name", Type)`. Ids are append-only and never reused. A removed key's row is
/// deleted here and its id moves to the library's tombstone table; a retyped key gets a new row
/// with a new id AND a new tag name. Tag names are never reused.

// clang-format off
#define HVEN_EXPERIMENTAL_OPTION_KEYS(X)                                                           \
    X(QpStationarityWitnessReading, 1, "qp.stationarity_witness_reading", bool)            \
    X(QpConvergedRefinement, 2, "qp.converged_refinement", bool)                          \
    X(QpStrictRowCertificate, 3, "qp.strict_row_certificate", bool)                        \
    X(SqpRestorationSlackReset, 4, "sqp.restoration_slack_reset", bool)                    \
    X(SqpRestorationProximity, 5, "sqp.restoration_proximity", double)                     \
    X(SqpRowScalingPowerOfTwo, 6, "sqp.row_scaling_power_of_two", bool)                    \
    X(SqpTrustRegionReset, 19, "sqp.trust_region_reset", bool)                            \
    X(SqpTrustRegionShrinkToStep, 22, "sqp.trust_region_shrink_to_step", bool)                 \
    X(QpRestoreFaceBeforePricing, 26, "qp.restore_face_before_pricing", bool)
// clang-format on
