// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// kernel_qp_adapter_seam.h -- a test seam on the QP kernel behind the QpProblem interface
// (src/sqp/kernel_qp_adapter.cpp), on the HVEN_TESTING convention of docs/testing.md.
//
// WHAT IT DOES. One per-thread hook sees each result of the kernel, with 1 or 2 for the solve it is
// of, before anything has been read from it. It may change the result, or throw in the kernel's
// place. A second one sees each reading of an answer, with whether sides were let go for it, and
// may change it. A third sees what a call starts its first solve from, before the solve, and only
// reads it. A fourth sees each input before the kernel is asked. A fifth sees the options of each
// solve before they are used, and may change them. Everything that follows is the production code.
//
// WHY. No input is known for which the kernel, started from a feasible 0, ends above the value at 0
// by more than a rounding, gives a proof that does not hold, a point far off its rows or a number
// that is not finite, calls a problem infeasible after it has found a point of it, or throws. The
// adapter has an answer to each. Nor is one known whose reading fails, and holds after a side was
// let go. And which labels a call starts from can leave no trace in its answer: two answers can
// have one activity.
//
// It compiles to nothing without HVEN_TESTING.

#ifdef HVEN_TESTING

#include <functional>

#include <hven/detail/qp/kernel/feasibility_kernel.h>
#include <hven/detail/qp/terminal_certificate_types.h>

namespace hven::detail::testing {

struct KernelQpAdapterSeam {
    // Defined out of line: an inline thread_local with a constructor can lose its first value under
    // Clang 18.1.3 (llvm/llvm-project#91312).
    static thread_local std::function<void(int, kernel::KernelResult &)> on_result;

    static thread_local std::function<void(bool, TerminalCertificate &)> on_reading;

    static thread_local std::function<void(const kernel::KernelStart &)> on_start;

    // Before every solve of the kernel, with the input it is given.
    static thread_local std::function<void(const kernel::KernelInput &)> on_input;

    // Before every solve of the kernel, with the options it is given; it may change them.
    static thread_local std::function<void(kernel::KernelOptions &)> on_options;

    static void reset() {
        on_result = nullptr;
        on_reading = nullptr;
        on_start = nullptr;
        on_input = nullptr;
        on_options = nullptr;
    }
};

} // namespace hven::detail::testing

#endif // HVEN_TESTING
