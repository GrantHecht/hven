// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_sqp_bound_complementarity.cpp -- the convergence test charges a variable bound's price
// times the variable's distance from the side that price pays for, at most optimality_tol per
// variable. Without that term a price was read for its sign alone, so a point up to
// feasibility_tol beside a bound passed at any price. Linear programs built by hand, solved with
// the default QP engine and with the active-set kernel.

#include <cmath>
#include <functional>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/errors.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/column_scaling.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/detail/warmstart/sqp_warm_access.h>
#include <hven/sqp/sqp_solver_types.h>

#include "qp/support/qp_as_nlp_model.h"

using namespace hven;
using hven::test_support::QpAsNlpModel;

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

Vec vec(const std::vector<double> &v) {
    return Eigen::Map<const Vec>(v.data(), static_cast<Index>(v.size()));
}

SpMatRM rows(const std::vector<std::vector<double>> &a, Index n) {
    SpMatRM m(static_cast<Index>(a.size()), n);
    for (std::size_t i = 0; i < a.size(); ++i) {
        for (std::size_t j = 0; j < a[i].size(); ++j) {
            if (a[i][j] != 0.0) {
                m.insert(static_cast<Index>(i), static_cast<Index>(j)) = a[i][j];
            }
        }
    }
    m.makeCompressed();
    return m;
}

// min c'x  s.t.  Ae x = be, Ai x <= bi, lo <= x <= up, from x0.
QpAsNlpModel lp(const std::vector<double> &c, const std::vector<double> &lo,
                const std::vector<double> &up, const std::vector<double> &x0,
                const std::vector<std::vector<double>> &ae = {}, const std::vector<double> &be = {},
                const std::vector<std::vector<double>> &ai = {},
                const std::vector<double> &bi = {}) {
    const Index n = static_cast<Index>(c.size());
    QpProblem qp;
    qp.H = SpMatRM(n, n);
    qp.g = vec(c);
    qp.Ae = rows(ae, n);
    qp.be = vec(be);
    qp.Ai = rows(ai, n);
    qp.bi = vec(bi);
    qp.lower = vec(lo);
    qp.upper = vec(up);
    return QpAsNlpModel(std::move(qp), vec(x0));
}

SqpOptions quiet() {
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    return o;
}

// The parameter: the active-set kernel in place of the default QP engine.
class SqpBoundComplementarity : public ::testing::TestWithParam<bool> {
  protected:
    SqpSolver solver(const SqpOptions &o) const {
        SqpSolver s(o);
        detail::SqpSolverAccess::impl(s).use_active_set_kernel(GetParam());
        return s;
    }
    SqpResult solve(const NlpModel &m, const SqpOptions &o = quiet()) const {
        SqpSolver s = solver(o);
        return s.solve(detail::problem_ref(m), m.start_point());
    }
};

INSTANTIATE_TEST_SUITE_P(Engines, SqpBoundComplementarity, ::testing::Bool(),
                         [](const ::testing::TestParamInfo<bool> &i) {
                             return std::string(i.param ? "Kernel" : "Walk");
                         });

// min -1e7 x over [0, 1e-6] from 0, and its mirror image: both sides are active at the start, so
// the sign test reads nothing there.
TEST_P(SqpBoundComplementarity, ANarrowBoxEndsOnThePayingSide) {
    const QpAsNlpModel up = lp({-1e7}, {0.0}, {1e-6}, {0.0});
    const SqpResult a = solve(up);
    EXPECT_EQ(a.status, SolveStatus::kOptimal) << a.message;
    EXPECT_NEAR(a.x(0), 1e-6, 1e-13);
    EXPECT_NEAR(a.f, -10.0, 1e-5);

    const QpAsNlpModel down = lp({1e7}, {0.0}, {1e-6}, {1e-6});
    const SqpResult b = solve(down);
    EXPECT_EQ(b.status, SolveStatus::kOptimal) << b.message;
    EXPECT_NEAR(b.x(0), 0.0, 1e-13);
    EXPECT_NEAR(b.f, 0.0, 1e-5);
}

// The same beside one side of a wide box.
TEST_P(SqpBoundComplementarity, APricedVariableBesideItsSideInAWideBoxIsMoved) {
    const QpAsNlpModel m = lp({1e7}, {0.0}, {1.0}, {1e-6});
    const SqpResult r = solve(m);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_NEAR(r.x(0), 0.0, 1e-13);
}

