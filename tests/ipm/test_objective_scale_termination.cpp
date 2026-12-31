// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// objective_scale multiplies the stationarity and the complementarity the convergence tests read.
// When it is not 1, an optimal exit also needs the caller-unit measures within Ipopt's unscaled
// bounds (stationarity 1, constraint violation 1e-4, complementarity 1e-4) and an acceptable one
// needs the acceptable tolerances in the caller's units, as under `ipm.gradient_scaling`. Without
// that a small factor makes any point optimal. The factor 1 tests nothing more than before.

#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <string>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

// One variable, no rows: f, f', f'' and the bounds given.
struct OneVariable : hven::Nlp {
    std::function<double(double)> f, df, ddf;
    double lower = -kInf, upper = kInf;
    hven::NlpDimensions dimensions() const override { return {1, 0, 0, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef, hven::VecRef) const override {
        xl[0] = lower;
        xu[0] = upper;
    }
    double eval_f(hven::ConstVecRef x) const override { return f(x[0]); }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override { g[0] = df(x[0]); }
    void eval_g(hven::ConstVecRef, hven::VecRef) const override {}
    void jacobian_structure(hven::IndexVecRef, hven::IndexVecRef) const override {}
    void eval_jacobian(hven::ConstVecRef, hven::VecRef) const override {}
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r[0] = 0;
        c[0] = 0;
    }
    void eval_hessian(hven::ConstVecRef x, double s, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v[0] = s * ddf(x[0]);
    }
};

// min x^2: stationarity 2 |x|.
std::shared_ptr<OneVariable> square() {
    auto p = std::make_shared<OneVariable>();
    p->f = [](double x) { return x * x; };
    p->df = [](double x) { return 2.0 * x; };
    p->ddf = [](double) { return 2.0; };
    return p;
}

// min (x - 3)^2, x <= 1: x = 1, f = 4, bound multiplier -4.
std::shared_ptr<OneVariable> bounded_square() {
    auto p = square();
    p->f = [](double x) { return (x - 3.0) * (x - 3.0); };
    p->df = [](double x) { return 2.0 * (x - 3.0); };
    p->upper = 1.0;
    return p;
}

// min x^4: Newton contracts x by 2/3, so its stationarity falls by 8/27 an iteration.
std::shared_ptr<OneVariable> quartic() {
    auto p = square();
    p->f = [](double x) { return x * x * x * x; };
    p->df = [](double x) { return 4.0 * x * x * x; };
    p->ddf = [](double x) { return 12.0 * x * x; };
    return p;
}

// min x^2 + 2 (y - 1)^2  s.t.  x + y >= 3: x = 4/3, y = 5/3, f = 8/3, multiplier -8/3.
struct HalfPlane : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl.setConstant(-kInf);
        xu.setConstant(kInf);
        gl[0] = 3.0;
        gu[0] = kInf;
    }
    double eval_f(hven::ConstVecRef x) const override {
        return x[0] * x[0] + 2.0 * (x[1] - 1.0) * (x[1] - 1.0);
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g << 2.0 * x[0], 4.0 * (x[1] - 1.0);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g[0] = x[0] + x[1]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v << 1.0, 1.0; }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(hven::ConstVecRef, double s, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v << 2.0 * s, 4.0 * s;
    }
};

hven::IpmOptions options(double factor) {
    hven::IpmOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.objective_scale = factor;
    return o;
}

hven::IpmResult solve(const std::shared_ptr<hven::Nlp> &nlp, const Eigen::VectorXd &x0,
                      const hven::IpmOptions &o) {
    hven::Problem problem(nlp);
    return hven::IpmSolver(o).solve(problem, x0);
}

const Eigen::VectorXd kThree = Eigen::VectorXd::Constant(1, 3.0);

} // namespace

// The smallest case: scaled, the gradient at the start is 6e-7, under optimality_tol.
TEST(ObjectiveScaleTermination, AStartIsNotOptimalBecauseTheFactorIsSmall) {
    const hven::IpmResult r = solve(square(), kThree, options(1e-7));
    ASSERT_EQ(r.status, hven::SolveStatus::kOptimal) << r.message;
    EXPECT_GT(r.iterations, 1);
    EXPECT_LE(r.stationarity, 1.0);
    EXPECT_NEAR(r.x[0], 0.0, 1e-6);
}

