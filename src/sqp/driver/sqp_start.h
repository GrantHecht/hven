// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// sqp_start.h -- private: what sqp_start.cpp offers to the other files of this folder.
// Declarations only; member functions are declared in sqp_solver_impl.h.

#include <cassert>
#include <cstddef>
#include <cstring>

#include "sqp_solver_state.h"

namespace hven::detail {

void require_consistent_core(const WarmStart &data);
void require_finite_core(const WarmStart &data);
void validate_staged_polish(const WarmStart &data);

} // namespace hven::detail
