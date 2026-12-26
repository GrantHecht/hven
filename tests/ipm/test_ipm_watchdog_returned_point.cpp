// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// When the watchdog gives up it goes back to the point it had saved, in the same iteration that
// evaluated the trial point it discards. A solve that ends in that iteration, and the best iterate
// recorded in it, must still describe ONE point: the reported f, g, stationarity and feasibility
// are those of the reported x and multipliers. Each test measures them itself, from the model's
// own callbacks.
//
// THE PREMISE. No counter or event says "went back" (counters.watchdog_activations counts the
// arming). It is read off the iteration events instead: going back restores x and the multipliers
// bit for bit, so a later point repeats one at least two events older. A rejected or undone step
// only repeats the point just before it.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>

namespace {

using hven::ConstVecRef;
using hven::Index;
using hven::IndexVecRef;
using hven::IpmOptions;
using hven::IpmResult;
using hven::SolveStatus;
using hven::Vec;
using hven::VecRef;

constexpr double kInf = std::numeric_limits<double>::infinity();

// c[0] x + c[1] x^2 + c[2] x^3 + c[3] x^4.
struct Quartic {
    std::array<double, 4> c;
    double value(double x) const { return x * (c[0] + x * (c[1] + x * (c[2] + x * c[3]))); }
    double slope(double x) const {
        return c[0] + x * (2.0 * c[1] + x * (3.0 * c[2] + x * 4.0 * c[3]));
    }
    double curvature(double x) const { return 2.0 * c[1] + x * (6.0 * c[2] + x * 12.0 * c[3]); }
};

// One variable: min f(x) s.t. 3x - 2x^2 >= 0.
struct OneRow : hven::Nlp {
    Quartic f;
    explicit OneRow(Quartic objective) : f(objective) {}
    hven::NlpDimensions dimensions() const override { return {1, 1, 1, 1}; }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl[0] = -kInf;
        xu[0] = kInf;
        gl[0] = 0.0;
        gu[0] = kInf;
    }
    double eval_f(ConstVecRef x) const override { return f.value(x[0]); }
    void eval_grad_f(ConstVecRef x, VecRef g) const override { g[0] = f.slope(x[0]); }
    void eval_g(ConstVecRef x, VecRef g) const override { g[0] = x[0] * (3.0 - 2.0 * x[0]); }
    void jacobian_structure(IndexVecRef r, IndexVecRef c) const override { r[0] = c[0] = 0; }
    void eval_jacobian(ConstVecRef x, VecRef v) const override { v[0] = 3.0 - 4.0 * x[0]; }
    void hessian_structure(IndexVecRef r, IndexVecRef c) const override { r[0] = c[0] = 0; }
    void eval_hessian(ConstVecRef x, double obj_factor, ConstVecRef lambda,
                      VecRef v) const override {
        v[0] = obj_factor * f.curvature(x[0]) - 4.0 * lambda[0];
    }
};

// min x s.t. 3 x y^2 >= 0, 4x - 3 x^2 y >= 3, y >= -2.
struct TwoRows : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {2, 2, 4, 3}; }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl << -kInf, -2.0;
        xu.setConstant(kInf);
        gl << 0.0, 3.0;
        gu.setConstant(kInf);
    }
    double eval_f(ConstVecRef v) const override { return v[0]; }
    void eval_grad_f(ConstVecRef, VecRef g) const override { g << 1.0, 0.0; }
    void eval_g(ConstVecRef v, VecRef g) const override {
        g << 3.0 * v[0] * v[1] * v[1], 4.0 * v[0] - 3.0 * v[0] * v[0] * v[1];
    }
    void jacobian_structure(IndexVecRef r, IndexVecRef c) const override {
        r << 0, 0, 1, 1;
        c << 0, 1, 0, 1;
    }
    void eval_jacobian(ConstVecRef v, VecRef j) const override {
        j << 3.0 * v[1] * v[1], 6.0 * v[0] * v[1], 4.0 - 6.0 * v[0] * v[1], -3.0 * v[0] * v[0];
    }
    void hessian_structure(IndexVecRef r, IndexVecRef c) const override {
        r << 0, 1, 1;
        c << 0, 0, 1;
    }
    void eval_hessian(ConstVecRef v, double, ConstVecRef lambda, VecRef h) const override {
        h << -6.0 * lambda[1] * v[1], 6.0 * lambda[0] * v[1] - 6.0 * lambda[1] * v[0],
            6.0 * lambda[0] * v[0];
    }
};

