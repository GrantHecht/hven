// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The experimental key ipm.perturbed_pivot_curvature_test, on the inertia-evidence override
// (hven/detail/linear/fault_injection.h, InertiaEvidenceOverride; docs/testing.md, "A twelfth
// seam"). The measured failure (CUTEst STEENBRC/STEENBRE, ipm-diag FINDING 3): MKL Pardiso
// perturbed pivots and reported the expected inertia of the PERTURBED matrix, the base
// factorization was accepted, and the solve (refined on the true matrix) gave an uphill
// direction with d'(H + Sigma)d < 0. No small fixture makes Pardiso do that on demand, so the
// override reports exactly that evidence -- the expected inertia with a positive perturbed-pivot
// count -- over a matrix whose true inertia is wrong:
//
//   min -x^2  s.t.  -1 <= x <= 2,  from x = 0.5
//
// whose Hessian -2 (plus the bound barrier's Sigma, small at the start) is negative: the true
// KKT (order 1, no constraints) has one negative eigenvalue where the inertia test expects none.
// Believing the count, the Newton step is -g/W with W < 0, which points uphill (toward the
// maximizer x = 0 and then x = -1); the curvature test refuses it, delta_w is raised and the
// step turns toward the global minimizer x = 2.

#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/detail/linear/fault_injection.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/linear/dense_policy.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>

#include "support/ipm_v020_search.h"

