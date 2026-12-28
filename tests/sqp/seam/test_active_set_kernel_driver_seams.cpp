// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// What the SQP driver does when the active-set kernel (SqpSolverImpl::use_active_set_kernel) gives
// no answer: the walk solves the subproblem as without the kernel, and its step is compared with
// the zero step before a trial is formed from it. The refusals come in through KernelQpAdapterSeam
// and the steps of the walk through SqpLadderSeam (docs/testing.md): no input is known that gives
// either on demand. Compiled only into hven_sqp_seam_tests.

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/errors.h>
#include <hven/core/stop.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/globalization/funnel.h>
#include <hven/detail/sqp/inner_boundary.h>
#include <hven/detail/sqp/kernel_qp_adapter_seam.h>
#include <hven/detail/sqp/ladder_testing.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/detail/warmstart/sqp_warm_access.h>
#include <hven/experimental/options.h>
#include <hven/model/problem.h>
#include <hven/solver/solve_result.h>
#include <hven/sqp/sqp_solver_types.h>
#include <hven/trace/json_lines_trace_sink.h>

#include "model/support/hs_problems.h"
#include "qp/support/qp_as_nlp_model.h"
#include "sqp/support/quadratic_models.h"

namespace {

using namespace hven;
using hven::test_support::make_hs;
using hven::test_support::QpAsNlpModel;
using KernelSeam = hven::detail::testing::KernelQpAdapterSeam;
using WalkSeam = hven::detail::testing::SqpLadderSeam;
using hven::detail::kernel::KernelReason;
using hven::detail::kernel::KernelResult;
using hven::detail::kernel::KernelStatus;

// The options, and beside them the switch, which is none of them.
struct Options : SqpOptions {
    bool kernel = false;
};

Options options(bool kernel = true) {
    Options o;
    o.kernel = kernel;
    o.common.verbosity = Verbosity::kSilent;
    o.trust_region_initial = 10.0;
    return o;
}

constexpr double kTimeLimitSeconds = 2.0;

// Waits past a 2 s limit whose clock started no later than `start`.
void wait_past_the_limit(const std::chrono::steady_clock::time_point &start) {
    std::this_thread::sleep_until(start + std::chrono::seconds(2) + std::chrono::milliseconds(50));
}

// The Hock-Schittkowski problems on which this route is developed. The others are kept apart.
constexpr std::array kDevelopmentSet{3,  5,  6,  7,  10, 11, 12, 14, 15, 22, 25, 26,
                                     27, 28, 30, 33, 35, 39, 40, 43, 45, 77, 79};

struct Solved : SqpResult {
    hven::detail::MainKernelCounts kernel;
    hven::detail::InnerFailures inner;
    Index walks(hven::detail::InnerPlace p) const {
        return inner.walks[static_cast<std::size_t>(p)];
    }
};

SqpSolver solver(const Options &o) {
    SqpSolver s(o);
    hven::detail::SqpSolverAccess::impl(s).use_active_set_kernel(o.kernel);
    return s;
}

template <class... Args> Solved solve_with(SqpSolver &s, Args &&...args) {
    Solved r{s.solve(std::forward<Args>(args)...), {}, {}};
    const hven::detail::SqpSolverImpl &impl = hven::detail::SqpSolverAccess::impl(s);
    r.kernel = impl.kernel_counts();
    r.inner = impl.inner_failures();
    return r;
}

template <class... Args> Solved solve_new(const Options &o, Args &&...args) {
    SqpSolver s = solver(o);
    return solve_with(s, std::forward<Args>(args)...);
}

Solved solve(const NlpModel &m, const Options &o) {
    return solve_new(o, hven::detail::problem_ref(m), m.start_point());
}

// min 3 x0 - x0^2 + 1/2 (x1 - c)^2 from (0, 0), 0 <= x0 <= 2, |x1| <= 5, with or without the row
// x1 = b. x0 = 0 is a minimizer, and a step to x0 = 2 is 2 above it.
QpAsNlpModel hill(double c, bool with_row = false, double b = 0.0) {
    QpProblem q;
    q.H = SpMatRM(2, 2);
    q.H.insert(0, 0) = -2.0;
    q.H.insert(1, 1) = 1.0;
    q.g = Vec(2);
    q.g << 3.0, -c;
    const Index rows = with_row ? 1 : 0;
    q.Ae = SpMatRM(rows, 2);
    if (with_row) {
        q.Ae.insert(0, 1) = 1.0;
    }
    q.be = Vec::Constant(rows, b);
    q.Ai = SpMatRM(0, 2);
    q.bi = Vec(0);
    q.lower = Vec(2);
    q.lower << 0.0, -5.0;
    q.upper = Vec(2);
    q.upper << 2.0, 5.0;
    return QpAsNlpModel(std::move(q), Vec::Zero(2));
}

class ActiveSetKernelDriverSeams : public ::testing::Test {
  protected:
    void SetUp() override { reset(); }
    void TearDown() override { reset(); }
    static void reset() {
        KernelSeam::reset();
        WalkSeam::reset();
    }
    // The kernel gives no answer, whatever it found.
    static void refuse_all(KernelReason why = KernelReason::kInfeasibleUncertified) {
        KernelSeam::on_result = [why](int, KernelResult &r) {
            r.status = KernelStatus::kNumericalError;
            r.reason = why;
        };
    }
    // The first step of the walk is this one instead of its own.
    static void walk_goes_to(std::vector<double> step) {
        WalkSeam::replace_optimal_walk_steps = 1;
        WalkSeam::replacement_step = std::move(step);
    }
};

// The experimental key changes the kernel's word alone.
TEST_F(ActiveSetKernelDriverSeams, TheKeyForTheCertificateChangesNoStep) {
    using Report = hven::detail::cert::SecondOrder;
    int certified = 0;
    for (const int number : kDevelopmentSet) {
        SCOPED_TRACE(number);
        const auto p = make_hs(number);
        std::array<Solved, 2> r;
        std::array<std::vector<double>, 2> steps;
        for (const bool key : {false, true}) {
            const auto at = static_cast<std::size_t>(key);
            KernelSeam::on_result = [&](int, KernelResult &k) {
                steps[at].insert(steps[at].end(), k.x.begin(), k.x.end());
                if (k.finished && k.finished->report == Report::kCertified) {
                    EXPECT_TRUE(key);
                    ++certified;
                }
            };
            Options o = options();
            o.experimental.set<hven::experimental::SqpCertifySecondOrder>(key);
            r[at] = solve(*p.model, o);
        }
        EXPECT_EQ(steps[0], steps[1]);
        EXPECT_EQ(r[0].status, r[1].status);
        EXPECT_EQ(r[0].x, r[1].x);
        EXPECT_EQ(r[0].message, r[1].message);
        EXPECT_EQ(r[0].kernel.iterations, r[1].kernel.iterations);
        EXPECT_EQ(r[0].kernel.factorizations, r[1].kernel.factorizations);
    }
    EXPECT_GT(certified, 20);
}

// The walk's answers are those of a solve without the kernel: the kernel leaves nothing behind, nor
// the multipliers of a point it had left. Only the rule for the walk's step can part the two
// solves; it does so on few of these problems.
TEST_F(ActiveSetKernelDriverSeams, WithoutAnAnswerTheSolveIsTheWalks) {
    KernelSeam::on_result = [](int, KernelResult &r) {
        r.status = KernelStatus::kNumericalError;
        r.reason = KernelReason::kInfeasibleUncertified;
        r.fall_since_left = 1.0;
        r.left_end = {r.x, r.labels, std::vector<double>(r.row_multipliers.size(), 1e3),
                      r.bound_multipliers};
    };
    Index asked = 0;
    int parted = 0;
    for (const int n : kDevelopmentSet) {
        SCOPED_TRACE(n);
        const auto p = make_hs(n);
        const Solved walk = solve(*p.model, options(false));
        const Solved r = solve(*p.model, options());
        asked += r.kernel.asked;
        EXPECT_EQ(r.kernel.refused_unproved, r.kernel.asked);
        EXPECT_EQ(r.status, walk.status);
        EXPECT_EQ(r.stop_reason, walk.stop_reason);
        if (r.kernel.walk_step_refused + r.kernel.walk_step_converged > 0) {
            ++parted;
            EXPECT_NEAR(r.f, walk.f, 1e-6 * (1.0 + std::abs(walk.f)));
            continue;
        }
        EXPECT_EQ(r.x, walk.x);
        EXPECT_EQ(r.lambda, walk.lambda);
        EXPECT_EQ(r.z, walk.z);
        EXPECT_EQ(r.counters.qp_minor_iters - r.kernel.iterations, walk.counters.qp_minor_iters);
        EXPECT_EQ(r.counters.factorizations - r.kernel.factorizations,
                  walk.counters.factorizations);
        ASSERT_EQ(r.history.size(), walk.history.size());
        for (std::size_t i = 0; i < r.history.size(); ++i) {
            EXPECT_EQ(r.history[i].f, walk.history[i].f);
            ASSERT_EQ(r.history[i].sqp.has_value(), walk.history[i].sqp.has_value());
            if (r.history[i].sqp) {
                EXPECT_EQ(r.history[i].sqp->trust_radius, walk.history[i].sqp->trust_radius);
                EXPECT_EQ(r.history[i].sqp->regularization_dual,
                          walk.history[i].sqp->regularization_dual);
            }
        }
    }
    EXPECT_GT(asked, 0);
    EXPECT_LE(parted, 5);
}

// A deadline passed at the start of the main subproblem of a later major is refused by the kernel
// at its first poll, and the solve ends at the last accepted point, as a limit between QPs does.
TEST_F(ActiveSetKernelDriverSeams, ADeadlineRefusalEndsAtTheLastAcceptedPoint) {
    Options o = options();
    o.trust_region_initial = 0.5;
    o.common.time_limit_seconds = kTimeLimitSeconds;
    SqpSolver s = solver(o);
    Vec last = Vec::Zero(2);
    Index seen = 0;
    s.set_iteration_callback([&](const IterationEvent &e) {
        if (e.sqp && e.sqp->depth == 0) {
            last = e.x;
            ++seen;
        }
        return CallbackAction::kContinue;
    });
    std::chrono::steady_clock::time_point start;
    int calls = 0;
    KernelSeam::on_start = [&](const hven::detail::kernel::KernelStart &) {
        ++calls;
        if (calls == 1) {
            start = std::chrono::steady_clock::now();
        } else if (calls == 2) {
            wait_past_the_limit(start);
        }
    };
    const Solved r = solve_with(s, hven::detail::problem_ref(hill(1.0)), Vec::Zero(2));
    EXPECT_EQ(calls, 2);
    EXPECT_EQ(r.kernel.asked, 2);
    EXPECT_EQ(r.kernel.optimal + r.kernel.inexact + r.kernel.infeasible, 1);
    EXPECT_EQ(r.kernel.refused_stopped, 1);
    EXPECT_EQ(r.kernel.refused_limit, 0);
    EXPECT_EQ(r.kernel.refused_unproved, 0);
    EXPECT_EQ(r.kernel.refused_uncertified, 0);
    EXPECT_EQ(r.kernel.refused_basis, 0);
    EXPECT_EQ(r.kernel.refused_inexact, 0);
    EXPECT_EQ(r.kernel.refused_worse_than_zero, 0);
    EXPECT_EQ(r.kernel.refused_other, 0);
    EXPECT_EQ(r.walks(hven::detail::InnerPlace::kWalk), 0);
    EXPECT_EQ(r.kernel.end.asked, 0);
    EXPECT_EQ(r.iterations, 1);
    ASSERT_GE(seen, 1);
    EXPECT_EQ(r.status, SolveStatus::kTimeLimit);
    EXPECT_EQ(r.stop_reason, StopReason::kNone);
    EXPECT_NE(r.message.find("time limit reached (time_limit_seconds = 2)"), std::string::npos);
    EXPECT_EQ(r.x, last);
    EXPECT_EQ(r.counters.restoration_entries, 0);
    EXPECT_EQ(r.counters.diagnostics.qp_retry_rung_shrink, 0);
    EXPECT_EQ(r.counters.diagnostics.qp_retry_rung_cold, 0);
    EXPECT_EQ(r.counters.diagnostics.qp_retry_rung_algebra, 0);
    EXPECT_EQ(r.counters.diagnostics.qp_retry_rung_regularization, 0);
    EXPECT_EQ(r.counters.diagnostics.qp_numerical_exits, 0);
    EXPECT_EQ(r.counters.diagnostics.qp_maxiter_exits, 0);
}

// The answer itself is usable: the deadline passed while it was made, and the solve ends at the
// last accepted point all the same.
TEST_F(ActiveSetKernelDriverSeams, AUsableAnswerAtTheDeadlineEndsAtTheLastAcceptedPoint) {
    Options o = options();
    o.trust_region_initial = 0.5;
    o.common.time_limit_seconds = kTimeLimitSeconds;
    SqpSolver s = solver(o);
    Vec last = Vec::Zero(2);
    s.set_iteration_callback([&](const IterationEvent &e) {
        if (e.sqp && e.sqp->depth == 0) {
            last = e.x;
        }
        return CallbackAction::kContinue;
    });
    std::chrono::steady_clock::time_point start;
    int calls = 0;
    KernelSeam::on_result = [&](int, KernelResult &) {
        ++calls;
        if (calls == 1) {
            start = std::chrono::steady_clock::now();
        } else if (calls == 2) {
            wait_past_the_limit(start);
        }
    };
    const Solved r = solve_with(s, hven::detail::problem_ref(hill(1.0)), Vec::Zero(2));
    EXPECT_EQ(calls, 2);
    EXPECT_EQ(r.kernel.asked, 2);
    EXPECT_EQ(r.kernel.end.asked, 0);
    EXPECT_EQ(r.kernel.optimal + r.kernel.inexact + r.kernel.infeasible, r.kernel.asked);
    EXPECT_EQ(r.iterations, 1);
    EXPECT_EQ(r.status, SolveStatus::kTimeLimit);
    EXPECT_NE(r.message.find("time limit reached (time_limit_seconds = 2)"), std::string::npos);
    EXPECT_EQ(r.x, last);
    EXPECT_EQ(r.counters.restoration_entries, 0);
    EXPECT_EQ(r.counters.diagnostics.qp_numerical_exits, 0);
    EXPECT_EQ(r.counters.diagnostics.qp_maxiter_exits, 0);
}

// A refusal in the check at the end leaves the end standing, as a stop token requested there does:
// same status, same words. The deadline passes in the check's start hook.
TEST_F(ActiveSetKernelDriverSeams, ADeadlineRefusalInTheEndCheckLeavesTheEnd) {
    const QpAsNlpModel model = hill(1.0, true, 0.5);
    Options o = options();
    o.common.time_limit_seconds = kTimeLimitSeconds;
    int calls = 0;
    SqpSolver s = solver(o);
    hven::detail::SqpSolverAccess::impl(s).use_active_set_kernel(true, false);
    std::chrono::steady_clock::time_point start;
    std::vector<KernelReason> reasons;
    KernelSeam::on_start = [&](const hven::detail::kernel::KernelStart &) {
        ++calls;
        if (calls == 1) {
            start = std::chrono::steady_clock::now();
        } else if (calls == 2) {
            wait_past_the_limit(start);
        }
    };
    KernelSeam::on_result = [&](int, KernelResult &r) { reasons.push_back(r.reason); };
    const Solved refused = solve_with(s, hven::detail::problem_ref(model), model.start_point());
    EXPECT_EQ(calls, 2);
    ASSERT_EQ(reasons.size(), 2u);
    EXPECT_EQ(reasons[1], KernelReason::kTimeLimit);
    EXPECT_EQ(refused.kernel.asked, 1);
    EXPECT_EQ(refused.kernel.optimal + refused.kernel.inexact + refused.kernel.infeasible, 1);
    EXPECT_EQ(refused.kernel.end.asked, 1);
    EXPECT_EQ(refused.kernel.end.passed, 0);
    EXPECT_EQ(refused.kernel.end.trials, 0);

    reset();
    StopSource source;
    calls = 0;
    reasons.clear();
    KernelSeam::on_start = [&](const hven::detail::kernel::KernelStart &) {
        if (++calls == 2) {
            source.request_stop();
        }
    };
    KernelSeam::on_result = [&](int, KernelResult &r) { reasons.push_back(r.reason); };
    SolveBudget budget;
    budget.stop = source.token();
    SqpSolver s2 = solver(o);
    hven::detail::SqpSolverAccess::impl(s2).use_active_set_kernel(true, false);
    const Solved stopped =
        solve_with(s2, hven::detail::problem_ref(model), model.start_point(), budget);
    EXPECT_EQ(calls, 2);
    ASSERT_EQ(reasons.size(), 2u);
    EXPECT_EQ(reasons[1], KernelReason::kStopRequested);
    EXPECT_EQ(stopped.kernel.asked, 1);
    EXPECT_EQ(stopped.kernel.optimal + stopped.kernel.inexact + stopped.kernel.infeasible, 1);
    EXPECT_EQ(stopped.kernel.end.asked, 1);
    EXPECT_EQ(stopped.kernel.end.passed, 0);
    EXPECT_EQ(stopped.kernel.end.trials, 0);
    EXPECT_EQ(refused.status, stopped.status);
    EXPECT_EQ(refused.message, stopped.message);
}

// What the kernel says of a way down is counted with every answer, taken or not, and the word on
// the last one is in the message of an optimal end. It changes nothing else.
TEST_F(ActiveSetKernelDriverSeams, AWayDownThatIsLeftIsCountedAndSaid) {
    using Search = hven::detail::kernel::DescentSearch;
    constexpr const char *kSaid = "can still fall by negative curvature";
    const Solved plain = solve(hill(1.0), options());
    ASSERT_EQ(plain.status, SolveStatus::kOptimal);
    EXPECT_EQ(plain.message.find(kSaid), std::string::npos);
    const Index asked = plain.kernel.asked;
    ASSERT_GT(asked, 0);
    for (const Search word : {Search::kNoneFound, Search::kBlockedAtZero, Search::kStopped,
                              Search::kSeenNotMade, Search::kGivenBack}) {
        SCOPED_TRACE(static_cast<int>(word));
        KernelSeam::on_result = [word](int, KernelResult &r) {
            if (r.finished) {
                r.finished->search = word;
                r.search.released_held = 1;
                r.search.released_sides = 2;
            }
        };
        const Solved r = solve(hill(1.0), options());
        const bool left = word == Search::kSeenNotMade || word == Search::kGivenBack;
        const bool blocked = word == Search::kBlockedAtZero;
        EXPECT_EQ(r.status, plain.status);
        EXPECT_EQ(r.x, plain.x);
        EXPECT_EQ(r.kernel.asked, asked);
        EXPECT_EQ(r.kernel.descents_released, 3 * asked);
        EXPECT_EQ(r.kernel.descents_left, left ? asked : 0);
        EXPECT_EQ(r.kernel.descents_blocked, blocked ? asked : 0);
        EXPECT_EQ(r.kernel.descent_left, left);
        EXPECT_EQ(r.kernel.descent_blocked, blocked);
        EXPECT_EQ(r.message.find(kSaid) != std::string::npos, left);
    }
}

// Only the last answer counts for the message, and the next solve begins without a word.
TEST_F(ActiveSetKernelDriverSeams, AWayDownOfAnEarlierSubproblemIsNotSaid) {
    using Search = hven::detail::kernel::DescentSearch;
    int results = 0;
    KernelSeam::on_result = [&](int, KernelResult &r) {
        if (r.finished && ++results == 1) {
            r.finished->search = Search::kSeenNotMade;
        }
    };
    const Solved r = solve(*make_hs(7).model, options());
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    ASSERT_GT(results, 1);
    EXPECT_EQ(r.kernel.descents_left, 1);
    EXPECT_FALSE(r.kernel.descent_left);
    EXPECT_EQ(r.message.find("negative curvature"), std::string::npos);
}

// Smooth in a box, without a row or with one inequality row.
struct Smooth : NlpModel {
    Smooth(const Vec &x, double lower, double upper)
        : start_(x), lower_(Vec::Constant(x.size(), lower)),
          upper_(Vec::Constant(x.size(), upper)) {}
    // The upper triangle of the Hessian: its diagonal, and the entry (0, 1).
    static SpMatRM hessian(const Vec &diagonal, double h01) {
        SpMatRM h(diagonal.size(), diagonal.size());
        for (Index j = 0; j < diagonal.size(); ++j) {
            h.insert(j, j) = diagonal(j);
        }
        h.insert(0, 1) = h01;
        h.makeCompressed();
        return h;
    }
    Index n() const override { return start_.size(); }
    Index me() const override { return 0; }
    Index mi() const override { return 0; }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, n()); }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, n()); }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return start_; }

  private:
    Vec start_, lower_, upper_;
};

