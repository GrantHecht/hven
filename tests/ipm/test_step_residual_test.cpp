// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The experimental key ipm.step_residual_test (Waechter-Biegler 2006 Sec. 3.10) on healthy
// factorizations: every step solve is refined at least once and the solve reaches the same
// point; no fresh analysis is needed. The wounded-factor case is the seam test's
// (seam/test_ipm_step_residual_seams.cpp).

#include <cmath>
#include <limits>

#include <gtest/gtest.h>

#include <hven/detail/ipm/ipm_solver_impl.h>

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

// A step whose residual is NaN is not a good step: the two products of one row overflow with
// opposite signs, the other rows are met exactly. The refinement cannot repair it and must not
// end with a ratio that keeps it.
TEST(StepResidualTest, AResidualThatIsNaNIsNoGoodStep) {
    hven::IpmOptions o = hven::test_support::ipm_v020_search();
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.linear.dense_policy = hven::linear::DensePolicy::kNever;
    hven::IpmSolver solver(o);
    hven::Problem problem(std::make_shared<CircleRows>(1));
    ASSERT_EQ(solver.solve(problem, (Eigen::VectorXd(2) << 1.5, 0.5).finished()).status,
              hven::SolveStatus::kOptimal);
    hven::SpMatRM kkt(3, 3);
    kkt.insert(0, 1) = 1e308;
    kkt.insert(1, 2) = -1e308;
    kkt.makeCompressed();
    const Eigen::VectorXd rhs = Eigen::VectorXd::Zero(3);
    Eigen::VectorXd x = (Eigen::VectorXd(3) << 2.0, 0.0, 2.0).finished();
    const Eigen::VectorXd r = kkt.selfadjointView<Eigen::Upper>() * x;
    ASSERT_TRUE(r[0] == 0.0 && std::isnan(r[1]) && r[2] == 0.0) << r.transpose();
    EXPECT_EQ(hven::detail::IpmSolverAccess::step_refine(solver, kkt, rhs, x),
              std::numeric_limits<double>::infinity());
}

} // namespace