// At price 1e3 and optimality_tol 1e-6 the product is at the limit at distance 1e-9.
TEST_P(SqpBoundComplementarity, TheLimitIsOptimalityTolOnTheProduct) {
    const QpAsNlpModel inside = lp({1e3}, {0.0}, {1.0}, {0.9e-9});
    const SqpResult a = solve(inside);
    EXPECT_EQ(a.status, SolveStatus::kOptimal) << a.message;
    EXPECT_EQ(a.counters.major_iters, 0);
    EXPECT_EQ(a.x(0), 0.9e-9);

    const QpAsNlpModel outside = lp({1e3}, {0.0}, {1.0}, {1.1e-9});
    const SqpResult b = solve(outside);
    EXPECT_EQ(b.status, SolveStatus::kOptimal) << b.message;
    EXPECT_LE(1e3 * b.x(0), 1e-6);
}

// A small price across a tiny box costs less than the tolerance: the point stays.
TEST_P(SqpBoundComplementarity, ASmallPriceAcrossATinyBoxPassesAtOnce) {
    const QpAsNlpModel m = lp({-1.0}, {0.0}, {1e-9}, {0.0});
    const SqpResult r = solve(m);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.counters.major_iters, 0);
    EXPECT_EQ(r.x(0), 0.0);
}

// l = u is charged like any pair of sides: on the bound the product is 0, beside it (only
// possible without start projection) it is not.
TEST_P(SqpBoundComplementarity, AFixedVariableBesideItsValueIsMovedOntoIt) {
    SqpOptions o = quiet();
    o.project_start_point = false;
    const QpAsNlpModel beside = lp({1e7}, {0.0}, {0.0}, {1e-6});
    const SqpResult a = solve(beside, o);
    EXPECT_EQ(a.status, SolveStatus::kOptimal) << a.message;
    EXPECT_NEAR(a.x(0), 0.0, 1e-13);

    const QpAsNlpModel on = lp({1e7}, {0.0}, {0.0}, {0.0});
    const SqpResult b = solve(on, o);
    EXPECT_EQ(b.status, SolveStatus::kOptimal) << b.message;
    EXPECT_EQ(b.counters.major_iters, 0);
}

TEST_P(SqpBoundComplementarity, AnAbsentSideContributesNothing) {
    const QpAsNlpModel lower_only = lp({1e7}, {0.0}, {kInf}, {1e-6});
    const SqpResult a = solve(lower_only);
    EXPECT_EQ(a.status, SolveStatus::kOptimal) << a.message;
    EXPECT_NEAR(a.x(0), 0.0, 1e-13);

    const QpAsNlpModel upper_only = lp({-1e7}, {-kInf}, {0.0}, {-1e-6});
    const SqpResult b = solve(upper_only);
    EXPECT_EQ(b.status, SolveStatus::kOptimal) << b.message;
    EXPECT_NEAR(b.x(0), 0.0, 1e-13);
}

// A point beyond its side is feasibility's to charge, as for a row.
TEST_P(SqpBoundComplementarity, AVariableBeyondItsSideIsChargedNothing) {
    SqpOptions o = quiet();
    o.project_start_point = false;
    const QpAsNlpModel m = lp({1e7}, {0.0}, {1.0}, {-1e-7});
    const SqpResult r = solve(m, o);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.counters.major_iters, 0);
    EXPECT_EQ(r.x(0), -1e-7);
}

// The same problem with the bound written as a row ends at the same point.
TEST_P(SqpBoundComplementarity, ABoundAndTheSameBoundAsARowAgree) {
    const QpAsNlpModel bound = lp({1e7}, {0.0}, {kInf}, {1e-6});
    const QpAsNlpModel row = lp({1e7}, {-kInf}, {kInf}, {1e-6}, {}, {}, {{-1.0}}, {0.0});
    const SqpResult a = solve(bound);
    const SqpResult b = solve(row);
    EXPECT_EQ(a.status, b.status) << a.message << " / " << b.message;
    EXPECT_NEAR(a.x(0), b.x(0), 1e-12);
}

// min 1e16 x  s.t.  1e7 (1 + 5e-7 - x) = 0,  0 <= x <= 1 + 5e-7, from 0: feasible at the upper
// side. A steep slope of the violation 5e-7 beside that side was absorbed by the bound, and the
// solve ended infeasible.
TEST_P(SqpBoundComplementarity, ASlopeAbsorbedBesideASideIsNoInfeasibility) {
    const double u = 1.0 + 5e-7;
    const QpAsNlpModel m = lp({1e16}, {0.0}, {u}, {0.0}, {{-1e7}}, {-1e7 * u});
    const SqpResult r = solve(m);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_NEAR(r.x(0), u, 1e-12);
}

// min -1e7 x over [0, 1 + 5e-7]: a step of length 1 ends 5e-7 short of the side.
TEST_P(SqpBoundComplementarity, AStepThatStopsShortOfTheSideIsNotTheEnd) {
    const double u = 1.0 + 5e-7;
    const QpAsNlpModel m = lp({-1e7}, {0.0}, {u}, {0.0});
    SqpOptions o = quiet();
    o.trust_region_initial = 1.0;
    const SqpResult r = solve(m, o);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_NEAR(r.x(0), u, 1e-13);
}