// min |x|^2  s.t.  exp(-8 |x|^2) <= exp(-8): every point of the unit circle is a solution. Beside
// the circle the Lagrangian curves down along it by as much as the first order is open, so every
// iterate there has a way down that the solution has not.
struct CircleOfSolutions final : Smooth {
    CircleOfSolutions() : Smooth(Vec{{1.0, 0.25}}, -1e20, 1e20) {}
    Index mi() const override { return 1; }
    double eval_f(const Vec &x) const override { return x.squaredNorm(); }
    Vec eval_grad(const Vec &x) const override { return 2.0 * x; }
    Vec eval_ci(const Vec &x) const override {
        return Vec::Constant(1, std::exp(-8.0 * x.squaredNorm()) - std::exp(-8.0));
    }
    SpMatRM eval_jac_i(const Vec &x) const override {
        const double d = -16.0 * std::exp(-8.0 * x.squaredNorm());
        SpMatRM j(1, 2);
        j.insert(0, 0) = d * x(0);
        j.insert(0, 1) = d * x(1);
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &, const Vec &l) const override {
        const double e = std::exp(-8.0 * x.squaredNorm());
        const double d = 2.0 * s - 16.0 * l(0) * e;
        const double w = 256.0 * l(0) * e;
        return hessian(Vec{{d + w * x(0) * x(0), d + w * x(1) * x(1)}}, w * x(0) * x(1));
    }
};

// Without an end to it the search goes round the circle: 93 majors and 40 steps downhill.
TEST_F(ActiveSetKernelDriverSeams, StepsDownhillDoNotGoRoundACircleOfSolutions) {
    Options o = options();
    o.trust_region_initial = 0.0625;
    o.common.max_iterations = 50;
    const Solved r = solve(CircleOfSolutions(), o);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_NEAR(r.f, 1.0, 1e-8);
    EXPECT_LE(r.iterations, 20);
    EXPECT_GE(r.kernel.descents_released, 1);
    EXPECT_GE(r.kernel.descents_withheld, 1);
}

// min -x0^2 / 2 + x1^2 (1/2 - x0) + (x2 - 1)^4 on [0, 1]^3 from 0. The way down along x1 is there
// only at x0 = 1, after the one along x0, and f has fallen by all that was promised. x2 takes many
// majors, so the first order is open at both.
struct TwoWaysDown final : Smooth {
    TwoWaysDown() : Smooth(Vec::Zero(3), 0.0, 1.0) {}
    double eval_f(const Vec &x) const override {
        return -0.5 * x(0) * x(0) + x(1) * x(1) * (0.5 - x(0)) + std::pow(x(2) - 1.0, 4);
    }
    Vec eval_grad(const Vec &x) const override {
        return Vec{{-x(0) - x(1) * x(1), 2.0 * x(1) * (0.5 - x(0)), 4.0 * std::pow(x(2) - 1.0, 3)}};
    }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &, const Vec &) const override {
        const double t = x(2) - 1.0;
        return hessian(s * Vec{{-1.0, 1.0 - 2.0 * x(0), 12.0 * t * t}}, -2.0 * s * x(1));
    }
};

