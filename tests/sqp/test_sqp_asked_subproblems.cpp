// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_sqp_asked_subproblems.cpp -- a main QP that comes up again with no step judged since is
// solved once more with nothing kept from earlier QPs, and the next repeat ends the solve. A step
// within the no-motion tolerance is committed without a judgement; most models here answer with a
// curvature so large that every step is one. Solved with the default QP engine and with the
// active-set kernel.

#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/asked_subproblems.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/sqp/sqp_solver_types.h>

using namespace hven;
using hven::detail::NlpModel;
using hven::detail::QpProblem;

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

// One free variable, no rows: the gradient is a function of x, the reported curvature a constant.
// The objective is read only where a step is judged: a test with such steps gives it.
class OneVariable final : public NlpModel {
  public:
    OneVariable(
        double x0, double h, std::function<double(double)> grad,
        std::function<double(double)> f = [](double) { return 0.0; })
        : x0_(x0), h_(h), grad_(std::move(grad)), f_(std::move(f)) {}

    Index n() const override { return 1; }
    Index me() const override { return 0; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return f_(x(0)); }
    Vec eval_grad(const Vec &x) const override { return Vec::Constant(1, grad_(x(0))); }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double s, const Vec &, const Vec &) const override {
        SpMatRM h(1, 1);
        h.insert(0, 0) = s * h_;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 1); }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 1); }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return Vec::Constant(1, x0_); }

  private:
    double x0_, h_;
    std::function<double(double)> grad_, f_;
    Vec lo_ = Vec::Constant(1, -kInf);
    Vec up_ = Vec::Constant(1, kInf);
};

SqpOptions quiet() {
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    o.common.max_iterations = 60;
    return o;
}

Index counter(const SqpResult &r, const char *name) {
    return r.counters.diagnostics.experimental.get(name);
}
bool wrote(const SqpResult &r, const char *name) {
    return r.counters.diagnostics.experimental.written(name);
}

// The parameter: the active-set kernel in place of the default QP engine.
class SqpAskedSubproblems : public ::testing::TestWithParam<bool> {
  protected:
    SqpResult solve(const NlpModel &m, const SqpOptions &o = quiet()) const {
        SqpSolver s(o);
        detail::SqpSolverAccess::impl(s).use_active_set_kernel(GetParam());
        return s.solve(detail::problem_ref(m), m.start_point());
    }
};

INSTANTIATE_TEST_SUITE_P(Engines, SqpAskedSubproblems, ::testing::Bool(),
                         [](const ::testing::TestParamInfo<bool> &i) {
                             return std::string(i.param ? "Kernel" : "Walk");
                         });

// p = -1e-3/1e15 leaves x = 1 unchanged. The first QP is asked without a warm start, the second
// with one, the third is the second again: solved once more with nothing kept, and the
// end comes at the fourth. Without the rule: the iteration limit.
TEST_P(SqpAskedSubproblems, AStepThatLeavesXEnds) {
    const OneVariable m(1.0, 1e15, [](double) { return 1e-3; });
    const SqpResult r = solve(m);
    EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
    EXPECT_EQ(r.counters.major_iters, 3);
    EXPECT_EQ(r.x(0), 1.0);
    EXPECT_EQ(counter(r, "sqp.repeated_qp_ends"), 1);
    EXPECT_EQ(counter(r, "sqp.unjudged_qp_list_peak"), 2);
    if (!GetParam()) {
        // The default engine factorizes for the first QP, keeps that for the second and makes a new
        // one for the third. (The kernel has nothing to factorize without a row.)
        EXPECT_EQ(r.counters.factorizations, 2);
    }
}

// The steps are -2^-53 and +2^-53: x goes between 1 and the double below it. The fourth QP is the
// second again and is solved once more, the fifth is the third again: the end. Without the rule, or
// comparing with the last QP alone: the iteration limit.
TEST_P(SqpAskedSubproblems, ACycleInTheLastBitsEnds) {
    const OneVariable m(1.0, std::ldexp(1.0, 43), [](double x) {
        return x >= 1.0 ? std::ldexp(1.0, -10) : -std::ldexp(1.0, -10);
    });
    const SqpResult r = solve(m);
    EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
    EXPECT_EQ(r.counters.major_iters, 4);
    EXPECT_EQ(counter(r, "sqp.unjudged_qp_list_peak"), 3);
}

// A solve whose every step is judged writes neither counter. min (x - 1/2)^2 from 0: one step.
TEST_P(SqpAskedSubproblems, ASolveOfJudgedStepsWritesNeitherCounter) {
    const OneVariable m(
        0.0, 2.0, [](double x) { return 2.0 * (x - 0.5); },
        [](double x) { return (x - 0.5) * (x - 0.5); });
    const SqpResult r = solve(m);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_GE(r.counters.steps_accepted, 1);
    EXPECT_FALSE(wrote(r, "sqp.repeated_qp_ends"));
    EXPECT_FALSE(wrote(r, "sqp.unjudged_qp_list_peak"));
}

// The test comes before the rule: a point that passes is optimal however often it was asked.
TEST_P(SqpAskedSubproblems, APassingPointIsOptimalNotStalled) {
    const OneVariable m(1.0, 1e15, [](double) { return 1e-7; });
    const SqpResult r = solve(m);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.counters.major_iters, 0);
}

SqpOptions quasi_newton() {
    SqpOptions o = quiet();
    o.hessian_mode = SqpHessianMode::kLbfgsDamped;
    return o;
}