// min 1e9 + 31 (x - 0.1 y - 1.2)^4 + 0.9 (0.7 x - 0.4 y + 1.5)^4, 0.5 <= x <= 0.9, y >= -1.9. The
// constant makes the last decreases of f smaller than its rounding, so steps are rejected.
struct LargeConstant : hven::Nlp {
    static double u(ConstVecRef v) { return v[0] - 0.1 * v[1] - 1.2; }
    static double w(ConstVecRef v) { return 0.7 * v[0] - 0.4 * v[1] + 1.5; }
    hven::NlpDimensions dimensions() const override { return {2, 0, 0, 3}; }
    void bounds(VecRef xl, VecRef xu, VecRef, VecRef) const override {
        xl << 0.5, -1.9;
        xu << 0.9, kInf;
    }
    double eval_f(ConstVecRef v) const override {
        // Summed before the constant and stored: the rounding of this one addition is what sends
        // the watchdog back, and fast-math would otherwise reorder the sum.
        const volatile double small = 31.0 * std::pow(u(v), 4) + 0.9 * std::pow(w(v), 4);
        return 1e9 + small;
    }
    void eval_grad_f(ConstVecRef v, VecRef g) const override {
        const double a = 124.0 * std::pow(u(v), 3);
        const double b = 3.6 * std::pow(w(v), 3);
        g << a + 0.7 * b, -0.1 * a - 0.4 * b;
    }
    void hessian_structure(IndexVecRef r, IndexVecRef c) const override {
        r << 0, 1, 1;
        c << 0, 0, 1;
    }
    void eval_hessian(ConstVecRef v, double obj_factor, ConstVecRef, VecRef h) const override {
        const double a = 372.0 * obj_factor * u(v) * u(v);
        const double b = 10.8 * obj_factor * w(v) * w(v);
        h << a + 0.49 * b, -0.1 * a - 0.28 * b, 0.01 * a + 0.16 * b;
    }
};

struct Case {
    std::shared_ptr<hven::Nlp> nlp;
    Vec x0;
    IpmOptions options;
};

// The filter search without its minimum-step rule and without backtracks: every refused trial
// counts as a rejection, and ten in a row arm the watchdog.
IpmOptions no_backtracks(double barrier_initial) {
    IpmOptions o;
    o.experimental.set("ipm.line_search_alpha_min", "false");
    o.advanced.max_line_search_backtracks = 0;
    o.advanced.watchdog = true;
    o.barrier_initial = barrier_initial;
    return o;
}

// min 5x + x^2 + 2x^3 + 2x^4 s.t. 3x - 2x^2 >= 0, from 4. The solution is x = 0: the objective's
// slope there is 5, so the row is active.
Case active_row() {
    Case c{std::make_shared<OneRow>(Quartic{{5, 1, 2, 2}}), Vec::Constant(1, 4.0),
           no_backtracks(1e-4)};
    c.options.common.optimality_tol = 1e-8;
    return c;
}

// min -5x - 3x^2 - 2x^3 + x^4 s.t. 3x - 2x^2 >= 0, from -6.
Case best_iterate_case() {
    return {std::make_shared<OneRow>(Quartic{{-5, -3, -2, 1}}), Vec::Constant(1, -6.0),
            no_backtracks(1e-3)};
}

// The kSolve phase, with its line search on, from (-2, -1). The violation stays high long enough
// for the feasibility-stall test to fire while the watchdog is still trying.
Case solve_phase() {
    Vec x0(2);
    x0 << -2.0, -1.0;
    Case c{std::make_shared<TwoRows>(), x0, hven::ipm_preset("soc_recovery_l1")};
    c.options.phases = {hven::IpmPhase::kSolve};
    c.options.advanced.solve_line_search_mode = hven::IpmLineSearchMode::kAugmentedLagrangian;
    return c;
}

Case large_constant() {
    Vec x0(2);
    x0 << 1.1, 1.8;
    return {std::make_shared<LargeConstant>(), x0, hven::ipm_preset("soc_recovery_l1")};
}

struct Event {
    Index iteration;
    bool recovering;
    Vec x;
    Vec lambda;
};

struct Solved {
    IpmResult result;
    std::vector<Event> events;
};

Solved solve(const Case &c) {
    Solved run;
    IpmOptions o = c.options;
    o.common.threads = 1;
    hven::IpmSolver solver(o);
    solver.set_iteration_callback([&run](const hven::IterationEvent &e) {
        run.events.push_back({e.iteration, e.recovering, e.x, e.lambda});
        return hven::CallbackAction::kContinue;
    });
    hven::Problem problem(c.nlp);
    run.result = solver.solve(problem, c.x0);
    return run;
}

bool repeats_an_older_event(const std::vector<Event> &events, std::size_t k, const Vec &x,
                            const Vec &lambda) {
    for (std::size_t j = 0; j + 2 <= k; ++j)
        if (!events[j].recovering && events[j].x == x && events[j].lambda == lambda)
            return true;
    return false;
}