TEST_F(ActiveSetKernelDriverSeams, ASecondStepDownhillAfterARealFall) {
    std::vector<double> promised;
    KernelSeam::on_result = [&](int, KernelResult &r) {
        if (r.fall_since_left) {
            promised.push_back(*r.fall_since_left);
        }
    };
    const Solved r = solve(TwoWaysDown(), options());
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.x(0), 1.0);
    EXPECT_EQ(r.x(1), 1.0);
    ASSERT_EQ(promised.size(), 2);
    EXPECT_NEAR(promised[0], 0.5, 1e-12);
    EXPECT_NEAR(promised[1], 0.5, 1e-12);
    EXPECT_EQ(r.kernel.descents_withheld, 0);
}

// min -x0^2 / 2 + x0^4 + x1^2 / 2 from (0, 1/2), |x| <= 1. The step to |x0| = 1 raises f; the one
// to 1/2 lowers it. With a cliff the first one lowers f too, and has no gradient at its end.
struct Rise final : Smooth {
    explicit Rise(bool with_cliff = false)
        : Smooth(Vec{{0.0, 0.5}}, -1.0, 1.0), cliff(with_cliff) {}
    bool over(const Vec &x) const { return cliff && std::abs(x(0)) > 0.75; }
    double eval_f(const Vec &x) const override {
        const double t = x(0) * x(0);
        return over(x) ? -1.0 : -0.5 * t + t * t + 0.5 * x(1) * x(1);
    }
    Vec eval_grad(const Vec &x) const override {
        const double t = x(0) * x(0);
        return Vec{
            {over(x) ? std::numeric_limits<double>::quiet_NaN() : x(0) * (4.0 * t - 1.0), x(1)}};
    }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &, const Vec &) const override {
        return hessian(s * Vec{{12.0 * x(0) * x(0) - 1.0, 1.0}}, 0.0);
    }
    bool cliff;
};

TEST_F(ActiveSetKernelDriverSeams, ARejectedStepDownhillIsTriedAgainInASmallerRegion) {
    const Solved r = solve(Rise(), options());
    EXPECT_GE(r.counters.rejected_steps, 1);
    EXPECT_GE(r.kernel.descents_released, 1);
    EXPECT_EQ(r.kernel.descents_withheld, 0);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_NEAR(std::abs(r.x(0)), 0.5, 1e-6);
}

// The multipliers that the kernel left are those of the rows it had. If they do not lift to all
// equality rows, none is taken: the rejection is an ordinary one, and a later one can take them.
TEST_F(ActiveSetKernelDriverSeams, NoMultiplierIsTakenWithoutTheLift) {
    using Throw = hven::detail::testing::InnerThrowSeam;
    const auto model = hven::test_support::flat_start_beside_a_row_twice();
    const auto run = [&](bool fails) {
        Options o = options();
        o.trust_region_initial = 1.0;
        o.common.max_iterations = 5; // the fifth is the rejected step
        Throw::reset();
        Throw::place = hven::detail::InnerPlace::kLiftStep;
        Throw::skip = 4; // the steps before it
        if (fails) {
            Throw::throw_this = [] { throw std::invalid_argument("no lift"); };
        }
        SqpSolver s(o);
        hven::detail::SqpSolverAccess::impl(s).use_active_set_kernel(true, false);
        SqpResult r = s.solve(hven::detail::problem_ref(model), model.start_point());
        EXPECT_EQ(Throw::thrown, fails ? 1 : 0);
        Throw::reset();
        return r;
    };
    const SqpResult taken = run(false);
    ASSERT_EQ(taken.counters.rejected_steps, 1);
    EXPECT_EQ(taken.lambda(2), 0.0);
    EXPECT_EQ(taken.equality_basis.lift_refusals, 0);
    const SqpResult kept = run(true);
    ASSERT_EQ(kept.counters.rejected_steps, 1);
    EXPECT_GT(kept.lambda(2), 1.0);
    EXPECT_NEAR(kept.lambda(0) + 2.0 * kept.lambda(1), 0.5, 1e-9);
    EXPECT_EQ(kept.equality_basis.lift_refusals, 1);
    EXPECT_EQ(kept.equality_basis.lift_refusal_sites.commit_lift, 1);
}

// min -x with the row y = 1/2 from 0: the first step is on the region of radius 1, which it
// doubles. It is good too where the subproblem calls itself failed, but then it says nothing of the
// region.
TEST_F(ActiveSetKernelDriverSeams, AFailedSubproblemsOwnStepKeepsTheRadius) {
    struct Line final : Smooth {
        Line() : Smooth(Vec::Zero(2), -10.0, 10.0) {}
        Index me() const override { return 1; }
        double eval_f(const Vec &x) const override { return -x(0); }
        Vec eval_grad(const Vec &) const override { return Vec{{-1.0, 0.0}}; }
        Vec eval_ce(const Vec &x) const override { return Vec::Constant(1, x(1) - 0.5); }
        SpMatRM eval_jac_e(const Vec &) const override {
            SpMatRM j(1, 2);
            j.insert(0, 1) = 1.0;
            j.makeCompressed();
            return j;
        }
        SpMatRM eval_hess(const Vec &, double, const Vec &, const Vec &) const override {
            return hessian(Vec::Zero(2), 0.0);
        }
    } const model;
    for (const bool failed : {false, true}) {
        SCOPED_TRACE(failed);
        int results = 0;
        KernelSeam::on_result = [&](int, KernelResult &r) {
            if (failed && ++results == 1) {
                r.status = KernelStatus::kNumericalError;
                r.reason = KernelReason::kFeasibilityUncertified;
            }
        };
        Options o = options();
        o.trust_region_initial = 1.0;
        SqpSolver s(o);
        hven::detail::SqpSolverAccess::impl(s).use_active_set_kernel(true, false);
        const Solved r = solve_with(s, hven::detail::problem_ref(model), model.start_point());
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        const auto &step = *r.history.at(1).sqp;
        ASSERT_EQ(step.qp_status, failed ? QpStatus::kNumericalError : QpStatus::kOptimal);
        ASSERT_EQ(step.trust_region_binding, true);
        ASSERT_EQ(step.violation_l1, 0.0);
        EXPECT_EQ(step.trust_radius, failed ? 1.0 : 2.0);
    }
}

// The kernel alone, on the row that ARowThatIsNotActiveLosesItsPrice (KernelLeftEnd) closes. The
// first subproblem that goes down from a point it left gives no answer there. `without_motion`: it
// ends at that point, so a smaller region is no other question, and the cold start is due.
// Otherwise it ends far away, and the region is made smaller.
class AFailedSubproblem : public ActiveSetKernelDriverSeams {
  protected:
    static Solved run(bool without_motion) {
        const hven::test_support::FlatStartRow model(1e-5, 1e-9, 10.0, 1.01, -5.0, 0.0);
        int failed = 0;
        KernelSeam::on_result = [&](int, KernelResult &r) {
            if (r.left_end && failed++ == 0) {
                r.status = KernelStatus::kNumericalError;
                r.reason = KernelReason::kFeasibilityUncertified;
                if (without_motion) {
                    r.x = r.left_end->x;
                    r.labels = r.left_end->labels;
                } else {
                    r.x[0] = 1e3;
                }
            }
        };
        Options o = options();
        o.trust_region_initial = 1.0;
        SqpSolver s(o);
        hven::detail::SqpSolverAccess::impl(s).use_active_set_kernel(true, false);
        const Solved r = solve_with(s, hven::detail::problem_ref(model), model.start_point());
        EXPECT_GE(failed, 1);
        EXPECT_EQ(r.counters.diagnostics.qp_retry_rung_cold, without_motion ? 1 : 0);
        EXPECT_EQ(r.counters.diagnostics.qp_retry_rung_shrink, without_motion ? 0 : 1);
        return r;
    }
    // The radius of the subproblem that failed and the one after it. A row has the status of the
    // subproblem before it.
    static std::pair<double, double> radii(const Solved &r) {
        for (std::size_t k = 1; k < r.history.size(); ++k) {
            if (r.history[k].sqp->qp_status == QpStatus::kNumericalError) {
                return {r.history[k - 1].sqp->trust_radius, r.history[k].sqp->trust_radius};
            }
        }
        ADD_FAILURE() << "no subproblem failed";
        return {};
    }
};

// The multipliers of the point it left are taken all the same, in half the region.
TEST_F(AFailedSubproblem, LeavesItsPointToo) {
    for (const bool without_motion : {false, true}) {
        SCOPED_TRACE(without_motion);
        const Solved r = run(without_motion);
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_NEAR(r.f, -12.5, 1e-9);
        EXPECT_EQ(r.lambda(0), 0.0);
        EXPECT_EQ(r.counters.rejected_steps, 1);
        const auto [before, after] = radii(r);
        EXPECT_EQ(after, 0.5 * before);
    }
}

// Where half the region is less than the smallest one the cold start keeps it, and takes nothing.
// The first subproblem with a step inside the region is the one that fails, in a region between one
// and two smallest ones, and the point it left has the price 7 for the row.
TEST_F(AFailedSubproblem, LeavesNothingWhereTheRegionCannotShrink) {
    const hven::test_support::FlatStartRow model(1.0, 0.0, 3.0, 1.01, -4.5, 0.0);
    for (const double smallest : {0.75, 0.25}) {
        SCOPED_TRACE(smallest);
        bool failed = false;
        KernelSeam::on_result = [&](int, KernelResult &r) {
            // A phase's subproblems have the slacks too.
            if (r.status == KernelStatus::kOptimal && r.x.size() == 2 && r.x[1] < 0.75 &&
                !std::exchange(failed, true)) {
                r.status = KernelStatus::kNumericalError;
                r.reason = KernelReason::kFeasibilityUncertified;
                std::ranges::fill(r.x, 0.0);
                r.left_end = {r.x, r.labels, {7.0}, r.bound_multipliers};
                r.fall_since_left = 1.0;
            }
        };
        Options o = options();
        o.trust_region_initial = o.trust_region_max = 1.0;
        o.trust_region_min = smallest;
        SqpSolver s(o);
        hven::detail::SqpSolverAccess::impl(s).use_active_set_kernel(true, false);
        const Solved r = solve_with(s, hven::detail::problem_ref(model), model.start_point());
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_EQ(r.counters.diagnostics.qp_retry_rung_cold, 1);
        const auto [before, after] = radii(r);
        EXPECT_EQ(before, 1.0);
        EXPECT_EQ(after, smallest == 0.75 ? 1.0 : 0.5);
    }
}

// min -x^2/2 + x^4 + 3 y with the row y = 0, from its saddle point 0, which passes the test of the
// first order once the first subproblem has left it.
struct SaddleWithARow final : Smooth {
    SaddleWithARow() : Smooth(Vec::Zero(2), -1e20, 1e20) {}
    Index me() const override { return 1; }
    double eval_f(const Vec &x) const override {
        const double s = x(0) * x(0);
        return s * (s - 0.5) + 3.0 * x(1);
    }
    Vec eval_grad(const Vec &x) const override {
        return Vec{{x(0) * (4.0 * x(0) * x(0) - 1.0), 3.0}};
    }
    Vec eval_ce(const Vec &x) const override { return Vec::Constant(1, x(1)); }
    SpMatRM eval_jac_e(const Vec &) const override {
        SpMatRM j(1, 2);
        j.insert(0, 1) = 1.0;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &, const Vec &) const override {
        return hessian(s * Vec{{12.0 * x(0) * x(0) - 1.0, 0.0}}, 0.0);
    }
};

// The subproblem that is asked before the solve ends gives no answer, once or every time: 0 is the
// answer, and not the failure. The check at the end asks once, so one failure is enough.
TEST_F(ActiveSetKernelDriverSeams, NoAnswerBeforeTheEndCostsNoEnd) {
    for (const bool once : {true, false}) {
        SCOPED_TRACE(once);
        int results = 0;
        KernelSeam::on_result = [&](int, KernelResult &r) {
            ++results;
            if (once ? results == 2 : results >= 2) {
                r.status = KernelStatus::kNumericalError;
                r.reason = KernelReason::kFeasibilityUncertified;
                r.fall_since_left.reset();
                r.left_end.reset();
                std::ranges::fill(r.x, 0.0); // or the step would be tried all the same
            }
        };
        const SaddleWithARow model;
        Options o = options();
        o.trust_region_initial = 1.0;
        SqpSolver s(o);
        hven::detail::SqpSolverAccess::impl(s).use_active_set_kernel(true, false);
        const Solved r = solve_with(s, hven::detail::problem_ref(model), model.start_point());
        EXPECT_GE(results, 2);
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_EQ(r.stop_reason, StopReason::kNone);
        EXPECT_NEAR(r.f, 0.0, 1e-10);
        EXPECT_NEAR(r.lambda(0), -3.0, 1e-9);
        EXPECT_NE(r.message.find("no step along it was accepted"), std::string::npos) << r.message;
    }
}

