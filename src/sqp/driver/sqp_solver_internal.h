// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// sqp_solver_internal.h -- private: small tools for all files of this folder: `emit_message`, the
// scope guard `OnExit`, and the macros of a test seam, which are empty outside test builds.

#include <cstddef>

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

// Runs `f` when the scope is left, by return or by a throw.
template <class F> struct OnExit {
    F f_;
    explicit OnExit(F f) : f_(std::move(f)) {}
    ~OnExit() { f_(); }
};

template <class Build> void SqpSolverImpl::emit_message(Build &&build) const {
    if (ipqp_trace_ != nullptr) {
        ipqp_trace_->on_message(build());
    }
}

} // namespace hven::detail