// The quasi-Newton model takes no pair from a step that leaves x, so its matrix stands too and the
// QP comes up again. With c = 2^17 the gradient is 2^23 at c + 1, 2^21 at c and 2^-18 at c - 1/3.
// Two steps are judged: the first is one trust radius long and gives the matrix the curvature
// 3 x 2^21, the second, 1/3, lies inside the radius. The next step is less than 2^-40, far below
// the spacing 2^-36 of the doubles there, and leaves x. Its QP comes up again, is solved once more
// with nothing kept, and comes up again: two judged steps and two that leave x. Without the rule:
// the iteration limit. For both forms of the matrix, the whole one and the window of pairs.
TEST_P(SqpAskedSubproblems, TheQuasiNewtonModeEndsToo) {
    const auto by_place = [](double at_start, double near_c, double beyond) {
        return [=](double x) {
            return x > 0x1p17 + 0.5 ? at_start : x > 0x1p17 - 0.125 ? near_c : beyond;
        };
    };
    const OneVariable m(0x1p17 + 1.0, 1.0, by_place(0x1p23, 0x1p21, 0x1p-18),
                        by_place(0x1p23, 0x1p18, 0.0));
    for (const Index full_memory : {Index(400), Index(0)}) {
        SqpOptions o = quasi_newton();
        o.advanced.max_lbfgs_full_memory_dimension = full_memory;
        const SqpResult r = solve(m, o);
        EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
        EXPECT_EQ(counter(r, "sqp.repeated_qp_ends"), 1);
        EXPECT_EQ(r.counters.major_iters, 4);
        EXPECT_NEAR(r.x(0), 0x1p17 - 1.0 / 3.0, 1e-3);
        EXPECT_EQ(r.counters.qn_updates, 2);
    }
}

// A step that is not judged but longer than 1e-12 does give the quasi-Newton model a pair. The
// points are 2 -> 1 (judged) -> 1 - 2^-32 -> 1 - 2^-33 -> 1: back at x = 1 with every input as
// before but the matrix, whose curvature is now 3 x 2^24 and was 2^24. That is another question:
// its step ends on a point of gradient 0. A comparison without the matrix ends stalled at 1.
TEST_P(SqpAskedSubproblems, TheSamePointUnderAnotherMatrixIsAsked) {
    const OneVariable m(
        2.0, 1.0,
        [](double x) {
            return x > 1.5              ? 0x1p24 + 0x1p-8
                   : x == 1.0           ? 0x1p-8
                   : x == 1.0 - 0x1p-32 ? -0x1p-8
                   : x == 1.0 - 0x1p-33 ? -0x1p-9
                                        : 0.0;
        },
        [](double x) { return x > 1.5 ? 0x1p24 : 0.0; });
    const SqpResult r = solve(m, quasi_newton());
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.counters.major_iters, 5);
    EXPECT_EQ(r.counters.qn_updates, 5);
    EXPECT_EQ(counter(r, "sqp.unjudged_qp_list_peak"), 4);
    EXPECT_NEAR(r.x(0), 1.0 - 0x1p-32 / 3.0, 0x1p-52);
}

// min -c x with the row x - x0 <= d, from x0 = 1e12: the model reports the curvature h, so the
// step is d, which leaves x as it is, and the QP's price of the row is c - h d, short of c by
// more than optimality_tol.
class ShortPriced final : public NlpModel {
  public:
    ShortPriced(double c, double h, double d) : c_(c), h_(h), d_(d) {}

    Index n() const override { return 1; }
    Index me() const override { return 0; }
    Index mi() const override { return 1; }
    double eval_f(const Vec &x) const override { return -c_ * (x(0) - kX0); }
    Vec eval_grad(const Vec &) const override { return Vec::Constant(1, -c_); }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override {
        const volatile double offset = x(0) - kX0;
        const volatile double gap = static_cast<double>(offset) - d_;
        return Vec::Constant(1, static_cast<double>(gap));
    }
    SpMatRM eval_hess(const Vec &, double s, const Vec &, const Vec &) const override {
        SpMatRM h(1, 1);
        h.insert(0, 0) = s * h_;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 1); }
    SpMatRM eval_jac_i(const Vec &) const override {
        SpMatRM a(1, 1);
        a.insert(0, 0) = 1.0;
        a.makeCompressed();
        return a;
    }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return Vec::Constant(1, kX0); }

    static constexpr double kX0 = 1e12;

  private:
    double c_, h_, d_;
    Vec lo_ = Vec::Constant(1, -kInf);
    Vec up_ = Vec::Constant(1, kInf);
};

// The solve's state after one major: what the QP answered at x.
SqpOptions one_major(SqpOptions o) {
    o.common.max_iterations = 1;
    return o;
}

// The QP's step c/h would pass the row by 9.5e-9, so both engines hold the row and price it, at
// 9.5e-3. The estimate reads the price c and the whole test passes. Without the estimate: stalled.
// Adopting without the new measurement cannot pass.
TEST_P(SqpAskedSubproblems, PricesEstimatedAgainEndOptimal) {
    const ShortPriced m(1e-2, 1e6, 5e-10);
    const SqpResult one = solve(m, one_major(quiet()));
    EXPECT_NEAR(one.lambda(0), 9.5e-3, 1e-6);
    const SqpResult r = solve(m);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.counters.major_iters, 1);
    EXPECT_EQ(r.x(0), ShortPriced::kX0);
    EXPECT_NEAR(r.lambda(0), 1e-2, 1e-9);
    EXPECT_EQ(counter(r, "sqp.standing_price_fits"), 1);
    EXPECT_EQ(counter(r, "sqp.standing_price_fit_adoptions"), 1);
    // One factorization, and it is counted.
    EXPECT_EQ(r.counters.factorizations, one.counters.factorizations + 1);
}