// min |x| + 3 y with the row y = 0 and the derivatives of -x^2/2 + 3 y, from its minimizer 0: no
// step is ever better, and 0 passes the test once the first subproblem has left it.
struct NoStepBesideARow final : Smooth {
    NoStepBesideARow() : Smooth(Vec::Zero(2), -1e20, 1e20) {}
    Index me() const override { return 1; }
    double eval_f(const Vec &x) const override { return std::abs(x(0)) + 3.0 * x(1); }
    Vec eval_grad(const Vec &x) const override { return Vec{{-x(0), 3.0}}; }
    Vec eval_ce(const Vec &x) const override { return Vec::Constant(1, x(1)); }
    SpMatRM eval_jac_e(const Vec &) const override {
        SpMatRM j(1, 2);
        j.insert(0, 1) = 1.0;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_hess(const Vec &, double s, const Vec &, const Vec &) const override {
        return hessian(s * Vec{{-1.0, 0.0}}, 0.0);
    }
};

// The multiplier -3 has passed the test. The next subproblem leaves a point too, here with another
// multiplier: that one is not taken.
TEST_F(ActiveSetKernelDriverSeams, MultipliersThatPassStay) {
    int results = 0;
    KernelSeam::on_result = [&](int, KernelResult &r) {
        if (++results == 2) {
            r.left_end = {r.x, r.labels, {5.0}, r.bound_multipliers};
            std::ranges::fill(r.left_end->x, 0.0);
            r.fall_since_left = 1.0;
        }
    };
    const NoStepBesideARow model;
    Options o = options();
    o.trust_region_initial = 1.0;
    o.common.max_iterations = 2;
    SqpSolver s(o);
    hven::detail::SqpSolverAccess::impl(s).use_active_set_kernel(true, /*walk_behind=*/true);
    const Solved r = solve_with(s, hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(results, 2);
    EXPECT_EQ(r.counters.rejected_steps, 2);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_NEAR(r.lambda(0), -3.0, 1e-12);
}

// min |v| + |w| + 3 y + 2^42 with the row y = 0, from its minimizer 0. The derivatives are others:
// without a multiplier v leads down, up to 1, and with the right one, -3, w does, up to 1/8.
struct ShortStepBesideARow final : Smooth {
    ShortStepBesideARow() : Smooth(Vec::Zero(3), -1e20, 1e20) {}
    const Vec &lower() const override { return least_; }
    const Vec &upper() const override { return most_; }
    Index me() const override { return 1; }
    double eval_f(const Vec &x) const override {
        return std::abs(x(0)) + std::abs(x(1)) + 3.0 * x(2) + 0x1p42;
    }
    Vec eval_grad(const Vec &x) const override { return Vec{{-x(0), x(1), 3.0}}; }
    Vec eval_ce(const Vec &x) const override { return Vec::Constant(1, x(2)); }
    SpMatRM eval_jac_e(const Vec &) const override {
        SpMatRM j(1, 3);
        j.insert(0, 2) = 1.0;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_hess(const Vec &, double s, const Vec &y, const Vec &) const override {
        return hessian(Vec{{-s - y(0), s + y(0), 0.0}}, 0.0);
    }

  private:
    Vec least_{{-1e20, -0.125, -1e20}}, most_{{1e20, 0.125, 1e20}};
};

// The region follows the length of a rejected step here, and the step of the second subproblem is
// so short that the next region would be below the smallest one: 0 is the answer, and neither the
// exit for the smallest region, which a promised fall of rounding size beside |f| would take, nor a
// restoration.
TEST_F(ActiveSetKernelDriverSeams, AShortStepBeforeTheEndCostsNoEnd) {
    int results = 0;
    KernelSeam::on_result = [&](int, KernelResult &) { ++results; };
    const ShortStepBesideARow model;
    Options o = options();
    o.trust_region_initial = 1.0;
    o.trust_region_min = 0.2;
    o.experimental.set<hven::experimental::SqpTrustRegionShrinkToStep>(true);
    SqpSolver s(o);
    hven::detail::SqpSolverAccess::impl(s).use_active_set_kernel(true, /*walk_behind=*/true);
    const Solved r = solve_with(s, hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(results, 2);
    EXPECT_EQ(r.counters.rejected_steps, 2);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.stop_reason, StopReason::kNone);
    EXPECT_EQ(r.counters.diagnostics.trust_region_floor_exits, 0);
    EXPECT_EQ(r.counters.restoration_entries, 0);
    EXPECT_TRUE(r.x.isZero(0.0));
    EXPECT_NE(r.message.find("no step along it was accepted"), std::string::npos) << r.message;
}

// The first subproblem fails after it left a point, and its own step is tried and refused: the
// problem was evaluated last at that trial. At the limit 0 is the answer, with the multiplier of
// that point and the problem's own row values.
TEST_F(ActiveSetKernelDriverSeams, TheTrialOfAFailedSubproblemLeavesTheRowValues) {
    int results = 0;
    KernelSeam::on_result = [&](int, KernelResult &r) {
        if (++results == 1) {
            EXPECT_TRUE(r.left_end.has_value()) << "the premise";
            r.status = KernelStatus::kNumericalError;
            r.reason = KernelReason::kFeasibilityUncertified;
        }
    };
    const auto nlp = std::make_shared<hven::test_support::BowlWithADistantBound>();
    Problem problem(nlp);
    Options o = options();
    o.trust_region_initial = 1.0;
    SqpSolver s(o);
    hven::detail::SqpSolverAccess::impl(s).use_active_set_kernel(true, /*walk_behind=*/false);
    SolveBudget budget;
    budget.max_iterations = 1;
    const Vec x = Vec::Zero(2);
    const SqpResult r = s.solve(
        problem, x, WarmStart::seed(problem, x, Vec::Constant(1, -4.0), Vec::Zero(2)), budget);
    ASSERT_NE(nlp->last_x, 0.0) << "the premise";
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_TRUE(r.x.isZero(0.0));
    ASSERT_EQ(r.g.size(), 1);
    EXPECT_EQ(r.g[0], 0x1p-21);
}

// These verdicts in turn, then the funnel's.
class Verdicts final : public hven::detail::GlobalizationStrategy {
  public:
    explicit Verdicts(std::vector<StepVerdict> first) : first_(std::move(first)) {}
    void reset(double h0) override { funnel_.reset(h0); }
    void resume_from_restoration(double h) override { funnel_.resume_from_restoration(h); }
    StepVerdict judge(const hven::detail::StepContext &c) override {
        return next_ < first_.size() ? first_[next_++] : funnel_.judge(c);
    }

  private:
    hven::detail::FunnelStrategy funnel_;
    std::vector<StepVerdict> first_;
    std::size_t next_ = 0;
};
std::function<std::unique_ptr<hven::detail::GlobalizationStrategy>()>
verdicts(std::vector<StepVerdict> first) {
    return [first] { return std::make_unique<Verdicts>(first); };
}

// A strategy that asks for a restoration gets none where the test has passed: 0 is the answer. The
// row is missed there by less than the tolerance, so a restoration would have something to do.
TEST_F(ActiveSetKernelDriverSeams, AnEndIsNotRestored) {
    struct Missed final : Smooth {
        NoStepBesideARow inner;
        Missed() : Smooth(Vec::Zero(2), -1e20, 1e20) {}
        Index me() const override { return 1; }
        double eval_f(const Vec &x) const override { return inner.eval_f(x); }
        Vec eval_grad(const Vec &x) const override { return inner.eval_grad(x); }
        Vec eval_ce(const Vec &x) const override { return Vec::Constant(1, x(1) + 0x1p-28); }
        SpMatRM eval_jac_e(const Vec &x) const override { return inner.eval_jac_e(x); }
        SpMatRM eval_hess(const Vec &x, double s, const Vec &le, const Vec &li) const override {
            return inner.eval_hess(x, s, le, li);
        }
    } const model;
    Options o = options();
    o.trust_region_initial = 1.0;
    o.advanced.make_strategy = verdicts({StepVerdict::kReject, StepVerdict::kRestore});
    SqpSolver s(o);
    hven::detail::SqpSolverAccess::impl(s).use_active_set_kernel(true, /*walk_behind=*/true);
    const Solved r = solve_with(s, hven::detail::problem_ref(model), model.start_point());
    EXPECT_EQ(r.counters.rejected_steps, 1);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.counters.restoration_entries, 0);
    EXPECT_TRUE(r.x.isZero(0.0));
    EXPECT_NEAR(r.lambda(0), -3.0, 1e-12);
}

// min x^2 (1/2 - y) + y^2/2 with the row y = 50 x^2, from (0, 1), where the objective bends down
// along x. The restoration moves to the solution (0, 0), which passes the test at once: the way
// down was at another point. Nothing is asked for it, and nothing said, also where the last
// subproblem had seen one and not taken it.
TEST_F(ActiveSetKernelDriverSeams, ARestorationLeavesTheWayDownBehind) {
    struct BendsAwayFromTheRow final : Smooth {
        BendsAwayFromTheRow() : Smooth(Vec{{0.0, 1.0}}, -1e20, 1e20) {}
        Index me() const override { return 1; }
        double eval_f(const Vec &x) const override {
            return x(0) * x(0) * (0.5 - x(1)) + 0.5 * x(1) * x(1);
        }
        Vec eval_grad(const Vec &x) const override {
            return Vec{{x(0) * (1.0 - 2.0 * x(1)), x(1) - x(0) * x(0)}};
        }
        Vec eval_ce(const Vec &x) const override {
            return Vec::Constant(1, x(1) - 50.0 * x(0) * x(0));
        }
        SpMatRM eval_jac_e(const Vec &x) const override {
            SpMatRM j(1, 2);
            j.insert(0, 0) = -100.0 * x(0);
            j.insert(0, 1) = 1.0;
            j.makeCompressed();
            return j;
        }
        SpMatRM eval_hess(const Vec &x, double s, const Vec &le, const Vec &) const override {
            return hessian(Vec{{s * (1.0 - 2.0 * x(1)) - 100.0 * le(0), s}}, -2.0 * s * x(0));
        }
    } const model;
    for (const bool seen : {false, true}) {
        SCOPED_TRACE(seen);
        int results = 0;
        KernelSeam::on_result = [&](int, KernelResult &r) {
            if (r.left_end) {
                ++results;
            }
            if (seen && r.finished) {
                r.finished->search = hven::detail::kernel::DescentSearch::kSeenNotMade;
            }
        };
        Options o = options();
        o.trust_region_initial = 4.0;
        o.advanced.make_strategy = verdicts({StepVerdict::kReject, StepVerdict::kRestore});
        SqpSolver s(o);
        hven::detail::SqpSolverAccess::impl(s).use_active_set_kernel(true, /*walk_behind=*/true);
        const Solved r = solve_with(s, hven::detail::problem_ref(model), model.start_point());
        EXPECT_GE(results, 1) << "the premise";
        EXPECT_EQ(r.kernel.descents_left, seen ? r.kernel.asked : 0) << "the premise";
        EXPECT_EQ(r.counters.restoration_entries, 1);
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_NEAR(r.f, 0.0, 1e-10);
        EXPECT_EQ(r.counters.steps_accepted, 0);
        EXPECT_EQ(r.counters.rejected_steps, 1);
        EXPECT_EQ(r.message.find("negative curvature"), std::string::npos) << r.message;
    }
}

TEST_F(ActiveSetKernelDriverSeams, SoIsOneThatIsTakenBack) {
    const Solved r = solve(Rise(true), options());
    EXPECT_GE(r.counters.nonfinite_step_rollbacks, 1);
    EXPECT_GE(r.kernel.descents_released, 1);
    EXPECT_EQ(r.kernel.descents_withheld, 0);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_NEAR(std::abs(r.x(0)), 0.5, 1e-6);
}

// The kernel's step is not made where the walk answers, whatever its result says. Nor does the
// message then tell of the way down that the kernel left.
TEST_F(ActiveSetKernelDriverSeams, AStepOfTheWalkIsNoStepDownhill) {
    KernelSeam::on_result = [](int, KernelResult &r) {
        r.status = KernelStatus::kNumericalError;
        r.reason = KernelReason::kFeasibilityUncertified;
        r.fall_since_left = 1e300;
        if (!r.finished) {
            r.finished.emplace();
        }
        r.finished->search = hven::detail::kernel::DescentSearch::kSeenNotMade;
    };
    const Solved r = solve(*make_hs(7).model, options());
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_GT(r.kernel.asked, 1);
    EXPECT_EQ(r.kernel.descents_withheld, 0);
    EXPECT_EQ(r.kernel.descents_left, r.kernel.asked);
    EXPECT_FALSE(r.kernel.descent_left);
    EXPECT_EQ(r.message.find("negative curvature"), std::string::npos);
}

// Lower, and by a share of the promise. A promise of 1e-13 has a share that is nothing beside 1.
TEST_F(ActiveSetKernelDriverSeams, OnlyAFallOfTheObjectiveAllowsTheNextStepDownhill) {
    using hven::detail::LeftIterate;
    using hven::detail::may_leave_again;
    const double below = std::nextafter(1.0, 0.0);
    EXPECT_FALSE(may_leave_again(1.0, LeftIterate{1.0, 1e-13}));
    EXPECT_TRUE(may_leave_again(below, LeftIterate{1.0, 1e-13}));
    EXPECT_FALSE(may_leave_again(1.0, LeftIterate{1.0, 0.0}));
    EXPECT_FALSE(may_leave_again(below, LeftIterate{1.0, 1.0}));
    EXPECT_TRUE(may_leave_again(1.0 - 2e-4, LeftIterate{1.0, 1.0}));
    EXPECT_FALSE(may_leave_again(std::numeric_limits<double>::quiet_NaN(), LeftIterate{1.0, 0.0}));
}

// The walk's step is above the zero step, and x is not a solution: no trial is formed, and the
// next radius is half the step's largest entry.
TEST_F(ActiveSetKernelDriverSeams, AStepAboveTheZeroStepIsRejectedWithoutATrial) {
    refuse_all();
    walk_goes_to({2.0, 0.5});
    const Solved r = solve(hill(1.0), options());
    ASSERT_EQ(WalkSeam::replaced_optimal_walk_steps, 1);
    EXPECT_EQ(r.kernel.walk_step_refused, 1);
    EXPECT_EQ(r.kernel.walk_step_marked + r.kernel.walk_step_converged, 0);
    EXPECT_EQ(r.counters.rejected_steps, 1);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.x(0), 0.0);
    EXPECT_NEAR(r.x(1), 1.0, 1e-9);

    // Without the rule the same step is a trial, which the funnel judges.
    reset();
    walk_goes_to({2.0, 0.5});
    const Solved walk = solve(hill(1.0), options(false));
    EXPECT_EQ(walk.counters.evals_full + walk.counters.diagnostics.evals_values,
              r.counters.evals_full + r.counters.diagnostics.evals_values + 1);
}

// The radius after it, seen in the step of the next major, which the walk takes to the window.
TEST_F(ActiveSetKernelDriverSeams, TheNextRadiusIsHalfTheStep) {
    refuse_all();
    walk_goes_to({1.5, 0.5});
    const Solved r = solve(hill(4.0), options());
    ASSERT_EQ(r.kernel.walk_step_refused, 1);
    std::vector<double> radii;
    for (const IterationRecord &row : r.history) {
        if (row.step_norm) {
            radii.push_back(*row.step_norm);
        }
    }
    ASSERT_FALSE(radii.empty());
    EXPECT_NE(std::find(radii.begin(), radii.end(), 0.75), radii.end());
}

// x is a solution with the multipliers of the walk's answer: the solve ends there, and the warm
// start it gives has the activity of the zero step, not that of the step.
TEST_F(ActiveSetKernelDriverSeams, AtASolutionTheStepIsReplacedByZero) {
    refuse_all();
    walk_goes_to({2.0, 0.0});
    const Solved r = solve(hill(1.0, true), options());
    ASSERT_EQ(WalkSeam::replaced_optimal_walk_steps, 1);
    EXPECT_EQ(r.kernel.walk_step_converged, 1);
    EXPECT_EQ(r.kernel.walk_step_refused, 0);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.x, Vec(Vec::Zero(2)));
    EXPECT_EQ(r.counters.rejected_steps, 0);
    const auto &warm = hven::detail::SqpWarmAccess::state(r.sqp_warm_start);
    ASSERT_EQ(warm.qp_working_set.bound_state().size(), 2u);
    EXPECT_EQ(warm.qp_working_set.bound_state()[0], BoundState::kAtLower);
    ASSERT_FALSE(r.history.empty());
    ASSERT_TRUE(r.history.back().step_norm.has_value());
    EXPECT_EQ(*r.history.back().step_norm, 0.0);
}

