// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The rungs of the elastic ladder on the active-set kernel (ElasticRungKernel), which is where
// SqpSolverImpl::use_active_set_kernel(true) puts them, with the multiplier stop. What a
// rung without an answer does, and the order in which a refused main subproblem gets to the
// ladder. The refusals come in through KernelQpAdapterSeam (docs/testing.md); the solves behind
// them are real. Compiled only into hven_sqp_seam_tests.

#include <atomic>
#include <chrono>
#include <functional>
#include <limits>
#include <numeric>
#include <set>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/stop.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/kernel_qp_adapter.h>
#include <hven/detail/sqp/kernel_qp_adapter_seam.h>
#include <hven/detail/sqp/ladder_testing.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/experimental/options.h>
#include <hven/sqp/sqp_solver_types.h>

#include "model/support/hs_problems.h"
#include "sqp/support/two_variable_models.h"

namespace {

using namespace hven;
using namespace hven::detail;
using hven::detail::kernel::KernelReason;
using hven::detail::kernel::KernelResult;
using hven::detail::kernel::KernelStatus;
using hven::test_support::LineProblem;
using hven::test_support::TwoVariableModel;
using Seam = hven::detail::testing::KernelQpAdapterSeam;

constexpr double kInf = std::numeric_limits<double>::infinity();

class KernelElasticRungs : public ::testing::Test {
  protected:
    void SetUp() override { Seam::reset(); }
    void TearDown() override { Seam::reset(); }
};

void refuse(KernelResult &r) {
    r.status = KernelStatus::kNumericalError;
    r.reason = KernelReason::kFeasibilityUncertified;
}

Index refused(const ElasticKernelCounts &c) {
    return std::accumulate(c.refused.begin(), c.refused.end(), Index{0});
}

// ---------------------------------------------------------------- one ladder

// min g p  s.t.  p <= b, |p| <= 1
QpProblem one_row(double g, double b) {
    QpProblem qp;
    qp.H = SpMatRM(1, 1);
    qp.g = Vec::Constant(1, g);
    qp.Ae = SpMatRM(0, 1);
    qp.be = Vec(0);
    qp.Ai = SpMatRM(1, 1);
    qp.Ai.insert(0, 0) = 1.0;
    qp.Ai.makeCompressed();
    qp.bi = Vec::Constant(1, b);
    qp.lower = Vec::Constant(1, -1.0);
    qp.upper = Vec::Constant(1, 1.0);
    return qp;
}

struct Ladder {
    ElasticLadderReport report;
    ElasticKernelCounts rungs;
    ElasticStopCounts stop;
    SqpCounters counters;
};

Ladder climb(const QpProblem &qp, bool on_kernel = true, bool stop = true) {
    const SqpOptions opts;
    QpEngine engine(opts.qp, 0, linear::DensePolicy::kNever, QpExperimental{});
    KernelQpAdapter adapter(opts.qp);
    Ladder l;
    ElasticRungKernel kernel{adapter, nullptr, l.rungs};
    l.report = run_elastic_ladder(engine, qp, ElasticSeedSource{}, 10.0, opts, l.counters,
                                  std::nullopt, nullptr, nullptr, nullptr, kInf, -1, nullptr,
                                  nullptr, stop ? &l.stop : nullptr, on_kernel ? &kernel : nullptr);
    return l;
}

// p <= -2 with the objective -5000 p: the least violation is 1, at p = -1, and it takes a weight
// above 5000 to get there. Below it every rung ends at p = 0: the slack may not exceed the
// violation there, which is 2.
QpProblem steep() { return one_row(-5000.0, -2.0); }

TEST_F(KernelElasticRungs, ClimbAsTheWalksDo) {
    const Ladder kernel = climb(steep());
    const Ladder walk = climb(steep(), /*on_kernel=*/false);
    for (const Ladder *l : {&kernel, &walk}) {
        ASSERT_EQ(l->report.qp_status, QpStatus::kOptimal);
        EXPECT_EQ(l->report.rungs_climbed, 2);
        EXPECT_NEAR(l->report.slack_l1, 1.0, 1e-6);
        EXPECT_TRUE(l->report.weight_exhausted);
        EXPECT_EQ(l->stop.stops, 1);
    }
    EXPECT_EQ(kernel.rungs.asked, 3);
    EXPECT_EQ(kernel.rungs.optimal, 3);
    EXPECT_EQ(walk.rungs.asked, 0);
    EXPECT_GT(kernel.rungs.iterations, 0);
    EXPECT_EQ(kernel.counters.qp_minor_iters, kernel.rungs.iterations);
    EXPECT_EQ(kernel.counters.factorizations, kernel.rungs.factorizations);
}

// The kernel refuses for a missing proof where the walk ends. The rung before has an answer: the
// ladder ends with that one, and nothing says that its violation is the least.
TEST_F(KernelElasticRungs, ARefusedRungLeavesTheLastAnsweredOne) {
    Seam::on_result = [call = 0](int solve, KernelResult &r) mutable {
        call += solve == 1 ? 1 : 0;
        if (call == 2) {
            refuse(r);
        }
    };
    const Ladder l = climb(steep());
    ASSERT_EQ(l.report.qp_status, QpStatus::kOptimal);
    EXPECT_NEAR(l.report.slack_l1, 2.0, 1e-6);
    EXPECT_FALSE(l.report.weight_exhausted);
    EXPECT_FALSE(l.report.closed);
    EXPECT_EQ(l.rungs.asked, 2);
    EXPECT_EQ(l.rungs.optimal, 1);
    EXPECT_EQ(l.rungs.refused[static_cast<std::size_t>(KernelQpRefusal::kFeasibilityUncertified)],
              1);
    EXPECT_EQ(refused(l.rungs), 1);
    EXPECT_EQ(l.rungs.ended_by_last_answer, 1);
    EXPECT_EQ(l.rungs.ended_without_answer, 0);
    EXPECT_EQ(l.counters.qp_minor_iters, l.rungs.iterations);
}

TEST_F(KernelElasticRungs, ARefusedFirstRungIsAFailedLadder) {
    Seam::on_result = [](int, KernelResult &r) { refuse(r); };
    const Ladder l = climb(steep());
    EXPECT_EQ(l.report.qp_status, QpStatus::kNumericalError);
    EXPECT_FALSE(l.report.weight_exhausted);
    EXPECT_FALSE(l.report.closed);
    EXPECT_EQ(l.rungs.asked, 1);
    EXPECT_EQ(refused(l.rungs), 1);
    EXPECT_EQ(l.rungs.ended_by_last_answer, 0);
    EXPECT_EQ(l.rungs.ended_without_answer, 1);
    EXPECT_GT(l.rungs.iterations, 0);
    EXPECT_EQ(l.counters.qp_minor_iters, l.rungs.iterations);
}

// A rung has a point by construction. One that is called infeasible all the same, here because its
// box is empty, is a failed one and is counted: it says nothing of the subproblem.
TEST_F(KernelElasticRungs, ARungCalledInfeasibleIsAFailedOne) {
    QpProblem qp = steep();
    qp.lower(0) = 0.5;
    qp.upper(0) = 0.25;
    const Ladder l = climb(qp);
    EXPECT_EQ(l.rungs.infeasible, 1);
    EXPECT_EQ(refused(l.rungs), 0);
    EXPECT_EQ(l.report.qp_status, QpStatus::kNumericalError);
    EXPECT_FALSE(l.report.weight_exhausted);
    EXPECT_EQ(l.rungs.ended_without_answer, 1);
}

// p = 0, and the second row, -p <= -1e-7, is missed there by less than the NLP's tolerance and more
// than the QP's. Without a slack of its own it makes the rung infeasible for the kernel.
TEST_F(KernelElasticRungs, EveryRowThatTheKernelHoldsIsRelaxed) {
    QpProblem qp = one_row(0.0, -2.0);
    qp.lower(0) = 0.0;
    qp.upper(0) = 0.0;
    qp.Ai = SpMatRM(2, 1);
    qp.Ai.insert(0, 0) = 1.0;
    qp.Ai.insert(1, 0) = -1.0;
    qp.Ai.makeCompressed();
    qp.bi = Vec{{-2.0, -1e-7}};
    const Ladder l = climb(qp);
    EXPECT_EQ(l.rungs.infeasible, 0);
    ASSERT_EQ(l.report.qp_status, QpStatus::kOptimal);
    EXPECT_NEAR(l.report.slack_l1, 2.0, 1e-6);
}

// The objective -5e7 p pays only at the last weight, 1e8, where the violation falls from 2 to 1.
// That gain says that the weight still helps; the multipliers prove that it cannot any more.
TEST_F(KernelElasticRungs, TheProofIsAskedAtTheLastWeightToo) {
    for (const bool on_kernel : {true, false}) {
        const Ladder with = climb(one_row(-5e7, -2.0), on_kernel);
        ASSERT_EQ(with.report.qp_status, QpStatus::kOptimal);
        EXPECT_EQ(with.report.rungs_climbed, 6);
        EXPECT_NEAR(with.report.slack_l1, 1.0, 1e-6);
        EXPECT_EQ(with.stop.stops, 1);
        EXPECT_TRUE(with.report.weight_exhausted);
        const Ladder without = climb(one_row(-5e7, -2.0), on_kernel, /*stop=*/false);
        EXPECT_NEAR(without.report.slack_l1, 1.0, 1e-6);
        EXPECT_FALSE(without.report.weight_exhausted);
    }
}

// The same row beside a variable y in [0, 1] with -y^2 / 2: at y = 0 the slope is 0, and only the
// curvature leads down. The main subproblem goes to y = 1. A rung does not look for that.
TEST_F(KernelElasticRungs, DoNotLookForAWayDown) {
    QpProblem qp = one_row(0.0, 0.0);
    qp.H = SpMatRM(2, 2);
    qp.H.insert(1, 1) = -1.0;
    qp.H.makeCompressed();
    qp.g = Vec::Zero(2);
    qp.Ae = SpMatRM(0, 2);
    qp.Ai = SpMatRM(1, 2);
    qp.Ai.insert(0, 0) = 1.0;
    qp.Ai.makeCompressed();
    qp.lower = Vec{{-1.0, 0.0}};
    qp.upper = Vec{{1.0, 1.0}};
    Index calls = 0;
    Index searches = 0;
    Index released = 0;
    Seam::on_result = [&](int, KernelResult &r) {
        ++calls;
        searches += r.search.searches;
        released += r.search.released_sides;
    };
    KernelQpAdapter adapter(SqpOptions{}.qp);
    const KernelQpAnswer main = adapter.solve({.qp = qp, .radius = 10.0});
    ASSERT_TRUE(main.usable()) << to_string(main.refusal);
    EXPECT_EQ(main.solution.x(1), 1.0);
    EXPECT_GT(searches, 0);
    EXPECT_EQ(released, 1);
    calls = searches = 0;
    qp.bi(0) = -2.0;
    const Ladder l = climb(qp);
    EXPECT_GT(l.rungs.asked, 0);
    EXPECT_GT(calls, 0);
    EXPECT_EQ(searches, 0);
}

// ---------------------------------------------------------------- whole solves

SqpOptions quiet(double radius = 10.0) {
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    o.trust_region_initial = radius;
    return o;
}

struct Solved : SqpResult {
    MainKernelCounts kernel;
    ElasticKernelCounts rungs;
    ElasticStopCounts stop;
    InnerFailures inner;
    Index walks(InnerPlace p) const { return inner.walks[static_cast<std::size_t>(p)]; }
    Index ladders() const { return counters.elastic_activations; }
};

template <class... Args> Solved solve_with(SqpSolver &s, const NlpModel &m, Args &&...args) {
    Solved r{s.solve(problem_ref(m), m.start_point(), std::forward<Args>(args)...), {}, {}, {}, {}};
    const SqpSolverImpl &impl = SqpSolverAccess::impl(s);
    r.kernel = impl.kernel_counts();
    r.rungs = impl.elastic_kernel_counts();
    r.stop = impl.elastic_stop_counts();
    r.inner = impl.inner_failures();
    return r;
}

Solved solve(const NlpModel &m, const SqpOptions &o = quiet()) {
    SqpSolver s(o);
    SqpSolverAccess::impl(s).use_active_set_kernel(true);
    return solve_with(s, m);
}

// The row x0 + x1 = 2 cannot be met within 0.5 of (0, 0).
LineProblem far_line() { return LineProblem(0.0, 0.0); }

constexpr double kTimeLimitSeconds = 2.0;

// Waits past a 2 s limit whose clock started no later than `start`.
void wait_past_the_limit(const std::chrono::steady_clock::time_point &start) {
    std::this_thread::sleep_until(start + std::chrono::seconds(2) + std::chrono::milliseconds(50));
}

// The answer of a rung in the iteration of the deadline is usable; the solve still ends at the
// major's start once the ladder has returned, with no trial formed.
TEST_F(KernelElasticRungs, ADeadlineInARungEndsTheSolve) {
    SqpOptions o = quiet(0.5);
    o.common.time_limit_seconds = kTimeLimitSeconds;
    const LineProblem m = far_line();
    std::chrono::steady_clock::time_point start;
    Index calls = 0;
    Seam::on_result = [&](int, KernelResult &) {
        ++calls;
        if (calls == 1) {
            start = std::chrono::steady_clock::now();
        } else if (calls == 2) {
            wait_past_the_limit(start);
        }
    };
    const Solved r = solve(m, o);
    EXPECT_EQ(r.status, SolveStatus::kTimeLimit);
    EXPECT_EQ(r.stop_reason, StopReason::kNone);
    EXPECT_NE(r.message.find("time limit reached (time_limit_seconds = 2)"), std::string::npos);
    EXPECT_GE(r.rungs.asked, 1);
    EXPECT_GT(r.rungs.iterations, 0);
    EXPECT_TRUE(r.x.isZero(0.0));
    EXPECT_EQ(r.counters.major_iters, 0);
    EXPECT_EQ(r.iterations, 0);
    EXPECT_EQ(r.counters.steps_accepted + r.counters.rejected_steps, 0);
    EXPECT_EQ(r.walks(InnerPlace::kElasticWalk), 0);
    EXPECT_EQ(r.counters.restoration_entries, 0);
}

TEST_F(KernelElasticRungs, RungsUseTheKernelStopAndCountTheirWork) {
    SqpSolver s(quiet(0.5));
    SqpSolverAccess::impl(s).use_active_set_kernel(true);
    Index iterations = 0;
    // Twice: the counts are of one solve, and the second one starts as the first did.
    for (int i = 0; i < 2; ++i) {
        const Solved r = solve_with(s, far_line());
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        ASSERT_GE(r.ladders(), 1);
        EXPECT_GE(r.rungs.asked, r.ladders());
        EXPECT_EQ(r.rungs.optimal, r.rungs.asked);
        EXPECT_GE(r.stop.stops, 1) << "the stop comes with the kernel";
        EXPECT_EQ(r.walks(InnerPlace::kElasticWalk), 0);
        EXPECT_EQ(r.counters.qp_minor_iters, r.kernel.iterations + r.rungs.iterations);
        if (i == 0) {
            iterations = r.rungs.iterations;
        }
        EXPECT_EQ(r.rungs.iterations, iterations);
    }
}

// min 1/2 x0^2 - x0 - x1^2 / 8  s.t.  x0 + x1 = 2: H is indefinite, but not along the row.
struct SaddleOnALine final : TwoVariableModel {
    SaddleOnALine() : TwoVariableModel(0.0, 0.0, 10.0) {}
    double f(double a, double b) const override { return 0.5 * a * a - a - 0.125 * b * b; }
    Vec g(double a, double b) const override { return pair(a - 1.0, -0.25 * b); }
    double c(double a, double b) const override { return a + b - 2.0; }
    Vec row(double, double) const override { return pair(1.0, 1.0); }
    Vec curvature(double, double, double s, double) const override { return pair(s, -0.25 * s); }
};

// The experimental key reaches the adapter of the rungs too, and changes nothing but its word.
TEST_F(KernelElasticRungs, CertifyTheirAnswersIfAsked) {
    int certified = 0;
    Seam::on_result = [&](int, KernelResult &r) {
        if (r.x.size() > 2 && r.finished) {
            certified += r.finished->report == cert::SecondOrder::kCertified ? 1 : 0;
        }
    };
    SqpOptions o = quiet(0.5);
    const Solved plain = solve(SaddleOnALine(), o);
    EXPECT_EQ(plain.status, SolveStatus::kOptimal) << plain.message;
    EXPECT_GE(plain.rungs.asked, 1);
    EXPECT_EQ(certified, 0);
    o.experimental.set<experimental::SqpCertifySecondOrder>(true);
    const Solved asked = solve(SaddleOnALine(), o);
    EXPECT_GT(certified, 0);
    EXPECT_EQ(asked.status, plain.status);
    EXPECT_EQ(asked.x, plain.x);
    EXPECT_EQ(asked.counters.qp_minor_iters, plain.counters.qp_minor_iters);
    EXPECT_EQ(asked.counters.factorizations, plain.counters.factorizations);
}

// Nor does the kernel of the rungs keep anything from one solve to the next: neither its labels nor
// its basis, which would show in the number of its factorizations.
TEST_F(KernelElasticRungs, ASecondSolveOnTheSameSolverIsTheFirstAgain) {
    int compared = 0;
    for (const int n : {7, 40, 77, 79}) {
        const auto p = test_support::make_hs(n);
        for (const double shift : {0.0, 0.5, -1.0, 2.0}) {
            for (const double radius : {0.1, 1.0}) {
                SCOPED_TRACE(::testing::Message() << n << ", " << shift << ", " << radius);
                Vec x0 = p.model->start_point();
                for (Index j = 0; j < x0.size(); ++j) {
                    x0(j) += j % 2 == 0 ? shift : -shift;
                }
                SqpSolver s(quiet(radius));
                SqpSolverAccess::impl(s).use_active_set_kernel(true);
                const auto once = [&] {
                    const SqpResult r = s.solve(problem_ref(*p.model), x0);
                    return std::pair(r, SqpSolverAccess::impl(s).elastic_kernel_counts());
                };
                const auto [first, rungs] = once();
                const auto [second, again] = once();
                compared += rungs.asked > 0 ? 1 : 0;
                EXPECT_EQ(second.status, first.status);
                EXPECT_EQ(second.x, first.x);
                EXPECT_EQ(again.asked, rungs.asked);
                EXPECT_EQ(again.iterations, rungs.iterations);
                EXPECT_EQ(again.factorizations, rungs.factorizations);
            }
        }
    }
    EXPECT_GE(compared, 8);
}

// A restoration phase of the kernel climbs no ladder here: judged by the violation every iterate of
// it has its slacks in closed form, so every subproblem has a point (restoration.h). A rung of such
// a phase, and a stop in it, are tested in test_kernel_restoration_seams.cpp.
TEST_F(KernelElasticRungs, APhaseJudgedByTheViolationClimbsNoLadder) {
    const auto p = test_support::make_hs(77);
    SqpSolver s(quiet(10.0));
    SqpSolverAccess::impl(s).use_active_set_kernel(true);
    (void)s.solve(problem_ref(*p.model), Vec{{0.4, -4.4, 3.6, -0.8, -3.2}});
    const SqpSolverImpl &impl = SqpSolverAccess::impl(s);
    ASSERT_FALSE(impl.restoration_kernel_counts().empty()) << "no restoration";
    for (const auto &run : impl.restoration_kernel_counts()) {
        EXPECT_GE(run.main.asked, 1);
        EXPECT_EQ(run.elastic.asked, 0);
    }
    EXPECT_EQ(impl.inner_failures()
                  .walks_in_restoration[static_cast<std::size_t>(InnerPlace::kElasticWalk)],
              0);
}

TEST_F(KernelElasticRungs, StayWithTheTierOrTheWalkWhereThoseAreAsked) {
    SqpOptions o = quiet(0.5);
    o.advanced.elastic_rung_engine = SqpElasticRungEngine::kTier;
    const Solved tier = solve(far_line(), o);
    ASSERT_GE(tier.ladders(), 1);
    EXPECT_EQ(tier.rungs.asked, 0);
    o = quiet(0.5);
    o.hessian_mode = SqpHessianMode::kLbfgsDamped;
    const Solved lifted = solve(far_line(), o);
    ASSERT_GE(lifted.ladders(), 1);
    EXPECT_EQ(lifted.rungs.asked, 0);
}

// The options of the subproblems are the rungs' too, also after set_options.
TEST_F(KernelElasticRungs, FollowSetOptions) {
    SqpOptions one_step = quiet(0.5);
    one_step.qp.max_iterations = 1;
    SqpSolver s(quiet(0.5));
    SqpSolverAccess::impl(s).use_active_set_kernel(true);
    ASSERT_EQ(refused(solve_with(s, far_line()).rungs), 0);
    s.set_options(one_step);
    const Solved r = solve_with(s, far_line());
    ASSERT_GE(r.rungs.asked, 1);
    EXPECT_GE(r.rungs.refused[static_cast<std::size_t>(KernelQpRefusal::kIterationLimit)], 1);
}

// A stop that arrives in a rung ends the solve there.
TEST_F(KernelElasticRungs, AStopEndsTheSolve) {
    StopSource source;
    int in_rungs = 0;
    Seam::on_result = [&](int, KernelResult &r) {
        if (r.x.size() > 2) {
            ++in_rungs;
            source.request_stop();
            r.status = KernelStatus::kIterationLimit;
            r.reason = KernelReason::kStopRequested;
        }
    };
    SolveBudget budget;
    budget.stop = source.token();
    SqpSolver s(quiet(0.5));
    SqpSolverAccess::impl(s).use_active_set_kernel(true);
    const Solved r = solve_with(s, far_line(), budget);
    EXPECT_EQ(in_rungs, 1);
    EXPECT_EQ(r.status, SolveStatus::kInterrupted);
    EXPECT_EQ(r.stop_reason, StopReason::kStopRequested);
}

// The stop flag reaches the kernel in a rung: it is up before the rung begins, and the rung sees
// it.
TEST_F(KernelElasticRungs, ARungSeesTheStopFlag) {
    const SqpOptions opts;
    QpEngine engine(opts.qp, 0, linear::DensePolicy::kNever, QpExperimental{});
    KernelQpAdapter adapter(opts.qp);
    ElasticKernelCounts counts;
    const std::atomic<bool> up{true};
    ElasticRungKernel kernel{adapter, &up, counts};
    SqpCounters counters;
    (void)run_elastic_ladder(engine, steep(), ElasticSeedSource{}, 10.0, opts, counters,
                             std::nullopt, nullptr, nullptr, nullptr, kInf, -1, nullptr, nullptr,
                             nullptr, &kernel);
    EXPECT_EQ(counts.refused[static_cast<std::size_t>(KernelQpRefusal::kStopped)], 1);
}

// ---------------------------------------------------------------- the order after a refusal

void put_off_the_rows(KernelResult &r) {
    for (double &x : r.x) {
        x += 100.0;
    }
}

// Refuses every call for the main subproblem, which has two variables, and hands the result of the
// k-th to `change`.
void refuse_the_main_calls(std::function<void(int, KernelResult &)> change) {
    Seam::on_result = [change = std::move(change), call = 0](int solve, KernelResult &r) mutable {
        if (r.x.size() == 2) {
            call += solve == 1 ? 1 : 0;
            change(call, r);
            refuse(r);
        }
    };
}

// Off the rows, with no point to try: a smaller radius and a cold start, where the kernel is asked
// again, and then the ladder, on the kernel too. The question to the walk's
// other algebra is not asked.
TEST_F(KernelElasticRungs, ComeAfterTheRetries) {
    refuse_the_main_calls([](int, KernelResult &r) { put_off_the_rows(r); });
    const Solved r = solve(far_line());
    ASSERT_GE(r.ladders(), 1);
    EXPECT_GE(r.rungs.asked, 1);
    EXPECT_EQ(r.counters.diagnostics.qp_retry_rung_algebra, 0);
    EXPECT_EQ(r.counters.diagnostics.qp_retry_rung_regularization, 0);
    EXPECT_GE(
        r.counters.diagnostics.qp_retry_rung_shrink + r.counters.diagnostics.qp_retry_rung_cold, 1);
    EXPECT_EQ(r.walks(InnerPlace::kWalk), 0);
    EXPECT_EQ(r.walks(InnerPlace::kElasticWalk), 0);
}

// The step of a ladder is its own: what the kernel promised for the refused subproblem is not kept.
TEST_F(KernelElasticRungs, KeepNoPromiseOfTheRefusedSubproblem) {
    refuse_the_main_calls([](int, KernelResult &r) {
        put_off_the_rows(r);
        r.fall_since_left = 1e300;
    });
    const Solved r = solve(far_line(), quiet(0.1));
    ASSERT_GE(r.ladders(), 2);
    EXPECT_EQ(r.kernel.descents_withheld, 0);
}

// Nor is a point that the kernel had left on its way to that refusal: a ladder's step that is
// rejected leaves the multipliers as they are.
TEST_F(KernelElasticRungs, ARejectedStepOfTheLadderTakesNoMultipliers) {
    const auto p = test_support::make_hs(7);
    std::set<int> ahead; // the refused calls before a ladder
    const auto run = [&](bool leaves) {
        int call = 0;
        Seam::on_result = [&, leaves](int solve, KernelResult &r) {
            if (static_cast<Index>(r.x.size()) != p.model->n()) {
                if (!leaves) {
                    ahead.insert(call);
                }
                return;
            }
            call += solve == 1 ? 1 : 0;
            put_off_the_rows(r);
            if (leaves && ahead.count(call) > 0) {
                r.fall_since_left = 1.0;
                r.left_end = {r.x, r.labels, std::vector<double>(r.row_multipliers.size(), -1e3),
                              r.bound_multipliers};
            }
            refuse(r);
        };
        return solve(*p.model, quiet(20.0));
    };
    const Solved plain = run(false);
    ASSERT_GT(plain.counters.rejected_steps, plain.ladders()) << "one retry each, and a ladder's";
    const Solved left = run(true);
    EXPECT_EQ(left.counters.major_iters, plain.counters.major_iters);
    EXPECT_EQ(left.x, plain.x);
    EXPECT_EQ(left.lambda, plain.lambda);
}

// The last refusal comes with a good point. It is tried before the ladder relaxes the rows that it
// stands on, and taken: no ladder.
TEST_F(KernelElasticRungs, ComeAfterTheKernelsLastPoint) {
    int main_calls = 0;
    int ahead_of_the_ladder = 0;
    Seam::on_result = [&](int solve, KernelResult &r) {
        if (r.x.size() > 2) {
            ahead_of_the_ladder = ahead_of_the_ladder == 0 ? main_calls : ahead_of_the_ladder;
            return;
        }
        main_calls += solve == 1 ? 1 : 0;
        put_off_the_rows(r);
        refuse(r);
    };
    ASSERT_GE(solve(far_line()).ladders(), 1);
    ASSERT_GE(ahead_of_the_ladder, 2);
    refuse_the_main_calls([&](int call, KernelResult &r) {
        if (call != ahead_of_the_ladder) {
            put_off_the_rows(r);
        }
    });
    const Solved r = solve(far_line());
    EXPECT_EQ(r.ladders(), 0);
    EXPECT_EQ(r.kernel.last_points_accepted, 1);
    EXPECT_EQ(r.counters.diagnostics.qp_failure_steps_accepted, 1);
}

// min 1/2 |x|^2 - 5 x0  s.t.  x0 + 1000 x1^2 = 2, from (0, 0), where the linearized row is x0 = 2.
struct BentRow final : TwoVariableModel {
    BentRow() : TwoVariableModel(0.0, 0.0, 10.0) {}
    double f(double a, double b) const override { return 0.5 * (a * a + b * b) - 5.0 * a; }
    Vec g(double a, double b) const override { return pair(a - 5.0, b); }
    double c(double a, double b) const override { return a + 1000.0 * b * b - 2.0; }
    Vec row(double, double b) const override { return pair(1.0, 2000.0 * b); }
    Vec curvature(double, double, double s, double l) const override {
        return pair(s, s + 2000.0 * l);
    }
};

// A point on the linearized row that violates the true one by 1000 is tried, once for each refusal,
// and not taken. The major is then the ladder's.
TEST_F(KernelElasticRungs, FollowAPointThatIsNotTaken) {
    int main_calls = 0;
    Seam::on_result = [&](int solve, KernelResult &r) {
        if (r.x.size() == 2 && main_calls >= 0) {
            main_calls += solve == 1 ? 1 : 0;
            r.x = {2.0, 1.0};
            refuse(r);
        } else {
            main_calls = -1; // the ladder is reached: everything is answered from here on
        }
    };
    const Solved r = solve(BentRow());
    EXPECT_EQ(main_calls, -1);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_GE(r.ladders(), 1);
    EXPECT_GE(r.kernel.last_points, 1);
    EXPECT_EQ(r.kernel.last_points_judged, r.kernel.last_points);
    EXPECT_EQ(r.kernel.last_points_accepted, 0);
    EXPECT_EQ(r.walks(InnerPlace::kWalk), 0);
}

// A subproblem that is proved infeasible is not retried.
TEST_F(KernelElasticRungs, ComeAtOnceAfterAProofOfInfeasibility) {
    const Solved r = solve(far_line(), quiet(0.5));
    ASSERT_GE(r.ladders(), 1);
    EXPECT_EQ(r.kernel.infeasible, r.ladders());
    EXPECT_EQ(r.counters.diagnostics.qp_retry_rung_shrink, 0);
    EXPECT_EQ(r.counters.diagnostics.qp_retry_rung_cold, 0);
    EXPECT_EQ(r.kernel.last_points_judged, 0);
}

// No verdict rests on a rung without an answer: with every rung refused, or all from the second on,
// a problem that has a solution is never called infeasible.
TEST_F(KernelElasticRungs, NoVerdictRestsOnARungWithoutAnAnswer) {
    for (const int from : {1, 2}) {
        Seam::on_result = [from, call = 0](int solve, KernelResult &r) mutable {
            if (r.x.size() > 2) {
                call += solve == 1 ? 1 : 0;
                if (call >= from) {
                    refuse(r);
                }
            }
        };
        const Solved r = solve(far_line(), quiet(0.1));
        EXPECT_GE(refused(r.rungs), 1);
        EXPECT_NE(r.status, SolveStatus::kInfeasible) << r.message;
    }
}

// ---------------------------------------------------------------- a refused rung that is lower

// Makes the reading of a rung, the call-th one counted from 1 or every one for call 0, a kInexact
// one that the rule of acceptance refuses: a stationarity far too large.
void read_as_far_from_a_minimizer(int call) {
    Seam::on_reading = [call, seen = 0](bool freed, TerminalCertificate &cert) mutable {
        if (hven::detail::testing::SqpLadderSeam::sub_driver_depth > 0) {
            return; // a restoration phase reads its own answers
        }
        seen += freed ? 0 : 1;
        if (call == 0 || seen == call) {
            cert.holds = false;
            cert.reason = QpCertificateRefusal::kStationarity;
            cert.failed = 1u << static_cast<unsigned>(QpCertificateRefusal::kStationarity);
            cert.stationarity = 1.0;
        }
    };
}

TEST_F(KernelElasticRungs, ARefusedRungThatIsLowerIsTaken) {
    read_as_far_from_a_minimizer(2);
    const Ladder l = climb(steep());
    ASSERT_EQ(l.report.qp_status, QpStatus::kOptimal);
    EXPECT_NEAR(l.report.slack_l1, 1.0, 1e-6);
    EXPECT_EQ(refused(l.rungs), 0);
    EXPECT_EQ(l.rungs.inexact, 1);
    EXPECT_EQ(l.rungs.taken_refused, 1);
    EXPECT_EQ(l.rungs.ended_by_last_answer, 0);
    EXPECT_EQ(l.counters.diagnostics.qp_inexact_accepted_elastic, 1);
    EXPECT_EQ(l.counters.diagnostics.qp_inexact_accepted_stationarity, 1);
    EXPECT_EQ(l.counters.diagnostics.qp_inexact_refused_residual, 0);
}

// The box is the point 0: nothing is to be gained over 0, so the rung has failed.
TEST_F(KernelElasticRungs, ARefusedRungThatIsNotLowerIsAFailedOne) {
    QpProblem qp = one_row(0.0, -2.0);
    qp.lower(0) = 0.0;
    qp.upper(0) = 0.0;
    read_as_far_from_a_minimizer(0);
    const Ladder l = climb(qp);
    EXPECT_EQ(l.report.qp_status, QpStatus::kNumericalError);
    EXPECT_EQ(l.rungs.taken_refused, 0);
    EXPECT_EQ(l.rungs.refused[static_cast<std::size_t>(KernelQpRefusal::kInexactRefused)], 1);
    EXPECT_EQ(l.rungs.ended_without_answer, 1);
}

// A rung whose answer only lacks its second order is refused all the same, unlike a main
// subproblem of the kernel alone: it is marked, and no evidence rests on it.
TEST_F(KernelElasticRungs, ARungWithoutItsSecondOrderIsMarkedAndNoEvidence) {
    const Ladder answered = climb(steep(), /*on_kernel=*/true, /*stop=*/false);
    EXPECT_TRUE(answered.report.weight_exhausted);
    Seam::on_reading = [](bool, TerminalCertificate &cert) {
        cert.holds = false;
        cert.reason = QpCertificateRefusal::kSecondOrderUnverified;
        cert.failed = 1u << static_cast<unsigned>(QpCertificateRefusal::kSecondOrderUnverified);
        cert.nonconvex = true;
        cert.inertia_trusted = false;
        cert.curvature = -1.0;
    };
    const Ladder unverified = climb(steep(), /*on_kernel=*/true, /*stop=*/false);
    ASSERT_EQ(unverified.report.qp_status, QpStatus::kOptimal);
    EXPECT_EQ(unverified.rungs.taken_refused, unverified.rungs.asked);
    EXPECT_FALSE(unverified.report.weight_exhausted);
}

// The evidence at the last weight is not read off a rung that is taken although it is refused; the
// proof of the multiplier stop is, since it needs no minimizer.
TEST_F(KernelElasticRungs, ATakenRungIsNoEvidenceThatTheWeightIsExhausted) {
    const Ladder answered = climb(steep(), /*on_kernel=*/true, /*stop=*/false);
    EXPECT_TRUE(answered.report.weight_exhausted);
    read_as_far_from_a_minimizer(0);
    const Ladder taken = climb(steep(), /*on_kernel=*/true, /*stop=*/false);
    ASSERT_EQ(taken.report.qp_status, QpStatus::kOptimal);
    EXPECT_EQ(taken.rungs.taken_refused, taken.rungs.asked);
    EXPECT_FALSE(taken.report.weight_exhausted);
    Seam::reset();
    read_as_far_from_a_minimizer(0);
    const Ladder proved = climb(steep());
    EXPECT_EQ(proved.stop.stops, 1);
    EXPECT_TRUE(proved.report.weight_exhausted);
}

// An adapter's request takes such a step only where it asks for that: 0 meets the row, and the step
// to p = 0.5 is lower than 0.
TEST_F(KernelElasticRungs, ARefusedStepIsTakenOnlyWhereTheRequestAsks) {
    const SqpOptions opts;
    const QpProblem qp = one_row(-1.0, 0.5);
    const QpInexactBounds bounds = qp_inexact_bounds(opts.qp, 1e-6, 1e-6);
    read_as_far_from_a_minimizer(0);
    for (const bool take : {false, true}) {
        KernelQpAdapter adapter(opts.qp);
        const KernelQpAnswer a = adapter.solve(
            {.qp = qp, .inexact = &bounds, .compare_with_zero = false, .take_lower_step = take});
        EXPECT_EQ(a.usable(), take);
        EXPECT_EQ(a.taken_refused, take);
        if (!take) {
            EXPECT_EQ(a.refusal, KernelQpRefusal::kInexactRefused);
        }
    }
}

// The row 0 * p <= -1 holds nowhere. A rung can lower the objective, not the violation.
QpProblem constant_row() {
    QpProblem qp = one_row(-1.0, -1.0);
    qp.Ai.coeffRef(0, 0) = 0.0;
    return qp;
}

// The rung closes the rows and is taken although the rule refuses its answer: its step is the
// ladder's, its prices are not verified and the project zeroes them.
TEST_F(KernelElasticRungs, ATakenRungThatClosesTheRowsKeepsOnlyItsStep) {
    read_as_far_from_a_minimizer(0);
    const QpProblem qp = one_row(-1.0, 0.5);
    const Ladder l = climb(qp);
    ASSERT_EQ(l.report.qp_status, QpStatus::kOptimal);
    EXPECT_GE(l.rungs.taken_refused, 1);
    EXPECT_EQ(l.rungs.optimal, 0);
    EXPECT_TRUE(l.report.closed);
    EXPECT_FALSE(l.report.prices_verified);
    EXPECT_TRUE(l.report.taken_for_step);
    const SqpElasticLadderRow row = make_elastic_ladder_row(
        l.report, SqpElasticEntry::kVerifiedInfeasible, QpStatus::kOptimal, l.report.usable);
    EXPECT_EQ(row.rung_status, QpStatus::kInexact);
    ASSERT_EQ(l.report.qs_e.x.size(), 1);
    EXPECT_NEAR(l.report.qs_e.x(0), 0.5, 1e-12);
    ASSERT_EQ(l.report.qs_e.lambda_i.size(), 1);
    EXPECT_NEAR(l.report.qs_e.lambda_i(0), 1.0, 1e-6);
    const QpSolution step =
        elastic_project(l.report.elastic, qp, l.report.qs_e, l.report.prices_verified);
    EXPECT_NEAR(step.x(0), 0.5, 1e-12);
    EXPECT_TRUE(step.lambda_i.isZero(0.0));
    EXPECT_TRUE(step.z.isZero(0.0));
    EXPECT_EQ(step.ineq_active, l.report.qs_e.ineq_active);
    // The old carry, on the same rung, would have passed the refused price through.
    const QpSolution carried =
        elastic_project(l.report.elastic, qp, l.report.qs_e, l.report.closed);
    EXPECT_NEAR(carried.lambda_i(0), l.report.qs_e.lambda_i(0), 0.0);
}

// A closed rung the rule accepts hands its multipliers over as before.
TEST_F(KernelElasticRungs, AClosedAcceptedRungHandsItsMultipliersOver) {
    const QpProblem qp = one_row(-1.0, 0.5);
    const Ladder l = climb(qp);
    ASSERT_EQ(l.report.qp_status, QpStatus::kOptimal);
    EXPECT_EQ(l.rungs.taken_refused, 0);
    EXPECT_TRUE(l.report.closed);
    EXPECT_TRUE(l.report.prices_verified);
    ASSERT_EQ(l.report.qs_e.lambda_i.size(), 1);
    EXPECT_NEAR(l.report.qs_e.lambda_i(0), 1.0, 1e-6);
    const QpSolution step =
        elastic_project(l.report.elastic, qp, l.report.qs_e, l.report.prices_verified);
    EXPECT_NEAR(step.x(0), 0.5, 1e-12);
    EXPECT_TRUE((step.lambda_i.array() == l.report.qs_e.lambda_i.array()).all());
    EXPECT_GT(std::abs(step.lambda_i(0)), 0.5);
}

// A taken rung whose step neither closes the rows nor lowers the violation is dropped; the
// accepted rung before it is handed back with taken false, so its prices are the verified ones.
TEST_F(KernelElasticRungs, ADroppedTakenRungHandsBackTheAcceptedOnesMultipliers) {
    struct LadderSeamGuard {
        LadderSeamGuard() { detail::testing::SqpLadderSeam::reset(); }
        ~LadderSeamGuard() { detail::testing::SqpLadderSeam::reset(); }
    } const ladder_guard;
    const QpProblem qp = constant_row();
    const double start_rho = 1e7;
    const auto run = [&](double rho_0) {
        const SqpOptions opts;
        QpEngine engine(opts.qp, 0, linear::DensePolicy::kNever, QpExperimental{});
        KernelQpAdapter adapter(opts.qp);
        Ladder l;
        ElasticRungKernel kernel{adapter, nullptr, l.rungs};
        l.report = run_elastic_ladder(engine, qp, ElasticSeedSource{}, 10.0, opts, l.counters,
                                      std::optional<double>(rho_0), nullptr, nullptr, nullptr, kInf,
                                      -1, nullptr, nullptr, &l.stop, &kernel);
        return l;
    };

    // Control: the second rung has no answer, so the ladder's own fallback hands the first back.
    detail::testing::SqpLadderSeam::off_rows_inloop_rungs = 1;
    detail::testing::SqpLadderSeam::report_reads_slacks_only = true;
    Seam::on_result = [call = 0](int solve, KernelResult &r) mutable {
        call += solve == 1 ? 1 : 0;
        if (call == 2) {
            refuse(r);
        }
    };
    const Ladder control = run(start_rho);
    ASSERT_EQ(control.report.qp_status, QpStatus::kOptimal);
    ASSERT_EQ(control.rungs.taken_refused, 0);
    EXPECT_TRUE(control.report.closed);
    EXPECT_TRUE(control.report.prices_verified);
    ASSERT_EQ(control.report.qs_e.lambda_i.size(), 1);
    ASSERT_GT(std::abs(control.report.qs_e.lambda_i(0)), 0.0);
    const QpSolution control_step = elastic_project(control.report.elastic, qp, control.report.qs_e,
                                                    control.report.prices_verified);
    ASSERT_GT(std::abs(control_step.lambda_i(0)), 0.0);

    // The second rung is refused as inexact, taken for its step and dropped at the end.
    Seam::reset();
    detail::testing::SqpLadderSeam::off_rows_inloop_rungs = 1;
    detail::testing::SqpLadderSeam::report_reads_slacks_only = true;
    read_as_far_from_a_minimizer(2);
    const Ladder l = run(start_rho);
    ASSERT_EQ(l.report.qp_status, QpStatus::kOptimal);
    EXPECT_EQ(l.rungs.taken_refused, 1);
    EXPECT_TRUE(l.report.closed);
    EXPECT_TRUE(l.report.prices_verified);
    EXPECT_EQ(l.report.qs_e.x, control.report.qs_e.x);
    ASSERT_EQ(l.report.qs_e.lambda_i.size(), 1);
    EXPECT_EQ(l.report.qs_e.lambda_i, control.report.qs_e.lambda_i);
    const QpSolution step =
        elastic_project(l.report.elastic, qp, l.report.qs_e, l.report.prices_verified);
    EXPECT_TRUE((step.lambda_i.array() == control_step.lambda_i.array()).all());
    EXPECT_GT(std::abs(step.lambda_i(0)), 0.0);
}

// A step that only lowers the objective is good for climbing on and is not handed back: a taken
// rung that keeps that mark is what the ladder falls back to when the next one has no answer.
TEST_F(KernelElasticRungs, TheFallBackToATakenRungKeepsItsMark) {
    read_as_far_from_a_minimizer(1);
    Seam::on_result = [call = 0](int solve, KernelResult &r) mutable {
        call += solve == 1 ? 1 : 0;
        if (call == 2) {
            refuse(r);
        }
    };
    const Ladder l = climb(constant_row(), /*on_kernel=*/true, /*stop=*/false);
    EXPECT_EQ(l.rungs.taken_refused, 1);
    EXPECT_EQ(refused(l.rungs), 1);
    EXPECT_EQ(l.report.qp_status, QpStatus::kNumericalError);
    EXPECT_FALSE(l.report.usable);
    EXPECT_FALSE(l.report.weight_exhausted);
}

// min -5000 x  s.t.  x + 2 <= 0, |x| <= 1. The first QP is infeasible. At the
// weight 100 the first rung uses all of its slack and stops at x = 0; the ladder climbs on.
struct SteepPoint final : NlpModel {
    Vec lo = Vec::Constant(1, -1.0);
    Vec up = Vec::Constant(1, 1.0);
    Index n() const override { return 1; }
    Index me() const override { return 0; }
    Index mi() const override { return 1; }
    double eval_f(const Vec &x) const override { return -5000.0 * x(0); }
    Vec eval_grad(const Vec &) const override { return Vec::Constant(1, -5000.0); }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override { return Vec::Constant(1, x(0) + 2.0); }
    SpMatRM eval_hess(const Vec &, double, const Vec &, const Vec &) const override {
        return SpMatRM(1, 1);
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 1); }
    SpMatRM eval_jac_i(const Vec &) const override {
        SpMatRM j(1, 1);
        j.insert(0, 0) = 1.0;
        j.makeCompressed();
        return j;
    }
    const Vec &lower() const override { return lo; }
    const Vec &upper() const override { return up; }
    Vec start_point() const override { return Vec::Zero(1); }
};

