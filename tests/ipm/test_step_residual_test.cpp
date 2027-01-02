// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The experimental key ipm.step_residual_test (Waechter-Biegler 2006 Sec. 3.10) on healthy
// factorizations: every step solve is refined at least once and the solve reaches the same
// point; no fresh analysis is needed. The wounded-factor case is the seam test's
// (seam/test_ipm_step_residual_seams.cpp).

#include <cmath>
#include <limits>
#include <memory>

#include <Eigen/Core>
#include <fmt/format.h>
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

// min sum (x_i - 1)^2: a KKT matrix of the order asked for.
class Separable final : public hven::Nlp {
  public:
    explicit Separable(int n) : n_(n) {}
    hven::NlpDimensions dimensions() const override { return {n_, 0, 0, n_}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef, hven::VecRef) const override {
        xl.setConstant(-std::numeric_limits<double>::infinity());
        xu.setConstant(std::numeric_limits<double>::infinity());
    }
    double eval_f(hven::ConstVecRef x) const override { return (x.array() - 1.0).square().sum(); }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g = 2.0 * (x.array() - 1.0);
    }
    void eval_g(hven::ConstVecRef, hven::VecRef) const override {}
    void jacobian_structure(hven::IndexVecRef, hven::IndexVecRef) const override {}
    void eval_jacobian(hven::ConstVecRef, hven::VecRef) const override {}
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        for (int i = 0; i < n_; ++i) {
            r[i] = c[i] = i;
        }
    }
    void eval_hessian(hven::ConstVecRef, double factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v.setConstant(2.0 * factor);
    }

  private:
    int n_;
};

// A step whose residual is NaN is not a good step: refinement cannot repair it and must not end
// with a ratio that keeps it. In a solve the NaN comes from products that overflow with opposite
// signs; here it stands on the diagonal, and every other row is met exactly. Every row in turn, for
// orders across the packet widths of 2, 4 and 8: which entry a plain norm loses depends on them.
TEST(StepResidualTest, AResidualThatIsNaNInAnyRowIsNoGoodStep) {
    hven::IpmOptions o = hven::test_support::ipm_v020_search();
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.linear.dense_policy = hven::linear::DensePolicy::kNever;
    for (int n = 1; n <= 17; ++n) {
        hven::IpmSolver solver(o);
        hven::Problem problem(std::make_shared<Separable>(n));
        ASSERT_EQ(solver.solve(problem, Eigen::VectorXd::Zero(n)).status,
                  hven::SolveStatus::kOptimal);
        for (int row = 0; row < n; ++row) {
            SCOPED_TRACE(fmt::format("row {} of {}", row, n));
            hven::SpMatRM kkt(n, n);
            kkt.insert(row, row) = std::numeric_limits<double>::quiet_NaN();
            kkt.makeCompressed();
            const Eigen::VectorXd rhs = Eigen::VectorXd::Zero(n);
            Eigen::VectorXd x = Eigen::VectorXd::Ones(n);
            const Eigen::VectorXd r = kkt.selfadjointView<Eigen::Upper>() * x;
            for (int i = 0; i < n; ++i) {
                ASSERT_TRUE(i == row ? std::isnan(r[i]) : r[i] == 0.0) << r.transpose();
            }
            EXPECT_EQ(hven::detail::IpmSolverAccess::step_refine(solver, kkt, rhs, x),
                      std::numeric_limits<double>::infinity());
        }
    }
}

} // namespace