// The same with the row's price times its distance above the tolerance 3.2e-12 at the estimated
// price, 4e-3 x 9e-10, and below it at the QP's, 3.1e-3 x 9e-10: not adopted. Testing the
// stationarity alone would adopt it.
TEST_P(SqpAskedSubproblems, AnEstimateWithAFailingProductIsNotAdopted) {
    const ShortPriced m(4e-3, 1e6, 9e-10);
    SqpOptions o = quiet();
    o.common.optimality_tol = 3.2e-12;
    const SqpResult r = solve(m, o);
    EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
    EXPECT_EQ(counter(r, "sqp.standing_price_fits"), 1); // once at this x
    EXPECT_FALSE(wrote(r, "sqp.standing_price_fit_adoptions"));
}

// As ShortPriced with a second variable in the row, x0 - x1 <= d, that sits `room` under its upper
// bound, within feasibility_tol of it. Its gradient is c - h d, the price of the row at the QP's
// step d, so there the bound's price is 0; the steps are too short to move either variable. At the
// estimated price c the bound's price is -h d and its product with `room` is what fails.
class ShortPricedAtABound final : public NlpModel {
  public:
    explicit ShortPricedAtABound(double room) : up_((Vec(2) << kInf, kX1 + room).finished()) {}

    Index n() const override { return 2; }
    Index me() const override { return 0; }
    Index mi() const override { return 1; }
    double eval_f(const Vec &x) const override {
        return -kC * (x(0) - kX0) + (kC - kH * kD) * (x(1) - kX1);
    }
    Vec eval_grad(const Vec &) const override { return (Vec(2) << -kC, kC - kH * kD).finished(); }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override {
        const volatile double dx0 = x(0) - kX0;
        const volatile double dx1 = x(1) - kX1;
        const volatile double gap = static_cast<double>(dx0) - static_cast<double>(dx1) - kD;
        return Vec::Constant(1, static_cast<double>(gap));
    }
    SpMatRM eval_hess(const Vec &, double s, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = s * kH;
        h.insert(1, 1) = s * kH;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_jac_i(const Vec &) const override {
        SpMatRM a(1, 2);
        a.insert(0, 0) = 1.0;
        a.insert(0, 1) = -1.0;
        a.makeCompressed();
        return a;
    }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return (Vec(2) << kX0, kX1).finished(); }

    static constexpr double kX0 = 1e12, kX1 = 1e6, kC = 4e-3, kH = 1e6, kD = 5e-10;

  private:
    Vec lo_ = Vec::Constant(2, -kInf);
    Vec up_;
};

// With no room the product is 0 and the estimate is adopted. With room 4e-8 the estimate passes
// the stationarity and the row and fails the product 5e-4 x 4e-8: not adopted.
TEST_P(SqpAskedSubproblems, AnEstimateWithAFailingBoundProductIsNotAdopted) {
    SqpOptions o = quiet();
    o.common.optimality_tol = 1e-11;
    const SqpResult on = solve(ShortPricedAtABound(0.0), o);
    EXPECT_EQ(on.status, SolveStatus::kOptimal) << on.message;
    EXPECT_EQ(counter(on, "sqp.standing_price_fit_adoptions"), 1);
    const SqpResult off = solve(ShortPricedAtABound(4e-8), o);
    EXPECT_EQ(off.status, SolveStatus::kStalled) << off.message;
    EXPECT_EQ(counter(off, "sqp.standing_price_fits"), 1);
    EXPECT_FALSE(wrote(off, "sqp.standing_price_fit_adoptions"));
}

// At the ceiling of factorizations the solve ends on it: no estimate is made.
TEST_P(SqpAskedSubproblems, NoEstimateAtTheFactorizationCeiling) {
    const ShortPriced m(1e-2, 1e6, 5e-10);
    const Index used = solve(m, one_major(quiet())).counters.factorizations;
    ASSERT_GT(used, 0);
    SqpOptions o = quiet();
    o.common.max_factorizations = used;
    const SqpResult r = solve(m, o);
    EXPECT_EQ(r.status, SolveStatus::kWorkLimit) << r.message;
    EXPECT_FALSE(wrote(r, "sqp.standing_price_fits"));
}

// min 2.5e10 x^2 - 1.1e11 x: the computed gradient is at least 1.5e-5 at every double near 2.2,
// and rho = 2u x 5e10 x 2.2 = 2.4e-5 is above it.
TEST_P(SqpAskedSubproblems, TheStallNamesWhatCannotBeResolved) {
    const OneVariable m(2.2, 5e10, [](double x) { return 5e10 * x - 1.1e11; });
    const SqpResult r = solve(m);
    EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
    EXPECT_LE(r.counters.major_iters, 4);
    EXPECT_NE(r.message.find("the stationarity of variable 0 is"), std::string::npos) << r.message;
    EXPECT_NE(r.message.find("resolves about 2.44e-05"), std::string::npos) << r.message;
    EXPECT_NE(r.message.find("cannot be decided at this scale"), std::string::npos) << r.message;
}

// A residual far above what is resolved: the number is given and no such claim is made. The
// steps are -2^-40 and +2^-40, x goes between 1 and 1 - 2^-40, and rho is about 2^-12 against a
// residual of 1.
TEST_P(SqpAskedSubproblems, AResolvableResidualIsNotCalledUndecidable) {
    const OneVariable m(1.0, std::ldexp(1.0, 40), [](double x) { return x >= 1.0 ? 1.0 : -1.0; });
    const SqpResult r = solve(m);
    EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
    EXPECT_EQ(r.counters.major_iters, 4);
    EXPECT_NE(r.message.find("resolves about"), std::string::npos) << r.message;
    EXPECT_EQ(r.message.find("cannot be decided"), std::string::npos) << r.message;
}

