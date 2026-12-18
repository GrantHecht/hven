// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// Linearly dependent equality rows (v0.2.1 Q-brief): the fixture of step_residual_fixture.h with
// its circle row stated twice.

#include <gtest/gtest.h>

#include "step_residual_fixture.h"

namespace {

using namespace hven_test_step_residual;

// Two identical equality rows: the Jacobian has rank 1 and the KKT matrix is singular. MKL
// Pardiso perturbs the zero pivot and reports the expected inertia whatever the sign of the
// curvature along the circle, so v0.2.0's search, believing the count, converges to the
// MAXIMIZER x = (1, 1), a KKT point; Waechter-Biegler's Algorithm IC would have seen a zero
// eigenvalue. The v0.2.1 search's curvature test (ipm.perturbed_pivot_curvature_test) tests
// directions taken through perturbed pivots and reaches the minimizer.
TEST(DuplicatedEqualityRows, TheSearchReachesTheMinimizerOnlyWithTheCurvatureTest) {
    for (const bool key : {false, true}) {
        const hven::IpmResult r = solve_circle(2, key, true);
        EXPECT_EQ(r.status, hven::SolveStatus::kOptimal) << "key " << key << ": " << r.message;
        EXPECT_NEAR(r.x[0], -1.0, 1e-6) << "key " << key;
        EXPECT_NEAR(r.x[1], -1.0, 1e-6) << "key " << key;
#ifndef USE_ACCELERATE_SPARSE // the measured MKL Pardiso behaviour
        const hven::IpmResult no_curvature =
            solve_circle(2, key, true, "ipm.perturbed_pivot_curvature_test");
        EXPECT_NEAR(no_curvature.x[0], 1.0, 1e-6) << "key " << key;
        const hven::IpmResult v020 = solve_circle(2, key);
        EXPECT_NEAR(v020.x[0], 1.0, 1e-6) << "key " << key;
#endif
    }
}

} // namespace
