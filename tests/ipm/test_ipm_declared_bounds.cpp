// A converged label holds at the DECLARED variable bounds.
//
// The solver moves every finite bound outward (bound_relax_factor) before the barrier sees it, by a
// distance that grows with the bound. The point it converges to can lie outside the declared bound
// by that distance, and the constraint rows' residuals do not show it. kOptimal therefore also
// needs the declared bounds within feasibility_tol, kAcceptable within the acceptable inequality
// tolerance, and the best iterate is ordered by the same violation.
//
// Violations are computed here from the problem's own numbers.

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/detail/model/nlp_adapter.h>
#include <hven/detail/model/non_linear_program.h>
#include <hven/detail/model/problem_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>

#include "support/mkl_threading.h"

namespace {

using hven::ConstVecRef;
using hven::IndexVecRef;
using hven::IpmFixedVariableTreatment;
using hven::IpmOptions;
using hven::IpmResult;
using hven::kInfinity;
using hven::ReturnBest;
using hven::SolveStatus;
using hven::VecRef;
using Vec = Eigen::VectorXd;

// min (y - 3)^2 + 10 y,  x - y = b,  b <= x <= upper.  Solution y = 0, f = 9 for upper > b; every
// unit x goes below b costs the objective about 4.
class ShiftedBound final : public hven::Nlp {
  public:
    explicit ShiftedBound(double b, double upper = kInfinity) : b_(b), upper_(upper) {}
    hven::NlpDimensions dimensions() const override {
        hven::NlpDimensions d;
        d.n = 2;
        d.m = 1;
        d.jacobian_nonzeros = 2;
        d.hessian_nonzeros = 1;
        return d;
    }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl << b_, -kInfinity;
        xu << upper_, kInfinity;
        gl[0] = gu[0] = b_;
    }
    double eval_f(ConstVecRef x) const override {
        return (x[1] - 3.0) * (x[1] - 3.0) + 10.0 * x[1];
    }
    void eval_grad_f(ConstVecRef x, VecRef g) const override {
        g << 0.0, 2.0 * (x[1] - 3.0) + 10.0;
    }
    void eval_g(ConstVecRef x, VecRef g) const override { g[0] = x[0] - x[1]; }
    void jacobian_structure(IndexVecRef rows, IndexVecRef cols) const override {
        rows << 0, 0;
        cols << 0, 1;
    }
    void eval_jacobian(ConstVecRef, VecRef values) const override { values << 1.0, -1.0; }
    void hessian_structure(IndexVecRef rows, IndexVecRef cols) const override {
        rows[0] = cols[0] = 1;
    }
    void eval_hessian(ConstVecRef, double s, ConstVecRef, VecRef values) const override {
        values[0] = 2.0 * s;
    }
    double violation(const Vec &x) const { return std::max({0.0, b_ - x[0], x[0] - upper_}); }
    Vec start() const { return (Vec(2) << b_ + 5.0, 5.0).finished(); }

  private:
    double b_, upper_;
};

// min x,  x >= b,  and with a row x <= row_upper.
class LinearInOne final : public hven::Nlp {
  public:
    explicit LinearInOne(double b, double row_upper = kInfinity) : b_(b), row_upper_(row_upper) {}
    hven::NlpDimensions dimensions() const override {
        hven::NlpDimensions d;
        d.n = 1;
        d.m = 1;
        d.jacobian_nonzeros = 1;
        d.hessian_nonzeros = 0;
        return d;
    }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl[0] = b_;
        xu[0] = kInfinity;
        gl[0] = -kInfinity;
        gu[0] = row_upper_;
    }
    double eval_f(ConstVecRef x) const override { return x[0]; }
    void eval_grad_f(ConstVecRef, VecRef g) const override { g[0] = 1.0; }
    void eval_g(ConstVecRef x, VecRef g) const override { g[0] = x[0]; }
    void jacobian_structure(IndexVecRef rows, IndexVecRef cols) const override {
        rows[0] = cols[0] = 0;
    }
    void eval_jacobian(ConstVecRef, VecRef values) const override { values[0] = 1.0; }
    void hessian_structure(IndexVecRef, IndexVecRef) const override {}
    void eval_hessian(ConstVecRef, double, ConstVecRef, VecRef) const override {}
    double violation(const Vec &x) const { return std::max(0.0, b_ - x[0]); }
    Vec start() const { return Vec::Constant(1, b_ + 3.0); }

  private:
    double b_, row_upper_;
};