// |H x| overflows: the number is left out, not printed as inf.
TEST_P(SqpAskedSubproblems, ANumberThatIsNotFiniteIsLeftOut) {
    const OneVariable m(1e300, 1e15, [](double) { return 1e-3; });
    const SqpResult r = solve(m);
    EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
    EXPECT_NE(r.message.find("the stationarity of variable 0 is"), std::string::npos) << r.message;
    EXPECT_EQ(r.message.find("resolves"), std::string::npos) << r.message;
}

// 1e8 (-x1^2/2 + x1 x2 + 3 x2^2/2 - x1 + 3 x2) with one equality and three inequality rows, two of
// them quadratic.
class LargeObjective final : public NlpModel {
  public:
    explicit LargeObjective(Vec start) : start_(std::move(start)) {}

    Index n() const override { return 3; }
    Index me() const override { return 1; }
    Index mi() const override { return 3; }
    double eval_f(const Vec &x) const override {
        return 1e8 * (-0.5 * x(1) * x(1) + x(1) * x(2) + 1.5 * x(2) * x(2) - x(1) + 3.0 * x(2));
    }
    Vec eval_grad(const Vec &x) const override {
        return 1e8 * (Vec(3) << 0.0, -x(1) + x(2) - 1.0, x(1) + 3.0 * x(2) + 3.0).finished();
    }
    Vec eval_ce(const Vec &x) const override {
        return Vec::Constant(1, 100.0 * (x(0) * x(0) + x(1) * x(1) - 0.5 * x(2) * x(2) -
                                         2.0 * x(0) - 2.0 * x(1) + 3.0 * x(2) - 15.25));
    }
    Vec eval_ci(const Vec &x) const override {
        return (Vec(3) << 1000.0 * (x(0) * x(0) + x(1) * x(1) + 0.5 * x(2) * x(2) - 2.0 * x(1) +
                                    x(2) - 16.25),
                100.0 * (x(0) + 2.0 * x(1) + 4.0), 1000.0 * (2.0 * x(1) + 3.0 * x(2) - 2.0))
            .finished();
    }
    SpMatRM eval_hess(const Vec &, double s, const Vec &le, const Vec &li) const override {
        const double e = 100.0 * le(0);
        const double q = 1000.0 * li(0);
        SpMatRM h(3, 3);
        h.insert(0, 0) = 2.0 * e + 2.0 * q;
        h.insert(1, 1) = -1e8 * s + 2.0 * e + 2.0 * q;
        h.insert(1, 2) = 1e8 * s;
        h.insert(2, 2) = 3e8 * s - e + q;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM a(1, 3);
        a.insert(0, 0) = 100.0 * (2.0 * x(0) - 2.0);
        a.insert(0, 1) = 100.0 * (2.0 * x(1) - 2.0);
        a.insert(0, 2) = 100.0 * (3.0 - x(2));
        a.makeCompressed();
        return a;
    }
    SpMatRM eval_jac_i(const Vec &x) const override {
        SpMatRM a(3, 3);
        a.insert(0, 0) = 2000.0 * x(0);
        a.insert(0, 1) = 1000.0 * (2.0 * x(1) - 2.0);
        a.insert(0, 2) = 1000.0 * (x(2) + 1.0);
        a.insert(1, 0) = 100.0;
        a.insert(1, 1) = 200.0;
        a.insert(2, 1) = 2000.0;
        a.insert(2, 2) = 3000.0;
        a.makeCompressed();
        return a;
    }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return start_; }

  private:
    Vec start_;
    Vec lo_ = Vec::Constant(3, -kInf);
    Vec up_ = (Vec(3) << 0.0, kInf, 2.0).finished();
};

// The kernel's answers near the solution turn on what it keeps from one subproblem to the next.
// From these starts a subproblem comes up again, bit for bit, at a stationarity between 1e-3 and
// 3e-2, and with nothing kept its answer is another one, which passes. Without the second solve, or
// with new factorizations alone and the kernel's labels kept: stalled.
TEST_P(SqpAskedSubproblems, ARepeatedQpIsSolvedOnceMoreWithNothingKept) {
    for (const double x2 : {0.75, 1.0, 1.25, 1.75}) {
        SCOPED_TRACE(x2);
        const SqpResult r = solve(LargeObjective((Vec(3) << -2.0, 0.75, x2).finished()));
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_FALSE(wrote(r, "sqp.repeated_qp_ends"));
    }
}

// From x = 1 a step of 2^-52 that nothing judges, then judged steps of 1/2 up and back down to
// exactly 1: f is free on the unjudged step, so the judged ones may descend the whole way round.
// The QP at 1 after a warm start comes up in every round and is asked again, because a step was
// judged since. A list not emptied there ends the second round stalled.
class RoundTrip final : public NlpModel {
  public:
    Index n() const override { return 1; }
    Index me() const override { return 0; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override {
        return x(0) == 1.0 ? 0.0 : std::ldexp(1.0, x(0) < 1.25 ? 41 : 40);
    }
    Vec eval_grad(const Vec &x) const override {
        const double g = x(0) == 1.0   ? -std::ldexp(1.0, -10)
                         : x(0) < 1.25 ? -std::ldexp(1.0, 39)
                                       : std::ldexp(x(0) - 1.0, 40);
        return Vec::Constant(1, g);
    }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &, const Vec &) const override {
        SpMatRM h(1, 1);
        h.insert(0, 0) = s * std::ldexp(1.0, x(0) == 1.0 ? 42 : 40);
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 1); }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 1); }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return Vec::Constant(1, 1.0); }

  private:
    Vec lo_ = Vec::Constant(1, -kInf);
    Vec up_ = Vec::Constant(1, kInf);
};