// In full-step mode the same step is marked and taken: the mode's path is not changed.
TEST_F(ActiveSetKernelDriverSeams, FullStepModeTakesTheStep) {
    const QpAsNlpModel m = hill(0.0, true);
    const Solved cold = solve(m, options(false));
    ASSERT_EQ(cold.status, SolveStatus::kOptimal);
    // The same solution with a multiplier that is not its own: a subproblem has to be solved.
    hven::detail::SqpWarmState state = hven::detail::SqpWarmAccess::state(cold.sqp_warm_start);
    ASSERT_EQ(state.lambda_e.size(), 1);
    state.lambda_e(0) = 1.0;
    refuse_all();
    walk_goes_to({2.0, 0.0});
    const Solved r = solve_new(options(), hven::detail::problem_ref(m), m.start_point(),
                               hven::detail::SqpWarmAccess::wrap(std::move(state)));
    ASSERT_EQ(WalkSeam::replaced_optimal_walk_steps, 1);
    ASSERT_NE(r.counters.start_level_used, StartLevel::kCold);
    EXPECT_EQ(r.kernel.walk_step_marked, 1);
    EXPECT_EQ(r.kernel.walk_step_converged + r.kernel.walk_step_refused, 0);
}

// The elastic ladder's step is not compared: the walk found the subproblem infeasible too.
TEST_F(ActiveSetKernelDriverSeams, NotAnElasticStep) {
    QpProblem q;
    q.H = SpMatRM(2, 2);
    q.g = Vec::Zero(2);
    q.Ae = SpMatRM(1, 2);
    q.Ae.insert(0, 0) = 1.0;
    q.Ae.insert(0, 1) = 1.0;
    q.be = Vec::Constant(1, 4.0);
    q.Ai = SpMatRM(0, 2);
    q.bi = Vec(0);
    q.lower = Vec::Constant(2, -1.0);
    q.upper = Vec::Constant(2, 1.0);
    refuse_all();
    const Solved r = solve(QpAsNlpModel(std::move(q), Vec::Zero(2)), options());
    EXPECT_NE(r.status, SolveStatus::kOptimal);
    EXPECT_GE(r.kernel.refused_unproved, 1);
    EXPECT_EQ(r.kernel.walk_step_zero_misses_rows + r.kernel.walk_step_read, 0);
}

// x0 + x1 = 4 on |x_j| <= box, no objective.
QpAsNlpModel sum_is_four(double box) {
    QpProblem q;
    q.H = SpMatRM(2, 2);
    q.g = Vec::Zero(2);
    q.Ae = SpMatRM(1, 2);
    q.Ae.insert(0, 0) = 1.0;
    q.Ae.insert(0, 1) = 1.0;
    q.be = Vec::Constant(1, 4.0);
    q.Ai = SpMatRM(0, 2);
    q.bi = Vec(0);
    q.lower = Vec::Constant(2, -box);
    q.upper = Vec::Constant(2, box);
    return QpAsNlpModel(std::move(q), Vec::Zero(2));
}

// 3 x <= 3 and 7 x >= 14 without bounds, no objective: infeasible. The weights that come back, 1
// and a double next to 3/7, do not cancel the slopes, and neither do the two roundings of them that
// are tried, so that no proof is found for the problem. In a window there is one.
QpAsNlpModel two_rows_apart() {
    QpProblem q;
    q.H = SpMatRM(1, 1);
    q.g = Vec::Zero(1);
    q.Ae = SpMatRM(0, 1);
    q.be = Vec(0);
    q.Ai = SpMatRM(2, 1);
    q.Ai.insert(0, 0) = 3.0;
    q.Ai.insert(1, 0) = -7.0;
    q.bi = Vec(2);
    q.bi << 3.0, -14.0;
    q.lower = Vec::Constant(1, -std::numeric_limits<double>::infinity());
    q.upper = Vec::Constant(1, std::numeric_limits<double>::infinity());
    return QpAsNlpModel(std::move(q), Vec::Zero(1));
}

// SolveResult::infeasibility_certified speaks of the rows at the returned point within the
// caller's bounds, and is proved from them at the end of the solve. What the kernel said of a
// subproblem is no part of it: not that it found no point and proved nothing, and not a proof,
// which has the radius in it here.
TEST_F(ActiveSetKernelDriverSeams, WhatTheKernelSaysOfASubproblemIsNotTheCertificate) {
    const QpAsNlpModel m = two_rows_apart();
    const Solved walk = solve(m, options(false));
    ASSERT_EQ(walk.status, SolveStatus::kInfeasible) << walk.message;
    ASSERT_FALSE(walk.infeasibility_certified) << "the premise: no proof is found";
    for (const bool refused : {true, false}) {
        SCOPED_TRACE(refused ? "without a proof" : "with a proof of the subproblem");
        reset();
        if (refused) {
            refuse_all();
        }
        const Solved r = solve(m, options());
        EXPECT_GE(r.kernel.asked, 1);
        EXPECT_EQ(refused ? r.kernel.refused_unproved : r.kernel.infeasible_in_window,
                  r.kernel.asked);
        EXPECT_GE(r.counters.restoration_entries, 1);
        EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
        EXPECT_EQ(r.stop_reason, StopReason::kNone);
        EXPECT_FALSE(r.infeasibility_certified) << r.message;
        EXPECT_EQ(r.infeasibility_second_order, walk.infeasibility_second_order);
        EXPECT_NE(r.message.find("uncertified"), std::string::npos) << r.message;
    }
}

// The other way round: a problem that is proved infeasible is certified whatever the kernel said,
// as without it, and the next one, which is feasible, is not. One solver, so that nothing is kept.
TEST_F(ActiveSetKernelDriverSeams, TheCertificateIsNotTheKernels) {
    const QpAsNlpModel never = sum_is_four(1.0);
    const QpAsNlpModel wide = sum_is_four(10.0);
    const Solved walk = solve(never, options(false));
    ASSERT_EQ(walk.status, SolveStatus::kInfeasible);
    ASSERT_TRUE(walk.infeasibility_certified) << walk.message;
    for (const bool refused : {true, false}) {
        SCOPED_TRACE(refused ? "without a proof" : "with a proof of the subproblem");
        reset();
        if (refused) {
            refuse_all();
        }
        const auto unanswered = [refused](const Solved &r) {
            return refused ? r.kernel.refused_unproved : r.kernel.infeasible;
        };
        Options o = options();
        o.trust_region_initial = 0.5;
        SqpSolver s = solver(o);
        const Solved r = solve_with(s, hven::detail::problem_ref(never), never.start_point());
        EXPECT_GE(unanswered(r), 1);
        EXPECT_EQ(r.status, walk.status);
        EXPECT_EQ(r.stop_reason, walk.stop_reason);
        EXPECT_TRUE(r.infeasibility_certified) << r.message;
        EXPECT_EQ(r.infeasibility_second_order, walk.infeasibility_second_order);
        EXPECT_EQ(r.message, walk.message);

        const Solved next = solve_with(s, hven::detail::problem_ref(wide), r.x, r.sqp_warm_start);
        EXPECT_GE(unanswered(next), 1);
        EXPECT_EQ(next.status, SolveStatus::kOptimal) << next.message;
        EXPECT_FALSE(next.infeasibility_certified);
    }
}