// min y - x,  x <= b,  y fixed at 2. The fixed variable comes first: once it is eliminated, the
// solver's own index of x is not the declared one. Solution x = b.
class FixedThenUpper final : public hven::Nlp {
  public:
    explicit FixedThenUpper(double b) : b_(b) {}
    hven::NlpDimensions dimensions() const override {
        hven::NlpDimensions d;
        d.n = 2;
        return d;
    }
    void bounds(VecRef xl, VecRef xu, VecRef, VecRef) const override {
        xl << 2.0, -kInfinity;
        xu << 2.0, b_;
    }
    double eval_f(ConstVecRef x) const override { return x[0] - x[1]; }
    void eval_grad_f(ConstVecRef, VecRef g) const override { g << 1.0, -1.0; }
    void eval_g(ConstVecRef, VecRef) const override {}
    void jacobian_structure(IndexVecRef, IndexVecRef) const override {}
    void eval_jacobian(ConstVecRef, VecRef) const override {}
    void hessian_structure(IndexVecRef, IndexVecRef) const override {}
    void eval_hessian(ConstVecRef, double, ConstVecRef, VecRef) const override {}
    double violation(const Vec &x) const {
        return std::max({0.0, std::abs(x[0] - 2.0), x[1] - b_});
    }
    Vec start() const { return (Vec(2) << 2.0, b_ - 3.0).finished(); }

  private:
    double b_;
};

// The violation a label allows; infinity for a status that claims nothing.
double allowed(SolveStatus status, const IpmOptions &o) {
    if (status == SolveStatus::kOptimal)
        return o.common.feasibility_tol;
    if (status == SolveStatus::kAcceptable)
        return std::max(o.common.feasibility_tol, o.termination.acceptable_inequality_tol);
    return kInfinity;
}

template <class Model>
IpmResult solve(const std::shared_ptr<Model> &model, const IpmOptions &options) {
    hven::Problem problem(model);
    hven::IpmSolver solver(options);
    return solver.solve(problem, model->start());
}

// The configurations whose convergence and acceptable tests take different paths.
std::vector<std::pair<std::string, IpmOptions>> configurations() {
    std::vector<std::pair<std::string, IpmOptions>> all;
    IpmOptions base;
    base.common.max_iterations = 60;
    all.emplace_back("default", base);
    IpmOptions best = base;
    best.common.return_best = ReturnBest::kOnAnyNonOptimal;
    all.emplace_back("return_best", best);
    IpmOptions scaled = base;
    scaled.experimental.set("ipm.gradient_scaling", "true");
    all.emplace_back("gradient_scaling", scaled);
    IpmOptions objective = base;
    objective.objective_scale = 0.1;
    all.emplace_back("objective_scale", objective);
    IpmOptions wide = base;
    wide.bound_relax_factor = 1e-2;
    all.emplace_back("wide_relaxation", wide);
    IpmOptions two_phase = base;
    two_phase.phases = {hven::IpmPhase::kSolve, hven::IpmPhase::kOptimize};
    all.emplace_back("solve_then_optimize", two_phase);
    return all;
}

} // namespace

