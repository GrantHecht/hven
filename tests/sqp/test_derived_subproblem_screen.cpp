// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_derived_subproblem_screen.cpp -- the SQP driver hands the QP engines only data they
// accept (their entries refuse non-finite data, a NaN bound, a lower bound at +inf and an upper
// bound at -inf by throwing std::invalid_argument). Each row below builds, from finite model
// values, a QP an engine would refuse, and pins that the solve returns a status instead of
// throwing:
//   - an elastic rung whose penalty gradient (the penalty times the slack scale) overflows, on
//     every rung engine and under the quasi-Newton lift (the rung's own screen in
//     run_elastic_ladder);
//   - a box shifted by a start point left outside it by more than the double range (the
//     subproblem builders' clamp_shifted_box);
//   - a column factor that would push a positive lower bound past the double range (the column
//     scaling is not installed);
//   - a subproblem none of whose columns is free where the terminal certificate fits its
//     multipliers (the fit has no system to factorize and is refused).
// And the SQP entry refuses a variable fixed at an infinity by name, as the interior-point path
// does.
//
// The second-order correction's screen has no row here. Its right-hand side overflows only when
// the constraint values near the top of the double range occur at both the iterate and the trial
// point; small probes did not reach it. The failure route it protects is the one
// tests/sqp/seam/test_sqp_optimal_answer_seams.cpp (corrupt_soc_qps) exercises.

#include <cmath>
#include <exception>
#include <functional>
#include <limits>
#include <stdexcept>
#include <string>

#include <gtest/gtest.h>

#include <hven/detail/model/nlp_model.h>
#include <hven/detail/model/problem_access.h>
#include <hven/qp/qp_options.h>
#include <hven/sqp/sqp_solver.h>
#include <hven/sqp/sqp_solver_types.h>

#include "support/sqp_walk.h"

using namespace hven;
using hven::detail::NlpModel;
using hven::test_support::with_sqp_walk;

namespace {
constexpr double kInf = std::numeric_limits<double>::infinity();

// n variables, at most one equality row c(x(0)), a linear objective g^T x, a zero Hessian.
class OneRowModel final : public NlpModel {
  public:
    std::function<double(double)> c;
    std::function<double(double)> dc;
    Vec g, lo, up, x0;
    Index rows = 1;

    Index n() const override { return lo.size(); }
    Index me() const override { return rows; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return g.dot(x); }
    Vec eval_grad(const Vec &) const override { return g; }
    Vec eval_ce(const Vec &x) const override {
        Vec v(rows);
        if (rows > 0) {
            v(0) = c(x(0));
        }
        return v;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double, const Vec &, const Vec &) const override {
        SpMatRM h(n(), n());
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM j(rows, n());
        if (rows > 0) {
            j.insert(0, 0) = dc(x(0));
        }
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, n()); }
    const Vec &lower() const override { return lo; }
    const Vec &upper() const override { return up; }
    Vec start_point() const override { return x0; }
};

SqpResult solve(const OneRowModel &m, const SqpOptions &o) {
    SqpSolver driver(o);
    return driver.solve(hven::detail::problem_ref(m), m.x0);
}

// min x s.t. x + 1e307 = 0, 0 <= x <= 1, from 0.5: the linearization cannot be met inside the
// box, so the elastic ladder runs, and its first rung's penalty gradient is rho_0 * 1e307 with
// rho_0 >= 100: +inf. Infeasible as an NLP.
OneRowModel elastic_overflow_model() {
    OneRowModel m;
    m.c = [](double x) { return x + 1e307; };
    m.dc = [](double) { return 1.0; };
    m.g = Vec::Ones(1);
    m.lo = Vec::Zero(1);
    m.up = Vec::Ones(1);
    m.x0 = Vec::Constant(1, 0.5);
    return m;
}

} // namespace