// 3 - 3 x <= 0 and twice 1.45 x + x^2/4 <= 0 on |x| <= 10 from 0.5: infeasible. The sum of the
// violations is least at x = 0.1, and the largest one is smaller at 0.5 than there.
class WorseWhereTheSumIsLeast final : public NlpModel {
  public:
    Index n() const override { return 1; }
    Index me() const override { return 0; }
    Index mi() const override { return 3; }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return Vec::Constant(1, 0.5); }
    double eval_f(const Vec &x) const override { return 5e-4 * x(0) * x(0); }
    Vec eval_grad(const Vec &x) const override { return 1e-3 * x; }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override {
        const double q = 1.45 * x(0) + 0.25 * x(0) * x(0);
        return Vec{{3.0 - 3.0 * x(0), q, q}};
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 1); }
    SpMatRM eval_jac_i(const Vec &x) const override {
        const double dq = 1.45 + 0.5 * x(0);
        return column({-3.0, dq, dq});
    }
    SpMatRM eval_hess(const Vec &, double s, const Vec &, const Vec &li) const override {
        return column({1e-3 * s + 0.5 * (li(1) + li(2))});
    }

  private:
    static SpMatRM column(const std::vector<double> &v) {
        SpMatRM a(static_cast<Index>(v.size()), 1);
        for (std::size_t i = 0; i < v.size(); ++i) {
            a.insert(static_cast<Index>(i), 0) = v[i];
        }
        a.makeCompressed();
        return a;
    }
    Vec lo_ = Vec::Constant(1, -10.0);
    Vec up_ = Vec::Constant(1, 10.0);
};

// Which point is returned hangs on the first-order test at the restored point, and that too is not
// the kernel's. It refuses here, because the restoration ends at a stationary point of the
// violation plus its proximity term, and the point where it was entered is put back: the better
// one, of which nothing is claimed.
TEST_F(ActiveSetKernelDriverSeams, TheFirstOrderTestOfTheRestorationIsNotTheKernels) {
    const WorseWhereTheSumIsLeast m;
    Options o = options(false);
    o.trust_region_initial = 1.0;
    ASSERT_NEAR(solve(m, o).x(0), 0.1, 1e-5) << "the premise: the restored point is returned";
    o.experimental.set("sqp.restoration_proximity", "0.01");
    const Solved walk = solve(m, o);
    ASSERT_EQ(walk.status, SolveStatus::kNumericalError) << walk.message;
    ASSERT_GT(walk.x(0), 0.4) << "the premise: the entry point is back";
    o.kernel = true;
    for (const bool refused : {true, false}) {
        SCOPED_TRACE(refused ? "without a proof" : "with a proof of the subproblem");
        reset();
        if (refused) {
            refuse_all();
        }
        const Solved r = solve(m, o);
        EXPECT_GE(refused ? r.kernel.refused_unproved : r.kernel.infeasible, 1);
        EXPECT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
        EXPECT_EQ(r.stop_reason, StopReason::kRestorationNoClaim);
        EXPECT_EQ(r.message, walk.message);
        EXPECT_GT(r.x(0), 0.4);
        EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kNotRun);
        EXPECT_FALSE(r.infeasibility_certified) << r.message;
    }
}

// min sum_i 1/4 x_i^4 - (1 + i/10) x_i on x_i + (1 + i/10) x_(i+1) <= 1, i = 0..4, |x| <= 5.
class Chain final : public NlpModel {
  public:
    Index n() const override { return 6; }
    Index me() const override { return 0; }
    Index mi() const override { return 5; }
    double eval_f(const Vec &x) const override {
        double f = 0.0;
        for (Index i = 0; i < 6; ++i) {
            f += 0.25 * x(i) * x(i) * x(i) * x(i) - weight(i) * x(i);
        }
        return f;
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(6);
        for (Index i = 0; i < 6; ++i) {
            g(i) = x(i) * x(i) * x(i) - weight(i);
        }
        return g;
    }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override {
        Vec c(5);
        for (Index i = 0; i < 5; ++i) {
            c(i) = x(i) + weight(i) * x(i + 1) - 1.0;
        }
        return c;
    }
    SpMatRM eval_hess(const Vec &x, double scale, const Vec &, const Vec &) const override {
        SpMatRM h(6, 6);
        for (Index i = 0; i < 6; ++i) {
            h.insert(i, i) = 3.0 * scale * x(i) * x(i);
        }
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 6); }
    SpMatRM eval_jac_i(const Vec &) const override {
        SpMatRM a(5, 6);
        for (Index i = 0; i < 5; ++i) {
            a.insert(i, i) = 1.0;
            a.insert(i, i + 1) = weight(i);
        }
        a.makeCompressed();
        return a;
    }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return Vec::Constant(6, 0.4); }

  private:
    static double weight(Index i) { return 1.0 + 0.1 * static_cast<double>(i); }
    Vec lower_ = Vec::Constant(6, -5.0);
    Vec upper_ = Vec::Constant(6, 5.0);
};

// The kernel has the walk's seed, the activity of the last answer: the rows are not found again.
TEST_F(ActiveSetKernelDriverSeams, TheKernelStartsFromTheSeed) {
    std::vector<long> iterations;
    KernelSeam::on_result = [&](int, KernelResult &r) {
        iterations.push_back(static_cast<long>(r.iterations));
    };
    ASSERT_EQ(solve(Chain(), options()).status, SolveStatus::kOptimal);
    ASSERT_GE(iterations.size(), 2u);
    EXPECT_LT(2 * iterations[1], iterations[0] + 1);
}

// The step's origin, where the kernel answered and the step is not its own: the elastic ladder's
// after an infeasible answer, and the correction's after a promoted one.
TEST_F(ActiveSetKernelDriverSeams, AnElasticStepIsNotTheKernels) {
    Options o = options();
    o.trust_region_initial = 0.5;
    const Solved r = solve(sum_is_four(10.0), o);
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    const auto infeasible = static_cast<std::size_t>(r.kernel.infeasible);
    ASSERT_GE(infeasible, 1u);
    ASSERT_GT(r.kernel.optimal, 0);
    // The radius grows from step to step: first the infeasible subproblems, then the others.
    std::vector<bool> expected(infeasible, false);
    expected.insert(expected.end(), static_cast<std::size_t>(r.kernel.optimal), true);
    expected.push_back(false); // the last row has no step
    EXPECT_EQ(WalkSeam::kernel_steps, expected);
}

// min 2 (x0^2 + x1^2 - 1) - x0 on the unit circle, from the angle 0.1: near the solution the full
// step raises the objective and the violation, and the corrected one is taken.
class OnTheCircle final : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return 2.0 * (x.squaredNorm() - 1.0) - x(0); }
    Vec eval_grad(const Vec &x) const override {
        Vec g = 4.0 * x;
        g(0) -= 1.0;
        return g;
    }
    Vec eval_ce(const Vec &x) const override { return Vec::Constant(1, x.squaredNorm() - 1.0); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double scale, const Vec &lambda, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = 4.0 * scale + 2.0 * lambda(0);
        h.insert(1, 1) = 4.0 * scale + 2.0 * lambda(0);
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM a(1, 2);
        a.insert(0, 0) = 2.0 * x(0);
        a.insert(0, 1) = 2.0 * x(1);
        a.makeCompressed();
        return a;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override {
        Vec x(2);
        x << std::cos(0.1), std::sin(0.1);
        return x;
    }

  private:
    Vec lower_ = Vec::Constant(2, -10.0);
    Vec upper_ = Vec::Constant(2, 10.0);
};

TEST_F(ActiveSetKernelDriverSeams, APromotedCorrectionIsNotTheKernels) {
    const Solved r = solve(OnTheCircle(), options());
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    ASSERT_GE(r.counters.diagnostics.soc_applied, 1) << "no correction was taken";
    ASSERT_EQ(r.kernel.optimal, r.kernel.asked);
    // A record tells of the attempt that led to its point, the internal row of the one that left
    // it.
    std::vector<bool> expected;
    for (std::size_t i = 1; i < r.history.size(); ++i) {
        expected.push_back(!r.history[i].soc.value_or(false));
    }
    expected.push_back(false);
    EXPECT_EQ(WalkSeam::kernel_steps, expected);
}

// Each major has one main subproblem and the kernel is called for that one only: not for the
// ladder's subproblems and not for the correction's. A second solve of the same subproblem, from
// 0, is no other call.
TEST_F(ActiveSetKernelDriverSeams, NotForElasticAndCorrectionSubproblems) {
    Index calls = 0;
    KernelSeam::on_result = [&](int solve, KernelResult &) { calls += solve == 1 ? 1 : 0; };
    Index elastic = 0;
    Index corrections = 0;
    for (const double radius : {1.0, 10.0}) {
        for (const int n : kDevelopmentSet) {
            SCOPED_TRACE(n);
            const auto p = make_hs(n);
            Options o = options();
            o.trust_region_initial = radius;
            calls = 0;
            const Solved r = solve(*p.model, o);
            const auto solved =
                std::count_if(r.history.begin(), r.history.end(), [](const IterationRecord &row) {
                    return row.sqp && row.sqp->qp_solved.value_or(false);
                });
            EXPECT_EQ(calls, solved);
            elastic += r.counters.elastic_activations;
            corrections += r.counters.soc_steps;
        }
    }
    EXPECT_GT(elastic, 0);
    EXPECT_GT(corrections, 0);
}

// Only the caller declares a Hessian convex, and that word reaches the kernel through the driver.
// The entries of this one, [2 1; 1 2], do not show it.
TEST_F(ActiveSetKernelDriverSeams, TheCallersWordOnConvexityReachesTheKernel) {
    using hven::detail::cert::SecondOrder;
    QpProblem q;
    q.H = SpMatRM(2, 2);
    q.H.insert(0, 0) = 2.0;
    q.H.insert(0, 1) = 1.0;
    q.H.insert(1, 1) = 2.0;
    q.g = Vec::Constant(2, -3.0);
    q.Ae = SpMatRM(0, 2);
    q.be = Vec(0);
    q.Ai = SpMatRM(0, 2);
    q.bi = Vec(0);
    q.lower = Vec::Constant(2, -5.0);
    q.upper = Vec::Constant(2, 5.0);
    const QpAsNlpModel m(std::move(q), Vec::Zero(2));
    for (const bool declared : {false, true}) {
        SCOPED_TRACE(declared);
        std::vector<SecondOrder> reports;
        KernelSeam::on_result = [&](int, KernelResult &r) {
            if (r.finished) {
                reports.push_back(r.finished->report);
            }
        };
        Options o = options();
        o.qp.hessian_known_convex = declared;
        ASSERT_EQ(solve(m, o).status, SolveStatus::kOptimal);
        ASSERT_FALSE(reports.empty());
        for (const SecondOrder report : reports) {
            EXPECT_EQ(report == SecondOrder::kDeclared, declared);
        }
    }
}

// With the walk behind the kernel a restoration's own subproblems are the walk's.
TEST_F(ActiveSetKernelDriverSeams, NotInTheRestoration) {
    std::ptrdiff_t calls = 0;
    KernelSeam::on_result = [&](int, KernelResult &) { ++calls; };
    QpProblem q;
    q.H = SpMatRM(2, 2);
    q.H.insert(0, 0) = 1.0;
    q.H.insert(1, 1) = 1.0;
    q.g = Vec::Zero(2);
    q.Ae = SpMatRM(1, 2);
    q.Ae.insert(0, 0) = 1.0;
    q.be = Vec::Constant(1, 5.0);
    q.Ai = SpMatRM(0, 2);
    q.bi = Vec(0);
    q.lower = Vec::Zero(2);
    q.upper = Vec::Ones(2);
    const Solved r = solve(QpAsNlpModel(std::move(q), Vec::Constant(2, 0.5)), options());
    ASSERT_GT(r.counters.restoration_iters, 0) << "no restoration";
    // The history has the rows of the main solve only.
    const auto solved = std::count_if(r.history.begin(), r.history.end(), [](const auto &row) {
        return row.sqp && row.sqp->qp_solved.value_or(false);
    });
    EXPECT_GE(calls, 1);
    EXPECT_EQ(calls, solved);
}

