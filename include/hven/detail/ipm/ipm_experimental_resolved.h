// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The interior-point engine's experimental keys resolved against the options that hold them.

#pragma once

#include <hven/detail/solver/experimental_resolved.h>
#include <hven/ipm/ipm_options.h>

namespace hven::detail {

/// The interior-point engine's keys as a solve reads them (src/ipm/ipm_options.cpp): the stored
/// entries over the registry defaults, except where a strategy the options select keeps an UNSET
/// key at its v0.2.0 value: acceptance_mode kClassicMerit keeps every key 0.2.1 turned on (it
/// keeps the v0.2.0 search), and barrier_governor_mode kClassicAdaptive or a kProbe barrier mode
/// in a phase that runs it keeps `ipm.monotone_barrier` off, so that governor runs. A key the
/// caller set is read as set (validate() refuses the contradictory pairs).
IpmExperimental resolve_ipm_experimental(const IpmOptions &o);

} // namespace hven::detail
