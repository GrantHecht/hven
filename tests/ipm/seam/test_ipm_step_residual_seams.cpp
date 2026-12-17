// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The experimental key ipm.step_residual_test on the sparse-solve wound
// (hven/detail/linear/fault_injection.h, SparseSolveFaultInjector; docs/testing.md). The measured
// failure (YORKNET, v0.2.1 Q-brief): MKL Pardiso, refactorizing into an analysis made at values
// far from the current ones, perturbed pivots, reported the expected inertia and returned a step
// with residual ratio 1 (|dy| 2.6e17 where the exact step has 5.9e5); the multipliers jumped to
// 8e12. Refinement against K cannot repair such a factor; a fresh analysis does. No small
// fixture makes Pardiso do that on demand, so the wound flips the sign of every sparse solve
// from the third factorization on until the next analysis.

#include <cmath>

#include <gtest/gtest.h>

#include <hven/detail/linear/fault_injection.h>

#include "../step_residual_fixture.h"

namespace {

using hven::linear::detail::testing::SparseSolveFaultInjector;
using namespace hven_test_step_residual;

hven::IpmResult wounded_solve(bool key) {
    SparseSolveFaultInjector::reset();
    SparseSolveFaultInjector::active = true;
    SparseSolveFaultInjector::from_factorization = 3;
    const hven::IpmResult r = solve_circle(1, key);
    const int wounded = SparseSolveFaultInjector::solves_wounded;
    SparseSolveFaultInjector::reset();
    EXPECT_GT(wounded, 0) << "the wound reached the sparse adapter";
    return r;
}

TEST(IpmStepResidualSeam, AWoundedSparseFactorIsAnalyzedAfreshAndTheSolveRecovers) {
    const hven::IpmResult healthy = solve_circle(1, true);
    ASSERT_EQ(healthy.status, hven::SolveStatus::kOptimal) << healthy.message;

    const hven::IpmResult off = wounded_solve(false);
    const bool off_reached =
        off.status == hven::SolveStatus::kOptimal && std::abs(off.x[0] + 1.0) < 1e-6;
    EXPECT_FALSE(off_reached) << "v0.2.0 takes the wounded steps as they come";

    const hven::IpmResult on = wounded_solve(true);
    EXPECT_EQ(on.status, hven::SolveStatus::kOptimal) << on.message;
    EXPECT_NEAR(on.x[0], -1.0, 1e-6);
    EXPECT_NEAR(on.x[1], -1.0, 1e-6);
    EXPECT_EQ(counter(on, "ipm.step_reanalyses"), 1) << "one fresh analysis heals the wound";
    EXPECT_LE(on.iterations, healthy.iterations + 2);
}

} // namespace