TEST(IpmDeclaredBounds, AConvergedLabelHoldsAtTheDeclaredBounds) {
    int converged = 0;
    for (const auto &[name, options] : configurations()) {
        for (const double b : {1.0, 1e2, 1e3, 1e4, 1e5, 1e6, 1e8, 1e10}) {
            SCOPED_TRACE(name + " b = " + std::to_string(b));
            const auto active = std::make_shared<ShiftedBound>(b);
            const IpmResult r = solve(active, options);
            EXPECT_LE(active->violation(r.x), allowed(r.status, options)) << r.message;
            converged += r.status == SolveStatus::kOptimal ? 1 : 0;
            const auto linear = std::make_shared<LinearInOne>(b);
            const IpmResult s = solve(linear, options);
            EXPECT_LE(linear->violation(s.x), allowed(s.status, options)) << s.message;
            const auto upper = std::make_shared<FixedThenUpper>(b);
            const IpmResult u = solve(upper, options);
            EXPECT_LE(upper->violation(u.x), allowed(u.status, options)) << u.message;
        }
    }
    EXPECT_GT(converged, 0) << "vacuous: nothing converged";
}

TEST(IpmDeclaredBounds, AFixedVariableStaysAtItsValueUnderEveryTreatment) {
    for (const auto treatment :
         {IpmFixedVariableTreatment::kMakeParameter, IpmFixedVariableTreatment::kMakeConstraint,
          IpmFixedVariableTreatment::kRelaxBounds}) {
        for (const double b : {1.0, 1e4, 1e6, 1e8}) {
            SCOPED_TRACE(std::to_string(static_cast<int>(treatment)) + " b = " + std::to_string(b));
            IpmOptions options;
            options.common.max_iterations = 60;
            options.fixed_variable_treatment = treatment;
            const auto model = std::make_shared<ShiftedBound>(b, b);
            const IpmResult r = solve(model, options);
            EXPECT_LE(model->violation(r.x), allowed(r.status, options)) << r.message;
            if (treatment != IpmFixedVariableTreatment::kRelaxBounds || b == 1.0)
                EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        }
    }
}