TEST_F(KernelElasticRungs, FirstRungsStartFromFailedEndOncePerLadder) {
    SqpOptions o = quiet(10.0);
    o.common.max_iterations = 1;
    const Solved r = solve(SteepPoint(), o);
    ASSERT_GE(r.ladders(), 1);
    EXPECT_GE(r.counters.diagnostics.elastic_escalations, 1);
    EXPECT_GT(r.rungs.asked, r.ladders());
    EXPECT_EQ(r.rungs.started_from_failed, r.ladders());
    EXPECT_EQ(r.rungs.failed_end_refused, 0);
}

TEST_F(KernelElasticRungs, AMainQpRefusedWithoutAProofLeavesNoFailedEnd) {
    refuse_the_main_calls([](int, KernelResult &r) { put_off_the_rows(r); });
    const Solved r = solve(far_line(), quiet(0.5));
    ASSERT_GE(r.ladders(), 1);
    EXPECT_EQ(r.kernel.infeasible, 0);
    EXPECT_EQ(r.rungs.started_from_failed, 0);
    EXPECT_EQ(r.rungs.failed_end_refused, 0);
}

// min x0  s.t.  1 <= 0, |x| <= 1.
struct NoPoint final : NlpModel {
    Vec lo = Vec::Constant(1, -1.0);
    Vec up = Vec::Constant(1, 1.0);
    Index n() const override { return 1; }
    Index me() const override { return 0; }
    Index mi() const override { return 1; }
    double eval_f(const Vec &x) const override { return -x(0); }
    Vec eval_grad(const Vec &) const override { return Vec::Constant(1, -1.0); }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &) const override { return Vec::Constant(1, 1.0); }
    SpMatRM eval_hess(const Vec &, double, const Vec &, const Vec &) const override {
        return SpMatRM(1, 1);
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 1); }
    SpMatRM eval_jac_i(const Vec &) const override {
        SpMatRM j(1, 1);
        j.insert(0, 0) = 0.0;
        j.makeCompressed();
        return j;
    }
    const Vec &lower() const override { return lo; }
    const Vec &upper() const override { return up; }
    Vec start_point() const override { return Vec::Zero(1); }
};

// Every rung is refused and lowers the objective alone: no step comes of the ladder, and the
// restoration finds that there is no feasible point.
TEST_F(KernelElasticRungs, ATakenRungThatLowersTheObjectiveAloneGivesNoStep) {
    read_as_far_from_a_minimizer(0);
    const Ladder l = climb(constant_row());
    EXPECT_GE(l.rungs.taken_refused, 1);
    EXPECT_EQ(l.report.qp_status, QpStatus::kNumericalError);
    EXPECT_FALSE(l.report.usable);
    const Solved r = solve(NoPoint(), quiet(0.5));
    EXPECT_GE(r.rungs.taken_refused, 1);
    EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
}

} // namespace