// The iteration whose point is the first one the watchdog went back to; the iteration before it is
// the one that went back. A phase of exactly that many iterations ends on the way back.
std::optional<Index> first_return(const Solved &run) {
    const auto &e = run.events;
    for (std::size_t k = 2; k < e.size(); ++k)
        if (!e[k].recovering && repeats_an_older_event(e, k, e[k].x, e[k].lambda))
            return e[k].iteration;
    return std::nullopt;
}

// Whether the solve went back at all, also when it ended doing so and no event followed.
bool went_back(const Solved &run) {
    return first_return(run).has_value() ||
           repeats_an_older_event(run.events, run.events.size(), run.result.x, run.result.lambda);
}

struct Measures {
    double f;
    Vec g;
    double stationarity;
    double feasibility;
    double gradient_size; // the largest sum of absolute terms in a stationarity component
};

// The definitions of SolveResult, evaluated with the model's callbacks at (x, lambda, z).
Measures measure(const hven::Nlp &nlp, const Vec &x, const Vec &lambda, const Vec &z) {
    const auto d = nlp.dimensions();
    Vec xl(d.n), xu(d.n), gl(d.m), gu(d.m), grad(d.n), g(d.m), jac(d.jacobian_nonzeros);
    Eigen::Matrix<Index, Eigen::Dynamic, 1> row(d.jacobian_nonzeros), col(d.jacobian_nonzeros);
    nlp.bounds(xl, xu, gl, gu);
    nlp.eval_grad_f(x, grad);
    if (d.m > 0) {
        nlp.eval_g(x, g);
        nlp.jacobian_structure(row, col);
        nlp.eval_jacobian(x, jac);
    }
    Vec size = grad.cwiseAbs() + z.cwiseAbs();
    grad -= z;
    for (Index k = 0; k < jac.size(); ++k) {
        grad[col[k]] += jac[k] * lambda[row[k]];
        size[col[k]] += std::abs(jac[k] * lambda[row[k]]);
    }
    double violation = std::max({0.0, (xl - x).maxCoeff(), (x - xu).maxCoeff()});
    if (d.m > 0)
        violation = std::max({violation, (gl - g).maxCoeff(), (g - gu).maxCoeff()});
    return {nlp.eval_f(x), g, grad.lpNorm<Eigen::Infinity>(), violation, size.maxCoeff()};
}

// The solver and the test call the same callbacks at the same point, so they may differ only by
// the rounding of short sums: at most a few units of the largest term. 64 units is a safe bound
// on that, about 1e-14 relative; the mixtures these tests look for are off by 1e-6 and more.
constexpr double kRounding = 64.0 * std::numeric_limits<double>::epsilon();

// Reported is a SolveResult or an IterationSnapshot.
template <class Reported>
void expect_one_point(const hven::Nlp &nlp, const Reported &r, bool has_objective = true) {
    const Measures at_x = measure(nlp, r.x, r.lambda, r.z);
    EXPECT_NEAR(r.f, at_x.f, kRounding * (1.0 + std::abs(at_x.f)));
    ASSERT_EQ(r.g.size(), at_x.g.size());
    // A row value is stored as a residual plus its slack and limit, both of the row's size.
    const double row_size =
        1.0 + (r.g.size() > 0 ? at_x.g.template lpNorm<Eigen::Infinity>() : 0.0);
    for (Index i = 0; i < r.g.size(); ++i)
        EXPECT_NEAR(r.g[i], at_x.g[i], kRounding * row_size) << "row " << i;
    EXPECT_NEAR(r.feasibility, at_x.feasibility,
                kRounding * (row_size + r.x.cwiseAbs().maxCoeff()));
    // The kSolve phase has no objective, so it reports no stationarity.
    if (has_objective)
        EXPECT_NEAR(r.stationarity, at_x.stationarity, kRounding * (1.0 + at_x.gradient_size));
}

TEST(IpmWatchdogReturnedPoint, OptimalDescribesTheReturnedPoint) {
    Case c = active_row();
    c.options.common.optimality_tol = 1e-5;
    c.options.common.feasibility_tol = 1e-6;
    const Solved run = solve(c);
    ASSERT_TRUE(went_back(run));
    EXPECT_EQ(run.result.status, SolveStatus::kOptimal);
    expect_one_point(*c.nlp, run.result);
    // The row is 3x near 0 with multiplier 5/3, so complementarity 1e-5 allows x up to 2e-6 and
    // feasibility 1e-6 allows x down to -3.4e-7.
    EXPECT_NEAR(run.result.x[0], 0.0, 5e-6);
}