TEST_P(SqpAskedSubproblems, AJudgedStepEmptiesTheList) {
    SqpOptions o = quiet();
    o.common.max_iterations = 12; // four rounds of three majors
    const SqpResult r = solve(RoundTrip(), o);
    EXPECT_EQ(r.status, SolveStatus::kIterationLimit) << r.message;
    EXPECT_EQ(r.counters.major_iters, 12);
    EXPECT_EQ(r.counters.steps_accepted, 12);
    EXPECT_EQ(r.x(0), 1.0);
    EXPECT_FALSE(wrote(r, "sqp.repeated_qp_ends"));
    EXPECT_EQ(counter(r, "sqp.unjudged_qp_list_peak"), 2);
}

// Two equality rows on x1, the second c times the first, so one is set aside and C is c or 1/c.
// Nothing moves x1. x0 goes through four adjacent doubles below 1 and back, by steps that nothing
// judges, and c is 1 at the first two and 2 at the others: the split changes at every other major
// and returns to what it was. The same QP with the same split comes up one round later. With
// `drift`, c is 5 and 3 in place of 1 and 2 from the second round on: then the second round is the
// first again in everything but C.
//
// The third row holds x2 at 1, against a gradient of -1, whatever c is: its multiplier is 1 and, at
// the start alone, 0. So the first QP of the second round is not the very first one again, whatever
// the sign is of the zeros that the QP engine returns for the other two rows.
class MovingSplit final : public NlpModel {
  public:
    explicit MovingSplit(bool drift = false) : drift_(drift) {}

    Index n() const override { return 3; }
    Index me() const override { return 3; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &) const override { return 0.0; }
    Vec eval_grad(const Vec &x) const override {
        return (Vec(3) << (x(0) == at(1) ? 3.0 : -1.0) * std::ldexp(1.0, -10), 0.0, -1.0)
            .finished();
    }
    Vec eval_ce(const Vec &x) const override {
        return (Vec(3) << x(1), factor(x) * x(1), x(2) - 1.0).finished();
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double s, const Vec &, const Vec &) const override {
        SpMatRM h(3, 3);
        h.insert(0, 0) = s * std::ldexp(1.0, 43);
        h.insert(1, 1) = s;
        h.insert(2, 2) = s;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM a(3, 3);
        a.insert(0, 1) = 1.0;
        a.insert(1, 1) = factor(x);
        a.insert(2, 2) = 1.0;
        a.makeCompressed();
        return a;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 3); }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return (Vec(3) << at(4), 0.0, 1.0).finished(); }

  private:
    // 1 - k 2^-53.
    static double at(int k) { return 1.0 - std::ldexp(static_cast<double>(k), -53); }
    double factor(const Vec &x) const {
        top_seen_ = top_seen_ || x(0) == at(1);
        second_ = second_ || (drift_ && top_seen_ && x(0) == at(4));
        return x(0) >= at(2) ? (second_ ? 3.0 : 2.0) : (second_ ? 5.0 : 1.0);
    }
    bool drift_;
    mutable bool top_seen_ = false;
    mutable bool second_ = false;
    Vec lo_ = Vec::Constant(3, -kInf);
    Vec up_ = Vec::Constant(3, kInf);
};

// Compared by a count of the changes instead of by the split, no key repeats: the iteration limit.
TEST_P(SqpAskedSubproblems, ASplitThatReturnsIsSeenAgain) {
    const SqpResult r = solve(MovingSplit());
    EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
    EXPECT_EQ(counter(r, "sqp.repeated_qp_ends"), 1);
    EXPECT_GE(r.equality_basis.split_changes, 3);
    EXPECT_FALSE(r.equality_basis.switched_off);
    EXPECT_LT(r.counters.major_iters, 20);
}

// The same rows set aside and the same QP data, another C from the second round on: every
// subproblem of that round is a new question. Without the drift the second round's second one is
// already the first repeat, and the list holds 5; with it the list holds both rounds, 8.
TEST_P(SqpAskedSubproblems, AnotherCAloneIsAnotherQuestion) {
    const SqpResult plain = solve(MovingSplit());
    const SqpResult drift = solve(MovingSplit(true));
    EXPECT_EQ(drift.status, SolveStatus::kStalled) << drift.message;
    EXPECT_EQ(counter(plain, "sqp.unjudged_qp_list_peak"), 5);
    EXPECT_EQ(counter(drift, "sqp.unjudged_qp_list_peak"), 8);
}

#if defined(HVEN_HAS_QP_KERNEL)
// The row x1 = 3 has no step inside the first radius: the elastic ladder, on the kernel's engine
// for the rungs. Once it is met, x0 alone is left, with a step of -g0 / 1e15 that leaves x0 = 1.
class LadderThenStill final : public NlpModel {
  public:
    explicit LadderThenStill(double g0) : g0_(g0) {}

    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &) const override { return 0.0; }
    Vec eval_grad(const Vec &) const override { return (Vec(2) << g0_, 0.0).finished(); }
    Vec eval_ce(const Vec &x) const override { return Vec::Constant(1, x(1) - 3.0); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double s, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = s * 1e15;
        h.insert(1, 1) = s;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override {
        SpMatRM a(1, 2);
        a.insert(0, 1) = 1.0;
        a.makeCompressed();
        return a;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return (Vec(2) << 1.0, 0.0).finished(); }

  private:
    double g0_;
    Vec lo_ = Vec::Constant(2, -kInf);
    Vec up_ = Vec::Constant(2, kInf);
};

