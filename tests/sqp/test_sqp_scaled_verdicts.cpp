// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_sqp_scaled_verdicts.cpp -- on a scaled solve `optimal`, `acceptable` and `infeasible` hold
// the slope to the tolerance in the caller's units, whatever the size of the terms it is the sum
// of. Linear programs built by hand whose large terms nearly cancel, solved with the default QP
// engine and with the active-set kernel.

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/sqp/sqp_solver_types.h>

#include "qp/support/qp_as_nlp_model.h"

using namespace hven;
using hven::test_support::QpAsNlpModel;

namespace {

using Row = std::vector<double>;

Vec vec(const Row &v) { return Eigen::Map<const Vec>(v.data(), static_cast<Index>(v.size())); }

SpMatRM rows(const std::vector<Row> &a, Index n) {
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

// min c'x  s.t.  Ae x = 0, Ai x <= bi, |x| <= box, from 0.
QpAsNlpModel lp(const Row &c, const Row &box, const std::vector<Row> &ae,
                const std::vector<Row> &ai = {}, const Row &bi = {}) {
    const Index n = static_cast<Index>(c.size());
    QpProblem qp;
    qp.H = SpMatRM(n, n);
    qp.g = vec(c);
    qp.Ae = rows(ae, n);
    qp.be = Vec::Zero(static_cast<Index>(ae.size()));
    qp.Ai = rows(ai, n);
    qp.bi = vec(bi);
    qp.upper = vec(box);
    qp.lower = -qp.upper;
    return QpAsNlpModel(std::move(qp), Vec::Zero(n));
}

// The parameter: the active-set kernel in place of the default QP engine.
class SqpScaledVerdicts : public ::testing::TestWithParam<bool> {
  protected:
    SqpResult solve(const NlpModel &m, SqpOptions o = {}) const {
        o.common.verbosity = Verbosity::kSilent;
        SqpSolver s(o);
        detail::SqpSolverAccess::impl(s).use_active_set_kernel(GetParam());
        return s.solve(detail::problem_ref(m), m.start_point());
    }
};

INSTANTIATE_TEST_SUITE_P(Engines, SqpScaledVerdicts, ::testing::Bool(),
                         [](const ::testing::TestParamInfo<bool> &i) {
                             return std::string(i.param ? "Kernel" : "Walk");
                         });

// min 1e8 x - (1e8 - 0.5) y, 1e8 (x - y) + z = 0, |z| <= 1. Along x = y the objective falls with
// slope 0.5, 2.5e-9 of the terms, down to -1 - box / 2. Default options scale the columns.
TEST_P(SqpScaledVerdicts, ASmallSlopeOfLargeTermsIsFollowedToTheBox) {
    for (const double box : {1.0, 100.0}) {
        const SqpResult r =
            solve(lp({1e8, -(1e8 - 0.5), 0.0}, {box, box, 1.0}, {{1e8, -1e8, 1.0}}));
        ASSERT_TRUE(r.scaling.columns_active);
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << box << " " << r.message;
        EXPECT_NEAR(r.f, -1.0 - 0.5 * box, 1e-4) << box;
        EXPECT_LE(r.stationarity, 1e-5) << box;
    }
}

// The same with the row and objective factors alone: min 1e9 x - (1e9 - 5) y, x = y.
TEST_P(SqpScaledVerdicts, ASmallSlopeOfLargeTermsIsFollowedUnderRowScaling) {
    SqpOptions o;
    o.row_scaling = true;
    const SqpResult r = solve(lp({1e9, -(1e9 - 5.0)}, {100.0, 100.0}, {{1.0, -1.0}}), o);
    ASSERT_TRUE(r.scaling.active);
    ASSERT_FALSE(r.scaling.columns_active);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_NEAR(r.f, -500.0, 1e-4);
    EXPECT_LE(r.stationarity, 1e-5);
}

// min 1e10 y + 1e3 (1 + 2e-5) z - 1e3 u with z = u and y >= 0, in a box of 1e6: along z = u the
// objective falls with slope 0.02, 1e-5 of the terms, down to -2e4. The objective factor hides that
// slope from the iteration, which stays at 0: a stall, not an acceptable point.
TEST_P(SqpScaledVerdicts, ASmallSlopeOfLargeTermsIsNotAcceptable) {
    SqpOptions o;
    o.row_scaling = true;
    o.column_scaling = SqpColumnScaling::kOff;
    o.common.max_iterations = 300;
    QpProblem qp;
    qp.H = SpMatRM(3, 3);
    qp.g = vec({1e10, 1e3 * (1.0 + 2e-5), -1e3});
    qp.Ae = rows({{0.0, 1.0, -1.0}}, 3);
    qp.be = Vec::Zero(1);
    qp.Ai = SpMatRM(0, 3);
    qp.bi = Vec(0);
    qp.lower = vec({0.0, -1e6, -1e6});
    qp.upper = Vec::Constant(3, 1e6);
    const SqpResult r = solve(QpAsNlpModel(std::move(qp), Vec::Zero(3)), o);
    ASSERT_TRUE(r.scaling.active);
    EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
    EXPECT_EQ(r.stop_reason, StopReason::kCallerStationarityStalled);
    EXPECT_GE(r.stationarity, 5e-3);
    // x and the prices stand through the refusals: they are not estimated again from the same.
    EXPECT_GE(r.counters.scaled_convergence_refusals, detail::kRefusalStallWindow);
    EXPECT_LT(r.counters.diagnostics.stationarity_polishes, r.counters.scaled_convergence_refusals);
}

// A feasible program: both rows are below 0 at x = -0.2, y = x + 1e-11, z = -0.1. The sum of the
// violations falls with slope 5e-3 where the solve stops, 2.5e-11 of the terms. Not solved, but not
// called infeasible either.
TEST_P(SqpScaledVerdicts, ASmallSlopeOfTheViolationIsNoInfeasibility) {
    const std::vector<Row> ai = {{1e8, -1e8, 1e-3}, {-(1e8 - 0.01), 1e8, 1e-3}};
    const QpAsNlpModel m = lp({0.0, 0.0, 0.0}, {100.0, 100.0, 0.1}, {}, ai, {-1e-3, -1e-3});
    ASSERT_LT(m.eval_ci(vec({-0.2, -0.2 + 1e-11, -0.1})).maxCoeff(), -5e-5) << "feasible";
    const SqpResult r = solve(m);
    ASSERT_TRUE(r.scaling.columns_active);
    EXPECT_NE(r.status, SolveStatus::kInfeasible) << r.message;
    EXPECT_FALSE(r.infeasibility_certified);
}

// One other line can write the word: SqpSolverImpl::map_status, for a QP status kInfeasible at the
// exit after a failed subproblem. No slope is read there. That it does not get that status is known
// from reading the driver only, no test shows it: run_major hands every kInfeasible to the elastic
// step first, whose answer replaces it or which ends in restoration. Whoever changes that order has
// to guard this line as well.
//
// THE EXIT TEST IS THE ONLY GUARD between restoration's sub-solve and the word. The sub-solve runs
// in the scaled columns and is not told their factors. Here x has the factor 2^-17 for the sake of
// a slack row, so the violation of 0.1 x + 1 <= 0 falls with slope 0.1 in the caller's units and
// 7.6e-7 in the sub-solve's, which calls the point optimal. The slope is a single term, not a
// difference of large ones; x = -10 is feasible.
TEST_P(SqpScaledVerdicts, ASlopeThatOnlyAColumnFactorHidesIsNoInfeasibility) {
    const QpAsNlpModel m = lp({0.0, 0.0}, {1e4, 0.1}, {}, {{0.1, 0.0}, {1e10, 1.0}}, {-1.0, 1e15});
    ASSERT_LE(m.eval_ci(vec({-20.0, 0.0})).maxCoeff(), 0.0) << "feasible";
    const SqpResult r = solve(m);
    ASSERT_TRUE(r.scaling.columns_active);
    ASSERT_LE(0.1 * r.scaling.column_min, 1e-6) << "the premise: hidden from the sub-solve";
    EXPECT_NE(r.status, SolveStatus::kInfeasible) << r.message;
    EXPECT_FALSE(r.infeasibility_certified);
}

} // namespace