// The rung is not solved; it fails as a kernel's kNumericalError rung does, the ladder ends, and
// the solve takes the subproblem-failure route to a status. On every rung engine, and under the
// quasi-Newton lift.
TEST(ElasticRungScreen, AnOverflowingPenaltyGradientFailsTheRungNotTheSolve) {
    struct Case {
        const char *name;
        std::function<void(SqpOptions &)> configure;
    };
    const Case cases[] = {
        {"default rung", [](SqpOptions &) {}},
        {"walk rung", [](SqpOptions &o) { o = with_sqp_walk(o); }},
        {"tier rung",
         [](SqpOptions &o) { o.advanced.elastic_rung_engine = SqpElasticRungEngine::kTier; }},
        {"quasi-Newton lift", [](SqpOptions &o) { o.hessian_mode = SqpHessianMode::kLbfgsDamped; }},
        {"interior-point QP mode", [](SqpOptions &o) { o.qp_mode = QpMode::kIpqp; }},
    };
    for (const Case &c : cases) {
        SCOPED_TRACE(c.name);
        SqpOptions o;
        c.configure(o);
        SqpResult r;
        try {
            r = solve(elastic_overflow_model(), o);
        } catch (const std::exception &e) {
            ADD_FAILURE() << "the solve threw: " << e.what();
            continue;
        }
        EXPECT_NE(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_NE(r.status, SolveStatus::kAcceptable) << r.message;
        // Only what every backend agrees on is asserted. Whether the ladder is reached at all
        // depends on the major subproblem (a right-hand side near 1e307) being reported as
        // infeasible rather than as a numerical failure, which the QP kernels on MKL, Accelerate
        // and Windows need not agree on; and the penalty gradient overflows only when the
        // residual itself is near the top of the double range, so no moderate-data fixture
        // reaches the rung's screen.
    }
}

// min x s.t. x >= 1e308, from x0 = -1e308 left unprojected: the subproblem's lower bound
// 1e308 - (-1e308) overflows. It is clamped to the largest double (a step no trust region
// allows either way), and the solve reaches the bound as 0.2.1 did.
TEST(SubproblemBoxClamp, ABoxShiftedByAnUnprojectedStartStaysLegal) {
    OneRowModel m;
    m.rows = 0;
    m.g = Vec::Ones(1);
    m.lo = Vec::Constant(1, 1e308);
    m.up = Vec::Constant(1, kInf);
    m.x0 = Vec::Constant(1, -1e308);
    SqpOptions o;
    o.common.infinite_bound = kInf; // 1e308 is a real bound
    o.project_start_point = false;
    SqpResult r;
    ASSERT_NO_THROW(r = solve(m, o));
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.x(0), 1e308);
}

// THE ENTRY REFUSAL: equal non-finite bounds describe no point. The model layer passes the pair
// on purpose (it is neither inverted nor empty); the SQP entry refuses it by name, as the
// interior-point path does.
TEST(SqpEntryBounds, AVariableFixedAtAnInfinityIsRefusedByName) {
    for (const double inf : {kInf, -kInf}) {
        OneRowModel m;
        m.rows = 0;
        m.g = Vec::Zero(2);
        m.lo = (Vec(2) << -1.0, inf).finished();
        m.up = (Vec(2) << 1.0, inf).finished();
        m.x0 = Vec::Zero(2);
        try {
            (void)solve(m, SqpOptions{});
            ADD_FAILURE() << "a variable fixed at " << inf << " was accepted";
        } catch (const std::invalid_argument &e) {
            const std::string what = e.what();
            EXPECT_NE(what.find("variable 1 has equal but non-finite bounds"), std::string::npos)
                << what;
        }
    }
}

namespace {
// min x s.t. 1e6 sin(x - s) = 0, x >= 1e306 (s = 0 near the origin, 1e306 far from it): the
// column rule reads a Jacobian entry of 1e6 at either start, so its factor for x is about 1e-3,
// and 1e306 / 1e-3 leaves the double range -- a lower bound at +inf in the scaled problem, a
// bound no point satisfies.
OneRowModel column_overflow_model() {
    OneRowModel m;
    const auto shifted = [](double x) { return std::abs(x) < 1e300 ? x : x - 1e306; };
    m.c = [shifted](double x) { return 1e6 * std::sin(shifted(x)); };
    m.dc = [shifted](double x) { return 1e6 * std::cos(shifted(x)); };
    m.g = Vec::Ones(1);
    m.lo = Vec::Constant(1, 1e306);
    m.up = Vec::Constant(1, kInf);
    m.x0 = Vec::Zero(1);
    return m;
}
} // namespace