// Column factor 2^-30 on x0: at distance 0.9e-6 the engine's own activity tolerance (feas_tol
// times the factor, in the caller's units) does not reach the bound, the caller's does. The rows
// are far from active and serve only to give the columns their factors.
TEST_P(SqpBoundComplementarity, TheCallersActiveSetIsReadOnAColumnScaledSolve) {
    const double a = std::ldexp(1.0, 60);
    const std::vector<std::vector<double>> ai{{a, 1.0}, {0.0, 1.0}};
    detail::ColumnScalingRule rule;
    rule.factor_limit = std::ldexp(1.0, 40);
    rule.threshold = 1.0;
    ASSERT_LT(detail::compute_column_scaling(2, SpMatRM(0, 2), rows(ai, 2), rule).cols(0), 1e-8)
        << "fixture premise";
    const QpAsNlpModel m =
        lp({100.0, 0.0}, {0.0, -10.0}, {1.0, 10.0}, {0.9e-6, 0.0}, {}, {}, ai, {2.0 * a, 1.0});
    SqpOptions o = quiet();
    o.column_scaling = SqpColumnScaling::kAlways;
    o.column_scaling_factor_max = std::ldexp(1.0, 40);
    const SqpResult r = solve(m, o);
    ASSERT_TRUE(r.scaling.columns_active);
    if (r.status == SolveStatus::kOptimal || r.status == SolveStatus::kAcceptable) {
        EXPECT_LE(100.0 * r.x(0), 1e-6) << r.message;
    }
}

// An LP whose evaluations a test can fail: each hook runs before the value is returned.
class Hooked final : public NlpModel {
  public:
    explicit Hooked(QpAsNlpModel m) : m_(std::move(m)) {}
    std::function<void(const Vec &)> f, grad, ce, hess;

    Index n() const override { return m_.n(); }
    Index me() const override { return m_.me(); }
    Index mi() const override { return m_.mi(); }
    double eval_f(const Vec &x) const override {
        run(f, x);
        return m_.eval_f(x);
    }
    Vec eval_grad(const Vec &x) const override {
        run(grad, x);
        return m_.eval_grad(x);
    }
    Vec eval_ce(const Vec &x) const override {
        run(ce, x);
        return m_.eval_ce(x);
    }
    Vec eval_ci(const Vec &x) const override { return m_.eval_ci(x); }
    SpMatRM eval_hess(const Vec &x, double of, const Vec &le, const Vec &li) const override {
        run(hess, x);
        return m_.eval_hess(x, of, le, li);
    }
    SpMatRM eval_jac_e(const Vec &x) const override { return m_.eval_jac_e(x); }
    SpMatRM eval_jac_i(const Vec &x) const override { return m_.eval_jac_i(x); }
    const Vec &lower() const override { return m_.lower(); }
    const Vec &upper() const override { return m_.upper(); }
    Vec start_point() const override { return m_.start_point(); }

  private:
    static void run(const std::function<void(const Vec &)> &h, const Vec &x) {
        if (h) {
            h(x);
        }
    }
    QpAsNlpModel m_;
};

// min 0  s.t.  1e-3 x + 1 = 0,  x >= 0, from 2e-6: infeasible. The row cannot be evaluated below
// 5e-7, so the solve ends beside the bound where the violation still slopes, and the objective's
// gradient cannot be measured at or below 1e-6. The bound's price is not known there, so neither is
// its product: not J^T lambda times the distance, and not 0. Where the row can be evaluated the
// solve ends on the bound, where the product is 0 at any price.
TEST_P(SqpBoundComplementarity, AnEndWithoutAGradientReportsNoBoundProduct) {
    Hooked m(lp({0.0}, {0.0}, {kInf}, {2e-6}, {{1e-3}}, {-1.0}));
    m.grad = [](const Vec &x) {
        if (x(0) <= 1e-6) {
            throw EvaluationError("gradient");
        }
    };
    const SqpResult on = solve(m);
    ASSERT_EQ(on.status, SolveStatus::kInfeasible) << on.message;
    ASSERT_EQ(on.x(0), 0.0) << "fixture premise: on the bound";
    ASSERT_TRUE(std::isnan(on.convergence.stationarity)) << "fixture premise: " << on.message;
    EXPECT_EQ(on.convergence.complementarity, 0.0);

    m.ce = [](const Vec &x) {
        if (x(0) < 5e-7) {
            throw EvaluationError("row");
        }
    };
    const SqpResult r = solve(m);
    ASSERT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
    ASSERT_GT(r.x(0), 0.0) << "fixture premise: beside the bound";
    ASSERT_LE(r.x(0), 1e-6) << "fixture premise: at the bound for the activity test";
    ASSERT_TRUE(std::isnan(r.convergence.stationarity)) << "fixture premise: " << r.message;
    EXPECT_TRUE(std::isnan(r.convergence.complementarity)) << r.convergence.complementarity;
}

