// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The inertia-free curvature test of the experimental key `ipm.perturbed_pivot_curvature_test`
// (Chiang & Zavala 2016 Eq. (28); hven/detail/kkt/curvature_condition.h), on small KKT systems
//   [H + delta_w   J'      ] x = [grad phi + J'lambda]
//   [J            -delta_c ]     [c                 ],   direction (d, dlambda) = -x.
// Its constraint term is read as J d. The published c (= -J d only without a dual shift) passes
// ascent directions under delta_c > 0, the regime the guard runs in.

#include <cmath>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include <Eigen/Core>
#include <Eigen/Dense>
#include <Eigen/SparseCore>
#include <gtest/gtest.h>

#include <hven/detail/kkt/curvature_condition.h>
#include <hven/detail/kkt/inertia_regularization.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/linear/dense_policy.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>

namespace {

using RowMajor = Eigen::SparseMatrix<double, Eigen::RowMajor>;

struct System {
    Eigen::MatrixXd K;    // full symmetric
    Eigen::VectorXd rhs;  // [grad phi + J'lambda; c]
    Eigen::VectorXd x;    // K^{-1} rhs
    Eigen::VectorXd xsl;  // the iterate: primal block (unused) and lambda
    Eigen::VectorXd grad; // grad phi
    Eigen::MatrixXd J;
    int n = 0, m = 0;
};

System make(const Eigen::MatrixXd &H, const Eigen::MatrixXd &J, double delta_c,
            const Eigen::VectorXd &grad, const Eigen::VectorXd &lambda, const Eigen::VectorXd &c) {
    System s;
    s.n = static_cast<int>(H.rows());
    s.m = static_cast<int>(J.rows());
    s.K.setZero(s.n + s.m, s.n + s.m);
    s.K.topLeftCorner(s.n, s.n) = H;
    s.K.topRightCorner(s.n, s.m) = J.transpose();
    s.K.bottomLeftCorner(s.m, s.n) = J;
    s.K.bottomRightCorner(s.m, s.m) = -delta_c * Eigen::MatrixXd::Identity(s.m, s.m);
    s.rhs.resize(s.n + s.m);
    s.rhs << grad + J.transpose() * lambda, c;
    s.x = s.K.fullPivLu().solve(s.rhs);
    s.xsl.setZero(s.n + s.m);
    s.xsl.tail(s.m) = lambda;
    s.grad = grad;
    s.J = J;
    return s;
}

bool holds(const System &s, double kappa) {
    RowMajor upper = s.K.triangularView<Eigen::Upper>().toDenseMatrix().sparseView();
    Eigen::VectorXd w, kw;
    return hven::detail::curvature_condition_holds(upper, s.x, s.xsl, s.n, s.m, kappa, w, kw);
}

// The published reading, max(-(lambda+)'c, 0), with c the right-hand side's constraint block.
bool holds_published(const System &s, double kappa) {
    const Eigen::VectorXd d = -s.x.head(s.n);
    const Eigen::VectorXd lambda_plus = s.xsl.tail(s.m) - s.x.tail(s.m);
    const double dhd = d.dot(s.K.topLeftCorner(s.n, s.n) * d);
    return dhd + std::max(-lambda_plus.dot(s.rhs.tail(s.m)), 0.0) >= kappa * d.squaredNorm();
}

Eigen::MatrixXd m1(double v) { return Eigen::MatrixXd::Constant(1, 1, v); }
Eigen::VectorXd v1(double v) { return Eigen::VectorXd::Constant(1, v); }

// delta_c = 1, H = 0, J = 1, grad phi = 1, lambda = -12, c = 10: x = (-1, -11), d = 1, an ascent
// direction (grad phi'd = 1). The published reading passes it (-(lambda+)c = 10); J d gives
// (lambda+)(J d) = -1, no curvature at all, and the test refuses it.
TEST(CurvatureCondition, ADualShiftedAscentDirectionPassesTheRhsReadingAndFailsJd) {
    const System s = make(m1(0.0), m1(1.0), 1.0, v1(1.0), v1(-12.0), v1(10.0));
    ASSERT_NEAR(s.x[0], -1.0, 1e-14);
    ASSERT_GT(s.grad.dot(-s.x.head(1)), 0.0) << "an ascent direction";
    EXPECT_TRUE(holds_published(s, hven::detail::kCurvatureTestKappa));
    EXPECT_FALSE(holds(s, hven::detail::kCurvatureTestKappa));
}

// A constrained direction that passes only through the multiplier term (H = 0, no dual shift):
// c = 1, grad phi = 2, lambda = 0 give d = -1, lambda+ = -2, (lambda+)(J d) = 2 >= kappa d'd.
// Without a shift the two readings agree.
TEST(CurvatureCondition, TheMultiplierTermCarriesAConstrainedDirection) {
    const System s = make(m1(0.0), m1(1.0), 0.0, v1(2.0), v1(0.0), v1(1.0));
    EXPECT_TRUE(holds(s, 1.0));
    EXPECT_FALSE(holds(s, 2.5));
    EXPECT_EQ(holds(s, 1.0), holds_published(s, 1.0));
    EXPECT_LT(s.grad.dot(-s.x.head(1)), 0.0) << "descent, as the condition promises";
}

// The guarantee the reading keeps, on random systems with a dual shift: whenever the test holds,
// grad phi'd <= -kappa d'd + max(-(lambda+)'(J d), 0) (exact solve: no stationarity residual).
TEST(CurvatureCondition, APassingDirectionMeetsTheDescentBound) {
    std::mt19937 gen(7);
    std::normal_distribution<double> nd(0.0, 1.0);
    int passed = 0, published_violations = 0;
    for (int trial = 0; trial < 400; ++trial) {
        const int n = 3, m = 2;
        Eigen::MatrixXd A = Eigen::MatrixXd::NullaryExpr(n, n, [&] { return nd(gen); });
        const Eigen::MatrixXd H = 0.5 * (A + A.transpose());
        const Eigen::MatrixXd J = Eigen::MatrixXd::NullaryExpr(m, n, [&] { return nd(gen); });
        const Eigen::VectorXd g = Eigen::VectorXd::NullaryExpr(n, [&] { return nd(gen); });
        const Eigen::VectorXd lam = Eigen::VectorXd::NullaryExpr(m, [&] { return 5.0 * nd(gen); });
        const Eigen::VectorXd c = Eigen::VectorXd::NullaryExpr(m, [&] { return nd(gen); });
        const System s = make(H, J, 0.5, g, lam, c);
        const double kappa = 0.1;
        const Eigen::VectorXd d = -s.x.head(n);
        const Eigen::VectorXd lambda_plus = lam - s.x.tail(m);
        const double bound = -kappa * d.squaredNorm() + std::max(-lambda_plus.dot(J * d), 0.0);
        const double slope = g.dot(d);
        const double tol = 1e-9 * (1.0 + std::abs(slope) + std::abs(bound));
        if (holds(s, kappa)) {
            ++passed;
            EXPECT_LE(slope, bound + tol) << trial;
        }
        if (holds_published(s, kappa) && slope > bound + tol)
            ++published_violations;
    }
    EXPECT_GT(passed, 50);
    EXPECT_GT(published_violations, 0) << "non-vacuous: the published reading breaks the bound";
}

// v0.2.1 H2. The dense arm (LAPACK Bunch-Kaufman / rook LDL^T) perturbs no pivot: a matrix it
// cannot factor without a zero pivot is refused, and a shifted factorization reports every pivot as
// perturbed. Its count is a known zero, not an unknown one, so under the key a dense factorization
// with the expected inertia is not tested, exactly as a sparse one reporting 0 is not: the solve is
// the key-off one. Before: the dense arm's absent count read as unknown and every accepted
// factorization's direction was tested (CRESC4: 808 tests, a second inertia correction at its
// fourth iteration that the key-off solve does not take).
class DenseNegativeCurvatureBox final : public hven::Nlp {
  public:
    hven::NlpDimensions dimensions() const override { return {2, 0, 0, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef, hven::VecRef) const override {
        xl << -1.0, -3.0;
        xu << 2.0, 1.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return -x[0] * x[0] - x[1] * x[1] + x[1]; }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g << -2.0 * x[0], -2.0 * x[1] + 1.0;
    }
    void eval_g(hven::ConstVecRef, hven::VecRef) const override {}
    void jacobian_structure(hven::IndexVecRef, hven::IndexVecRef) const override {}
    void eval_jacobian(hven::ConstVecRef, hven::VecRef) const override {}
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v << -2.0 * obj_factor, -2.0 * obj_factor;
    }
    std::string name() const override { return "DenseNegativeCurvatureBox"; }
};

