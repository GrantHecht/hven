// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// sqp_solver_internal.h -- private to src/sqp/. What the files of SqpSolverImpl share besides its
// state: the helper functions that more than one of them calls. Each is described at its
// definition, in the file named above the group.

#include <chrono>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>

#include <hven/detail/sqp/column_scaling.h>
#include <hven/detail/sqp/curvature_excess.h>
#include <hven/detail/sqp/kernel_qp_adapter.h>
#include <hven/detail/sqp/ladder_testing.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>

#include "sqp_solver_state.h"

// THE ANSWER GUARD'S SOURCE SEAM (v0.2.1; detail/sqp/ladder_testing.h, docs/testing.md): each
// kernel call site names its route before the call, and the injector may break the answer between
// the kernel's return and the source guard. Nothing in a production build.
#ifdef HVEN_TESTING
#define HVEN_SQP_SEAM_ROUTE(r)                                                                     \
    (::hven::detail::testing::SqpLadderSeam::current_route =                                       \
         ::hven::detail::testing::SqpLadderSeam::Route::r)
#define HVEN_SQP_SEAM_SOURCE(answer)                                                               \
    ((void)::hven::detail::testing::SqpLadderSeam::corrupt_at_source(answer, false, -1))
#else
#define HVEN_SQP_SEAM_ROUTE(r) ((void)0)
#define HVEN_SQP_SEAM_SOURCE(answer) ((void)0)
#endif

namespace hven::detail {

// ---- templates -------------------------------------------------------------------------------

template <class Build> void SqpSolverImpl::emit_message(Build &&build) const {
    if (ipqp_trace_ != nullptr) {
        ipqp_trace_->on_message(build());
    }
}

} // namespace hven::detail