// The factor set is not installed: the solve runs unscaled and returns a status.
TEST(ColumnScalingOverflow, AFactorThatOverflowsAPositiveLowerBoundIsNotInstalled) {
    SqpOptions o;
    o.common.infinite_bound = kInf;
    o.column_scaling = SqpColumnScaling::kAlways;
    o.project_start_point = false;
    SqpResult r;
    ASSERT_NO_THROW(r = solve(column_overflow_model(), o));
    EXPECT_FALSE(r.scaling.columns_active) << r.message;
}

// The same bound with the projected start (the raw x0 is 0, so this reaches the bound branch of
// the check, not the start-point one): x0 = 1e306 after projection is already optimal, and the
// unscaled solve certifies it.
TEST(ColumnScalingOverflow, AnOverflowingBoundWithAProjectedStartKeepsTheSolveUnscaled) {
    SqpOptions o;
    o.common.infinite_bound = kInf;
    o.column_scaling = SqpColumnScaling::kAlways;
    SqpResult r;
    ASSERT_NO_THROW(r = solve(column_overflow_model(), o));
    EXPECT_FALSE(r.scaling.columns_active) << r.message;
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.x(0), 1e306);
}

// The start-point branch: the raw x0 = 1e306 is finite and the model is stationary there, but
// x0 / 1e-3 leaves the double range. Scaling used to make the solve throw "x0 contains a NaN or
// infinite entry"; now it is not installed and the point is certified.
TEST(ColumnScalingOverflow, AStartPointWhoseQuotientOverflowsKeepsTheSolveUnscaled) {
    OneRowModel m = column_overflow_model();
    m.g = Vec::Zero(1);
    m.lo = Vec::Constant(1, -kInf);
    m.x0 = Vec::Constant(1, 1e306);
    SqpOptions o;
    o.common.infinite_bound = kInf;
    o.column_scaling = SqpColumnScaling::kAlways;
    SqpResult r;
    ASSERT_NO_THROW(r = solve(m, o));
    EXPECT_FALSE(r.scaling.columns_active) << r.message;
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.x(0), 1e306);
}

// A bound on the correct side overflows to the infinity of its own side, which is a dropped
// bound: scaling stays active. (Lower bound -1e306 and a factor of about 1e-3.)
TEST(ColumnScalingOverflow, ACorrectSideOverflowingBoundKeepsScalingActive) {
    OneRowModel m = column_overflow_model();
    m.g = Vec::Zero(1);
    m.lo = Vec::Constant(1, -1e306);
    SqpOptions o;
    o.common.infinite_bound = kInf;
    o.column_scaling = SqpColumnScaling::kAlways;
    SqpResult r;
    ASSERT_NO_THROW(r = solve(m, o));
    EXPECT_TRUE(r.scaling.columns_active) << r.message;
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
}

// min x s.t. s x = 1 with x fixed at 0: no solution at any s. From s = 1e9 on the elastic
// subproblem's certificate asks for a multiplier fit with every column on a bound.
TEST(TerminalFit, AProblemWithoutAFreeColumnEndsWithAStatus) {
    for (const double s : {1.0, 1e8, 1e9, 1e12, 1e70}) {
        SCOPED_TRACE(s);
        OneRowModel m;
        m.c = [s](double x) { return s * x - 1.0; };
        m.dc = [s](double) { return s; };
        m.g = Vec::Ones(1);
        m.lo = m.up = m.x0 = Vec::Zero(1);
        SqpResult r;
        ASSERT_NO_THROW(r = solve(m, SqpOptions{}));
        EXPECT_NE(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_NE(r.status, SolveStatus::kAcceptable) << r.message;
    }
}
