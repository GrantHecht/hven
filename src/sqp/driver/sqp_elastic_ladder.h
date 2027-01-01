// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// sqp_elastic_ladder.h -- private: what sqp_elastic_ladder.cpp offers to the other files of this
// folder.
// Declarations only; the ladder itself is declared in sqp_solver_impl.h.

#include <cassert>
#include <cstddef>
#include <cstring>

#include "sqp_solver_state.h"

namespace hven::detail {

void corrupt_optimal_answer(QpSolution &qs);

} // namespace hven::detail