// The complementarity bound, on a variable bound and on an inequality row: the barrier parameter
// must fall below its unscaled floor (1e-6 / 11) for the exit to exist at all.
TEST(ObjectiveScaleTermination, AnOptimalExitNeedsTheCallersComplementarity) {
    for (const double factor : {1e-4, 1e-6, 1e-8, 1e-10}) {
        for (const auto mode :
             {hven::IpmAcceptanceMode::kFilter, hven::IpmAcceptanceMode::kClassicMerit}) {
            SCOPED_TRACE("factor " + std::to_string(std::log10(factor)) + ", mode " +
                         std::to_string(static_cast<int>(mode)));
            hven::IpmOptions o = options(factor);
            o.advanced.acceptance_mode = mode;
            const hven::IpmResult b = solve(bounded_square(), -kThree, o);
            ASSERT_EQ(b.status, hven::SolveStatus::kOptimal) << b.message;
            EXPECT_LE(b.stationarity, 1.0);
            EXPECT_LE(b.complementarity, 1.01e-4);
            EXPECT_NEAR(b.f, 4.0, 1e-3);

            const hven::IpmResult h =
                solve(std::make_shared<HalfPlane>(), Eigen::Vector2d(7.0, 4.0), o);
            ASSERT_EQ(h.status, hven::SolveStatus::kOptimal) << h.message;
            EXPECT_LE(h.stationarity, 1.0);
            EXPECT_LE(h.complementarity, 1.01e-4);
            EXPECT_NEAR(h.f, 8.0 / 3.0, 1e-3);
        }
    }
}

// optimality_tol 1e-13 keeps the scaled optimal test out of reach while the scaled stationarity
// 4e-7 x^3 is inside the acceptable 1e-4 from the start. In the caller's units 4 x^3 <= 1e-4 needs
// |x| <= 0.0293.
TEST(ObjectiveScaleTermination, AnAcceptableExitNeedsTheAcceptableToleranceInTheCallersUnits) {
    for (const auto best : {hven::ReturnBest::kNever, hven::ReturnBest::kOnAnyNonOptimal}) {
        hven::IpmOptions o = options(1e-7);
        o.common.optimality_tol = 1e-13;
        o.common.return_best = best;
        o.termination.acceptable_iterations = 1;
        const hven::IpmResult r = solve(quartic(), kThree, o);
        ASSERT_EQ(r.status, hven::SolveStatus::kAcceptable) << r.message;
        EXPECT_LE(r.stationarity, 1e-4);
        EXPECT_LE(std::abs(r.x[0]), 0.0293);
    }
}

// A barrier_min above what the scaled test needs: a factor below 1 goes below it, or the exit could
// be out of reach; with a factor of 1 or more the caller's value holds.
TEST(ObjectiveScaleTermination, OnlyAFactorBelowOneGoesBelowTheCallersBarrierMin) {
    const auto run = [](double factor) {
        hven::IpmOptions o = options(factor);
        o.barrier_min = 1e-6;
        return solve(std::make_shared<HalfPlane>(), Eigen::Vector2d(-4.0, 1.0), o);
    };
    for (const double factor : {1.0, 2.0, 1e4}) {
        const hven::IpmResult r = run(factor);
        EXPECT_GE(r.convergence.complementarity, 0.99e-6)
            << "factor " << factor << ": " << r.message;
    }
    for (const double factor : {0.5, 1e-7}) {
        const hven::IpmResult r = run(factor);
        EXPECT_EQ(r.status, hven::SolveStatus::kOptimal)
            << "factor " << factor << ": " << r.message;
        EXPECT_LT(r.convergence.complementarity, 0.99e-6) << "factor " << factor;
        EXPECT_LE(r.complementarity, 1.01e-4) << "factor " << factor;
    }
}

