// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The experimental key ipm.step_residual_test (Waechter-Biegler 2006 Sec. 3.10) on healthy
// factorizations: every step solve is refined at least once and the solve reaches the same
// point; no fresh analysis is needed. The wounded-factor case is the seam test's
// (seam/test_ipm_step_residual_seams.cpp).

#include <gtest/gtest.h>

#include "step_residual_fixture.h"

namespace {

using namespace hven_test_step_residual;

TEST(StepResidualTest, EveryStepSolveIsRefinedAndTheSolveReachesTheSamePoint) {
    const hven::IpmResult off = solve_circle(1, false);
    const hven::IpmResult on = solve_circle(1, true);
    ASSERT_EQ(off.status, hven::SolveStatus::kOptimal) << off.message;
    ASSERT_EQ(on.status, hven::SolveStatus::kOptimal) << on.message;
    EXPECT_NEAR(on.x[0], -1.0, 1e-6);
    EXPECT_NEAR(on.x[1], -1.0, 1e-6);
    EXPECT_NEAR(on.x[0], off.x[0], 1e-8);
    EXPECT_FALSE(off.counters.diagnostics.experimental.written("ipm.step_refinement_solves"));
    EXPECT_GE(counter(on, "ipm.step_refinement_solves"), on.iterations - 1);
    EXPECT_EQ(counter(on, "ipm.step_reanalyses"), 0);
}

} // namespace
