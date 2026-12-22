// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// optimality_phase_seam.h -- the test seam of the QP kernel's optimality phase.
//
// WHAT. on_rates may change the rates of a direction, by label, before the ratio test reads them,
// and on_entering a column that may replace the basic label that ends a step: its entry in that
// label's row, and whether repairs have barred it. refuses_descent and refuses_end_point answer
// "not certified" for a step whose descent, or whose end point, passed; the argument of the first
// says whether the exact sums were used. The end point after a reset is asked for in the same way.
// Everything that follows is the production code.
//
// WHY. The rates that decide these cases are rounding noise or differ by eleven orders of
// magnitude, and no input is known whose step fails its certificate at a chosen place or that has
// repairs remove one column twice before it is to enter.
//
// It compiles to nothing without HVEN_TESTING.

#ifdef HVEN_TESTING

#include <functional>
#include <span>

#include <hven/detail/qp/kernel/optimality_ratio.h>

namespace hven::detail::testing {

struct OptimalityPhaseSeam {
    static inline thread_local std::function<void(std::span<double>)> on_rates{};
    static inline thread_local std::function<void(kernel::EnteringColumn &)> on_entering{};
    static inline thread_local std::function<bool(bool)> refuses_descent{};
    static inline thread_local std::function<bool()> refuses_end_point{};

    static void reset() {
        on_rates = nullptr;
        on_entering = nullptr;
        refuses_descent = nullptr;
        refuses_end_point = nullptr;
    }
};

} // namespace hven::detail::testing

#endif // HVEN_TESTING
