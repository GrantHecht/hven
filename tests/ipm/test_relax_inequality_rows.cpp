// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// v0.2.1: the experimental `ipm.relax_inequality_rows` (Waechter & Biegler 2006 (35); Ipopt
// relaxes d_L and d_U as it relaxes x_L and x_U): the engine's row formed against the declared
// bound b becomes c_I(x) <= min(1e-4, bound_relax_factor * max(1, |b|)) (Ipopt
// OrigIpoptNLP::relax_bounds, its constr_viol_tol cap), in the caller's units; the tolerances read
// the relaxed rows, and what the caller is told about the rows is measured against the original
// ones.

#include <cmath>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/detail/solver/result_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>

#include "ipm/support/declared_route.h" // NOLINT(build/include_subdir)

namespace {

// min (x1 - 1)^2 + (x2 - 2)^2  s.t.  x1 - x2 <= 0  and  x2 - x1 <= 0: an opposed pair with an
// empty interior (NET3's structure, 12 such pairs there). Solution x1 = x2 = 1.5, f = 0.5.
struct OpposedPairProblem : hven::Nlp {
    static constexpr double kInf = std::numeric_limits<double>::infinity();
    hven::NlpDimensions dimensions() const override { return {2, 2, 4, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl.setConstant(-kInf);
        xu.setConstant(kInf);
        gl.setConstant(-kInf);
        gu.setConstant(0.0);
    }
    double eval_f(hven::ConstVecRef x) const override {
        return (x[0] - 1.0) * (x[0] - 1.0) + (x[1] - 2.0) * (x[1] - 2.0);
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g << 2.0 * (x[0] - 1.0), 2.0 * (x[1] - 2.0);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g << x[0] - x[1], x[1] - x[0];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0, 1, 1;
        c << 0, 1, 0, 1;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v << 1, -1, -1, 1; }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v.setConstant(2.0 * obj_factor);
    }
    std::string name() const override { return "OpposedPair"; }
};

hven::IpmResult solve(bool relax, const Eigen::Vector2d &x0) {
    const auto route = hven_ipm_tests::transcribe(std::make_shared<OpposedPairProblem>());
    hven::IpmSolver solver;
    auto o = solver.options();
    o.common.verbosity = hven::Verbosity::kSilent;
    o.experimental.set("ipm.relax_inequality_rows", relax ? "true" : "false");
    solver.set_options(std::move(o));
    return hven_ipm_tests::solve_declared(solver, route, x0);
}

// min 1/2 x^2 over one row gl <= a x <= gu, started at x0.
struct OneRowProblem : hven::Nlp {
    static constexpr double kInf = std::numeric_limits<double>::infinity();
    double a = 1.0, gl = -kInf, gu = kInf;
    OneRowProblem(double a_, double gl_, double gu_) : a(a_), gl(gl_), gu(gu_) {}
    hven::NlpDimensions dimensions() const override { return {1, 1, 1, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef l, hven::VecRef u) const override {
        xl.setConstant(-kInf);
        xu.setConstant(kInf);
        l[0] = gl;
        u[0] = gu;
    }
    double eval_f(hven::ConstVecRef x) const override { return 0.5 * x[0] * x[0]; }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override { g[0] = x[0]; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g[0] = a * x[0]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v[0] = a; }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v[0] = obj_factor;
    }
    std::string name() const override { return "OneRow"; }
};

// The start row's feasibility (the violated row's residual, its slack pushed to the same value
// either way) without the key minus with it: the tested row's relaxation.
double start_relaxation(const OneRowProblem &p, double x0, bool scaled) {
    const auto feas = [&](bool relax) {
        const auto route = hven_ipm_tests::transcribe(std::make_shared<OneRowProblem>(p));
        hven::IpmSolver solver;
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        o.common.max_iterations = 1;
        o.experimental.set("ipm.relax_inequality_rows", relax ? "true" : "false");
        o.experimental.set("ipm.gradient_scaling", scaled ? "true" : "false");
        solver.set_options(std::move(o));
        const hven::IpmResult r =
            hven_ipm_tests::solve_declared(solver, route, Eigen::Matrix<double, 1, 1>(x0));
        return r.history.front().feasibility;
    };
    return feas(false) - feas(true);
}

} // namespace

// The tested rows are the relaxed ones: from x0 = (2, 0) the first row is violated by 2, and the
// convergence test's feasibility at the start row is smaller by 1e-8 (the default
// bound_relax_factor) with the key than without it.
TEST(RelaxInequalityRows, TheTestedRowsAreRelaxedByTheBoundRelaxFactor) {
    const hven::IpmResult off = solve(false, Eigen::Vector2d(2.0, 0.0));
    const hven::IpmResult on = solve(true, Eigen::Vector2d(2.0, 0.0));
    ASSERT_FALSE(off.history.empty());
    ASSERT_FALSE(on.history.empty());
    EXPECT_NEAR(off.history.front().feasibility - on.history.front().feasibility, 1e-8, 1e-12);
}