// x >= 2^40 without a price, and the row x <= 2^40 + 2^-31, whose price turns the curvature of x.
// Without it the QP falls along x up to the row; with it the QP goes back to the bound, where the
// row has no price. Neither step moves x, and y, pushed by 2^-10 under the curvature 2^50, does not
// move at all and keeps the test from passing. With powers of two every price is exact, and a
// subproblem that comes back is the same bit for bit.
class TurnedByAPrice final : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 0; }
    Index mi() const override { return 1; }
    double eval_f(const Vec &) const override { return 0.0; }
    Vec eval_grad(const Vec &) const override { return (Vec(2) << 0.0, 0x1p-10).finished(); }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override {
        const volatile double offset = x(0) - kX0;
        return Vec::Constant(1, static_cast<double>(offset) - 0x1p-31);
    }
    SpMatRM eval_hess(const Vec &, double s, const Vec &, const Vec &li) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = -0x1p20 * s + 0x1p33 * li(0); // the price is 2^-11
        h.insert(1, 1) = 0x1p50 * s;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_jac_i(const Vec &) const override {
        SpMatRM a(1, 2);
        a.insert(0, 0) = 1.0;
        a.makeCompressed();
        return a;
    }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return (Vec(2) << kX0, 1.0).finished(); }

    static constexpr double kX0 = 0x1p40;

  private:
    Vec lo_ = (Vec(2) << kX0, -kInf).finished();
    Vec up_ = Vec::Constant(2, kInf);
};

// The kernel leaves a point downhill once and then not again until the objective is lower, so the
// same data with and without that search are two questions. From the price 1 the first QP ends at
// the bound. The second searches and ends at the row, the third comes back, and the fourth is the
// second without the search: it is asked. The fifth is the fourth, is solved once more with
// nothing kept, and the sixth ends the solve. If the search did not count, the fourth would already
// be the second again, and the solve would end one major earlier.
TEST(SqpAskedSubproblemsKernel, WithoutTheSearchItIsAnotherQuestion) {
    const TurnedByAPrice m;
    SqpSolver s(quiet());
    detail::SqpSolverImpl &im = detail::SqpSolverAccess::impl(s);
    im.use_active_set_kernel(true);
    Problem p = detail::problem_from_model(m);
    const SqpResult r =
        s.solve(p, m.start_point(),
                WarmStart::seed(p, m.start_point(), Vec::Constant(1, 1.0), Vec::Zero(2)));
    EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
    EXPECT_EQ(r.x, m.start_point());
    EXPECT_EQ(r.counters.major_iters, 6);
    EXPECT_EQ(im.kernel_counts().descents_withheld, 4);
    EXPECT_EQ(counter(r, "sqp.repeated_qp_ends"), 1);
}

// The one further solve after a repeat keeps nothing from earlier QPs, the labels of the rungs'
// engine included. Without a repeat (g0 = 0) those labels stay.
TEST(SqpAskedSubproblemsRungs, TheFurtherSolveDropsTheLabelsOfTheRungs) {
    for (const double g0 : {0.0, 1e-3}) {
        SCOPED_TRACE(g0);
        SqpSolver s(quiet());
        detail::SqpSolverAccess::impl(s).use_active_set_kernel(true);
        const LadderThenStill m(g0);
        const SqpResult r = s.solve(detail::problem_ref(m), m.start_point());
        EXPECT_GE(detail::SqpSolverAccess::impl(s).elastic_kernel_counts().asked, 1);
        if (g0 == 0.0) {
            EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
            EXPECT_TRUE(detail::SqpSolverAccess::rung_kernel_keeps_labels(s));
        } else {
            EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
            EXPECT_EQ(counter(r, "sqp.repeated_qp_ends"), 1);
            EXPECT_FALSE(detail::SqpSolverAccess::rung_kernel_keeps_labels(s));
        }
    }
}
#endif

// h x = -4 has no step inside the radius from x = 1, and with the curvature 1e20 the elastic step
// is its penalty weight, at most 1e8, over that curvature: restoration. Its subproblems have the
// same curvature, so it takes unjudged steps until one comes up again. The solve ends on that stall
// and says no infeasibility.
class StuckRow final : public NlpModel {
  public:
    Index n() const override { return 1; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &) const override { return 0.0; }
    Vec eval_grad(const Vec &) const override { return Vec::Zero(1); }
    Vec eval_ce(const Vec &x) const override { return Vec::Constant(1, x(0) + 4.0); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double, const Vec &, const Vec &) const override {
        SpMatRM h(1, 1);
        h.insert(0, 0) = 1e20;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override {
        SpMatRM a(1, 1);
        a.insert(0, 0) = 1.0;
        a.makeCompressed();
        return a;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 1); }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return Vec::Constant(1, 1.0); }

  private:
    Vec lo_ = Vec::Constant(1, -kInf);
    Vec up_ = Vec::Constant(1, kInf);
};

TEST_P(SqpAskedSubproblems, AStallInsideRestorationEndsTheSolveStalled) {
    const SqpResult r = solve(StuckRow());
    EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
    EXPECT_EQ(r.stop_reason, StopReason::kNone);
    EXPECT_EQ(counter(r, "sqp.repeated_qp_ends"), 1);
    EXPECT_NE(r.message.find("in restoration: the same QP subproblem"), std::string::npos)
        << r.message;
    EXPECT_EQ(r.message.find("nfeasib"), std::string::npos) << r.message;
    // No number of the restoration's own problem, and no advice about an objective that is 0.
    EXPECT_EQ(r.message.find("stationarity"), std::string::npos) << r.message;
    EXPECT_EQ(r.message.find("rescale"), std::string::npos) << r.message;
    // Every step was within the no-motion tolerance 1e-9 max(1, |p|), and there were not ten.
    EXPECT_LT(r.counters.major_iters + r.counters.restoration_iters, 10);
    EXPECT_NEAR(r.x(0), 1.0, 1e-8);
}

