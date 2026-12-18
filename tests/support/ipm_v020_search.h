// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// The interior-point search of v0.2.0, reconstructed on top of the 0.2.1 defaults: every option
// whose default 0.2.1 changed is set back to its v0.2.0 value. A test that states a property of
// the v0.2.0 search as such (an off path, a v0.2.0 counter pin, the reference side of an A/B)
// runs on this; a test of the default runs on `IpmOptions{}`. `ipm_v020_search` overwrites only
// these fourteen settings, so a test may set any of them again afterwards.

#include <utility>

#include <hven/ipm/ipm_options.h>

namespace hven::test_support {

/// The experimental keys whose default 0.2.1 changed, with their v0.2.0 values.
inline constexpr const char *kIpmV021DefaultKeys[][2] = {
    {"ipm.line_search_alpha_min", "false"},
    {"ipm.perturbed_pivot_curvature_test", "false"},
    {"ipm.barrier_model_slope", "false"},
    {"ipm.slack_multiplier_clamp", "false"},
    {"ipm.primal_divergence_test", "false"},
    {"ipm.undamped_bound_multiplier_step", "false"},
    {"ipm.slack_reset_rule", "0"},
    {"ipm.monotone_barrier", "false"},
    {"ipm.published_inertia_correction", "false"},
    {"ipm.step_residual_test", "false"},
    {"ipm.unit_multiplier_start", "false"},
};

/// @p o with barrier_initial 1e-3 and the eleven experimental keys above at their v0.2.0 values;
/// the fields an `ipm_preset` assigns (restoration, second-order corrections, ...) are left alone,
/// so `ipm_v020_keys(ipm_preset(name))` is the v0.2.0 preset.
inline IpmOptions ipm_v020_keys(IpmOptions o) {
    o.barrier_initial = 1.0e-3;
    for (const auto &kv : kIpmV021DefaultKeys)
        o.experimental.set(kv[0], kv[1]);
    return o;
}

/// @p o with the v0.2.0 interior-point search: `ipm_v020_keys`, restoration off and no
/// second-order correction.
inline IpmOptions ipm_v020_search(IpmOptions o = {}) {
    o = ipm_v020_keys(std::move(o));
    o.advanced.restoration_mode = IpmRestorationMode::kOff;
    o.advanced.max_second_order_corrections = 0;
    return o;
}

} // namespace hven::test_support