// What the caller is told about the rows is measured against the ORIGINAL rows: at the returned
// point each reported constraint value is c_I(x) itself, not c_I(x) - 1e-8.
TEST(RelaxInequalityRows, TheReportedRowsAreTheOriginalOnes) {
    const hven::IpmResult r = solve(true, Eigen::Vector2d(0.0, 0.0));
    ASSERT_EQ(r.status, hven::SolveStatus::kOptimal) << r.message;
    EXPECT_NEAR(r.x[0], 1.5, 1e-6);
    EXPECT_NEAR(r.x[1], 1.5, 1e-6);
    const auto &rows = hven::detail::engine_rows(r);
    ASSERT_EQ(rows.ci.size(), 2);
    // The relaxed solve ends with the pair's rows near +-1e-8 (the relaxed problem's solution);
    // a report against the relaxed rows would be off by 1e-8, two orders above this tolerance.
    EXPECT_NEAR(rows.ci[0], r.x[0] - r.x[1], 1e-10);
    EXPECT_NEAR(rows.ci[1], r.x[1] - r.x[0], 1e-10);
}

// Each row is relaxed by min(1e-4, 1e-8 max(1, |b|)) with the bound b it was formed against, each
// start violating the tested row by 1: an upper bound 1e3 (1e-5), a lower bound -5e5 (5e-3,
// capped at 1e-4), both parts of the range [2, 3] (3e-8 and 2e-8), and a zero bound (1e-8).
TEST(RelaxInequalityRows, EachRowIsRelaxedByItsOwnBoundsMagnitudeCappedAtTheViolationTolerance) {
    constexpr double kInf = std::numeric_limits<double>::infinity();
    struct Case {
        const char *what;
        OneRowProblem p;
        double x0;
        double eps;
    };
    const Case cases[] = {
        {"upper 1e3", OneRowProblem(1.0, -kInf, 1e3), 1e3 + 1.0, 1e-5},
        {"lower -5e5 (capped)", OneRowProblem(1.0, -5e5, kInf), -5e5 - 1.0, 1e-4},
        {"range, upper part", OneRowProblem(1.0, 2.0, 3.0), 4.0, 3e-8},
        {"range, lower part", OneRowProblem(1.0, 2.0, 3.0), 1.0, 2e-8},
        {"zero", OneRowProblem(1.0, -kInf, 0.0), 1.0, 1e-8},
    };
    for (const Case &c : cases) {
        SCOPED_TRACE(c.what);
        EXPECT_NEAR(start_relaxation(c.p, c.x0, false), c.eps, 1e-12 + 1e-9 * c.eps);
    }
}

// Under `ipm.gradient_scaling` the relaxation is taken in the caller's units and scaled with the
// row, as Ipopt relaxes the unscaled bounds before it scales: the row 1e4 x <= 1e3 (eps 1e-5) has
// the factor 100 / 1e4 = 1e-2, so its scaled relaxation is 1e-7.
TEST(RelaxInequalityRows, TheRelaxationIsScaledWithItsRow) {
    constexpr double kInf = std::numeric_limits<double>::infinity();
    EXPECT_NEAR(start_relaxation(OneRowProblem(1e4, -kInf, 1e3), 0.2, true), 1e-7, 1e-15);
}

// The row scaling and the relaxation belong to the solve: they are removed from the program (which
// the caller, later solves and other solvers share) when the solve ends, also when a callback's
// exception ends it. Before the repair both stayed installed until the next interior-point entry,
// and anything else evaluating the program read the scaled, relaxed rows.
TEST(RelaxInequalityRows, TheProgramCarriesNeitherScalingNorRelaxationAfterTheSolve) {
    constexpr double kInf = std::numeric_limits<double>::infinity();
    for (const bool throw_in_callback : {false, true}) {
        SCOPED_TRACE(throw_in_callback ? "a callback throws" : "the solve returns");
        const auto route =
            hven_ipm_tests::transcribe(std::make_shared<OneRowProblem>(1e4, -kInf, 1e3));
        hven::IpmSolver solver;
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        o.experimental.set("ipm.relax_inequality_rows", "true");
        o.experimental.set("ipm.gradient_scaling", "true");
        solver.set_options(std::move(o));
        bool seen_installed = false;
        solver.set_iteration_callback([&](const hven::IterationEvent &) {
            seen_installed = seen_installed || (route.program->row_scaling_active() &&
                                                route.program->inequality_relaxed());
            if (throw_in_callback)
                throw std::runtime_error("the caller stops the solve");
            return hven::CallbackAction::kContinue;
        });
        bool thrown = false;
        try {
            (void)hven_ipm_tests::solve_declared(solver, route, Eigen::Matrix<double, 1, 1>(0.2));
        } catch (const std::runtime_error &) {
            thrown = true;
        }
        EXPECT_EQ(thrown, throw_in_callback);
        EXPECT_TRUE(seen_installed) << "non-vacuous: both were installed during the solve";
        EXPECT_FALSE(route.program->row_scaling_active());
        EXPECT_FALSE(route.program->inequality_relaxed());
    }
}