// The words of a stall for an iterate with a row of no entries whose price is not finite: that row
// is not named and no such number is written. The driver never gets here (a price that is not
// finite makes the measurement not finite, and the solve ends before any subproblem), so the
// builder is called directly, with the measurement taken at finite prices.
TEST(FailingTestWords, APriceOnAnEmptyRowThatIsNotFiniteIsNotNamed) {
    detail::NlpEval ev;
    ev.ce = Vec(0);
    ev.Je = SpMatRM(0, 1);
    ev.Ji = SpMatRM(2, 1); // row 1 has no entries
    ev.Ji.insert(0, 0) = 1.0;
    ev.Ji.makeCompressed();
    const Vec x = Vec::Zero(1), lo = Vec::Constant(1, -kInf), up = Vec::Constant(1, kInf);
    const Vec d = Vec::Ones(1), none;
    const detail::ProblemScaling unscaled{};
    const auto words = [&](double price, double slack, double other) {
        ev.grad = Vec::Constant(1, -price); // stationary with the price of row 0
        ev.ci = (Vec(2) << -slack, -1.0).finished();
        const Vec priced = (Vec(2) << price, 0.0).finished();
        const detail::SqpKkt kkt =
            detail::evaluate_kkt_over(1, 0, 2, lo, up, ev, x, Vec(0), priced, 1e-6);
        const Vec given = (Vec(2) << price, other).finished();
        return detail::describe_failing_test({.kkt = kkt,
                                              .ev = ev,
                                              .x = x,
                                              .lambda_e = none,
                                              .lambda_i = given,
                                              .lower = lo,
                                              .upper = up,
                                              .d = d,
                                              .bound_tol = none,
                                              .scaling = unscaled,
                                              .optimality_tol = 1e-6,
                                              .feasibility_tol = 1e-6});
    };
    const double nan = std::numeric_limits<double>::quiet_NaN();
    for (const double bad : {nan, kInf}) { // the product of a price and a slack
        const std::string w = words(2.0, 1.0, bad);
        EXPECT_NE(w.find("the price times the slack of inequality row 0 is 2 "), std::string::npos)
            << w;
    }
    for (const double bad : {nan, -kInf}) { // the sign of a price
        const std::string w = words(-2.0, 0.0, bad);
        EXPECT_NE(w.find("the multiplier of inequality row 0 has the wrong sign, -2"),
                  std::string::npos)
            << w;
    }
}

detail::SubproblemKey key_at(double x) {
    detail::SubproblemKey k;
    k.x = Vec::Constant(1, x);
    k.lambda_e = Vec(0);
    k.lambda_i = Vec(0);
    return k;
}

// Held from remember until clear.
TEST(AskedSubproblemsList, HoldsWhatItRememberedUntilCleared) {
    detail::AskedSubproblems asked;
    EXPECT_FALSE(asked.holds(7, key_at(1.0)));
    asked.remember(7, key_at(1.0));
    asked.remember(8, key_at(2.0));
    EXPECT_TRUE(asked.holds(7, key_at(1.0)));
    EXPECT_FALSE(asked.holds(8, key_at(1.0)));
    EXPECT_TRUE(asked.ask_afresh()); // once, until cleared
    EXPECT_FALSE(asked.ask_afresh());
    asked.clear();
    EXPECT_TRUE(asked.ask_afresh());
    EXPECT_FALSE(asked.holds(7, key_at(1.0)));
    EXPECT_EQ(asked.size(), 0);
}

// Equal checksums do not end a solve: the bits decide, and +0 is not -0.
TEST(AskedSubproblemsList, TheBitsDecideWhereChecksumsAgree) {
    detail::AskedSubproblems asked;
    asked.remember(7, key_at(0.0));
    EXPECT_FALSE(asked.holds(7, key_at(-0.0)));
    asked.remember(7, key_at(1.0));
    EXPECT_FALSE(asked.holds(7, key_at(std::nextafter(1.0, 2.0))));
    EXPECT_TRUE(asked.holds(7, key_at(1.0)));
}

// Every field of the key is compared, and enters the checksum.
TEST(AskedSubproblemsList, EveryFieldOfTheKeyCounts) {
    const QpProblem qp;
    const detail::SubproblemKey base = key_at(1.0);
    const std::uint64_t sum = detail::subproblem_checksum(qp, base);
    const auto differs = [&](const std::function<void(detail::SubproblemKey &)> &change) {
        detail::SubproblemKey k = key_at(1.0);
        change(k);
        EXPECT_FALSE(detail::same_subproblem_key(base, k));
        EXPECT_NE(detail::subproblem_checksum(qp, k), sum);
    };
    differs([](auto &k) { k.x(0) = 2.0; });
    differs([](auto &k) { k.lambda_e = Vec::Constant(1, 1.0); });
    differs([](auto &k) { k.lambda_i = Vec::Constant(1, 1.0); });
    differs([](auto &k) { k.overrides.trust_region_radius = 3.0; });
    differs([](auto &k) { k.overrides.primal_regularization = 3.0; });
    differs([](auto &k) { k.overrides.dual_regularization = 3.0; });
    differs([](auto &k) { k.overrides.row_accuracy_cap = 3.0; });
    differs([](auto &k) { k.overrides.row_accuracy_eq_rows = 3; });
    differs([](auto &k) { k.feasibility_limit = 1e-9; });
    differs([](auto &k) { k.optimality_limit = 1e-9; });
    differs([](auto &k) { k.split = std::make_shared<const detail::RowSplit>(); });
    differs([](auto &k) { k.rung = 1; });
    differs([](auto &k) { k.seeded = true; });
    differs([](auto &k) { k.seed_x = Vec::Constant(1, 1.0); });
    differs([](auto &k) { k.seed_bounds.resize(1); });
    differs([](auto &k) { k.seed_rows.push_back(true); });
    differs([](auto &k) { k.labels.push_back(1); });
    differs([](auto &k) { k.leave_points = true; });
    differs([](auto &k) { k.lift = std::make_shared<const detail::MixedLiftData>(); });
}