TEST(IpmWatchdogReturnedPoint, IterationLimitOnTheWayBack) {
    Case c = active_row();
    const std::optional<Index> back = first_return(solve(c));
    ASSERT_TRUE(back.has_value());
    // One iteration before the return, on it, and one after it.
    for (const Index limit : {*back - 1, *back, *back + 1}) {
        SCOPED_TRACE(limit);
        c.options.common.max_iterations = limit;
        const Solved run = solve(c);
        ASSERT_EQ(run.result.status, SolveStatus::kIterationLimit);
        ASSERT_EQ(run.events.back().iteration, limit - 1);
        expect_one_point(*c.nlp, run.result);
    }
}

TEST(IpmWatchdogReturnedPoint, ShippedPresetWithALargeObjectiveConstant) {
    const Case c = large_constant();
    ASSERT_TRUE(c.options.advanced.watchdog);
    const Solved run = solve(c);
    ASSERT_TRUE(went_back(run));
    ASSERT_TRUE(run.result.status == SolveStatus::kOptimal ||
                run.result.status == SolveStatus::kAcceptable);
    expect_one_point(*c.nlp, run.result);
    if (run.result.status == SolveStatus::kOptimal) {
        const Measures at_x = measure(*c.nlp, run.result.x, run.result.lambda, run.result.z);
        // The solver's own sum met the tolerance; this one may round differently.
        EXPECT_LE(at_x.stationarity,
                  c.options.common.optimality_tol + kRounding * (1.0 + at_x.gradient_size));
    }
}

// The iteration that goes back is a candidate for the best iterate. The solve is stopped one
// iteration later, so the result itself is not the mixture under test.
TEST(IpmWatchdogReturnedPoint, BestIterateDescribesOnePoint) {
    Case c = best_iterate_case();
    const std::optional<Index> back = first_return(solve(c));
    ASSERT_TRUE(back.has_value());
    c.options.common.max_iterations = *back + 1;
    const Solved run = solve(c);
    ASSERT_EQ(run.result.status, SolveStatus::kIterationLimit);
    ASSERT_TRUE(run.result.best_iterate.has_value());
    // The premise: the best iterate was recorded in the iteration that went back.
    ASSERT_EQ(run.result.best_iterate->iteration, *back - 1);
    expect_one_point(*c.nlp, *run.result.best_iterate);
}

// A feasibility stall in the kSolve phase also sends the watchdog back, before the iteration is
// recorded. PREMISE: such an iteration has no event. An iteration that enters restoration has none
// either, but a solve that ends inside restoration reports no row values, so the two are told
// apart by ending the solve on it.
TEST(IpmWatchdogReturnedPoint, FeasibilityStallOnTheLastIterationOfTheSolvePhase) {
    Case c = solve_phase();
    const Solved probe = solve(c);
    bool found = false;
    for (std::size_t k = 1; k < probe.events.size() && !found; ++k) {
        const Index before = probe.events[k - 1].iteration;
        if (probe.events[k].iteration < before + 2)
            continue;
        c.options.common.max_iterations = before + 2;
        const Solved run = solve(c);
        ASSERT_EQ(run.result.status, SolveStatus::kIterationLimit);
        ASSERT_EQ(run.events.back().iteration, before);
        if (run.result.g.size() == 0)
            continue;
        found = true;
        expect_one_point(*c.nlp, run.result, /*has_objective=*/false);
    }
    EXPECT_TRUE(found);
}

// The control: the same problems and options with the watchdog off, at an early limit and at the
// default one. The kSolve phase is only stopped early; it would end inside restoration.
TEST(IpmWatchdogReturnedPoint, WatchdogOffDescribesTheReturnedPoint) {
    const Index no_limit = IpmOptions{}.common.max_iterations;
    const std::vector<std::pair<Case, Index>> runs = {
        {active_row(), 5},        {active_row(), no_limit},
        {best_iterate_case(), 5}, {best_iterate_case(), no_limit},
        {large_constant(), 5},    {large_constant(), no_limit},
        {solve_phase(), 5}};
    for (std::size_t i = 0; i < runs.size(); ++i) {
        SCOPED_TRACE(i);
        Case c = runs[i].first;
        c.options.advanced.watchdog = false;
        c.options.common.max_iterations = runs[i].second;
        const Solved run = solve(c);
        EXPECT_EQ(run.result.counters.watchdog_activations, 0);
        EXPECT_EQ(run.result.status, runs[i].second == no_limit ? SolveStatus::kOptimal
                                                                : SolveStatus::kIterationLimit);
        const bool has_objective = c.options.phases != solve_phase().options.phases;
        expect_one_point(*c.nlp, run.result, has_objective);
        if (has_objective && run.result.best_iterate.has_value())
            expect_one_point(*c.nlp, *run.result.best_iterate);
    }
}

} // namespace