TEST(IpmDeclaredBounds, AnInfeasibleProblemIsNotOptimalForItsLargeBound) {
    // x >= 1e8 and x <= 1e8 - 0.5: the default relaxation moves the bound by 1.
    const auto model = std::make_shared<LinearInOne>(1e8, 1e8 - 0.5);
    const IpmResult r = solve(model, IpmOptions{});
    EXPECT_NE(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_NE(r.status, SolveStatus::kAcceptable) << r.message;
}

// The rule by itself, whatever the solver does to a bound before the barrier: a declared bound of
// the program moves inward by `gap` once the solver has recorded its own bounds, so the solver
// converges to a point `gap` outside the declared one.
IpmResult solve_with_moved_declaration(bool upper, double gap, const IpmOptions &options) {
    std::shared_ptr<hven::detail::NonLinearProgram> program;
    Vec x0;
    if (upper) {
        const auto model = std::make_shared<FixedThenUpper>(5.0);
        program = hven::detail::make_nlp_program(model);
        x0 = model->start();
    } else {
        const auto model = std::make_shared<ShiftedBound>(5.0);
        program = hven::detail::make_nlp_program(model);
        x0 = model->start();
    }
    hven::IpmSolver solver(options);
    solver.set_iteration_callback([&](const hven::IterationEvent &) {
        if (upper)
            program->x_upper_[1] = 5.0 - gap;
        else
            program->x_lower_[0] = 5.0 + gap;
        return hven::CallbackAction::kContinue;
    });
    return solver.solve(hven::detail::problem_ref(*program), x0);
}

TEST(IpmDeclaredBounds, EachLabelHasItsOwnToleranceForTheDeclaredBounds) {
    IpmOptions options;
    options.common.max_iterations = 60;
    for (const bool upper : {false, true}) {
        SCOPED_TRACE(upper ? "upper bound after a fixed variable" : "lower bound");
        // Inside feasibility_tol (1e-6), between the two tolerances, and outside the acceptable
        // one (1e-4).
        EXPECT_EQ(solve_with_moved_declaration(upper, 5e-7, options).status, SolveStatus::kOptimal);
        const IpmResult between = solve_with_moved_declaration(upper, 5e-5, options);
        EXPECT_EQ(between.status, SolveStatus::kAcceptable) << between.message;
        const IpmResult outside = solve_with_moved_declaration(upper, 2e-4, options);
        EXPECT_NE(outside.status, SolveStatus::kOptimal) << outside.message;
        EXPECT_NE(outside.status, SolveStatus::kAcceptable) << outside.message;
        // The rows alone are within every tolerance; the message says what is not.
        EXPECT_LT(outside.convergence.feasibility, options.common.feasibility_tol);
        EXPECT_NE(outside.message.find("violates a declared variable bound by 0.0002"),
                  std::string::npos)
            << outside.message;
    }
    // The other measures meet the acceptable tolerances alone.
    options.common.optimality_tol = 1e-15;
    options.termination.acceptable_stationarity_tol = 1e-4;
    options.termination.acceptable_complementarity_tol = 1e-4;
    const IpmResult loose = solve_with_moved_declaration(false, 2e-4, options);
    EXPECT_NE(loose.status, SolveStatus::kAcceptable) << loose.message;
    EXPECT_NE(loose.message.find("above the acceptable tolerance"), std::string::npos)
        << loose.message;
}

// With an objective factor other than 1 an optimal point also violates no declared bound by more
// than 1e-4, whatever feasibility_tol says; with the factor 1 the tolerance decides alone.
// THE PREMISE IS BUILT IN: a complementarity under 1e-6 with the multiplier of the active bound, 1
// or more (times the factor), leaves the point within 2e-6 of the solver's bound, on any path, and
// so more than 1e-4 outside the declared one, which is 2e-4 further in.
TEST(IpmDeclaredBounds, TheFixedBoundInTheCallersUnitsHoldsForTheDeclaredBoundsToo) {
    IpmOptions options;
    options.common.max_iterations = 60;
    options.common.feasibility_tol = 0.1;
    for (const bool upper : {false, true}) {
        SCOPED_TRACE(upper ? "upper bound after a fixed variable" : "lower bound");
        options.objective_scale = 1.0;
        const IpmResult plain = solve_with_moved_declaration(upper, 2e-4, options);
        ASSERT_EQ(plain.status, SolveStatus::kOptimal) << plain.message;
        ASSERT_GT(upper ? plain.x[1] - (5.0 - 2e-4) : 5.0 + 2e-4 - plain.x[0], 1e-4)
            << "PREMISE: the optimal point is inside the fixed bound already";
        options.objective_scale = 0.5;
        const IpmResult scaled = solve_with_moved_declaration(upper, 2e-4, options);
        EXPECT_NE(scaled.status, SolveStatus::kOptimal) << scaled.message;
        EXPECT_NE(scaled.message.find("in the caller's units the violation of a declared variable "
                                      "bound is "),
                  std::string::npos)
            << scaled.message;
    }
}

// The message names the tests that refused a point whose scaled measures meet the tolerances, and
// no other: the declared bound, a measure in the caller's units, or both. Two problems, three
// factors, and every length of each solve; the message is checked against the result's own numbers
// at each, and each of the three cases must occur. While the barrier parameter falls from the
// factor to 1e-4 times the factor, the caller's complementarity is above its bound and the scaled
// one below its tolerance, with the point next to the solver's bound, 0.2 outside the declared one.
TEST(IpmDeclaredBounds, TheMessageNamesTheTestsThatRefusedThePoint) {
    int bound_alone = 0, units_alone = 0, both = 0;
    for (const bool upper : {false, true}) {
        for (const double factor : {1.0, 1e-5, 1e-7}) {
            for (const double gap : {0.0, 0.2}) {
                for (int limit = 2; limit <= 40; ++limit) {
                    IpmOptions options;
                    options.common.return_best = ReturnBest::kNever;
                    options.common.max_iterations = limit;
                    options.objective_scale = factor;
                    const IpmResult r = solve_with_moved_declaration(upper, gap, options);
                    if (r.status == SolveStatus::kOptimal || !r.x.allFinite() ||
                        !(r.convergence.stationarity < options.common.optimality_tol &&
                          r.convergence.complementarity < options.common.optimality_tol &&
                          r.convergence.feasibility < options.common.feasibility_tol)) {
                        continue;
                    }
                    const double outside = upper ? r.x[1] - (5.0 - gap) : 5.0 + gap - r.x[0];
                    const bool bound = outside >= options.common.feasibility_tol;
                    const bool units =
                        factor != 1.0 && (r.convergence.stationarity / factor > 1.0 ||
                                          r.convergence.complementarity / factor > 1e-4);
                    SCOPED_TRACE(::testing::Message()
                                 << (upper ? "upper" : "lower") << " bound, factor " << factor
                                 << ", gap " << gap << ", limit " << limit << ": " << r.message);
                    const auto says = [&](const char *text) {
                        return r.message.find(text) != std::string::npos;
                    };
                    EXPECT_EQ(says("violates a declared variable bound"), bound);
                    EXPECT_EQ(says("in the caller's units"), units);
                    EXPECT_EQ(says("and meets the other tolerances"), bound && !units);
                    bound_alone += bound && !units;
                    units_alone += units && !bound;
                    both += bound && units;
                }
            }
        }
    }
    EXPECT_GT(bound_alone, 0) << "PREMISE: no solve was refused by the declared bound alone";
    EXPECT_GT(units_alone, 0) << "PREMISE: no solve was refused by the caller's units alone";
    EXPECT_GT(both, 0) << "PREMISE: no solve was refused by both";
}

// After a feasibility phase the same clause does not suggest that optimality was tested. The
// declared bound is moved far past any point the phase can end at.
TEST(IpmDeclaredBounds, TheMessageOfAFeasibilityPhaseDoesNotSpeakOfOptimality) {
    IpmOptions options;
    options.common.max_iterations = 60;
    options.phases = {hven::IpmPhase::kSolve};
    const IpmResult r = solve_with_moved_declaration(false, 1e3, options);
    ASSERT_NE(r.status, SolveStatus::kOptimal) << r.message;
    ASSERT_NE(r.status, SolveStatus::kAcceptable) << r.message;
    ASSERT_GT(5.0 + 1e3 - r.x[0], 1.0) << "PREMISE: the point meets the moved bound";
    ASSERT_TRUE(r.convergence.feasibility < options.common.feasibility_tol &&
                r.convergence.complementarity < options.common.optimality_tol)
        << "PREMISE: the phase's other measures do not meet their tolerances: " << r.message;
    EXPECT_NE(r.message.find("violates a declared variable bound by"), std::string::npos)
        << r.message;
    EXPECT_NE(r.message.find("and meets the feasibility phase's other tolerances"),
              std::string::npos)
        << r.message;
}

TEST(IpmDeclaredBounds, TheBestIterateIsOrderedByTheDeclaredBoundsToo) {
    // min x, x >= 1e8: the rows are free, so the rows' residuals tie every iterate and the lowest
    // objective is the point farthest outside the bound.
    const auto model = std::make_shared<LinearInOne>(1e8);
    IpmOptions options;
    options.common.max_iterations = 7;
    options.common.return_best = ReturnBest::kOnAnyNonOptimal;
    hven::Problem problem(model);
    hven::IpmSolver solver(options);
    double least = kInfinity;
    solver.set_iteration_callback([&](const hven::IterationEvent &e) {
        least = std::min(least, e.feasibility);
        return hven::CallbackAction::kContinue;
    });
    const IpmResult r = solver.solve(problem, model->start());
    ASSERT_NE(r.status, SolveStatus::kOptimal) << "the limit does not bind";
    ASSERT_TRUE(r.returned_best_iterate);
    EXPECT_LE(model->violation(r.x), std::max(least, options.common.feasibility_tol));
}

// ---- the cap on the move ----------------------------------------------------

namespace {

// The bounds the barrier sees for b <= x <= upper after one iteration under @p options.
hven::detail::BoundSet moved_bounds(double b, double upper, IpmOptions options) {
    options.common.max_iterations = 1;
    const auto model = std::make_shared<ShiftedBound>(b, upper);
    const auto program = hven::detail::make_nlp_program(model);
    hven::IpmSolver solver(options);
    solver.solve(hven::detail::problem_ref(*program), model->start());
    return program->variable_bound_set();
}

} // namespace

TEST(IpmBoundRelaxation, TheMoveIsCappedAndLeavesTheDeclaredBoundStrictlyInside) {
    for (const double factor : {1e-8, 1e-2}) {
        for (const double tolerance : {1e-6, 1e-3, 1e-9}) {
            for (const double magnitude : {0.3, 1.0, 50.0, 1e3, 1e6, 1e8, 1e10, 1e12, 1e15}) {
                for (const double b : {magnitude, -magnitude}) {
                    SCOPED_TRACE("factor " + std::to_string(factor) + " tolerance " +
                                 std::to_string(tolerance) + " b " + std::to_string(b));
                    IpmOptions options;
                    options.bound_relax_factor = factor;
                    options.common.feasibility_tol = tolerance;
                    const double cap = std::min(1e-4, options.common.feasibility_tol);
                    const double shift = factor * std::max(1.0, magnitude);
                    const double upper = b + std::max(1.0, magnitude);
                    const auto set = moved_bounds(b, upper, options);
                    ASSERT_EQ(set.lower_val_.size(), 1);
                    ASSERT_EQ(set.upper_val_.size(), 1);
                    const double down = b - set.lower_val_[0];
                    const double up = set.upper_val_[0] - upper;
                    EXPECT_GT(down, 0.0);
                    EXPECT_GT(up, 0.0);
                    // At most the cap, unless one unit in the last place is more than that.
                    EXPECT_LE(down, std::max(cap, b - std::nextafter(b, -kInfinity)));
                    EXPECT_LE(up, std::max(cap, std::nextafter(upper, kInfinity) - upper));
                    if (shift < cap)
                        EXPECT_EQ(set.lower_val_[0], b - shift) << "the uncapped move";
                }
            }
        }
    }
    IpmOptions verbatim;
    verbatim.bound_relax_factor = 0.0;
    EXPECT_EQ(moved_bounds(1e8, kInfinity, verbatim).lower_val_[0], 1e8);
}

TEST(IpmBoundRelaxation, EqualOrNearlyEqualLargeBoundsKeepAnInterior) {
    for (const double b : {1e8, 1e10, 1e12, 1e15}) {
        double upper = b;
        for (int ulps = 0; ulps < 3; ++ulps, upper = std::nextafter(upper, kInfinity)) {
            SCOPED_TRACE("b " + std::to_string(b) + " ulps " + std::to_string(ulps));
            IpmOptions options;
            options.fixed_variable_treatment = IpmFixedVariableTreatment::kRelaxBounds;
            const auto set = moved_bounds(b, upper, options);
            ASSERT_EQ(set.lower_val_.size(), 1);
            EXPECT_LT(set.lower_val_[0], b);
            EXPECT_GT(set.upper_val_[0], upper);
            // The start keeps strictly inside that interior, however few numbers it holds.
            // From outside either bound, so that each side of the box is the one that holds.
            const auto model = std::make_shared<ShiftedBound>(b, upper);
            for (const double x0 : {b - 10.0, upper + 10.0}) {
                hven::IpmSolver solver(options);
                hven::Problem problem(model);
                const IpmResult r = solver.solve(problem, (Vec(2) << x0, x0 - b).finished());
                EXPECT_NE(r.status, SolveStatus::kNumericalError) << x0 - b << ' ' << r.message;
            }
        }
    }
}

TEST(IpmBoundRelaxation, TheCapHoldsForAFixedVariableToo) {
    IpmOptions options;
    options.fixed_variable_treatment = IpmFixedVariableTreatment::kRelaxBounds;
    for (const double tolerance : {1e-6, 1e-8}) {
        options.common.feasibility_tol = tolerance;
        for (const double b : {1e3, -1e6, 1e8, -1e10}) {
            SCOPED_TRACE("tolerance " + std::to_string(tolerance) + " b " + std::to_string(b));
            const auto set = moved_bounds(b, b, options);
            ASSERT_EQ(set.lower_val_.size(), 1);
            ASSERT_EQ(set.upper_val_.size(), 1);
            EXPECT_LE(b - set.lower_val_[0],
                      std::max(tolerance, b - std::nextafter(b, -kInfinity)));
            EXPECT_LE(set.upper_val_[0] - b, std::max(tolerance, std::nextafter(b, kInfinity) - b));
        }
    }
}

TEST(IpmBoundRelaxation, LargeActiveBoundsConvergeToTheDeclaredSolution) {
    for (const double b : {1.0, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8}) {
        SCOPED_TRACE("b = " + std::to_string(b));
        const auto model = std::make_shared<ShiftedBound>(b);
        const IpmResult r = solve(model, IpmOptions{});
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_NEAR(r.f, 9.0, 1e-5);
        EXPECT_LE(r.feasibility, 1e-6);
    }
    const auto infeasible = std::make_shared<LinearInOne>(1e8, 1e8 - 0.5);
    EXPECT_EQ(solve(infeasible, IpmOptions{}).status, SolveStatus::kInfeasible);
}

TEST(IpmBoundRelaxation, ATightFeasibilityToleranceStaysAttainable) {
    // min x, x >= 1: the uncapped move is 1e-8, more than the tolerance.
    IpmOptions options;
    options.common.feasibility_tol = 1e-9;
    const auto model = std::make_shared<LinearInOne>(1.0);
    const IpmResult r = solve(model, options);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_LE(model->violation(r.x), 1e-9);
}

TEST(IpmBoundRelaxation, AnotherFeasibilityToleranceMovesTheBoundsWithoutAnotherAnalysis) {
    // A fixed variable under the default treatment: re-classifying would lay the system again.
    class FixedAndBounded final : public hven::Nlp {
      public:
        hven::NlpDimensions dimensions() const override {
            hven::NlpDimensions d;
            d.n = 2;
            d.hessian_nonzeros = 1;
            return d;
        }
        void bounds(VecRef xl, VecRef xu, VecRef, VecRef) const override {
            xl << 1e6, 2.0;
            xu << kInfinity, 2.0;
        }
        double eval_f(ConstVecRef x) const override { return x[0] - 1e6 + x[1]; }
        void eval_grad_f(ConstVecRef, VecRef g) const override { g << 1.0, 1.0; }
        void eval_g(ConstVecRef, VecRef) const override {}
        void jacobian_structure(IndexVecRef, IndexVecRef) const override {}
        void eval_jacobian(ConstVecRef, VecRef) const override {}
        void hessian_structure(IndexVecRef rows, IndexVecRef cols) const override {
            rows[0] = cols[0] = 0;
        }
        void eval_hessian(ConstVecRef, double, ConstVecRef, VecRef v) const override { v[0] = 0; }
    };
    const auto program = hven::detail::make_nlp_program(std::make_shared<FixedAndBounded>());
    const Vec x0 = (Vec(2) << 1e6 + 1.0, 2.0).finished();
    hven::IpmSolver solver;
    const IpmResult first = solver.solve(hven::detail::problem_ref(*program), x0);
    EXPECT_EQ(first.status, SolveStatus::kOptimal) << first.message;
    const double loose = 1e6 - program->variable_bound_set().lower_val_[0];
    IpmOptions tight = solver.options();
    tight.common.feasibility_tol = 1e-8;
    solver.set_options(tight);
    const IpmResult second = solver.solve(hven::detail::problem_ref(*program), x0);
    const double close = 1e6 - program->variable_bound_set().lower_val_[0];
    EXPECT_LE(loose, 1e-6);
    EXPECT_GT(loose, 5e-7);
    EXPECT_LE(close, 1e-8);
    EXPECT_GT(close, 0.0);
    EXPECT_EQ(second.kkt_analyses_total, first.kkt_analyses_total);
    EXPECT_LE(1e6 - second.x[0], allowed(second.status, tight));
}

TEST(IpmSetOptions, DensePolicySwitchesTheFactorizationArmOnTheNextSolve) {
    const auto model = std::make_shared<ShiftedBound>(1.0);
    const auto program = hven::detail::make_nlp_program(model);
    const Vec x0 = model->start();
    IpmOptions options;
    options.common.verbosity = hven::Verbosity::kSilent;
    options.common.threads = 1;
    options.linear.dense_policy = hven::linear::DensePolicy::kNever;
    hven::IpmSolver solver(options);
    const IpmResult sparse = solver.solve(hven::detail::problem_ref(*program), x0);
    ASSERT_EQ(sparse.status, SolveStatus::kOptimal) << sparse.message;
    ASSERT_GT(sparse.counters.factorizations, 0);
    ASSERT_EQ(sparse.counters.dense_factorizations, 0);
    ASSERT_TRUE(solver.kkt_pattern_is_analyzed(hven::detail::problem_ref(*program)));

    options = solver.options();
    options.linear.dense_policy = hven::linear::DensePolicy::kAlways;
    solver.set_options(options);
    const IpmResult dense = solver.solve(hven::detail::problem_ref(*program), x0);
    ASSERT_EQ(dense.status, SolveStatus::kOptimal) << dense.message;
    EXPECT_GT(dense.counters.dense_factorizations, 0);

    options.linear.dense_policy = hven::linear::DensePolicy::kAuto;
    solver.set_options(options);
    EXPECT_FALSE(solver.kkt_pattern_is_analyzed(hven::detail::problem_ref(*program)));
    const IpmResult automatic = solver.solve(hven::detail::problem_ref(*program), x0);
    ASSERT_EQ(automatic.status, SolveStatus::kOptimal) << automatic.message;
    EXPECT_EQ(automatic.counters.symbolic_analyses, 1);
    EXPECT_EQ(automatic.counters.dense_factorizations, dense.counters.dense_factorizations);
    EXPECT_EQ(automatic.x, dense.x);
}

#ifndef USE_ACCELERATE_SPARSE
TEST(IpmSetOptions, EveryChangedThreadCountIsANewAnalysisReproducibleOrNot) {
    HVEN_SKIP_IF_MKL_SEQUENTIAL();
    for (const bool reproducible : {false, true}) {
        SCOPED_TRACE(reproducible);
        const auto model = std::make_shared<ShiftedBound>(1.0);
        const auto program = hven::detail::make_nlp_program(model);
        IpmOptions options;
        options.common.verbosity = hven::Verbosity::kSilent;
        options.common.threads = 1;
        options.linear.dense_policy = hven::linear::DensePolicy::kNever;
        options.linear.conditional_reproducibility = reproducible;
        hven::IpmSolver solver(options);
        const IpmResult result = solver.solve(hven::detail::problem_ref(*program), model->start());
        ASSERT_EQ(result.status, SolveStatus::kOptimal) << result.message;
        ASSERT_TRUE(solver.kkt_pattern_is_analyzed(hven::detail::problem_ref(*program)));

        options = solver.options();
        options.common.threads = 2;
        solver.set_options(options);
        // Asked before any backend call at the new count: the solver keeps its transcription, and
        // the factor, which compares the counts, analyzes again in the next solve.
        EXPECT_TRUE(solver.kkt_pattern_is_analyzed(hven::detail::problem_ref(*program)));
        const IpmResult second = solver.solve(hven::detail::problem_ref(*program), model->start());
        ASSERT_EQ(second.status, SolveStatus::kOptimal) << second.message;
        EXPECT_EQ(second.counters.symbolic_analyses, 1);
    }
}
#endif