// The stop flag reaches the kernel: set between its two solves, it ends the second. The first is
// made to end above 0, which is what the second is for.
TEST_F(ActiveSetKernelDriverSeams, TheKernelReadsTheStopFlag) {
    StopSource source;
    std::vector<KernelReason> reasons;
    KernelSeam::on_result = [&](int solve, KernelResult &r) {
        reasons.push_back(r.reason);
        if (solve == 1) {
            source.request_stop();
            r.x = {2.0, 0.0};
        }
    };
    SolveBudget budget;
    budget.stop = source.token();
    const QpAsNlpModel m = hill(1.0);
    const Solved r = solve_new(options(), hven::detail::problem_ref(m), m.start_point(), budget);
    EXPECT_EQ(r.status, SolveStatus::kInterrupted);
    ASSERT_EQ(reasons.size(), 2u);
    EXPECT_EQ(reasons[1], KernelReason::kStopRequested);
}

// The adapter judges an inexact answer by the driver's bounds: one that the driver would refuse is
// no answer, and the walk is asked.
TEST_F(ActiveSetKernelDriverSeams, AnInexactAnswerIsJudgedByTheDriversBounds) {
    KernelSeam::on_result = [](int, KernelResult &r) {
        r.status = KernelStatus::kInexact;
        // A gradient of 2.4e-7 is left: relative to the largest entry of g, 3, it is within the
        // driver's bound of 1e-7 and above the QP's own.
        r.x[1] -= 0x1p-22;
    };
    const Solved good = solve(hill(1.0), options());
    EXPECT_EQ(good.status, SolveStatus::kOptimal);
    EXPECT_GE(good.kernel.inexact, 1);
    EXPECT_EQ(good.kernel.refused_inexact, 0);
    EXPECT_EQ(good.counters.qp_failures_routed, 0);

    KernelSeam::on_result = [](int, KernelResult &r) {
        r.status = KernelStatus::kInexact;
        r.x = {0.0, 0.5}; // half the way: better than 0, with a gradient of 1/2 left
    };
    const Solved bad = solve(hill(1.0), options());
    EXPECT_EQ(bad.status, SolveStatus::kOptimal);
    EXPECT_GE(bad.kernel.refused_inexact, 1);
    EXPECT_EQ(bad.counters.qp_failures_routed, 0);
    EXPECT_EQ(bad.iterations, good.iterations);
}

// Every reading of the kernel says: first order met, second order not verified, x'H x < 0.
void read_as_not_verified() {
    KernelSeam::on_reading = [](bool, TerminalCertificate &c) {
        c.holds = false;
        c.reason = QpCertificateRefusal::kSecondOrderUnverified;
        c.failed = 1u << static_cast<unsigned>(QpCertificateRefusal::kSecondOrderUnverified);
        c.nonconvex = true;
        c.inertia_trusted = false;
        c.curvature = -1.0;
    };
}

Solved solve_with_the_kernel(const NlpModel &m, bool walk_behind) {
    SqpSolver s = solver(options());
    hven::detail::SqpSolverAccess::impl(s).use_active_set_kernel(true, walk_behind);
    return solve_with(s, hven::detail::problem_ref(m), m.start_point());
}

// The kernel also says kInexact of a point whose tests have all held, when its last look at the
// rows finds one missed beyond its tolerance. The row of the iteration record then names the rows,
// and not the second order, which here the entries of H give.
TEST_F(ActiveSetKernelDriverSeams, AMissedRowIsNotReportedAsTheSecondOrder) {
    QpProblem q;
    q.H = SpMatRM(2, 2);
    q.H.insert(0, 0) = 2.0;
    q.H.insert(1, 1) = 1.0;
    q.g = Vec(2);
    q.g << -2.0, -1.0;
    q.Ae = SpMatRM(1, 2);
    q.Ae.insert(0, 1) = 1.0;
    q.be = Vec::Constant(1, 0.5);
    q.Ai = SpMatRM(0, 2);
    q.bi = Vec(0);
    q.lower = Vec::Constant(2, -5.0);
    q.upper = Vec::Constant(2, 5.0);
    const QpAsNlpModel model(std::move(q), Vec::Zero(2));
    KernelSeam::on_result = [](int, KernelResult &r) {
        if (r.status == KernelStatus::kOptimal) {
            r.status = KernelStatus::kInexact;
            r.reason = KernelReason::kRowFeasibility;
        }
    };
    const Solved r = solve(model, options());
    ASSERT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    Index inexact = 0;
    for (const auto &record : r.history) {
        if (record.sqp && record.sqp->qp_inexact_reason) {
            ++inexact;
            EXPECT_EQ(record.sqp->qp_inexact_reason, QpInexactReason::kRowFeasibility);
            EXPECT_EQ(record.sqp->qp_second_order, QpSecondOrder::kConvex);
        }
    }
    EXPECT_GE(inexact, 1);
    EXPECT_GE(r.counters.diagnostics.qp_inexact_accepted_row_feasibility, 1);
    EXPECT_EQ(r.counters.diagnostics.qp_inexact_accepted_second_order_unverified, 0);
}

// With no walk behind the kernel such an answer to a main subproblem is the step, and its
// multipliers are those of the next point. The row's price, 1/2, is new with that step.
TEST_F(ActiveSetKernelDriverSeams, AnAnswerWithoutItsSecondOrderIsTheStepAndItsMultipliers) {
    const QpAsNlpModel model = hill(1.0, true, 0.5);
    const Solved plain = solve_with_the_kernel(model, false);
    ASSERT_EQ(plain.status, SolveStatus::kOptimal) << plain.message;
    ASSERT_NE(plain.lambda(0), 0.0);
    read_as_not_verified();
    const Solved r = solve_with_the_kernel(model, false);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.x, plain.x);
    EXPECT_EQ(r.lambda, plain.lambda);
    EXPECT_EQ(r.iterations, plain.iterations);
    EXPECT_GE(r.counters.diagnostics.qp_inexact_accepted_second_order_unverified, 1);
    EXPECT_EQ(r.kernel.refused_inexact, 0);
    EXPECT_EQ(r.counters.diagnostics.qp_failure_steps_judged, 0);
    // With the walk behind it the kernel gives no such answer, and the walk is asked.
    const Solved walked = solve_with_the_kernel(model, true);
    EXPECT_GE(walked.kernel.refused_inexact, 1);
}

// Such an answer is no word: an end at which the subproblem has only such a one says that the
// second order is not verified.
TEST_F(ActiveSetKernelDriverSeams, AnAnswerWithoutItsSecondOrderCertifiesNoEnd) {
    constexpr const char *kSaid = "second order not verified";
    const QpAsNlpModel model = hill(1.0, true, 0.5);
    const Solved plain = solve_with_the_kernel(model, false);
    ASSERT_EQ(plain.status, SolveStatus::kOptimal) << plain.message;
    ASSERT_EQ(plain.message.find(kSaid), std::string::npos);
    ASSERT_GE(plain.kernel.end.asked, 1);
    read_as_not_verified();
    const Solved r = solve_with_the_kernel(model, false);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_GE(r.kernel.end.asked, 1);
    EXPECT_EQ(r.kernel.end.passed, 0);
    EXPECT_NE(r.message.find(kSaid), std::string::npos) << r.message;
}

// A row missed by less than the tolerance of the NLP still leaves 0 a reference for the kernel's
// answer: one that is above it is solved again, from 0.
TEST_F(ActiveSetKernelDriverSeams, TheToleranceOfTheNlpReachesTheKernel) {
    constexpr double kMiss = 0x1p-24; // above qp.feasibility_tol, below common.feasibility_tol
    std::vector<int> solves;
    KernelSeam::on_result = [&](int solve, KernelResult &r) {
        solves.push_back(solve);
        if (solves.size() == 1) {
            r.x = {2.0, kMiss};
        }
    };
    const Solved r = solve(hill(1.0, true, kMiss), options());
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.x(0), 0.0);
    ASSERT_GE(solves.size(), 2u);
    EXPECT_EQ(solves[0], 1);
    EXPECT_EQ(solves[1], 2);
}

// The first subproblem is the walk's and the others are the kernel's: the internal row tells whose
// each step is, and the factorization that the walk has kept, of the first, is not handed on.
TEST_F(ActiveSetKernelDriverSeams, AfterTheWalkTheKernel) {
    int calls = 0;
    KernelSeam::on_result = [&](int, KernelResult &r) {
        if (++calls == 1) {
            r.status = KernelStatus::kNumericalError;
            r.reason = KernelReason::kInfeasibleUncertified;
        }
    };
    Options o = options();
    o.common.start_level = StartLevel::kHot;
    SqpSolver s = solver(o);
    const Chain m;
    const Solved r = solve_with(s, hven::detail::problem_ref(m), m.start_point());
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    ASSERT_GE(calls, 2);
    // A record tells of the attempt that led to its point, and the internal row of the one that
    // left it: the first record has none, and the last row.
    std::vector<bool> expected;
    int solved = 0;
    for (std::size_t i = 1; i < r.history.size(); ++i) {
        const bool qp = r.history[i].sqp && r.history[i].sqp->qp_solved.value_or(false);
        solved += qp ? 1 : 0;
        expected.push_back(qp && solved > 1);
    }
    expected.push_back(false);
    EXPECT_EQ(WalkSeam::kernel_steps, expected);
    EXPECT_EQ(hven::detail::SqpWarmAccess::state(r.sqp_warm_start).hot, nullptr);
}

// A failed subproblem that is solved again on the other algebra belongs to the walk.
TEST_F(ActiveSetKernelDriverSeams, NotOnAPendingRetryRung) {
    int calls = 0;
    KernelSeam::on_result = [&](int, KernelResult &r) {
        ++calls;
        r.status = KernelStatus::kNumericalError;
        r.reason = KernelReason::kInfeasibleUncertified;
    };
    WalkSeam::fail_walk_qps = 1;
    Options o = options();
    o.advanced.qp_failure_step = false; // the failed step itself is not tried
    const Solved r = solve(hill(1.0), o);
    ASSERT_EQ(WalkSeam::forced, 1);
    ASSERT_EQ(r.counters.diagnostics.qp_retry_rung_algebra, 1);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(calls, r.kernel.asked);
    EXPECT_EQ(calls, r.iterations - 1);
}

// Nor is the kernel asked on the rung after it, the same subproblem with more regularization.
TEST_F(ActiveSetKernelDriverSeams, NotOnTheRungWithMoreRegularization) {
    int calls = 0;
    KernelSeam::on_result = [&](int solve, KernelResult &r) {
        calls += solve == 1 ? 1 : 0;
        r.status = KernelStatus::kNumericalError;
        r.reason = KernelReason::kInfeasibleUncertified;
    };
    WalkSeam::fail_walk_qps = 3;
    WalkSeam::as_e2_termination = true; // the failure for which that rung is meant
    Options o = options();
    o.advanced.qp_failure_step = false;
    o.advanced.max_consecutive_qp_failures = 4;
    const Solved r = solve(hill(1.0), o);
    ASSERT_EQ(WalkSeam::forced, 3);
    ASSERT_EQ(r.counters.diagnostics.qp_retry_rung_algebra, 1);
    ASSERT_EQ(r.counters.diagnostics.qp_retry_rung_cold, 1); // an ordinary one: asked again
    ASSERT_EQ(r.counters.diagnostics.qp_retry_rung_regularization, 1);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(calls, r.kernel.asked);
    EXPECT_EQ(calls, r.iterations - 2);
}