namespace {

using hven::IpmOptions;
using hven::IpmResult;
using hven::SolveStatus;
using hven::linear::detail::testing::InertiaEvidenceOverride;

constexpr const char *kCurvatureKey = "ipm.perturbed_pivot_curvature_test";

class NegativeCurvatureBox final : public hven::Nlp {
  public:
    hven::NlpDimensions dimensions() const override { return {1, 0, 0, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef, hven::VecRef) const override {
        xl << -1.0;
        xu << 2.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return -x[0] * x[0]; }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override { g << -2.0 * x[0]; }
    void eval_g(hven::ConstVecRef, hven::VecRef) const override {}
    void jacobian_structure(hven::IndexVecRef, hven::IndexVecRef) const override {}
    void eval_jacobian(hven::ConstVecRef, hven::VecRef) const override {}
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v << -2.0 * obj_factor;
    }
    std::string name() const override { return "NegativeCurvatureBox"; }
};

struct CurvatureSolve {
    IpmResult result;
    std::vector<double> xs; ///< The iterate at each iteration event.
};

// `perturbed`: InertiaEvidenceOverride's mode (1 a count of `value`, 2 no count); `lie`: report
// the expected inertia whatever the matrix's is.
CurvatureSolve curvature_solve(bool key, bool lie, int perturbed, long value) {
    InertiaEvidenceOverride::reset();
    InertiaEvidenceOverride::active = true;
    InertiaEvidenceOverride::report_negative = lie ? 0 : -1;
    InertiaEvidenceOverride::perturbed = perturbed;
    InertiaEvidenceOverride::perturbed_value = value;
    // The key on or off over the v0.2.0 search (it is on by default since 0.2.1).
    IpmOptions o = hven::test_support::ipm_v020_search();
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.linear.dense_policy = hven::linear::DensePolicy::kNever; // the sparse adapter's evidence
    o.experimental.set(kCurvatureKey, key ? "true" : "false");
    hven::IpmSolver solver(o);
    CurvatureSolve out;
    solver.set_iteration_callback([&out](const hven::IterationEvent &e) {
        out.xs.push_back(e.x[0]);
        return hven::CallbackAction::kContinue;
    });
    hven::Problem problem(std::make_shared<NegativeCurvatureBox>());
    out.result = solver.solve(problem, (Eigen::VectorXd(1) << 0.5).finished());
    const int applied = InertiaEvidenceOverride::applied;
    InertiaEvidenceOverride::reset();
    EXPECT_GT(applied, 0) << "the override reached the sparse adapter";
    return out;
}

hven::Index counter(const IpmResult &r, const char *name) {
    return r.counters.diagnostics.experimental.get(name);
}

// The measured case: expected inertia reported through perturbed pivots. Off, the first step is
// the uphill Newton step (x moves left of 0.5, toward the maximizer); on, the curvature test
// refuses it, delta_w is raised and the solve reaches the minimizer x = 2.
TEST(IpmCurvatureTestSeam, AnInertiaReadThroughPerturbedPivotsIsTestedAndCorrected) {
    const CurvatureSolve off = curvature_solve(false, true, 1, 3);
    ASSERT_GE(off.xs.size(), 2u);
    EXPECT_LT(off.xs[1], 0.5) << "v0.2.0 takes the uphill direction the count allowed";
    EXPECT_FALSE(off.result.counters.diagnostics.experimental.written("ipm.curvature_tests"));
    EXPECT_GT(std::abs(off.result.x[0] - 2.0), 1e-3) << "and does not reach x = 2";

    const CurvatureSolve on = curvature_solve(true, true, 1, 3);
    ASSERT_GE(on.xs.size(), 2u);
    EXPECT_GT(on.xs[1], 0.5) << "the corrected direction is downhill";
    EXPECT_EQ(on.result.status, SolveStatus::kOptimal) << on.result.message;
    EXPECT_NEAR(on.result.x[0], 2.0, 1e-6);
    EXPECT_GE(counter(on.result, "ipm.curvature_tests"), 2);
    EXPECT_GE(counter(on.result, "ipm.curvature_test_failures"), 1);
    EXPECT_EQ(counter(on.result, "ipm.curvature_tests_unknown_pivots"), 0);
    EXPECT_GE(on.result.counters.inertia_corrections, 1);
}

// No count at all (Accelerate's shape) is not "no perturbed pivot": the direction is tested.
TEST(IpmCurvatureTestSeam, AnAbsentPerturbedPivotCountIsTestedAsUnknown) {
    const CurvatureSolve on = curvature_solve(true, true, 2, 0);
    EXPECT_EQ(on.result.status, SolveStatus::kOptimal) << on.result.message;
    EXPECT_NEAR(on.result.x[0], 2.0, 1e-6);
    EXPECT_GE(counter(on.result, "ipm.curvature_test_failures"), 1);
    EXPECT_EQ(counter(on.result, "ipm.curvature_tests_unknown_pivots"),
              counter(on.result, "ipm.curvature_tests"));
}

// A factorization that reports no perturbed pivot is not touched, even when its count is wrong
// (that case is the inertia ladder's, not this test's): the solve is the key-off one, bit for bit.
TEST(IpmCurvatureTestSeam, ACountOfZeroPerturbedPivotsChangesNothing) {
    const CurvatureSolve off = curvature_solve(false, true, 1, 0);
    const CurvatureSolve on = curvature_solve(true, true, 1, 0);
    EXPECT_EQ(counter(on.result, "ipm.curvature_tests"), 0);
    EXPECT_TRUE(on.result.counters.diagnostics.experimental.written("ipm.curvature_tests"));
    EXPECT_EQ(on.xs, off.xs);
    EXPECT_EQ(on.result.status, off.result.status);
    EXPECT_EQ(on.result.x, off.result.x);
    EXPECT_EQ(on.result.iterations, off.result.iterations);
}

// The backend's own evidence, unrewritten (the inertia ladder corrects the true wrong inertia and
// Pardiso perturbs no pivot of this order-1 matrix): the key changes nothing. On Accelerate, which
// reports no count, every accepted factorization's direction is tested (as unknown) and passes.
TEST(IpmCurvatureTestSeam, TheBackendsOwnEvidenceChangesNothingHere) {
    const CurvatureSolve off = curvature_solve(false, false, 0, 0);
    const CurvatureSolve on = curvature_solve(true, false, 0, 0);
#if defined(USE_ACCELERATE_SPARSE)
    EXPECT_EQ(counter(on.result, "ipm.curvature_tests"),
              counter(on.result, "ipm.curvature_tests_unknown_pivots"));
#else
    EXPECT_EQ(counter(on.result, "ipm.curvature_tests"), 0);
#endif
    EXPECT_EQ(counter(on.result, "ipm.curvature_test_failures"), 0);
    EXPECT_EQ(on.result.status, SolveStatus::kOptimal) << on.result.message;
    EXPECT_EQ(on.xs, off.xs);
    EXPECT_EQ(on.result.x, off.result.x);
    EXPECT_EQ(on.result.iterations, off.result.iterations);
}

// A truthful count over a positive-curvature direction: tested and passed, nothing re-solved.
TEST(IpmCurvatureTestSeam, ATruthfulInertiaPassesTheTest) {
    const CurvatureSolve off = curvature_solve(false, false, 1, 3);
    const CurvatureSolve on = curvature_solve(true, false, 1, 3);
    EXPECT_GE(counter(on.result, "ipm.curvature_tests"), 1);
    EXPECT_EQ(counter(on.result, "ipm.curvature_test_failures"), 0);
    EXPECT_EQ(on.xs, off.xs);
    EXPECT_EQ(on.result.x, off.result.x);
}

} // namespace