// Changes of sign come in pairs (g and -g in two variables): the checksum tells them apart.
TEST(AskedSubproblemsList, TwoChangesOfSignChangeTheChecksum) {
    const auto qp = [](double g0, double g1, double h01) {
        QpProblem p;
        p.g = (Vec(2) << g0, g1).finished();
        p.H.resize(2, 2);
        p.H.insert(0, 1) = h01;
        p.H.insert(1, 0) = h01;
        p.H.makeCompressed();
        return p;
    };
    const detail::SubproblemKey key = key_at(1.0);
    const std::uint64_t sum = detail::subproblem_checksum(qp(1.0, 2.0, 0.5), key);
    EXPECT_NE(detail::subproblem_checksum(qp(-1.0, -2.0, 0.5), key), sum);
    EXPECT_NE(detail::subproblem_checksum(qp(1.0, 2.0, -0.5), key), sum);
}

// Two QPs that differ in C alone, with the same rows set aside, are two questions. A split is
// compared by its bits, and held again only where it has changed.
TEST(AskedSubproblemsList, TheSplitIsComparedByItsContents) {
    const QpProblem qp;
    Eigen::SparseMatrix<double> c(2, 1);
    c.insert(0, 0) = 1.0;
    c.insert(1, 0) = 0.0;
    c.makeCompressed();
    const std::vector<Index> dropped = {2};
    const auto held = detail::hold_row_split(nullptr, dropped, c);
    EXPECT_EQ(detail::hold_row_split(held, dropped, c), held);
    detail::SubproblemKey base = key_at(1.0);
    base.split = held;
    detail::SubproblemKey copy = key_at(1.0);
    copy.split = detail::hold_row_split(nullptr, dropped, c);
    EXPECT_TRUE(detail::same_subproblem_key(base, copy));
    EXPECT_EQ(detail::subproblem_checksum(qp, base), detail::subproblem_checksum(qp, copy));
    detail::AskedSubproblems asked;
    asked.remember(7, base);
    const auto other_is_asked = [&](const std::vector<Index> &rows,
                                    const Eigen::SparseMatrix<double> &coefficients) {
        detail::SubproblemKey k = key_at(1.0);
        k.split = detail::hold_row_split(held, rows, coefficients);
        EXPECT_NE(k.split, held);
        EXPECT_FALSE(asked.holds(7, k)); // under equal checksums too
        EXPECT_NE(detail::subproblem_checksum(qp, base), detail::subproblem_checksum(qp, k));
    };
    Eigen::SparseMatrix<double> value = c;
    value.valuePtr()[0] = 2.0;
    other_is_asked(dropped, value);
    Eigen::SparseMatrix<double> sign = c;
    sign.valuePtr()[1] = -0.0;
    other_is_asked(dropped, sign);
    Eigen::SparseMatrix<double> pattern(2, 1);
    pattern.insert(0, 0) = 1.0;
    pattern.makeCompressed();
    other_is_asked(dropped, pattern);
    other_is_asked({1}, c);
}

// Quasi-Newton matrices are compared by their contents, not by where they are held.
TEST(AskedSubproblemsList, TheMatrixIsComparedByItsContents) {
    const QpProblem qp;
    const auto with = [](const std::function<void(detail::MixedLiftData &)> &change) {
        detail::MixedLiftData m;
        m.sigma = 2.0;
        m.diag = Vec::Zero(1);
        m.base = SpMatRM(1, 1);
        m.base.insert(0, 0) = 2.0;
        m.base.makeCompressed();
        m.u_plus = Eigen::MatrixXd::Ones(1, 1);
        m.theta_plus = Vec::Ones(1);
        m.v = Eigen::MatrixXd::Ones(1, 1);
        change(m);
        detail::SubproblemKey k = key_at(1.0);
        k.lift = std::make_shared<const detail::MixedLiftData>(std::move(m));
        return k;
    };
    const detail::SubproblemKey base = with([](auto &) {});
    const detail::SubproblemKey copy = with([](auto &) {});
    EXPECT_TRUE(detail::same_subproblem_key(base, copy));
    EXPECT_EQ(detail::subproblem_checksum(qp, base), detail::subproblem_checksum(qp, copy));
    const std::function<void(detail::MixedLiftData &)> changes[] = {
        [](auto &m) { m.sigma = 3.0; },
        [](auto &m) { m.diag(0) = 1.0; },
        [](auto &m) { m.base.valuePtr()[0] = 3.0; },
        [](auto &m) { m.u_plus(0, 0) = -1.0; },
        [](auto &m) { m.theta_plus(0) = 2.0; },
        [](auto &m) { m.v(0, 0) = 2.0; }};
    for (const auto &change : changes) {
        const detail::SubproblemKey other = with(change);
        EXPECT_FALSE(detail::same_subproblem_key(base, other));
        EXPECT_NE(detail::subproblem_checksum(qp, base), detail::subproblem_checksum(qp, other));
    }
}

} // namespace
