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

/// The start point moved into the box of `seam`, into `projected`; returns how many components of
/// `x0` were outside. `projected` is written only where there is one.
Index move_start_into_bounds(const AssemblyEvalSeam &seam, const Vec &x0, Vec &projected);
void require_consistent_core(const WarmStart &data);
void require_finite_core(const WarmStart &data);
void validate_staged_polish(const WarmStart &data);

} // namespace hven::detail
