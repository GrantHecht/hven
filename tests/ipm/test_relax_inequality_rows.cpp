// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// v0.2.1: the experimental `ipm.relax_inequality_rows` (Waechter & Biegler 2006 (35); Ipopt
// relaxes d_L and d_U as it relaxes x_L and x_U): the engine's row formed against the declared
// bound b becomes c_I(x) <= min(1e-4, common.feasibility_tol, bound_relax_factor * max(1, |b|))
// in the caller's units; the tolerances read the relaxed rows AND the violation of the declared
// rows, and what the caller is told about the rows is measured against the original ones.

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>

#include <Eigen/Core>
#include <fmt/format.h>
#include <gtest/gtest.h>

#include <hven/detail/solver/result_access.h>
#include <hven/detail/warmstart/crossover.h>
#include <hven/detail/warmstart/warm_start_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>
#include <hven/warmstart/ipm_polish_extension.h>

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

hven::IpmResult solve_problem(const std::shared_ptr<hven::Nlp> &problem, const Eigen::VectorXd &x0,
                              bool relax, double feasibility_tol = -1.0,
                              double bound_relax_factor = -1.0) {
    const auto route = hven_ipm_tests::transcribe(problem);
    hven::IpmSolver solver;
    auto o = solver.options();
    o.common.verbosity = hven::Verbosity::kSilent;
    if (feasibility_tol > 0.0)
        o.common.feasibility_tol = feasibility_tol;
    if (bound_relax_factor >= 0.0)
        o.bound_relax_factor = bound_relax_factor;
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
double start_relaxation(const OneRowProblem &p, double x0, bool scaled,
                        double feasibility_tol = -1.0) {
    const auto feas = [&](bool relax) {
        const auto route = hven_ipm_tests::transcribe(std::make_shared<OneRowProblem>(p));
        hven::IpmSolver solver;
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        o.common.max_iterations = 1;
        if (feasibility_tol > 0.0)
            o.common.feasibility_tol = feasibility_tol;
        o.experimental.set("ipm.relax_inequality_rows", relax ? "true" : "false");
        o.experimental.set("ipm.gradient_scaling", scaled ? "true" : "false");
        solver.set_options(std::move(o));
        const hven::IpmResult r =
            hven_ipm_tests::solve_declared(solver, route, Eigen::Matrix<double, 1, 1>(x0));
        return r.history.front().feasibility;
    };
    return feas(false) - feas(true);
}

// min -x subject to -x^2/2 <= 0 and the variable bound x <= 3: -x^2/2 is never positive, so the
// declared row excludes only x = 0, where the barrier is singular. A positive relaxation makes
// x = 0 strictly feasible and gives the row an interior the solve can cross.
struct CrossingRowProblem : hven::Nlp {
    static constexpr double kInf = std::numeric_limits<double>::infinity();
    hven::NlpDimensions dimensions() const override { return {1, 1, 1, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef l, hven::VecRef u) const override {
        xl[0] = -kInf;
        xu[0] = 3.0;
        l[0] = -kInf;
        u[0] = 0.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return -x[0]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override { g[0] = -1.0; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g[0] = -0.5 * x[0] * x[0]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override { v[0] = -x[0]; }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        v[0] = -lambda[0];
    }
    std::string name() const override { return "CrossingRow"; }
};

// min -x subject to one row x <= b, with no variable bounds: the solution sits at b + d.
struct PushOutProblem : hven::Nlp {
    static constexpr double kInf = std::numeric_limits<double>::infinity();
    double b = 0.0;
    explicit PushOutProblem(double b_) : b(b_) {}
    hven::NlpDimensions dimensions() const override { return {1, 1, 1, 0}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef l, hven::VecRef u) const override {
        xl[0] = -kInf;
        xu[0] = kInf;
        l[0] = -kInf;
        u[0] = b;
    }
    double eval_f(hven::ConstVecRef x) const override { return -x[0]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override { g[0] = -1.0; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g[0] = x[0]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void hessian_structure(hven::IndexVecRef, hven::IndexVecRef) const override {}
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v[0] = 1.0; }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef, hven::VecRef) const override {}
    std::string name() const override { return "PushOut"; }
};

// min -x subject to kA x <= b: gradient scaling gives the row the factor 100 / kA.
struct ScaledPushOutProblem : hven::Nlp {
    static constexpr double kInf = std::numeric_limits<double>::infinity();
    static constexpr double kA = 200.0;
    explicit ScaledPushOutProblem(double b_) : b(b_) {}
    hven::NlpDimensions dimensions() const override { return {1, 1, 1, 0}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl[0] = -kInf;
        xu[0] = kInf;
        gl[0] = -kInf;
        gu[0] = b;
    }
    double eval_f(hven::ConstVecRef x) const override { return -x[0]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override { g[0] = -1.0; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g[0] = kA * x[0]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v[0] = kA; }
    void hessian_structure(hven::IndexVecRef, hven::IndexVecRef) const override {}
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef, hven::VecRef) const override {}
    std::string name() const override { return "ScaledPushOut"; }
    double b;
};

// min x subject to x^2 <= 0.
struct SquareRowProblem : hven::Nlp {
    static constexpr double kInf = std::numeric_limits<double>::infinity();
    hven::NlpDimensions dimensions() const override { return {1, 1, 1, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef l, hven::VecRef u) const override {
        xl[0] = -kInf;
        xu[0] = kInf;
        l[0] = -kInf;
        u[0] = 0.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return x[0]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override { g[0] = 1.0; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g[0] = x[0] * x[0]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override { v[0] = 2.0 * x[0]; }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        v[0] = 2.0 * lambda[0];
    }
    std::string name() const override { return "SquareRow"; }
};

// min -x0 - 1e-4 x1 subject to x0 <= 1e5 and x1 <= 1e5, with an inactive variable upper bound on
// x0 so the hand-off carries its extension. The multipliers are 1 and 1e-4.
struct TwoActiveRowsProblem : hven::Nlp {
    static constexpr double kInf = std::numeric_limits<double>::infinity();
    hven::NlpDimensions dimensions() const override { return {2, 2, 2, 0}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef l, hven::VecRef u) const override {
        xl.setConstant(-kInf);
        xu << 1e6, kInf;
        l.setConstant(-kInf);
        u.setConstant(1e5);
    }
    double eval_f(hven::ConstVecRef x) const override { return -x[0] - 1e-4 * x[1]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override { g << -1.0, -1e-4; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g = x; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void hessian_structure(hven::IndexVecRef, hven::IndexVecRef) const override {}
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v << 1.0, 1.0; }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef, hven::VecRef) const override {}
    std::string name() const override { return "TwoActiveRows"; }
};

// min x^2/2 subject to the contradictory rows x <= 0 and 1 - x <= 0.
struct ConflictRowsProblem : hven::Nlp {
    static constexpr double kInf = std::numeric_limits<double>::infinity();
    hven::NlpDimensions dimensions() const override { return {1, 2, 2, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef l, hven::VecRef u) const override {
        xl[0] = -kInf;
        xu[0] = kInf;
        l.setConstant(-kInf);
        u.setConstant(0.0);
    }
    double eval_f(hven::ConstVecRef x) const override { return 0.5 * x[0] * x[0]; }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override { g[0] = x[0]; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = x[0];
        g[1] = 1.0 - x[0];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 0;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v << 1.0, -1.0; }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v[0] = obj_factor;
    }
    std::string name() const override { return "ConflictRows"; }
};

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

// Each row is relaxed by min(1e-4, feasibility_tol, 1e-8 max(1, |b|)) with the bound b it was
// formed against, each start violating the tested row by 1. With the default feasibility_tol of
// 1e-6, both upper 1e3 (1e-5 by its bound) and lower -5e5 (5e-3 by its bound) cap at 1e-6, not at
// Ipopt's 1e-4; the smaller bounds still show their own magnitude: the range [2, 3] by 3e-8 and
// 2e-8, and a zero bound by 1e-8.
TEST(RelaxInequalityRows, EachRowIsRelaxedByItsOwnBoundsMagnitudeCappedAtTheViolationTolerance) {
    constexpr double kInf = std::numeric_limits<double>::infinity();
    struct Case {
        const char *what;
        OneRowProblem p;
        double x0;
        double eps;
    };
    const Case cases[] = {
        {"upper 1e3 (capped by feasibility_tol)", OneRowProblem(1.0, -kInf, 1e3), 1e3 + 1.0, 1e-6},
        {"lower -5e5 (capped by feasibility_tol)", OneRowProblem(1.0, -5e5, kInf), -5e5 - 1.0,
         1e-6},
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
// row, as Ipopt relaxes the unscaled bounds before it scales: the row 1e4 x <= 1e3 has caller
// relaxation min(1e-6, 1e-5) = 1e-6 (the default feasibility_tol cap) and the factor
// 100 / 1e4 = 1e-2, so its scaled relaxation is 1e-8.
TEST(RelaxInequalityRows, TheRelaxationIsScaledWithItsRow) {
    constexpr double kInf = std::numeric_limits<double>::infinity();
    EXPECT_NEAR(start_relaxation(OneRowProblem(1e4, -kInf, 1e3), 0.2, true), 1e-8, 1e-15);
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

// min -x subject to -x^2/2 <= 0 and x <= 3, from a negative start: with the option on the row
// has a strict interior at x = 0, so the solve crosses it and reaches the variable bound x = 3.
TEST(RelaxInequalityRows, TheRelaxationLetsTheSolveCrossAZeroRowToTheVariableBound) {
    const auto p = std::make_shared<CrossingRowProblem>();
    for (const double start : {-1.0, -0.3}) {
        SCOPED_TRACE(start);
        const hven::IpmResult r = solve_problem(p, Eigen::VectorXd::Constant(1, start), true);
        ASSERT_EQ(r.status, hven::SolveStatus::kOptimal) << r.message;
        EXPECT_NEAR(r.x[0], 3.0, 1e-4);
    }
}

// A row with |b| = 3e5 would be relaxed by 3e-3 without the caps. With the cap at feasibility_tol
// the relaxed solution sits at most that far outside the declared row, so an optimal end never
// reports a declared violation above the tolerance. The test fails if the cap stops bounding d by
// feasibility_tol while the optimal test reads only the relaxed rows (the old pair of defects: the
// relaxed solution lies 1e-4 or 3e-3 outside the declared row and is still called optimal).
TEST(RelaxInequalityRows, ARowWithALargeBoundIsNotOptimalAboveTheFeasibilityTolerance) {
    constexpr double kBound = 3e5;
    const double tol = hven::IpmOptions{}.common.feasibility_tol;
    const double uncapped = hven::IpmOptions{}.bound_relax_factor * std::max(1.0, std::abs(kBound));
    ASSERT_GT(uncapped, tol) << "PREMISE: the caps bind on this bound";
    const auto p = std::make_shared<PushOutProblem>(kBound);
    const hven::IpmResult r = solve_problem(p, Eigen::VectorXd::Zero(1), true);
    ASSERT_TRUE(r.x.allFinite());
    ASSERT_GT(r.x[0], kBound) << "PREMISE: the solve sits past the declared row";
    const double violation = r.x[0] - kBound;
    if (r.status == hven::SolveStatus::kOptimal)
        EXPECT_LE(violation, tol) << r.message;
    // The returned row value and violation are the model's own at x, to rounding of its size.
    const double rounding = 16.0 * std::numeric_limits<double>::epsilon() *
                            std::max({1.0, std::abs(kBound), std::abs(r.x[0])});
    ASSERT_EQ(r.g.size(), 1) << r.message;
    EXPECT_NEAR(r.g[0], violation, rounding) << r.message;
    ASSERT_TRUE(std::isfinite(r.feasibility)) << r.message;
    EXPECT_NEAR(r.feasibility, violation, rounding) << r.message;
}

// min x subject to x^2 <= 0: the relaxation lets the solve stand at -sqrt(d) = -1e-4, whose
// declared violation is x^2 = 1e-8, the known price of the relaxation.
TEST(RelaxInequalityRows, ASquareRowEndsAtTheRootOfItsRelaxationAndReportsTheViolation) {
    const auto p = std::make_shared<SquareRowProblem>();
    const hven::IpmResult r = solve_problem(p, Eigen::VectorXd::Constant(1, 1.0), true);
    ASSERT_EQ(r.status, hven::SolveStatus::kOptimal) << r.message;
    EXPECT_NEAR(r.x[0], -1e-4, 1e-5);
    const auto &rows = hven::detail::engine_rows(r);
    ASSERT_EQ(rows.ci.size(), 1);
    EXPECT_NEAR(rows.ci[0], 1e-8, 2e-9);
}

// With bound_relax_factor 0 the rows and bounds are as declared: turning the option on changes
// nothing, bit for bit, in the point, objective, multipliers and iteration count.
TEST(RelaxInequalityRows, AZeroBoundRelaxFactorMakesTheOptionEqualItsOffStateBitForBit) {
    const auto p = std::make_shared<OpposedPairProblem>();
    const hven::IpmResult off = solve_problem(p, Eigen::Vector2d(0.0, 0.0), false, -1.0, 0.0);
    const hven::IpmResult on = solve_problem(p, Eigen::Vector2d(0.0, 0.0), true, -1.0, 0.0);
    ASSERT_FALSE(off.x.size() == 0);
    EXPECT_TRUE(off.x.cwiseEqual(on.x).all());
    EXPECT_EQ(std::bit_cast<std::uint64_t>(off.f), std::bit_cast<std::uint64_t>(on.f));
    EXPECT_EQ(off.lambda.size(), on.lambda.size());
    EXPECT_TRUE(off.lambda.cwiseEqual(on.lambda).all());
    EXPECT_EQ(off.iterations, on.iterations);
    EXPECT_EQ(off.status, on.status);
    EXPECT_EQ(off.message, on.message);
}

// A tighter feasibility_tol caps d_j as the bounds are capped: with 1e-9 the zero-bound row,
// whose uncapped relaxation is 1e-8, is relaxed by 1e-9.
TEST(RelaxInequalityRows, ATightFeasibilityToleranceCapsTheRowRelaxation) {
    constexpr double kInf = std::numeric_limits<double>::infinity();
    constexpr double kTol = 1e-9;
    const OneRowProblem p(1.0, -kInf, 0.0);
    const double uncapped = hven::IpmOptions{}.bound_relax_factor * 1.0;
    ASSERT_GT(uncapped, kTol) << "PREMISE: the cap binds";
    EXPECT_NEAR(start_relaxation(p, 1.0, false, kTol), kTol, 1e-12 + 1e-9 * kTol);
}

// A point refused because the declared row, not the relaxed row, is beyond the tolerance says so
// in the message, with the value and the tolerance; a feasibility tolerance cannot let a relaxed
// solve claim optimal there. The relaxation is enlarged in a callback so the point ends outside
// the declared row by more than feasibility_tol (the cap normally keeps d at or below it).
TEST(RelaxInequalityRows, ARefusedPointMessageNamesTheDeclaredRowViolationAndTolerance) {
    const auto route = hven_ipm_tests::transcribe(std::make_shared<PushOutProblem>(0.0));
    hven::IpmSolver solver;
    auto o = solver.options();
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.max_iterations = 200;
    o.experimental.set("ipm.relax_inequality_rows", "true");
    solver.set_options(std::move(o));
    solver.set_iteration_callback([&](const hven::IterationEvent &) {
        route.program->set_inequality_relaxation(Eigen::VectorXd::Constant(1, 1e-5));
        return hven::CallbackAction::kContinue;
    });
    const hven::IpmResult r =
        hven_ipm_tests::solve_declared(solver, route, Eigen::VectorXd::Zero(1));
    const double tol = hven::IpmOptions{}.common.feasibility_tol;
    const auto &rows = hven::detail::engine_rows(r);
    ASSERT_EQ(rows.ci.size(), 1);
    const double violation = rows.ci[0];
    ASSERT_GT(violation, tol) << "PREMISE: the point violates the declared row above the tolerance";
    EXPECT_NE(r.status, hven::SolveStatus::kOptimal) << r.message;
    EXPECT_NE(r.message.find("violates a declared inequality row by"), std::string::npos)
        << r.message;
    EXPECT_NE(r.message.find(fmt::format("{:.3g}", violation)), std::string::npos) << r.message;
    EXPECT_NE(r.message.find(fmt::format("above the tolerance {:.3g}", tol)), std::string::npos)
        << r.message;
}

// A point refused because of the caller's inequality bound names the declared row too: with
// feasibility_tol 1e-3 the declared violation 1.5e-4 is inside the optimal tolerance, but above
// the caller's 1e-4. The relaxation is in the caller's units; 100 / kA = 0.5 scales the row.
TEST(RelaxInequalityRows, ACallerBoundRefusalNamesTheDeclaredRow) {
    constexpr double kBound = 1.0;
    const auto route = hven_ipm_tests::transcribe(std::make_shared<ScaledPushOutProblem>(kBound));
    hven::IpmSolver solver;
    auto o = solver.options();
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.feasibility_tol = 1e-3;
    o.common.max_iterations = 200;
    o.experimental.set("ipm.relax_inequality_rows", "true");
    o.experimental.set("ipm.gradient_scaling", "true");
    solver.set_options(std::move(o));
    const double relaxation = 1.5e-4;
    solver.set_iteration_callback([&](const hven::IterationEvent &) {
        route.program->set_inequality_relaxation(Eigen::VectorXd::Constant(1, relaxation));
        return hven::CallbackAction::kContinue;
    });
    const hven::IpmResult r =
        hven_ipm_tests::solve_declared(solver, route, Eigen::VectorXd::Zero(1));
    const double violation = ScaledPushOutProblem::kA * r.x[0] - kBound;
    ASSERT_GT(violation, 1e-4) << "PREMISE: past the caller's inequality bound";
    ASSERT_LT(violation, 1e-3) << "PREMISE: inside feasibility_tol";
    EXPECT_NE(r.status, hven::SolveStatus::kOptimal) << r.message;
    EXPECT_NE(r.message.find("in the caller's units the violation of a declared inequality row"),
              std::string::npos)
        << r.message;
    EXPECT_NE(r.message.find("above 0.0001"), std::string::npos) << r.message;
}

// The acceptable tier refuses a row whose declared violation is past its own inequality
// tolerance, however well the scaled measures pass.
TEST(RelaxInequalityRows, ARelaxedRowPastTheAcceptableToleranceIsNotAcceptable) {
    const auto route = hven_ipm_tests::transcribe(std::make_shared<PushOutProblem>(0.0));
    hven::IpmSolver solver;
    auto o = solver.options();
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.max_iterations = 200;
    o.experimental.set("ipm.relax_inequality_rows", "true");
    solver.set_options(std::move(o));
    const double relaxation = 3e-4;
    solver.set_iteration_callback([&](const hven::IterationEvent &) {
        route.program->set_inequality_relaxation(Eigen::VectorXd::Constant(1, relaxation));
        return hven::CallbackAction::kContinue;
    });
    const hven::IpmResult r =
        hven_ipm_tests::solve_declared(solver, route, Eigen::VectorXd::Zero(1));
    ASSERT_GT(std::max(0.0, r.x[0]), 1e-4)
        << "PREMISE: the point is past the acceptable inequality tolerance";
    EXPECT_NE(r.status, hven::SolveStatus::kAcceptable) << r.message;
    EXPECT_NE(r.status, hven::SolveStatus::kOptimal) << r.message;
}

// The best iterate is ordered by the declared rows too: a later iterate past the relaxed row has
// the lower objective and must not win over an earlier one within feasibility_tol.
TEST(RelaxInequalityRows, TheBestIterateIsOrderedByTheDeclaredRowsToo) {
    const auto route = hven_ipm_tests::transcribe(std::make_shared<PushOutProblem>(0.0));
    hven::IpmSolver solver;
    auto o = solver.options();
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.max_iterations = 10;
    o.common.return_best = hven::ReturnBest::kOnAnyNonOptimal;
    o.experimental.set("ipm.relax_inequality_rows", "true");
    const double tol = o.common.feasibility_tol;
    solver.set_options(std::move(o));
    const double relaxation = 1e-2;
    double largest = 0.0;
    solver.set_iteration_callback([&](const hven::IterationEvent &e) {
        route.program->set_inequality_relaxation(Eigen::VectorXd::Constant(1, relaxation));
        if (e.x.size() == 1)
            largest = std::max(largest, std::max(0.0, e.x[0]));
        return hven::CallbackAction::kContinue;
    });
    const hven::IpmResult r =
        hven_ipm_tests::solve_declared(solver, route, Eigen::VectorXd::Zero(1));
    ASSERT_GT(largest, relaxation / 2.0) << "PREMISE: an iterate reached the relaxed row";
    ASSERT_TRUE(r.returned_best_iterate) << r.message;
    EXPECT_LE(std::max(0.0, r.x[0]), tol) << r.message;
}

// An infeasible end with the option on says the relaxed rows were used; the contradictory rows
// are still infeasible after the relaxation.
TEST(RelaxInequalityRows, AnInfeasibleEndWithTheOptionOnSaysTheRelaxedRowsWereUsed) {
    const auto p = std::make_shared<ConflictRowsProblem>();
    const hven::IpmResult r = solve_problem(p, Eigen::VectorXd::Constant(1, 0.25), true);
    ASSERT_EQ(r.status, hven::SolveStatus::kInfeasible) << r.message;
    EXPECT_NE(r.message.find("relaxed rows were used"), std::string::npos) << r.message;
}

// The hand-off's activity estimate reads the relaxed rows when the option is on: both active rows
// stay active, as they are with the option off. The second row's multiplier (1e-4) is below the
// threshold a declared residual of 1e-5 to 1e-4 would set, so handing the declared rows over here
// would drop it.
TEST(RelaxInequalityRows, AHandOffToSqpFindsTheSameActiveRowsWithTheOptionOnAsWithItOff) {
    const auto p = std::make_shared<TwoActiveRowsProblem>();
    const auto solve_with = [&](bool relax) {
        const auto route = hven_ipm_tests::transcribe(p);
        hven::IpmSolver solver;
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        o.common.optimality_tol = 1e-9;
        o.common.feasibility_tol = 1e-4;
        o.termination.complementarity_tol = 1e-9;
        o.common.max_iterations = 200;
        o.experimental.set("ipm.relax_inequality_rows", relax ? "true" : "false");
        solver.set_options(std::move(o));
        return hven_ipm_tests::solve_declared(solver, route, Eigen::VectorXd::Zero(2));
    };
    const hven::IpmResult off = solve_with(false);
    const hven::IpmResult on = solve_with(true);
    ASSERT_EQ(off.status, hven::SolveStatus::kOptimal) << off.message;
    ASSERT_EQ(on.status, hven::SolveStatus::kOptimal) << on.message;
    ASSERT_NE(hven::find_ipm_polish(off.warm_start), nullptr);
    ASSERT_NE(hven::find_ipm_polish(on.warm_start), nullptr);
    Eigen::VectorXd lower(2), upper(2), gl(2), gu(2);
    p->bounds(lower, upper, gl, gu);
    hven::IpmCrossoverOptions crossover;
    crossover.activity_relative_tol = 0.0;
    const auto off_state = hven::detail::to_sqp_warm_state(
        off.warm_start, lower, upper, hven::detail::WarmStartAccess::key(off.warm_start),
        crossover);
    const auto on_state = hven::detail::to_sqp_warm_state(
        on.warm_start, lower, upper, hven::detail::WarmStartAccess::key(on.warm_start), crossover);
    ASSERT_EQ(off_state.ineq_active.size(), 2u);
    ASSERT_EQ(on_state.ineq_active.size(), 2u);
    EXPECT_TRUE(on_state.ineq_active == off_state.ineq_active);
    EXPECT_EQ(static_cast<int>(off_state.ineq_active[0]), 1);
    EXPECT_EQ(static_cast<int>(off_state.ineq_active[1]), 1);
}
