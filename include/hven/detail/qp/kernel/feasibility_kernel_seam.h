// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// feasibility_kernel_seam.h -- a test seam on the QP kernel's feasibility phases
// (src/qp/kernel/feasibility_kernel.cpp), on the HVEN_TESTING convention of docs/testing.md.
//
// WHAT IT DOES. Per-thread hooks sit at four places of the solve: before the end point is tested
// (the hook may move x; the rows and the shifts are then read there), where a label is asked to
// become superbasic (the hook may refuse, as the basis layer does for a contract violation), after
// a release (the hook may hide a violated label), and where the return to a saved point asks
// whether a label may enter the basis (the hook may say that repairs have barred it). Everything
// that follows is the production code.
//
// WHY. No input is known that ends phase 1 at a chosen point off its working rows, that makes the
// layer refuse a label, or that has repairs remove one column twice between a release and the
// return. A failing row that phase 1 does not see after a release cannot come from input here: the
// violation is above the limit, the row counts as violated from half of it on, and the rounding of
// its activity is smaller than the rest.
//
// It compiles to nothing without HVEN_TESTING.

#ifdef HVEN_TESTING

#include <functional>
#include <span>

#include <hven/detail/qp/kernel/basis_layer.h>

namespace hven::detail::testing {

struct FeasibilityKernelSeam {
    static inline thread_local std::function<void(std::span<double>)> on_end_point{};
    static inline thread_local std::function<bool(basis::Index)> refuses_superbasic{};
    static inline thread_local std::function<bool(basis::Index)> hides_after_release{};
    static inline thread_local std::function<bool(basis::Index)> barred_at_return{};

    static void reset() {
        on_end_point = nullptr;
        refuses_superbasic = nullptr;
        hides_after_release = nullptr;
        barred_at_return = nullptr;
    }
};

} // namespace hven::detail::testing

#endif // HVEN_TESTING
