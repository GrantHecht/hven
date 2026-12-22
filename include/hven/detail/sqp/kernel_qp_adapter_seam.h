// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// kernel_qp_adapter_seam.h -- a test seam on the QP kernel behind the QpProblem interface
// (src/sqp/kernel_qp_adapter.cpp), on the HVEN_TESTING convention of docs/testing.md.
//
// WHAT IT DOES. One per-thread hook sees each result of the kernel, with 1 or 2 for the solve it is
// of, before anything has been read from it. It may change the result, or throw in the kernel's
// place. Everything that follows is the production code.
//
// WHY. No input is known for which the kernel, started from a feasible 0, ends above the value at
// 0, gives a proof that does not hold, a point far off its rows or a number that is not finite,
// calls a problem infeasible after it has found a point of it, or throws. The adapter has an answer
// to each.
//
// It compiles to nothing without HVEN_TESTING.

#ifdef HVEN_TESTING

#include <functional>

#include <hven/detail/qp/kernel/feasibility_kernel.h>

namespace hven::detail::testing {

struct KernelQpAdapterSeam {
    static inline thread_local std::function<void(int, kernel::KernelResult &)> on_result{};

    static void reset() { on_result = nullptr; }
};

} // namespace hven::detail::testing

#endif // HVEN_TESTING
