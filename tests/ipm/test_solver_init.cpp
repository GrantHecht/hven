// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The one-time start-up work is each sparse solver's own: after the build's solver has started,
// a second one (linear/support/backend_double.h) still gets its start-up, once, and the first
// call alone reports a time. When the build's own solver does its start-up is not checked here:
// an earlier solve in this process may have done it.

#include <gtest/gtest.h>

#include <hven/detail/ipm/solver_init.h>
#include <hven/ipm/ipm_options.h>

#include "linear/support/backend_double.h"

namespace {

TEST(SolverStartUp, ASecondSolverInTheProcessGetsItsOwn) {
    hven::detail::ensure_solver_initialized(); // the build's solver, as a first solve does
    ASSERT_EQ(hven::test::double_start_ups, 0);

    const double first = hven::detail::ensure_solver_initialized(hven::test::double_backend());
    EXPECT_EQ(hven::test::double_start_ups, 1);
    EXPECT_EQ(hven::test::double_start_up_threads, HVEN_DEFAULT_IPM_THREADS);
    EXPECT_GE(first, 4.0); // milliseconds; the double's start-up sleeps for 5

    EXPECT_EQ(hven::detail::ensure_solver_initialized(hven::test::double_backend()), 0.0);
    EXPECT_EQ(hven::test::double_start_ups, 1);
    EXPECT_EQ(hven::detail::ensure_solver_initialized(), 0.0);
}

} // namespace