// A warm start with a price of -8e-7 on an active row passes the test: grad L times the distance
// is under the limit with that price in it. The returned price is set to 0, and there the product
// is over the limit.
TEST_P(SqpBoundComplementarity, TheBoundProductIsReadAtThePriceThatIsReturned) {
    const double d = std::ldexp(1.0, -20);
    const double c = 1e-6 / d + 4e-7;
    const QpAsNlpModel m = lp({c}, {0.0}, {kInf}, {d}, {}, {}, {{1.0}}, {d});
    SqpSolver s = solver(quiet());
    SqpWarmStart warm = s.solve(detail::problem_ref(m), m.start_point()).sqp_warm_start;
    detail::SqpWarmState &w = detail::SqpWarmAccess::mutable_state(warm);
    w.x = Vec::Constant(1, d);
    w.lambda_i = Vec::Constant(1, -8e-7);
    w.z = Vec::Zero(1);
    const SqpResult r = s.solve(detail::problem_ref(m), m.start_point(), warm);
    ASSERT_EQ(r.counters.major_iters, 0) << "fixture premise: " << r.message;
    EXPECT_EQ(r.lambda(0), 0.0);
    EXPECT_EQ(r.status, SolveStatus::kAcceptable) << r.message;
    EXPECT_NE(r.message.find("complementarity exceeds"), std::string::npos) << r.message;
}

// Every evaluation away from the start fails, so the solve ends at x0 without having converged. The
// objective factor is 1e-3: the engine's own product is 1e-3 of the caller's, and the acceptable
// label reads the caller's. The engine's is under both limits at both prices; the caller's, 5e-7
// times the price, is over the smaller limit at the larger price, and that alone refuses the label.
TEST_P(SqpBoundComplementarity, TheAcceptableLabelReadsTheBoundProductInTheCallersUnits) {
    for (const double price : {100.0, 1e4}) {
        for (const double limit : {1e-4, 1e-2}) {
            SCOPED_TRACE(testing::Message() << "price " << price << ", limit " << limit);
            Hooked m(lp({price}, {0.0}, {kInf}, {5e-7}));
            m.f = [](const Vec &x) {
                if (x(0) != 5e-7) {
                    throw EvaluationError("away from the start");
                }
            };
            SqpOptions o = quiet();
            o.row_scaling = true;
            o.scaling_max_gradient = 1e-3 * price;
            o.termination.acceptable_complementarity_tol = limit;
            const SqpResult r = solve(m, o);
            ASSERT_TRUE(r.scaling.active) << "fixture premise";
            ASSERT_NEAR(r.scaling.objective, 1e-3, 1e-12) << "fixture premise";
            ASSERT_EQ(r.x(0), 5e-7) << "fixture premise";
            EXPECT_NEAR(r.convergence.complementarity, 5e-7 * price, 1e-12);
            EXPECT_EQ(r.status == SolveStatus::kAcceptable, 5e-7 * price <= limit) << r.message;
            EXPECT_NE(r.status, SolveStatus::kOptimal) << r.message;
        }
    }
}

// min 1e15 + 1e5 x  s.t.  y - 10 x = 0,  x >= 0: the move onto the bound gains less than the
// spacing of f, so the solve may fail to finish. It may not report success or infeasibility.
class OffsetRamp final : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return 1e15 + 1e5 * x(0); }
    Vec eval_grad(const Vec &) const override { return (Vec(2) << 1e5, 0.0).finished(); }
    Vec eval_ce(const Vec &x) const override { return Vec::Constant(1, x(1) - 10.0 * x(0)); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double, const Vec &, const Vec &) const override {
        return SpMatRM(2, 2);
    }
    SpMatRM eval_jac_e(const Vec &) const override { return rows({{-10.0, 1.0}}, 2); }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return (Vec(2) << 5e-7, 5e-6).finished(); }

  private:
    Vec lower_ = (Vec(2) << 0.0, -kInf).finished();
    Vec upper_ = Vec::Constant(2, kInf);
};

TEST_P(SqpBoundComplementarity, AGainBelowTheSpacingOfTheObjectiveIsNoFalseWord) {
    const OffsetRamp m;
    const SqpResult r = solve(m);
    EXPECT_NE(r.status, SolveStatus::kInfeasible) << r.message;
    if (r.status == SolveStatus::kOptimal) {
        EXPECT_LE(1e5 * r.x(0), 1e-6) << r.message;
    }
    if (r.status == SolveStatus::kAcceptable) {
        EXPECT_LE(1e5 * r.x(0), SqpTerminationOptions{}.acceptable_complementarity_tol)
            << r.message;
    }
}

} // namespace