// 0 misses a row: there is nothing to compare with, and the step is taken as without the kernel.
TEST_F(ActiveSetKernelDriverSeams, NotWhereTheZeroStepMissesARow) {
    refuse_all();
    walk_goes_to({2.0, 1.0});
    const Solved far = solve(hill(1.0, true, 1.0), options());
    ASSERT_EQ(WalkSeam::replaced_optimal_walk_steps, 1);
    EXPECT_GE(far.kernel.walk_step_zero_misses_rows, 1);
    EXPECT_EQ(far.kernel.walk_step_zero_misses_within_tol, 0);
    EXPECT_EQ(far.kernel.walk_step_refused + far.kernel.walk_step_converged, 0);

    reset();
    refuse_all();
    walk_goes_to({2.0, 0x1p-34});
    const Solved near = solve(hill(1.0, true, 0x1p-34), options()); // 5.8e-11 < 1e-9
    ASSERT_EQ(WalkSeam::replaced_optimal_walk_steps, 1);
    EXPECT_GE(near.kernel.walk_step_zero_misses_within_tol, 1);
    EXPECT_EQ(near.kernel.walk_step_zero_misses_rows, 0);
    EXPECT_EQ(near.kernel.walk_step_refused + near.kernel.walk_step_converged, 0);
}

// A step without motion is the driver's zero step already, although this one is above 0 by 5e-23.
TEST_F(ActiveSetKernelDriverSeams, NotAStepWithoutMotion) {
    refuse_all();
    walk_goes_to({0x1p-37, 0.0});
    const Solved r = solve(hill(1.0, true), options());
    ASSERT_EQ(WalkSeam::replaced_optimal_walk_steps, 1);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.iterations, 1);
    EXPECT_EQ(r.kernel.walk_step_read, 0);
}

// At the smallest radius the step is taken: the rule ends no solve.
TEST_F(ActiveSetKernelDriverSeams, NotBelowTheSmallestRadius) {
    refuse_all();
    walk_goes_to({2.0, 0.5});
    Options o = options();
    o.trust_region_min = 1.5;
    const Solved r = solve(hill(1.0), o);
    ASSERT_EQ(WalkSeam::replaced_optimal_walk_steps, 1);
    EXPECT_EQ(r.kernel.walk_step_marked, 1);
    EXPECT_EQ(r.kernel.walk_step_refused, 0);

    reset();
    refuse_all();
    walk_goes_to({2.0, 0.5});
    o.trust_region_min = 1.0; // the next radius, and not above it: rejected
    EXPECT_EQ(solve(hill(1.0), o).kernel.walk_step_refused, 1);
}

// A stop during the kernel's solve ends the solve as one during the walk's does.
TEST_F(ActiveSetKernelDriverSeams, AStopDuringTheKernelEndsTheSolve) {
    StopSource source;
    int calls = 0;
    KernelSeam::on_result = [&](int, KernelResult &r) {
        ++calls;
        source.request_stop();
        r.status = KernelStatus::kNumericalError;
        r.reason = KernelReason::kStopRequested;
    };
    SolveBudget budget;
    budget.stop = source.token();
    const QpAsNlpModel m = hill(1.0);
    const Solved r = solve_new(options(), hven::detail::problem_ref(m), m.start_point(), budget);
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(r.kernel.refused_stopped, 1);
    EXPECT_EQ(r.status, SolveStatus::kInterrupted);
    EXPECT_EQ(r.stop_reason, StopReason::kStopRequested);
}

// An input that the kernel does not take goes to the walk, and so does a call that ends in any
// other exception; the message names the latter. What passes the inner boundary leaves the solve.
TEST_F(ActiveSetKernelDriverSeams, AnInputTheKernelRefusesGoesToTheWalk) {
    KernelSeam::on_result = [](int, KernelResult &) { throw std::invalid_argument("test"); };
    const Solved r = solve(hill(1.0), options());
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_GE(r.kernel.refused_other, 1);
    EXPECT_EQ(r.kernel.refused_other, r.kernel.asked);
    KernelSeam::on_result = [](int, KernelResult &) { throw std::runtime_error("test"); };
    const Solved converted = solve(hill(1.0), options());
    EXPECT_EQ(converted.status, SolveStatus::kOptimal);
    EXPECT_NE(converted.message.find("ended in an exception"), std::string::npos);
    EXPECT_GE(converted.kernel.refused_other, 1);
    EXPECT_EQ(converted.kernel.refused_other, converted.kernel.asked);
    KernelSeam::on_result = [](int, KernelResult &) { throw BackendError("test"); };
    EXPECT_THROW((void)solve(hill(1.0), options()), BackendError);
}

// The solve with everything it writes about itself: the whole trace (every row of the path, every
// subproblem, the counters) without what the clock says.
struct Recorded {
    Solved solved;
    std::string trace;
    std::string counters;
    int kernel_calls = 0;
};

Recorded record(const NlpModel &m, int at_call, const std::function<void()> &throw_this) {
    Recorded out;
    KernelSeam::on_result = [&](int solves, KernelResult &) {
        if (solves == 1 && out.kernel_calls++ == at_call) {
            throw_this();
        }
    };
    std::ostringstream text;
    {
        JsonLinesTraceSink sink(text);
        SqpSolver s = solver(options());
        s.attach_trace(&sink);
        out.solved = solve_with(s, hven::detail::problem_ref(m), m.start_point());
    }
    KernelSeam::reset();
    static const std::regex clock("\"[a-z_]*seconds\":[^,}]*");
    out.trace = std::regex_replace(text.str(), clock, "");
    std::ostringstream counters;
    dump_counters(out.solved, counters);
    out.counters = counters.str();
    return out;
}

bool same_bits(double a, double b) {
    return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
}
bool same_bits(const Vec &a, const Vec &b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (Index i = 0; i < a.size(); ++i) {
        if (!same_bits(a(i), b(i))) {
            return false;
        }
    }
    return true;
}

// The default engine with a limit it does not reach does what it does without a limit, in every
// counter and in every bit.
TEST_F(ActiveSetKernelDriverSeams, ADefaultEngineLimitNotReachedChangesNothing) {
    const QpAsNlpModel m = hill(1.0);
    const Solved plain = solve(m, options(false));
    ASSERT_EQ(plain.status, SolveStatus::kOptimal);
    Options o = options(false);
    o.common.time_limit_seconds = 1000.0;
    const Solved r = solve(m, o);
    EXPECT_EQ(r.status, plain.status);
    EXPECT_EQ(r.stop_reason, plain.stop_reason);
    EXPECT_EQ(r.iterations, plain.iterations);
    EXPECT_EQ(r.kernel.asked, 0);
    EXPECT_TRUE(same_bits(r.x, plain.x));
    EXPECT_TRUE(same_bits(r.lambda, plain.lambda));
    EXPECT_TRUE(same_bits(r.z, plain.z));
    EXPECT_TRUE(same_bits(r.f, plain.f));
    EXPECT_EQ(r.work.objective_evals, plain.work.objective_evals);
    EXPECT_EQ(r.work.gradient_evals, plain.work.gradient_evals);
    EXPECT_EQ(r.work.constraint_evals, plain.work.constraint_evals);
    EXPECT_EQ(r.work.jacobian_evals, plain.work.jacobian_evals);
    EXPECT_EQ(r.work.hessian_evals, plain.work.hessian_evals);
    EXPECT_EQ(r.work.factorizations, plain.work.factorizations);
    std::ostringstream counters_r, counters_plain;
    dump_counters(r, counters_r);
    dump_counters(plain, counters_plain);
    EXPECT_EQ(counters_r.str(), counters_plain.str());
}

// A limit past what steady_clock can represent from the clock start is no deadline: the solve
// with one ends like the solve without a limit, in every counter and in every bit of x.
TEST_F(ActiveSetKernelDriverSeams, ALimitTheClockCannotRepresentIsNoDeadline) {
    const QpAsNlpModel m = hill(1.0);
    const Solved plain = solve(m, options());
    ASSERT_GT(plain.kernel.asked, 0);
    for (const double limit : {1e20, std::numeric_limits<double>::max()}) {
        SCOPED_TRACE(limit);
        Options o = options();
        o.common.time_limit_seconds = limit;
        const Solved r = solve(m, o);
        EXPECT_EQ(r.status, plain.status);
        EXPECT_EQ(r.stop_reason, plain.stop_reason);
        EXPECT_EQ(r.iterations, plain.iterations);
        EXPECT_TRUE(same_bits(r.x, plain.x));
        EXPECT_EQ(r.work.objective_evals, plain.work.objective_evals);
        EXPECT_EQ(r.work.gradient_evals, plain.work.gradient_evals);
        EXPECT_EQ(r.work.constraint_evals, plain.work.constraint_evals);
        EXPECT_EQ(r.work.jacobian_evals, plain.work.jacobian_evals);
        EXPECT_EQ(r.work.hessian_evals, plain.work.hessian_evals);
        EXPECT_EQ(r.work.factorizations, plain.work.factorizations);
        EXPECT_EQ(r.kernel.asked, plain.kernel.asked);
        EXPECT_EQ(r.kernel.iterations, plain.kernel.iterations);
        EXPECT_EQ(r.kernel.factorizations, plain.kernel.factorizations);
        EXPECT_EQ(r.kernel.refused_stopped, plain.kernel.refused_stopped);
        EXPECT_EQ(r.kernel.refused_limit, plain.kernel.refused_limit);
        std::ostringstream counters_r, counters_plain;
        dump_counters(r, counters_r);
        dump_counters(plain, counters_plain);
        EXPECT_EQ(counters_r.str(), counters_plain.str());
    }
}

// A CALL THAT ENDS IN AN EXCEPTION IS AN ORDINARY REFUSAL AND NOTHING ELSE. The same call of the
// same solve is ended in two ways: by the exception that the adapter itself answers with a refusal
// (std::invalid_argument, after which it has forgotten its labels and its basis too), and by one
// that is converted at the inner boundary. Each adds exactly one to `asked` and to
// `refused_other`, and the two solves agree in all they return and in every line of the trace.
// Left out: the clause of the message that names the converted call, and what the clock says.
// The kernel's work counts are compared as well: neither end reports work of the call it ends.
TEST_F(ActiveSetKernelDriverSeams, AConvertedExceptionIsAnOrdinaryRefusal) {
    int compared = 0;
    for (const int number : kDevelopmentSet) {
        const auto m = make_hs(number);
        for (const int at : {0, 1, 2, 5}) {
            SCOPED_TRACE(::testing::Message() << "problem " << number << ", call " << at);
            const Recorded refused =
                record(*m.model, at, [] { throw std::invalid_argument("refused"); });
            if (refused.kernel_calls <= at) {
                break;
            }
            const Recorded converted =
                record(*m.model, at, [] { throw std::runtime_error("converted"); });
            ++compared;
            const Solved &a = refused.solved;
            const Solved &b = converted.solved;
            EXPECT_EQ(refused.kernel_calls, converted.kernel_calls);
            EXPECT_EQ(b.kernel.refused_other, 1);
            EXPECT_EQ(a.kernel.refused_other, 1);
            EXPECT_EQ(b.kernel.asked, converted.kernel_calls);
            EXPECT_EQ(a.kernel.asked, b.kernel.asked);
            EXPECT_EQ(a.kernel.iterations, b.kernel.iterations);
            EXPECT_EQ(a.kernel.factorizations, b.kernel.factorizations);
            EXPECT_EQ(a.status, b.status);
            EXPECT_EQ(a.stop_reason, b.stop_reason);
            EXPECT_EQ(a.infeasibility_certified, b.infeasibility_certified);
            EXPECT_EQ(a.returned_best_iterate, b.returned_best_iterate);
            EXPECT_EQ(a.iterations, b.iterations);
            EXPECT_EQ(a.history.size(), b.history.size());
            EXPECT_TRUE(same_bits(a.f, b.f));
            EXPECT_TRUE(same_bits(a.x, b.x));
            EXPECT_TRUE(same_bits(a.lambda, b.lambda));
            EXPECT_TRUE(same_bits(a.z, b.z));
            // The clause of the message, there and in the trace's last line, is all that differs.
            const std::string clause = "; 1 inner solve ended in an exception (the QP subproblem's "
                                       "active-set kernel solve: converted)";
            EXPECT_EQ(b.message, a.message + clause);
            std::string trace = converted.trace;
            const std::size_t at_clause = trace.find(clause);
            ASSERT_NE(at_clause, std::string::npos);
            EXPECT_TRUE(refused.trace == trace.erase(at_clause, clause.size()));
            EXPECT_EQ(refused.counters, converted.counters);
        }
    }
    EXPECT_GE(compared, 23); // the first call of every problem at least
}

} // namespace