TEST(CurvatureCondition, ADenseFactorizationsPivotCountIsAKnownZero) {
    auto solve = [](bool key, std::vector<Eigen::VectorXd> &xs) {
        hven::IpmOptions o;
        o.common.verbosity = hven::Verbosity::kSilent;
        o.common.threads = 1;
        o.linear.dense_policy = hven::linear::DensePolicy::kAlways;
        if (key)
            o.experimental.set("ipm.perturbed_pivot_curvature_test", "true");
        hven::IpmSolver solver(o);
        solver.set_iteration_callback([&xs](const hven::IterationEvent &e) {
            xs.emplace_back(e.x);
            return hven::CallbackAction::kContinue;
        });
        hven::Problem problem(std::make_shared<DenseNegativeCurvatureBox>());
        return solver.solve(problem, Eigen::Vector2d(0.5, -0.5));
    };
    std::vector<Eigen::VectorXd> xs_off, xs_on;
    const hven::IpmResult off = solve(false, xs_off);
    const hven::IpmResult on = solve(true, xs_on);
    ASSERT_GE(off.counters.inertia_corrections, 1) << "non-vacuous: the Hessian is indefinite";
    const auto &x = on.counters.diagnostics.experimental;
    EXPECT_TRUE(x.written("ipm.curvature_tests"));
    EXPECT_EQ(x.get("ipm.curvature_tests"), 0);
    EXPECT_EQ(x.get("ipm.curvature_tests_unknown_pivots"), 0);
    EXPECT_EQ(on.status, off.status) << on.message;
    EXPECT_EQ(xs_on, xs_off);
    EXPECT_EQ(on.counters.inertia_corrections, off.counters.inertia_corrections);
}

} // namespace
