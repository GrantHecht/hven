// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// sqp_start.h -- private to the driver: what sqp_start.cpp lends to its other files.

#include <cassert>
#include <cstddef>
#include <cstring>

#include "sqp_solver_state.h"

namespace hven::detail {

void require_consistent_core(const WarmStart &data);
void require_finite_core(const WarmStart &data);
void validate_staged_polish(const WarmStart &data);

} // namespace hven::detail