// The violation bound of an equality and of an inequality row: 1e-4 in the caller's units also
// under a looser feasibility_tol, as under `ipm.gradient_scaling`. (With the factor 1 the tolerance
// decides.)
// THE PREMISE IS BUILT IN: min -x  s.t.  exp(x) = 1e-3 (or <= 1e-3). A step to the linearized row
// lowers x by less than 1 (by less than 1 + slack / exp(x) for the inequality, and the slack is
// small against exp(x) out there), so exp(x) falls by at most about e an iteration, and by less if
// the step is shortened. The first violation inside the tolerance 0.1 is therefore above 0.02,
// whatever the path, and several more steps lead from there to 1e-4. The stationarity
// |multiplier * exp(x) - 1| and the complementarity stay under their tolerance 1 on that way.
TEST(ObjectiveScaleTermination, AnOptimalExitNeedsTheCallersConstraintViolation) {
    struct ExponentialRow : OneVariable {
        bool equality;
        explicit ExponentialRow(bool eq) : equality(eq) {
            f = [](double x) { return -x; };
            df = [](double) { return -1.0; };
        }
        hven::NlpDimensions dimensions() const override { return {1, 1, 1, 1}; }
        void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl,
                    hven::VecRef gu) const override {
            xl[0] = -kInf;
            xu[0] = kInf;
            gl[0] = equality ? 1e-3 : -kInf;
            gu[0] = 1e-3;
        }
        void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g[0] = std::exp(x[0]); }
        void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
            r[0] = 0;
            c[0] = 0;
        }
        void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
            v[0] = std::exp(x[0]);
        }
        void eval_hessian(hven::ConstVecRef x, double, hven::ConstVecRef l,
                          hven::VecRef v) const override {
            v[0] = l[0] * std::exp(x[0]);
        }
    };
    for (const bool equality : {true, false}) {
        SCOPED_TRACE(equality ? "equality" : "inequality");
        const auto violation = [&](const hven::IpmResult &r) {
            const double g = std::exp(r.x[0]) - 1e-3;
            return equality ? std::abs(g) : g;
        };
        const auto run = [&](double factor) {
            hven::IpmOptions o = options(factor);
            o.common.optimality_tol = 1.0;
            o.common.feasibility_tol = 0.1;
            // The acceptable window would end the solve first.
            o.termination.acceptable_iterations = 1000;
            return solve(std::make_shared<ExponentialRow>(equality),
                         Eigen::VectorXd::Constant(1, 2.0), o);
        };
        const hven::IpmResult plain = run(1.0);
        ASSERT_EQ(plain.status, hven::SolveStatus::kOptimal) << plain.message;
        ASSERT_GT(violation(plain), 1e-4)
            << "PREMISE: the first point that meets the tolerances is inside the bound already";
        const hven::IpmResult scaled = run(0.5);
        ASSERT_EQ(scaled.status, hven::SolveStatus::kOptimal) << scaled.message;
        EXPECT_LE(violation(scaled), 1e-4);
    }
}

// The bounds are not the tolerances: this optimal point is far from optimality_tol in the
// caller's units, and optimality_tol times the factor holds it.
TEST(ObjectiveScaleTermination, TheBoundsAreFixedAndNotTheTolerance) {
    hven::IpmOptions o = options(1e-7);
    const hven::IpmResult r = solve(quartic(), kThree, o);
    ASSERT_EQ(r.status, hven::SolveStatus::kOptimal) << r.message;
    EXPECT_LE(r.stationarity, 1.0);
    EXPECT_GT(r.stationarity, 1e-2);
    o.common.optimality_tol = 1e-6 * 1e-7;
    const hven::IpmResult tight = solve(quartic(), kThree, o);
    ASSERT_EQ(tight.status, hven::SolveStatus::kOptimal) << tight.message;
    EXPECT_LE(tight.stationarity, 1e-6);
}

// The factor 1 installs nothing: a caller whose own optimality_tol is above the bound 1 still
// ends at it.
TEST(ObjectiveScaleTermination, TheFactorOneAddsNoTest) {
    hven::IpmOptions o = options(1.0);
    o.common.optimality_tol = 10.0;
    const hven::IpmResult r = solve(square(), kThree, o);
    ASSERT_EQ(r.status, hven::SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.iterations, 1);
    EXPECT_DOUBLE_EQ(r.stationarity, 6.0);
}

// A phase that solves the equations carries no objective: the factor changes neither its tests
// nor the barrier parameter's floor.
TEST(ObjectiveScaleTermination, AFeasibilityPhaseDoesNotReadTheFactor) {
    hven::IpmOptions o = options(1.0);
    o.phases = {hven::IpmPhase::kSolve};
    const Eigen::Vector2d start(-4.0, 1.0);
    const hven::IpmResult plain = solve(std::make_shared<HalfPlane>(), start, o);
    ASSERT_EQ(plain.status, hven::SolveStatus::kOptimal) << plain.message;
    o.objective_scale = 1e-8;
    const hven::IpmResult scaled = solve(std::make_shared<HalfPlane>(), start, o);
    EXPECT_EQ(scaled.status, plain.status) << scaled.message;
    EXPECT_EQ(scaled.iterations, plain.iterations);
    EXPECT_EQ(scaled.convergence.complementarity, plain.convergence.complementarity);
}
