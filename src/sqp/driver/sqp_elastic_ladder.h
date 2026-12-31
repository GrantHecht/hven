// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// sqp_elastic_ladder.h -- private: what sqp_elastic_ladder.cpp lends to other driver files.
// Declarations only; the rest of the ladder is in sqp_solver_impl.h.

#include <cassert>
#include <cstddef>
#include <cstring>

#include "sqp_solver_state.h"

namespace hven::detail {

void corrupt_optimal_answer(QpSolution &qs);

} // namespace hven::detail
