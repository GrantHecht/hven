// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The restoration phase on the active-set kernel, where SqpSolverImpl::use_active_set_kernel(true)
// puts it: whose subproblems are whose, their starts, how their answers are judged, the
// stall window, and what a phase may claim. The refusals come in through KernelQpAdapterSeam
// (docs/testing.md); the solves behind them are real. Compiled only into hven_sqp_seam_tests.

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <numbers>
#include <numeric>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <fmt/format.h>
#include <gtest/gtest.h>

#include <hven/core/errors.h>
#include <hven/core/stop.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/kernel_qp_adapter.h>
#include <hven/detail/sqp/kernel_qp_adapter_seam.h>
#include <hven/detail/sqp/ladder_testing.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/sqp/sqp_solver_types.h>
#include <hven/trace/trace.h>

#include "qp/support/qp_as_nlp_model.h"
#include "sqp/support/curve_through_points.h"
#include "sqp/support/two_variable_models.h"

namespace {

using namespace hven;
using hven::detail::ElasticKernelCounts;
using hven::detail::InnerFailures;
using hven::detail::MainKernelCounts;
using hven::detail::problem_ref;
using hven::detail::QpProblem;
using hven::detail::RestorationRunKernelCounts;
using hven::detail::SideKernelCounts;
using hven::detail::SqpSolverAccess;
using hven::detail::SqpSolverImpl;
using hven::detail::TerminalCertificate;
using hven::detail::cert::SecondOrder;
using hven::detail::kernel::KernelReason;
using hven::detail::kernel::KernelResult;
using hven::detail::kernel::KernelStart;
using hven::detail::kernel::KernelStatus;
using hven::detail::kernel::LabelState;
using hven::detail::kernel::StartKind;
using hven::test_support::QpAsNlpModel;
using hven::test_support::TwoVariableModel;
using hven::test_support::ValleyProblem;
using Seam = hven::detail::testing::KernelQpAdapterSeam;
using Ladder = hven::detail::testing::SqpLadderSeam;

// A phase of the two-variable problems has their x and two slacks of the row.
constexpr std::size_t kPhaseColumns = 4;

bool in_phase() { return Ladder::sub_driver_depth > 0; }

class KernelRestoration : public ::testing::Test {
  protected:
    void SetUp() override { reset(); }
    void TearDown() override { reset(); }
    static void reset() {
        Seam::reset();
        Ladder::reset();
    }
};

struct Solved : SqpResult {
    MainKernelCounts kernel;
    ElasticKernelCounts rungs;
    SideKernelCounts corrections;
    std::vector<RestorationRunKernelCounts> runs;
    InnerFailures inner;

    Index walks() const {
        return std::accumulate(inner.walks.begin(), inner.walks.end(), Index{0});
    }
    Index walks_in_restoration() const {
        return std::accumulate(inner.walks_in_restoration.begin(), inner.walks_in_restoration.end(),
                               Index{0});
    }
    Index switches() const { return counters.diagnostics.restoration_curvature_switches; }
    Index in_runs(Index MainKernelCounts::*count) const {
        Index sum = 0;
        for (const RestorationRunKernelCounts &run : runs) {
            sum += run.main.*count;
        }
        return sum;
    }
};

// From a radius of 8 the steps leave the valley. Without corrections, whose problems have the shape
// of the phase's own, a phase's subproblems can be counted by their size.
SqpOptions quiet(double radius = 8.0) {
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    o.trust_region_initial = radius;
    o.advanced.second_order_correction = false;
    return o;
}
SqpOptions with_corrections() {
    SqpOptions o = quiet();
    o.advanced.second_order_correction = true;
    return o;
}

template <class... Args> Solved solve_with(SqpSolver &s, const NlpModel &m, Args &&...args) {
    Solved r{
        s.solve(problem_ref(m), m.start_point(), std::forward<Args>(args)...), {}, {}, {}, {}, {}};
    const SqpSolverImpl &impl = SqpSolverAccess::impl(s);
    r.kernel = impl.kernel_counts();
    r.rungs = impl.elastic_kernel_counts();
    r.corrections = impl.correction_kernel_counts();
    r.runs = impl.restoration_kernel_counts();
    r.inner = impl.inner_failures();
    return r;
}

SqpSolver solver(const SqpOptions &o = quiet(), bool kernel = true) {
    SqpSolver s(o);
    SqpSolverAccess::impl(s).use_active_set_kernel(kernel);
    return s;
}

Solved solve(const NlpModel &m, const SqpOptions &o = quiet()) {
    SqpSolver s = solver(o);
    return solve_with(s, m);
}

// x0 + x1 = 4 on |x_j| <= 1, no objective: infeasible, with the least violation 2 at (1, 1).
QpAsNlpModel sum_is_four(const Vec &from = Vec::Zero(2)) {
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
    return QpAsNlpModel(std::move(q), from);
}

// min 1/2 |x|^2  s.t.  q |x|^2 = 100, |x_j| <= 1, from (0.1, 0.2): infeasible, and the violation,
// 100 less q |x|^2, is concave. So a phase on the exact curvature has nonconvex subproblems, from
// the second on: in the first the multipliers are 0.
struct FarCircle final : TwoVariableModel {
    explicit FarCircle(double times = 1.0) : TwoVariableModel(0.1, 0.2, 1.0), q(times) {}
    double f(double a, double b) const override { return 0.5 * (a * a + b * b); }
    Vec g(double a, double b) const override { return pair(a, b); }
    double c(double a, double b) const override { return q * (a * a + b * b) - 100.0; }
    Vec row(double a, double b) const override { return pair(2.0 * q * a, 2.0 * q * b); }
    Vec curvature(double, double, double s, double l) const override {
        return pair(s + 2.0 * q * l, s + 2.0 * q * l);
    }
    double q;
};

// min x0  s.t.  4 - |x|^2 = 0, |x_j| <= 10, from (0.1, 0.2), inside the circle: there the violation
// is concave, as in FarCircle, and the problem has solutions.
struct NearCircle final : TwoVariableModel {
    NearCircle() : TwoVariableModel(0.1, 0.2, 10.0) {}
    double f(double a, double) const override { return a; }
    Vec g(double, double) const override { return pair(1.0, 0.0); }
    double c(double a, double b) const override { return 4.0 - a * a - b * b; }
    Vec row(double a, double b) const override { return pair(-2.0 * a, -2.0 * b); }
    Vec curvature(double, double, double, double l) const override {
        return pair(-2.0 * l, -2.0 * l);
    }
};

// min 1/2 x1^2  s.t.  w(x0) + x0/8 + x1/64 + 1 = 0, from (0, 0). There w and its slope are 0; at
// x0 = -4 w has the value `height`, as height/16 x0^2, or as height sin^2(pi x0 / 8), whose slope
// is 0 again and whose curvature is negative there.
//
// Within a radius of 4 the linearized row has no point, and where the elastic ladder that follows
// is made to fail the restoration starts at (0, 0), with the violation 1 and that radius. Its first
// step is (-4, -4). It takes 9/16 off the slack, as the model says, and leaves the row off by
// `height`. All these numbers are exact in double.
struct BentRow final : TwoVariableModel {
    explicit BentRow(double w_at_4, bool is_wave = false)
        : TwoVariableModel(0.0, 0.0, 1e20), height(w_at_4), wave(is_wave) {}
    double f(double, double b) const override { return 0.5 * b * b; }
    Vec g(double, double b) const override { return pair(0.0, b); }
    double c(double a, double b) const override {
        const double s = std::sin(kPi / 8.0 * a);
        return (wave ? height * s * s : height / 16.0 * a * a) + a / 8.0 + b / 64.0 + 1.0;
    }
    Vec row(double a, double) const override {
        return pair((wave ? height * kPi / 8.0 * std::sin(kPi / 4.0 * a) : height / 8.0 * a) +
                        1.0 / 8.0,
                    1.0 / 64.0);
    }
    Vec curvature(double a, double, double s, double l) const override {
        return pair(l * (wave ? height * kPi * kPi / 32.0 * std::cos(kPi / 4.0 * a) : height / 8.0),
                    s);
    }
    static constexpr double kPi = std::numbers::pi;
    double height;
    bool wave;
};

Solved bend(const BentRow &m, int majors, SqpOptions o = quiet(4.0)) {
    Ladder::exhaust_main_elastic = 1;
    o.common.max_iterations = majors;
    return solve(m, o);
}

using Change = std::function<void(KernelResult &)>;

// Another point in the place of the kernel's, with no label held.
void put(KernelResult &r, double times) {
    for (double &x : r.x) {
        x *= times;
    }
    std::fill(r.labels.state.begin(), r.labels.state.end(), LabelState::kBasic);
}

// Hands `change` the results of a phase's subproblems from the k-th on, `times` of them, all with a
// negative number. The rungs and corrections of the phase and the calls of the main solve are left
// alone; a second solve of one call is changed as its first.
void change_in_phase(int k, int times, Change change) {
    Seam::on_result = [k, times, change = std::move(change), call = 0](int solve,
                                                                       KernelResult &r) mutable {
        if (!in_phase() || r.x.size() != kPhaseColumns) {
            return;
        }
        call += solve == 1 ? 1 : 0;
        if (call >= k && (times < 0 || call < k + times)) {
            change(r);
        }
    };
}

void fails_its_tests(KernelResult &r) {
    r.status = KernelStatus::kNumericalError;
    r.reason = KernelReason::kFeasibilityUncertified;
}

// The same results come back refused for the second order alone: the kernel has not verified it,
// and in the reading every test of the first order holds and the curvature along the step is
// negative. The kernel says that only of a Hessian that its entries do not show to be convex, so
// those alone are counted and changed. `also` changes the result further, `reading` what is read.
using Reading = std::function<void(TerminalCertificate &)>;
void second_order_unverified_in_phase(int k, int times, const Change &also = nullptr,
                                      const Reading &reading = nullptr) {
    const auto changed = std::make_shared<bool>(false);
    Seam::on_result = [k, times, also, changed, call = 0](int solve, KernelResult &r) mutable {
        if (!in_phase() || r.x.size() != kPhaseColumns || !r.finished ||
            r.finished->report == SecondOrder::kConvex) {
            return;
        }
        call += solve == 1 ? 1 : 0;
        if (call < k || (times >= 0 && call >= k + times)) {
            return;
        }
        r.status = KernelStatus::kInexact;
        r.reason = KernelReason::kSecondOrderUnverified;
        r.finished->report = SecondOrder::kUnverified;
        if (also) {
            also(r);
        }
        *changed = true;
    };
    Seam::on_reading = [reading, changed](bool, TerminalCertificate &c) {
        if (std::exchange(*changed, false)) {
            c.failed = 0;
            c.row = c.bound = c.stationarity = c.sign = c.dual_sign = c.complementarity = 0.0;
            c.nonconvex = true;
            c.inertia_trusted = false;
            c.curvature = -1.0;
            if (reading) {
                reading(c);
            }
        }
    };
}

// ---------------------------------------------------------------- whose subproblems they are

TEST_F(KernelRestoration, RestorationInheritsTheParentsDefaultChoice) {
    SqpOptions opts = with_corrections();
    SqpSolver kernel(opts);
    const Solved on = solve_with(kernel, ValleyProblem());
    ASSERT_GT(on.counters.restoration_iters, 0);
    EXPECT_GT(on.in_runs(&MainKernelCounts::asked), 0);

    // The phase resets this option to kWalk. It must still inherit the parent's engine.
    opts.advanced.elastic_rung_engine = SqpElasticRungEngine::kTier;
    SqpSolver walk(opts);
    Ladder::exhaust_main_elastic = 1;
    const Solved off = solve_with(walk, sum_is_four());
    ASSERT_GT(off.counters.restoration_iters, 0);
    ASSERT_FALSE(off.runs.empty());
    EXPECT_EQ(off.kernel.asked, 0);
    EXPECT_EQ(off.in_runs(&MainKernelCounts::asked), 0);
}

TEST_F(KernelRestoration, RestorationSubproblemsAreKernelsAndCountTheirWork) {
    SqpSolver s = solver(with_corrections());
    int of_the_main = 0;
    int of_the_phase = 0;
    Seam::on_result = [&](int solve, KernelResult &r) {
        if (solve == 1 && !in_phase() && r.x.size() == 2) {
            ++of_the_main;
        } else if (solve == 1 && in_phase() && r.x.size() == kPhaseColumns) {
            ++of_the_phase;
        }
    };
    std::vector<Index> iterations;
    // Twice: the counts are of one solve, and the second one starts as the first did.
    for (int i = 0; i < 2; ++i) {
        of_the_main = of_the_phase = 0;
        const Solved r = solve_with(s, ValleyProblem());
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_NEAR(r.f, ValleyProblem::kOptimum, 1e-5);
        ASSERT_GT(r.counters.restoration_iters, 0) << "no restoration";
        EXPECT_EQ(r.walks() + r.walks_in_restoration(), 0);
        ASSERT_FALSE(r.runs.empty());
        // The phase's counts are its own, and the solve's work is that of both.
        EXPECT_EQ(r.kernel.asked + r.corrections.asked, of_the_main);
        EXPECT_GE(r.in_runs(&MainKernelCounts::asked), 1);
        Index asked = 0;
        Index all = r.kernel.iterations + r.rungs.iterations + r.corrections.iterations;
        for (const RestorationRunKernelCounts &run : r.runs) {
            asked += run.main.asked + run.correction.asked;
            all += run.main.iterations + run.elastic.iterations + run.correction.iterations;
        }
        EXPECT_EQ(asked, of_the_phase);
        EXPECT_EQ(r.counters.qp_minor_iters, all);
        iterations.push_back(all);
    }
    EXPECT_EQ(iterations[0], iterations[1]);
}

// The limit is the number of the problem's own variables: a phase, which has the slacks beside
// them, still solves on the kernel.
TEST_F(KernelRestoration, IsTheKernelsWithAQuasiNewtonMatrixAtTheSizeLimit) {
    SqpOptions o = quiet();
    o.hessian_mode = SqpHessianMode::kLbfgsDamped;
    o.advanced.max_lbfgs_full_memory_dimension = sum_is_four().n();
    int in_a_phase = 0;
    Seam::on_result = [&](int, KernelResult &) { in_a_phase += in_phase() ? 1 : 0; };
    const Solved r = solve(sum_is_four(), o);
    ASSERT_GT(r.counters.restoration_iters, 0) << "no restoration";
    EXPECT_EQ(r.walks_in_restoration(), 0);
    EXPECT_GE(r.in_runs(&MainKernelCounts::asked), 1);
    EXPECT_GE(in_a_phase, 1);
}

// A restoration phase of a quasi-Newton solve gives the kernel the low-rank part of its own
// model once a step has updated it.
TEST_F(KernelRestoration, AQuasiNewtonRestorationGivesTheKernelALowRankPart) {
    SqpOptions o = quiet(4.0);
    o.hessian_mode = SqpHessianMode::kLbfgsDamped;
    o.advanced.max_lbfgs_full_memory_dimension = 0;
    o.common.max_iterations = 60;
    Ladder::exhaust_main_elastic = 1;
    bool phase_input = false;
    bool low = false;
    Seam::on_input = [&](const hven::detail::kernel::KernelInput &in) {
        if (!in_phase()) {
            return;
        }
        phase_input = true;
        low = low || in.hessian.low_rank.p + in.hessian.low_rank.q > 0;
    };
    const Solved r = solve(BentRow(2.0), o);
    ASSERT_FALSE(r.runs.empty()) << "no restoration";
    ASSERT_TRUE(phase_input);
    EXPECT_TRUE(low);
}
// ValleyProblem(0.0005) from a radius of 4: the phase rejects many steps, and corrects them.
TEST_F(KernelRestoration, ItsCorrectionsAreTheKernelsToo) {
    SqpOptions o = with_corrections();
    o.trust_region_initial = 4.0;
    const Solved r = solve(ValleyProblem(0.0005), o);
    Index corrections = 0;
    for (const RestorationRunKernelCounts &run : r.runs) {
        corrections += run.correction.asked;
    }
    EXPECT_GE(corrections, 1);
    EXPECT_EQ(r.walks() + r.walks_in_restoration(), 0);
}

// ---------------------------------------------------------------- the start of a subproblem

// Every subproblem of a phase has a start, and the first one of a sub-solve has the activity of the
// iterate: one of the two slacks of the violated row is on its bound and the other is not. The
// labels are those of no other subproblem. After the phase the main subproblem is cold.
TEST_F(KernelRestoration, EverySubproblemHasAStartAndNoLabelsCrossItsBorder) {
    struct Start {
        bool phase;
        StartKind kind;
        std::vector<bool> held;
    };
    std::vector<Start> starts;
    Seam::on_start = [&](const KernelStart &s) {
        std::vector<bool> held;
        for (const LabelState state : s.labels.state) {
            held.push_back(state == LabelState::kNonbasic);
        }
        starts.push_back({in_phase(), s.kind, std::move(held)});
    };
    const Solved r = solve(ValleyProblem());
    ASSERT_FALSE(r.runs.empty());
    int entered = 0;
    int left = 0;
    for (std::size_t i = 0; i < starts.size(); ++i) {
        SCOPED_TRACE(i);
        const Start &s = starts[i];
        const bool before = i > 0 && starts[i - 1].phase;
        if (s.phase) {
            EXPECT_NE(s.kind, StartKind::kCold);
        }
        if (s.phase && !before) {
            ++entered;
            EXPECT_EQ(s.kind, StartKind::kSeeded);
            ASSERT_EQ(s.held.size(), kPhaseColumns + 1);
            EXPECT_FALSE(s.held[0] || s.held[1]) << "x has no bounds";
            EXPECT_NE(s.held[2], s.held[3]) << "one slack is on its bound";
            EXPECT_TRUE(s.held[4]) << "the row";
        } else if (!s.phase && before) {
            ++left;
            EXPECT_EQ(s.kind, StartKind::kCold);
        }
    }
    EXPECT_GE(entered, 1);
    EXPECT_GE(left, 1);
}

// A variable next to its bound is held if it is as near as the subproblem's own tolerance, 1e-9,
// and not already if it is as near as that of the nonlinear problem, 1e-6.
TEST_F(KernelRestoration, ItsStartHoldsWhatIsOnABoundWithinTheSubproblemsTolerance) {
    std::vector<bool> held;
    Seam::on_start = [&](const KernelStart &s) {
        if (in_phase() && held.empty()) {
            for (const LabelState state : s.labels.state) {
                held.push_back(state == LabelState::kNonbasic);
            }
        }
    };
    SqpOptions o = quiet();
    o.advanced.restoration_elastic_seed = false; // the phase starts where the solve stands
    Ladder::exhaust_main_elastic = 1;
    Vec from(2);
    from << 1.0 - 1e-10, 1.0 - 1e-7;
    (void)solve(sum_is_four(from), o);
    ASSERT_EQ(held.size(), kPhaseColumns + 1);
    EXPECT_TRUE(held[0]);
    EXPECT_FALSE(held[1]);
}

// The start that a phase gives itself without a seed is the one that the cold rung would lead to,
// so that this rung would ask the same question again. The refused step is 0: a smaller radius
// would not change it either.
// With crash_basis the phase's first subproblem has a seed of its own, the same activity: the cold
// rung would repeat it too.
TEST_F(KernelRestoration, TheFirstSubproblemIsNotRepeatedByTheColdRung) {
    for (const bool crash_basis : {false, true}) {
        SCOPED_TRACE(crash_basis);
        reset();
        change_in_phase(1, -1, [](KernelResult &r) {
            put(r, 0.0);
            fails_its_tests(r);
        });
        SqpOptions o = quiet();
        o.advanced.crash_basis = crash_basis;
        const Solved r = solve(ValleyProblem(), o);
        ASSERT_GE(r.runs.size(), 2u) << "the run on the exact curvature and the regularized one";
        EXPECT_EQ(r.runs[1].main.asked, 1);
        EXPECT_EQ(r.runs[1].main.refused_uncertified, 1);
        EXPECT_EQ(r.counters.diagnostics.qp_retry_rung_cold, 0);
    }
}

// The caller's word is about the Hessian of the caller's own problem, and here it would be wrong
// of the phase's, whose curvature is that of the violation. The kernel asks for the word only where
// the entries do not show a Hessian to be convex. The phase starts at the first iterate, far from
// the corner where the violation is least, so that it has subproblems with multipliers in hand.
TEST_F(KernelRestoration, TheCallersWordOnConvexityIsNotPassedOn) {
    int unshown = 0;
    Seam::on_result = [&](int, KernelResult &r) {
        if (in_phase() && r.finished) {
            EXPECT_NE(r.finished->report, SecondOrder::kDeclared);
            unshown += r.finished->report != SecondOrder::kConvex ? 1 : 0;
        }
    };
    SqpOptions o = quiet(0.25);
    o.qp.hessian_known_convex = true;
    o.advanced.restoration_elastic_seed = false;
    Ladder::exhaust_main_elastic = 1;
    const Solved r = solve(FarCircle(), o);
    ASSERT_FALSE(r.runs.empty()) << "no restoration";
    EXPECT_GE(unshown, 1) << "no subproblem of the phase was nonconvex";
}

// ---------------------------------------------------------------- how an answer is judged

// The phase has no check at its optimal end: that is a rule of the solve around it.
TEST_F(KernelRestoration, ItsOptimalEndIsNotChecked) {
    const Solved r = solve(sum_is_four());
    ASSERT_FALSE(r.runs.empty());
    EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
    for (const RestorationRunKernelCounts &run : r.runs) {
        EXPECT_EQ(run.main.end.asked + run.main.end.convex, 0);
    }
}

// ---------------------------------------------------------------- the switch of the curvature

// After any other refusal the phase switches at once, however good the point is.
TEST_F(KernelRestoration, EveryOtherRefusalSwitchesAtOnce) {
    const std::vector<std::pair<KernelStatus, KernelReason>> ends{
        {KernelStatus::kNumericalError, KernelReason::kFeasibilityUncertified},
        {KernelStatus::kNumericalError, KernelReason::kInfeasibleUncertified},
        {KernelStatus::kIterationLimit, KernelReason::kIterationCap}};
    for (const auto &[status, reason] : ends) {
        SCOPED_TRACE(std::string(to_string(reason)));
        reset();
        change_in_phase(1, 1, [status = status, reason = reason](KernelResult &r) {
            r.status = status;
            r.reason = reason;
        });
        const Solved r = solve(ValleyProblem());
        ASSERT_GE(r.runs.size(), 2u);
        EXPECT_TRUE(r.runs[0].can_switch);
        EXPECT_FALSE(r.runs[1].can_switch);
        EXPECT_EQ(r.runs[0].main.asked, 1);
        EXPECT_EQ(r.runs[0].main.last_points, 1);
        EXPECT_EQ(r.runs[0].main.last_points_judged, 0);
        EXPECT_EQ(r.switches(), 1);
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_EQ(r.walks() + r.walks_in_restoration(), 0);
    }
}

// The regularized run has no switch left: there a refused point is tried whatever the refusal is.
TEST_F(KernelRestoration, TheRegularizedRunTriesThePointOfEveryRefusal) {
    change_in_phase(1, 2, fails_its_tests);
    const Solved r = solve(ValleyProblem());
    ASSERT_GE(r.runs.size(), 2u);
    EXPECT_EQ(r.runs[1].main.last_points, 1);
    EXPECT_EQ(r.runs[1].main.last_points_judged, 1);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
}

// An exhausted ladder of a phase is the other occasion of the switch, and its rungs are the
// kernel's.
TEST_F(KernelRestoration, AnExhaustedLadderSwitches) {
    Ladder::fail_restoration_walk_qps = 1;
    Ladder::exhaust_restoration_elastic = 1;
    const Solved r = solve(ValleyProblem());
    ASSERT_EQ(Ladder::forced_restoration, 1);
    ASSERT_GE(r.runs.size(), 2u);
    EXPECT_GE(r.runs[0].elastic.asked, 1);
    EXPECT_EQ(r.switches(), 1);
    EXPECT_EQ(r.walks() + r.walks_in_restoration(), 0);
}

// The walk's phase can leave a row violated after a step, and the next subproblem then has no point
// in its window. Judged by the violation every iterate has its slacks in closed form, so p = 0
// satisfies the rows of every subproblem and the phase climbs no ladder of its own accord.
TEST_F(KernelRestoration, EverySubproblemOfAPhaseHasAPoint) {
    const Solved r = bend(BentRow(50.0, /*is_wave=*/true), 6, quiet(4.0));
    ASSERT_FALSE(r.runs.empty()) << "no restoration";
    for (const RestorationRunKernelCounts &run : r.runs) {
        EXPECT_EQ(run.main.infeasible_in_window, 0);
        EXPECT_EQ(run.elastic.asked, 0);
    }
    EXPECT_EQ(r.walks() + r.walks_in_restoration(), 0);
    EXPECT_NE(r.status, SolveStatus::kInfeasible) << r.message;
    EXPECT_FALSE(r.infeasibility_certified) << r.message;
}

// ---------------------------------------------------------------- the stall window

// With a radius of 1e-3 the violation, 4, falls by 1e-3 a step. The kernel solves these subproblems
// with fewer factorizations than iterations, so a window that all factorizations of the phase would
// not fill passes in iterations. That ends the phase as stalled, and as such it can go on by the
// reduction it has reached; at its iteration limit it cannot.
TEST_F(KernelRestoration, ItsStallWindowCountsTheKernelsIterations) {
    const auto creep = [](Index window, double resume) {
        reset();
        Ladder::exhaust_main_elastic = 1;
        SqpOptions o = quiet(1e-3);
        o.trust_region_max = 1e-3;
        o.common.max_iterations = 60;
        o.advanced.restoration_stall_factorizations = window;
        o.advanced.restoration_resume_reduction = resume;
        return solve(sum_is_four(), o);
    };
    const Solved slow = creep(100000, 0.9999);
    ASSERT_EQ(slow.runs.size(), 1u);
    ASSERT_EQ(slow.status, SolveStatus::kIterationLimit) << slow.message;
    EXPECT_EQ(slow.counters.diagnostics.restoration_reduction_resumes, 0);
    const Index window = slow.in_runs(&MainKernelCounts::factorizations) + 1;
    ASSERT_GT(slow.in_runs(&MainKernelCounts::iterations), window) << "no phase to tell them apart";

    const Solved stalled = creep(window, 0.0);
    EXPECT_LT(stalled.counters.restoration_iters, slow.counters.restoration_iters);
    EXPECT_EQ(stalled.status, SolveStatus::kStalled) << stalled.message;
    EXPECT_EQ(stalled.stop_reason, StopReason::kRestorationStalled);

    const Solved resumed = creep(window, 0.9999);
    EXPECT_GE(resumed.counters.diagnostics.restoration_reduction_resumes, 1);
}
// ---------------------------------------------------------------- what a phase may claim

TEST_F(KernelRestoration, AtALeastViolationIsCalledInfeasible) {
    const Solved r = solve(sum_is_four());
    EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
    EXPECT_TRUE(r.infeasibility_certified) << r.message;
    EXPECT_NEAR(r.feasibility, 2.0, 1e-6);
    EXPECT_EQ(r.walks() + r.walks_in_restoration(), 0);
}

// Neither "infeasible" nor the certified flag comes from a refusal, a limit or an exception. The
// first problem is infeasible: with every subproblem of its phase unanswered nothing is claimed.
// The second has a solution: it is never called infeasible, from whichever subproblem on the
// answers stop, for one of them or for good.
TEST_F(KernelRestoration, NoVerdictRestsOnASubproblemWithoutAnAnswer) {
    const auto ends_with = [](KernelStatus status, KernelReason reason) {
        return [status, reason](KernelResult &r) {
            r.status = status;
            r.reason = reason;
        };
    };
    const std::vector<std::pair<std::string, Change>> unanswered{
        {"fails its tests", fails_its_tests},
        {"infeasible without a proof",
         ends_with(KernelStatus::kNumericalError, KernelReason::kInfeasibleUncertified)},
        {"the iteration limit",
         ends_with(KernelStatus::kIterationLimit, KernelReason::kIterationCap)},
        {"unbounded", ends_with(KernelStatus::kNumericalError, KernelReason::kUnbounded)},
        {"no usable point",
         [](KernelResult &r) {
             std::fill(r.x.begin(), r.x.end(), 100.0);
             fails_its_tests(r);
         }},
        {"not finite",
         [](KernelResult &r) { r.x.assign(r.x.size(), std::numeric_limits<double>::quiet_NaN()); }},
        {"an exception", [](KernelResult &) { throw std::runtime_error("test"); }}};
    for (const auto &[name, change] : unanswered) {
        SCOPED_TRACE(name);
        reset();
        change_in_phase(1, -1, change);
        const Solved none = solve(sum_is_four());
        EXPECT_FALSE(none.runs.empty());
        EXPECT_NE(none.status, SolveStatus::kInfeasible) << none.message;
        EXPECT_NE(none.status, SolveStatus::kOptimal) << none.message;
        EXPECT_FALSE(none.infeasibility_certified) << none.message;
        EXPECT_EQ(none.walks() + none.walks_in_restoration(), 0);
        for (const int times : {1, -1}) {
            for (int k = 1; k <= 6; ++k) {
                SCOPED_TRACE(::testing::Message() << "from call " << k << ", " << times);
                reset();
                change_in_phase(k, times, change);
                const Solved r = solve(ValleyProblem());
                EXPECT_NE(r.status, SolveStatus::kInfeasible) << r.message;
                EXPECT_FALSE(r.infeasibility_certified) << r.message;
                EXPECT_EQ(r.walks() + r.walks_in_restoration(), 0);
                if (r.status == SolveStatus::kOptimal) {
                    EXPECT_NEAR(r.f, ValleyProblem::kOptimum, 1e-5);
                }
            }
        }
    }
}

// The limit is that of the options, and not only that of a hook. A subproblem with a row takes two
// iterations at least, so here none has an answer, and of an infeasible problem nothing is said.
TEST_F(KernelRestoration, AtTheIterationLimitClaimsNothing) {
    SqpOptions o = quiet();
    o.qp.max_iterations = 1;
    const Solved r = solve(sum_is_four(), o);
    ASSERT_FALSE(r.runs.empty()) << "no restoration";
    EXPECT_GE(r.in_runs(&MainKernelCounts::asked), 1);
    EXPECT_EQ(r.in_runs(&MainKernelCounts::refused_limit), r.in_runs(&MainKernelCounts::asked));
    EXPECT_NE(r.status, SolveStatus::kInfeasible) << r.message;
    EXPECT_NE(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_FALSE(r.infeasibility_certified);
    EXPECT_EQ(r.walks() + r.walks_in_restoration(), 0);
}

// A stop that arrives in a phase ends the solve there: no second run and no other subproblem.
TEST_F(KernelRestoration, AStopEndsTheSolve) {
    StopSource source;
    int after = 0;
    change_in_phase(1, -1, [&](KernelResult &r) {
        ++after;
        source.request_stop();
        r.status = KernelStatus::kIterationLimit;
        r.reason = KernelReason::kStopRequested;
    });
    SolveBudget budget;
    budget.stop = source.token();
    SqpSolver s = solver();
    const Solved r = solve_with(s, ValleyProblem(), budget);
    EXPECT_EQ(after, 1);
    EXPECT_EQ(r.status, SolveStatus::kInterrupted);
    EXPECT_EQ(r.stop_reason, StopReason::kStopRequested);
    EXPECT_FALSE(r.infeasibility_certified);
}

// An error that is not the kernel's ends the solve, and what the phase had counted by then is kept:
// its first subproblem, and not the one that threw. The radius is small, so that there is a second.
TEST_F(KernelRestoration, AnErrorThatLeavesTheSolveKeepsTheCounts) {
    change_in_phase(2, -1, [](KernelResult &) { throw BackendError("test"); });
    Ladder::exhaust_main_elastic = 1;
    SqpSolver s = solver(quiet(1e-3));
    const QpAsNlpModel m = sum_is_four();
    EXPECT_THROW((void)s.solve(problem_ref(m), m.start_point()), BackendError);
    const SqpSolverImpl &impl = SqpSolverAccess::impl(s);
    ASSERT_EQ(impl.restoration_kernel_counts().size(), 1u);
    EXPECT_EQ(impl.restoration_kernel_counts().front().main.asked, 1);
}

// ---------------------------------------------------------------- the judge of a phase's steps

double violation(const NlpModel &m, const Vec &x) {
    Vec ce, ci;
    m.eval_ce_in_place(x, ce);
    m.eval_ci_in_place(x, ci);
    return (ce.size() > 0 ? ce.lpNorm<1>() : 0.0) + (ci.size() > 0 ? ci.cwiseMax(0.0).sum() : 0.0);
}

// What an iteration record says of the second order of its subproblem fits what it says of the
// answer (qp_second_order_row_identities_hold, which a Debug build asserts too).
struct SecondOrderIdentities final : TraceSink {
    int refused = 0; ///< records of an answer refused for the second order
    void on_iter(const IterTraceEvent &e) override {
        const IterationRecord &r = e.record;
        ASSERT_TRUE(r.sqp.has_value() && r.diagnostics.sqp.has_value());
        EXPECT_TRUE(hven::detail::qp_second_order_row_identities_hold(
            r.sqp->qp_solved, r.sqp->qp_inexact_reason, r.sqp->qp_second_order,
            r.diagnostics.sqp->qp_second_order_diagnostics))
            << "iteration " << r.iteration << " at depth " << r.sqp->depth;
        refused += r.sqp->qp_inexact_reason == QpInexactReason::kSecondOrderUnverified ? 1 : 0;
    }
};

// The violation at every iterate of every sub-solve of the phases of a solve, one list each.
struct Followed {
    Solved result;
    std::vector<std::vector<double>> paths;
    int refused_for_second_order = 0;
};
Followed follow(const NlpModel &m, const SqpOptions &o, bool kernel = true) {
    SqpSolver s = solver(o, kernel);
    SecondOrderIdentities identities;
    s.attach_trace(&identities);
    Followed out;
    Index last = std::numeric_limits<Index>::max();
    s.set_iteration_callback(
        [&](const IterationEvent &e) {
            if (e.sqp->depth > 0) {
                if (e.iteration <= last) {
                    out.paths.emplace_back();
                }
                last = e.iteration;
                out.paths.back().push_back(violation(m, e.x.head(m.n())));
            }
            return CallbackAction::kContinue;
        },
        kDefaultIterationPayload, CallbackScope::kIncludeRestoration);
    out.result = solve_with(s, m);
    out.refused_for_second_order = identities.refused;
    return out;
}

// The first iterate of a phase that is above the one before it, beyond rounding; -1 for none.
int first_rise(const std::vector<double> &path) {
    for (std::size_t k = 1; k < path.size(); ++k) {
        if (!(path[k] <= path[k - 1] + 1e-12 * std::max(1.0, path[k - 1]))) {
            return static_cast<int>(k);
        }
    }
    return -1;
}

SqpOptions bent_options(double radius, int majors, bool corrections) {
    SqpOptions o = quiet(radius);
    o.advanced.second_order_correction = corrections;
    o.common.max_iterations = majors;
    return o;
}

// The first step of the phase runs to the corner of its region, along which the model is flat: the
// slack falls by what the linearization promises and the row is left off by the height. A funnel
// 100 wide takes that step for any height under 99 -- the walk's phase does. Judged by the
// violation, no step of the phase raises it.
TEST_F(KernelRestoration, NoAcceptedStepRaisesTheViolation) {
    int grew_under_the_funnel = 0;
    for (const bool wave : {false, true}) {
        for (const double height : {2.0, 50.0, 90.0, 200.0}) {
            SCOPED_TRACE(::testing::Message() << "height " << height << ", wave " << wave);
            const BentRow m(height, wave);
            for (const bool kernel : {true, false}) {
                reset();
                Ladder::exhaust_main_elastic = 1;
                const Followed f = follow(m, bent_options(4.0, 60, false), kernel);
                ASSERT_FALSE(f.paths.empty()) << "no restoration";
                for (const std::vector<double> &path : f.paths) {
                    if (!kernel) {
                        grew_under_the_funnel += first_rise(path) >= 0 ? 1 : 0;
                    } else {
                        EXPECT_EQ(first_rise(path), -1);
                    }
                }
                if (kernel) {
                    EXPECT_LT(f.paths.front().back(), f.paths.front().front());
                }
            }
        }
    }
    EXPECT_GE(grew_under_the_funnel, 1) << "the models do not tell the two judges apart";
}

// The last point of a subproblem that failed is judged the same way. With the first subproblem of
// both runs of the phase unanswered, the regularized run tries that point: the model promises a
// fall of the slack, and the violation at the point is higher.
TEST_F(KernelRestoration, TheLastPointOfAFailedSubproblemIsJudgedByTheViolation) {
    for (const double height : {50.0, 200.0}) {
        SCOPED_TRACE(height);
        reset();
        change_in_phase(1, 2, fails_its_tests);
        Ladder::exhaust_main_elastic = 1;
        const Followed f = follow(BentRow(height), bent_options(4.0, 60, false));
        ASSERT_GE(f.result.runs.size(), 2u);
        EXPECT_EQ(f.result.runs[1].main.last_points_judged, 1);
        EXPECT_EQ(f.result.runs[1].main.last_points_accepted, 0);
        for (const std::vector<double> &path : f.paths) {
            EXPECT_EQ(first_rise(path), -1);
        }
    }
}

// And so is a second-order correction.
TEST_F(KernelRestoration, ACorrectionIsJudgedByTheViolation) {
    Index corrections = 0;
    for (const bool wave : {false, true}) {
        for (const double height : {2.0, 8.0, 20.0, 50.0, 90.0, 200.0}) {
            for (const double radius : {1.0, 4.0}) {
                SCOPED_TRACE(::testing::Message()
                             << "height " << height << ", wave " << wave << ", radius " << radius);
                reset();
                Ladder::exhaust_main_elastic = 1;
                const Followed f = follow(BentRow(height, wave), bent_options(radius, 60, true));
                for (const RestorationRunKernelCounts &run : f.result.runs) {
                    corrections += run.correction.asked;
                }
                for (const std::vector<double> &path : f.paths) {
                    EXPECT_EQ(first_rise(path), -1);
                }
            }
        }
    }
    EXPECT_GE(corrections, 1);
}

// A number moved by a part in 1e15 to 1e9.
double moved(std::mt19937 &gen, double v) {
    const double u = static_cast<double>(gen()) / 4294967296.0;
    const double sign = gen() % 2 == 0 ? 1.0 : -1.0;
    return v * (1.0 + sign * std::pow(10.0, -15.0 + 6.0 * u));
}

// Over a family of models and 1,000 moves of their numbers: no phase ends above its entry, no step
// of a phase raises the violation, and a problem with solutions is not called infeasible.
TEST_F(KernelRestoration, NoPhaseEndsAboveItsEntry) {
    std::mt19937 gen(20261226);
    int phases = 0;
    for (int i = 0; i < 1000; ++i) {
        SCOPED_TRACE(i);
        reset();
        std::unique_ptr<NlpModel> m;
        SqpOptions o = bent_options(moved(gen, 4.0), 60, i % 3 == 0);
        bool feasible = true;
        switch (i % 4) {
        case 0:
        case 1: {
            const std::array<double, 6> heights{0.5, 2.0, 20.0, 50.0, 200.0, 1000.0};
            m = std::make_unique<BentRow>(moved(gen, heights[(i / 4) % heights.size()]),
                                          i % 4 == 1);
            Ladder::exhaust_main_elastic = 1;
            break;
        }
        case 2:
            m = std::make_unique<ValleyProblem>(moved(gen, i % 8 == 2 ? 5.0 : 0.0005));
            o.trust_region_initial = moved(gen, 8.0);
            break;
        default: {
            Vec from(2);
            from << moved(gen, 0.1), moved(gen, -0.2);
            m = std::make_unique<QpAsNlpModel>(sum_is_four(from));
            o.trust_region_initial = moved(gen, 1.0);
            feasible = false;
            break;
        }
        }
        const Followed f = follow(*m, o);
        const SqpCounters &c = f.result.counters;
        if (c.restoration_entries > 0) {
            ++phases;
            EXPECT_LE(c.diagnostics.restoration_h_out,
                      c.diagnostics.restoration_h_in * (1.0 + 1e-12) + 1e-12);
        }
        for (const std::vector<double> &path : f.paths) {
            EXPECT_EQ(first_rise(path), -1);
        }
        if (feasible) {
            EXPECT_NE(f.result.status, SolveStatus::kInfeasible) << f.result.message;
        }
        if (::testing::Test::HasFailure()) {
            break;
        }
    }
    EXPECT_GE(phases, 500);
}

// ---------------------------------------------------------------- an answer without its second
// order

// Without the elastic seed the phase starts at the iterate, and has nonconvex subproblems from the
// second on.
SqpOptions unseeded(double radius) {
    SqpOptions o = quiet(radius);
    o.advanced.restoration_elastic_seed = false;
    return o;
}

// As a main subproblem of the solve, such an answer of a phase is a step (main_kernel_bounds): the
// phase goes on with it, on the exact curvature.
TEST_F(KernelRestoration, AnAnswerRefusedForTheSecondOrderAloneIsAStep) {
    second_order_unverified_in_phase(1, 1);
    Ladder::exhaust_main_elastic = 1;
    const Followed f = follow(NearCircle(), unseeded(0.25));
    const Solved &r = f.result;
    EXPECT_GE(f.refused_for_second_order, 1) << "no record shows the answer";
    ASSERT_EQ(r.runs.size(), 1u);
    EXPECT_EQ(r.runs[0].main.refused_inexact, 0);
    EXPECT_EQ(r.runs[0].main.inexact, 1);
    EXPECT_EQ(r.switches(), 0);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.walks() + r.walks_in_restoration(), 0);
}

// The tests of "infeasible" read the point and the multipliers, not where these come from. The
// problem, a circle flat enough that no window holds back a slack, is infeasible, and the phase
// ends where its violation is least, on multipliers of such answers.
TEST_F(KernelRestoration, TheTestsOfInfeasibleDecideOnAnAnswerWithoutItsSecondOrder) {
    for (const double curvature : {-1.0, 1.0}) {
        SCOPED_TRACE(curvature);
        reset();
        second_order_unverified_in_phase(
            1, -1, nullptr, [curvature](TerminalCertificate &c) { c.curvature = curvature; });
        Ladder::exhaust_main_elastic = 1;
        const Followed f = follow(FarCircle(0.25), unseeded(0.25));
        const Solved &r = f.result;
        EXPECT_GE(f.refused_for_second_order, 1) << "no record shows the answer";
        ASSERT_FALSE(r.runs.empty()) << "no restoration";
        EXPECT_GE(r.in_runs(&MainKernelCounts::inexact), 1);
        EXPECT_NEAR(r.feasibility, 99.5, 1e-6);
        EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
        EXPECT_NE(r.infeasibility_second_order, SecondOrderCheckState::kNotRun);
    }
}

// min 1/2 |x|^2  s.t.  10 - x0 - x1^2 = 0, |x_j| <= 1, from (0.1, 0): infeasible, and along x1 = 0
// the phase comes to (1, 0), where the slope of the violation is 0 but for the price of the bound,
// and from where the violation falls along x1. Every number passes through `move`.
struct Ridge final : TwoVariableModel {
    using Move = std::function<double(double)>;
    explicit Ridge(const Move &move)
        : TwoVariableModel(move(0.1), 0.0, move(1.0)), to(move(10.0)), slope(move(1.0)),
          bend(move(1.0)) {}
    double f(double a, double b) const override { return 0.5 * (a * a + b * b); }
    Vec g(double a, double b) const override { return pair(a, b); }
    double c(double a, double b) const override { return to - slope * a - bend * b * b; }
    Vec row(double, double b) const override { return pair(-slope, -2.0 * bend * b); }
    Vec curvature(double a, double, double s, double l) const override {
        if (hole && a > 0.99 && l != 0.0) {
            throw EvaluationError("no second derivative");
        }
        return pair(s, s - 2.0 * bend * l);
    }
    bool hole = false; // no second derivative of the row where the phase ends
    double to, slope, bend;
};

// Nor do they say less there: a point that the second-order check refutes, and one where it cannot
// evaluate the model, end with that reason, whether the answer's curvature was verified or not.
TEST_F(KernelRestoration, TheCheckKeepsItsWordOnAnAnswerWithoutItsSecondOrder) {
    std::mt19937 gen(20261228);
    std::array<int, 4> forced{}; // by curvature and hole
    for (int i = 0; i < 244; ++i) {
        // The first four are not moved.
        const auto move = [&gen, i](double v) { return i < 4 ? v : moved(gen, v); };
        const double curvature = i % 2 == 0 ? -1.0 : 1.0;
        Ridge m(move);
        m.hole = i % 4 >= 2;
        SCOPED_TRACE(fmt::format("move {}, curvature {}, hole {}", i, curvature, m.hole));
        reset();
        second_order_unverified_in_phase(
            1, -1,
            [](KernelResult &r) { // stays on the ridge
                r.x[1] = 0.0;
                r.labels.state[1] = LabelState::kBasic;
            },
            [curvature](TerminalCertificate &c) { c.curvature = curvature; });
        Ladder::exhaust_main_elastic = 1;
        SqpOptions o = unseeded(move(0.25));
        o.advanced.max_restoration_escapes = 0;
        const Followed f = follow(m, o);
        const Solved &r = f.result;
        // Rounding in the last step can end the phase before such an answer.
        forced[static_cast<std::size_t>(i % 4)] += f.refused_for_second_order >= 1 ? 1 : 0;
        EXPECT_EQ(r.counters.diagnostics.restoration_second_order_checks, 1) << "the premise";
        EXPECT_NEAR(r.x(0), 1.0, 1e-8) << "the premise";
        EXPECT_EQ(r.x(1), 0.0) << "the premise";
        EXPECT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
        EXPECT_EQ(r.stop_reason, m.hole ? StopReason::kEvaluationFailure
                                        : StopReason::kRestorationSecondOrderRefuted)
            << r.message;
        EXPECT_EQ(r.infeasibility_second_order,
                  m.hole ? SecondOrderCheckState::kNotRun : SecondOrderCheckState::kRefuted);
        if (::testing::Test::HasFailure()) {
            break;
        }
    }
    for (const int count : forced) {
        EXPECT_GE(count, 40) << "the premise: a record shows the answer";
    }
}

// Every answer here lacks its second order and carries no prices. At the corner of least violation
// the step does not move, and the prices are estimated again there: "infeasible" rests on those.
TEST_F(KernelRestoration, InfeasibleCanRestOnPricesEstimatedAgain) {
    second_order_unverified_in_phase(1, -1, [](KernelResult &r) {
        for (double &y : r.row_multipliers) {
            y *= 3.0;
        }
    });
    Ladder::exhaust_main_elastic = 1;
    SqpSolver s = solver(unseeded(0.25));
    const FarCircle circle(0.25);
    const SqpResult r = s.solve(problem_ref(circle), circle.start_point());
    EXPECT_GE(r.counters.diagnostics.experimental.get("sqp.standing_price_fit_adoptions"), 1)
        << "the premise";
    EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
}

// min 1/2 x^2  s.t.  1 - 1/2 x^2 <= 0,  1 <= 0,  |x| <= 1.45, from 1: infeasible by the constant
// row, with the least violation 1 at every |x| >= sqrt(2). From 1 a phase steps to the bound, with
// multiplier 1 on the first row, which is off by 0.05 there in the linearization and holds in
// truth. Every number passes through `move`.
struct RowPastItsRoot final : hven::detail::NlpModel {
    explicit RowPastItsRoot(const std::function<double(double)> &move)
        : first(move(1.0)), bend(move(0.5)), second(move(1.0)), lower_(Vec::Constant(1, -1.45)),
          upper_(Vec::Constant(1, move(1.45))), start_(Vec::Constant(1, move(1.0))) {}
    static SpMatRM column(const Vec &v) {
        SpMatRM out(v.size(), 1);
        for (Index i = 0; i < v.size(); ++i) {
            out.insert(i, 0) = v(i);
        }
        out.makeCompressed();
        return out;
    }
    Index n() const override { return 1; }
    Index me() const override { return 0; }
    Index mi() const override { return 2; }
    double eval_f(const Vec &x) const override { return 0.5 * x(0) * x(0); }
    Vec eval_grad(const Vec &x) const override { return x; }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override { return Vec{{first - bend * x(0) * x(0), second}}; }
    SpMatRM eval_hess(const Vec &, double s, const Vec &, const Vec &l) const override {
        return column(Vec::Constant(1, s - 2.0 * bend * l(0)));
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 1); }
    SpMatRM eval_jac_i(const Vec &x) const override {
        return column(Vec{{-2.0 * bend * x(0), 0.0}});
    }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return start_; }
    double first, bend, second;
    Vec lower_, upper_, start_;
};

// A phase can end on the prices of a point that the kernel left because the objective fell from
// there, and "infeasible" can rest on them, as here, where it is true. No answer is changed: at the
// bound the first row holds and its multiplier in hand makes the subproblem concave, so the kernel
// leaves x and stops where the linearized row begins to be off. The violation has not fallen there
// and the step is rejected. Of the point left the first row has no price, and with that the phase
// ends at the bound.
TEST_F(KernelRestoration, InfeasibleCanRestOnThePricesOfAPointLeft) {
    std::mt19937 gen(20261229);
    for (int i = 0; i < 80; ++i) {
        SCOPED_TRACE(fmt::format("move {}", i)); // the first is not moved
        reset();
        int left = 0;
        Seam::on_result = [&left](int, KernelResult &r) {
            left += in_phase() && r.left_end ? 1 : 0;
        };
        Ladder::exhaust_main_elastic = 1;
        const RowPastItsRoot m([&gen, i](double v) { return i == 0 ? v : moved(gen, v); });
        const Followed f = follow(m, unseeded(1.0));
        const Solved &r = f.result;
        EXPECT_EQ(left, 1) << "the premise";
        EXPECT_NEAR(r.x(0), 1.45, 1e-8);
        EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
        EXPECT_EQ(r.stop_reason, StopReason::kNone);
        EXPECT_TRUE(r.infeasibility_certified) << r.message;
        EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kPassed) << r.message;
        EXPECT_NEAR(r.feasibility, 1.0, 1e-8);
        if (::testing::Test::HasFailure()) {
            break;
        }
    }
}

// The phase's kernel is given the token, the one of its subproblems and the one of its rungs: asked
// for as one of them starts, the stop is seen by the kernel itself, which ends that solve.
TEST_F(KernelRestoration, AStopReachesThePhasesKernel) {
    for (const bool rung : {false, true}) {
        SCOPED_TRACE(rung);
        reset();
        StopSource source;
        std::vector<KernelReason> ends;
        const auto there = [rung] {
            return in_phase() && (!rung || Ladder::forced_restoration == 1);
        };
        Seam::on_start = [&](const KernelStart &) {
            if (there()) {
                source.request_stop();
            }
        };
        Seam::on_result = [&](int, KernelResult &r) {
            if (there() && source.stop_requested()) {
                ends.push_back(r.reason);
            }
        };
        if (rung) {
            Ladder::exhaust_main_elastic = 1;
            Ladder::pass_restoration_walk_qps = 1;
            Ladder::fail_restoration_walk_qps = 1;
            Ladder::exhaust_restoration_elastic = 1;
        }
        const FarCircle circle(0.25);
        const ValleyProblem valley;
        SqpSolver s = solver(rung ? unseeded(0.25) : quiet());
        SolveBudget budget;
        budget.stop = source.token();
        const Solved r = solve_with(
            s, rung ? static_cast<const NlpModel &>(circle) : static_cast<const NlpModel &>(valley),
            budget);
        ASSERT_EQ(ends.size(), 1u);
        EXPECT_EQ(ends.front(), KernelReason::kStopRequested);
        EXPECT_EQ(r.status, SolveStatus::kInterrupted);
        EXPECT_FALSE(r.infeasibility_certified);
    }
}

// A phase comes to a rung only after a failed subproblem that reads as infeasible (restoration.h).
// The rungs there are the kernel's, on the phase's Hessian, which is not convex here, and the
// caller's word on convexity does not reach them.
TEST_F(KernelRestoration, ARungOfAPhaseIsTheKernelsAndHasNotTheCallersWord) {
    // The phase has no row off, so a rung has the shape of the subproblem: the rung is the first
    // answer after the forced one.
    std::vector<SecondOrder> rung;
    Seam::on_result = [&](int, KernelResult &r) {
        if (in_phase() && Ladder::forced_restoration == 1 && rung.empty() && r.finished) {
            rung.push_back(r.finished->report);
        }
    };
    SqpOptions o = unseeded(0.25);
    o.qp.hessian_known_convex = true;
    Ladder::exhaust_main_elastic = 1;
    Ladder::pass_restoration_walk_qps = 1; // the first one has no multipliers, and H = 0
    Ladder::fail_restoration_walk_qps = 1;
    Ladder::exhaust_restoration_elastic = 1;
    const Solved r = solve(FarCircle(0.25), o);
    ASSERT_EQ(Ladder::forced_restoration, 1);
    ASSERT_FALSE(r.runs.empty()) << "no restoration";
    EXPECT_EQ(r.runs.front().elastic.asked, 1);
    ASSERT_EQ(rung.size(), 1u);
    EXPECT_NE(rung.front(), SecondOrder::kDeclared);
    EXPECT_NE(rung.front(), SecondOrder::kConvex) << "the rung is convex";
    EXPECT_EQ(r.walks() + r.walks_in_restoration(), 0);
}

// Two rows of one variable along a path of the phase from 2.75: at 3 they miss by 0.07 each, within
// the tolerance of 0.1, though their violation, 0.14, is not; at 3.125 the violation is 0.12 and
// one row misses by all of it. There the subproblem gets no answer, with a step of 0, and the phase
// starts again; its second run stays at 3.125, with no iterate within the tolerance.
struct TwoRowPath final : hven::detail::NlpModel {
    static hven::test_support::CurveValue c(double x) {
        return hven::test_support::curve_through(
            {{2.75, 1.0, -2.0}, {3.0, 0.07, -0.56}, {3.125, 0.0, 0.0}}, x);
    }
    static hven::test_support::CurveValue q(double x) {
        return hven::test_support::curve_through(
            {{2.75, 0.07, 0.0}, {3.0, 0.07, 0.1}, {3.125, 0.12, -0.1}}, x);
    }
    static SpMatRM one(double v) {
        SpMatRM out(1, 1);
        out.insert(0, 0) = v;
        out.makeCompressed();
        return out;
    }
    Index n() const override { return 1; }
    Index me() const override { return 1; }
    Index mi() const override { return 1; }
    double eval_f(const Vec &x) const override { return 0.5 * x(0) * x(0); }
    Vec eval_grad(const Vec &x) const override { return Vec::Constant(1, x(0)); }
    Vec eval_ce(const Vec &x) const override { return Vec::Constant(1, c(x(0)).value); }
    Vec eval_ci(const Vec &x) const override { return Vec::Constant(1, q(x(0)).value); }
    // No curvature: every subproblem is a linear program.
    SpMatRM eval_hess(const Vec &, double, const Vec &, const Vec &) const override {
        return one(0.0);
    }
    SpMatRM eval_jac_e(const Vec &x) const override { return one(c(x(0)).slope); }
    SpMatRM eval_jac_i(const Vec &x) const override { return one(q(x(0)).slope); }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return Vec::Constant(1, 2.75); }
    Vec lower_ = Vec::Constant(1, -10.0);
    Vec upper_ = Vec::Constant(1, 10.0);
};

// The feasible point is held across the two runs: the solve goes on from it.
TEST_F(KernelRestoration, AFeasiblePointOfTheFirstRunIsHeldAcrossTheRestart) {
    change_in_phase(3, -1, [](KernelResult &r) {
        put(r, 0.0);
        fails_its_tests(r);
    });
    Ladder::exhaust_main_elastic = 1;
    SqpOptions o = unseeded(0.25);
    o.trust_region_max = o.trust_region_initial;
    o.common.feasibility_tol = 0.1;
    SqpSolver s = solver(o);
    std::vector<std::vector<double>> paths;
    std::vector<double> main;
    s.set_iteration_callback(
        [&](const IterationEvent &e) {
            if (e.sqp->depth == 0) {
                main.push_back(e.x(0));
            } else {
                if (e.iteration == 0) {
                    paths.emplace_back();
                }
                paths.back().push_back(e.x(0));
            }
            return CallbackAction::kContinue;
        },
        kDefaultIterationPayload, CallbackScope::kIncludeRestoration);
    const Solved r = solve_with(s, TwoRowPath());
    ASSERT_GE(r.runs.size(), 2u) << "the premise";
    ASSERT_EQ(paths.size(), r.runs.size()) << "the premise";
    ASSERT_GE(paths.front().size(), 3u) << "the premise: 2.75, 3, 3.125";
    EXPECT_NEAR(paths.front()[1], 3.0, 1e-7) << "the premise";
    EXPECT_NEAR(paths.front().back(), 3.125, 1e-7) << "the premise";
    for (const double x : paths[1]) {
        EXPECT_NEAR(x, 3.125, 1e-7) << "the premise: the second run stays";
    }
    EXPECT_TRUE(
        std::any_of(main.begin(), main.end(), [](double x) { return std::abs(x - 3.0) <= 1e-7; }))
        << "the solve did not go on from 3: " << r.message;
    EXPECT_NE(r.status, SolveStatus::kInfeasible) << r.message;
    EXPECT_FALSE(r.infeasibility_certified) << r.message;
}

// Three rows along a path of falling violation. At 3 each is within the tolerance of 0.1, though
// their violation, 0.27, is not. It is least at the upper bound, 3.25, where it is 0.245 and one
// row misses by 0.24, more than twice the tolerance. There is no objective at 3, so the solve
// cannot go on from that point.
struct PathPastAFeasiblePoint final : hven::detail::NlpModel {
    static hven::test_support::CurveValue c(double x) {
        return hven::test_support::curve_through(
            {{2.75, 1.0, -2.0}, {3.0, 0.09, -0.72}, {3.125, 0.04, -0.32}, {3.25, 0.005, -0.24}}, x);
    }
    static hven::test_support::CurveValue q(double x) {
        return hven::test_support::curve_through(
            {{2.75, 0.09, 0.0}, {3.0, 0.09, 0.64}, {3.125, 0.17, 0.64}, {3.25, 0.24, -0.2}}, x);
    }
    static hven::test_support::CurveValue u(double x) {
        return hven::test_support::curve_through(
            {{2.75, 0.09, 0.0}, {3.0, 0.09, -0.36}, {3.125, 0.045, -0.36}, {3.25, -0.02, -0.36}},
            x);
    }
    static SpMatRM two(double a, double b) {
        SpMatRM out(2, 1);
        out.insert(0, 0) = a;
        out.insert(1, 0) = b;
        out.makeCompressed();
        return out;
    }
    Index n() const override { return 1; }
    Index me() const override { return 1; }
    Index mi() const override { return 2; }
    double eval_f(const Vec &x) const override {
        return std::abs(x(0) - 3.0) <= 1e-7 ? std::numeric_limits<double>::quiet_NaN()
                                            : 0.5 * x(0) * x(0);
    }
    Vec eval_grad(const Vec &x) const override { return Vec::Constant(1, x(0)); }
    Vec eval_ce(const Vec &x) const override { return Vec::Constant(1, c(x(0)).value); }
    Vec eval_ci(const Vec &x) const override { return Vec{{q(x(0)).value, u(x(0)).value}}; }
    SpMatRM eval_hess(const Vec &, double, const Vec &, const Vec &) const override {
        return TwoRowPath::one(0.0);
    }
    SpMatRM eval_jac_e(const Vec &x) const override { return TwoRowPath::one(c(x(0)).slope); }
    SpMatRM eval_jac_i(const Vec &x) const override { return two(q(x(0)).slope, u(x(0)).slope); }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return Vec::Constant(1, 2.75); }
    Vec lower_ = Vec::Constant(1, -10.0);
    Vec upper_ = Vec::Constant(1, 3.25);
};

// The first run of the phase passes 3, where every row is within the tolerance, and gets no answer
// at 3.125. The second run starts from there and ends where the violation is least, never back at
// a feasible point. The first run's point still counts: nothing is claimed.
TEST_F(KernelRestoration, AnIterateBeforeRestorationStartsAgainCounts) {
    Seam::on_result = [call = 0](int solve, KernelResult &r) mutable {
        if (!in_phase()) {
            return;
        }
        call += solve == 1 ? 1 : 0;
        if (call == 3) {
            put(r, 0.0);
            fails_its_tests(r);
        }
    };
    Ladder::exhaust_main_elastic = 1;
    SqpOptions o = unseeded(0.25);
    o.trust_region_max = o.trust_region_initial;
    o.common.feasibility_tol = 0.1;
    SqpSolver s = solver(o);
    std::vector<std::vector<double>> paths;
    s.set_iteration_callback(
        [&](const IterationEvent &e) {
            if (e.sqp->depth > 0) {
                if (e.iteration == 0) {
                    paths.emplace_back();
                }
                paths.back().push_back(e.x(0));
            }
            return CallbackAction::kContinue;
        },
        kDefaultIterationPayload, CallbackScope::kIncludeRestoration);
    const Solved r = solve_with(s, PathPastAFeasiblePoint());
    ASSERT_EQ(r.runs.size(), 2u) << "the premise";
    ASSERT_EQ(paths.size(), 2u) << "the premise";
    EXPECT_TRUE(std::any_of(paths[0].begin(), paths[0].end(), [](double x) {
        return std::abs(x - 3.0) <= 1e-7;
    })) << "the premise: the first run passes 3";
    for (const double x : paths[1]) {
        EXPECT_GE(x, 3.125 - 1e-7) << "the premise: the second run meets no feasible point";
    }
    EXPECT_NEAR(r.x(0), 3.25, 1e-7) << "the premise: the least violation";
    EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
    EXPECT_NE(r.message.find("had evaluated feasible points"), std::string::npos) << r.message;
    EXPECT_FALSE(r.infeasibility_certified);
}

// c(x) = 0 in one variable, from 0, with an objective that falls and then rises. The first
// subproblem's step, to 1, reaches a point where the row holds; nowhere else near does it.
struct RowHoldsAtTheFirstStep final : hven::detail::NlpModel {
    static hven::test_support::CurveValue c(double x) {
        return hven::test_support::curve_through(
            {{0, 1, -1}, {.5, .5, 0, 1}, {.75, 1, 0}, {1, 0, -1}}, x);
    }
    static hven::test_support::CurveValue f(double x) {
        return hven::test_support::curve_through({{0, 0, -4}, {.5, -1, 0}, {1, 5, 0}}, x);
    }
    Index n() const override { return 1; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return f(x(0)).value; }
    Vec eval_grad(const Vec &x) const override { return Vec::Constant(1, f(x(0)).slope); }
    Vec eval_ce(const Vec &x) const override {
        asked.push_back(x(0));
        return Vec::Constant(1, c(x(0)).value);
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &le, const Vec &) const override {
        return TwoRowPath::one(s * f(x(0)).curvature + le(0) * c(x(0)).curvature);
    }
    SpMatRM eval_jac_e(const Vec &x) const override { return TwoRowPath::one(c(x(0)).slope); }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 1); }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return Vec::Zero(1); }
    Vec lower_ = Vec::Constant(1, -std::numeric_limits<double>::infinity());
    Vec upper_ = Vec::Constant(1, std::numeric_limits<double>::infinity());
    mutable std::vector<double> asked; ///< where the row was evaluated
};

// The first subproblem gets no answer; its last point, 1, is tried, found feasible and not taken.
// The solve ends where the row is violated, and that point alone keeps "infeasible" from being
// said.
TEST_F(KernelRestoration, ThePointOfAFailedSubproblemCounts) {
    // The first answer is none.
    Seam::on_result = [call = 0](int solve, KernelResult &r) mutable {
        call += solve == 1 ? 1 : 0;
        if (call == 1) {
            fails_its_tests(r);
        }
    };
    SqpOptions o = quiet(1.001); // the step to 1 is inside the region, not on its edge
    o.trust_region_max = o.trust_region_initial;
    SqpSolver s = solver(o);
    std::vector<double> iterates;
    s.set_iteration_callback(
        [&](const IterationEvent &e) {
            iterates.push_back(e.x(0));
            return CallbackAction::kContinue;
        },
        kDefaultIterationPayload, CallbackScope::kIncludeRestoration);
    const RowHoldsAtTheFirstStep m;
    const Solved r = solve_with(s, m);
    const auto there = [](double x) { return std::abs(x - 1.0) <= 1e-7; };
    EXPECT_GE(r.counters.qp_failures_routed, 1) << "the premise";
    EXPECT_TRUE(std::any_of(m.asked.begin(), m.asked.end(), there)) << "the premise: tried";
    EXPECT_TRUE(std::none_of(iterates.begin(), iterates.end(), there)) << "the premise: not taken";
    EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
    EXPECT_NE(r.message.find("had evaluated feasible points"), std::string::npos) << r.message;
    EXPECT_FALSE(r.infeasibility_certified);
}

// ---------------------------------------------------------------- the end of a phase

// scale (x0^2 + x0 + x1 - 4) = 0: within a radius of 1/4 the linearized row has no point.
struct ScaledRow final : TwoVariableModel {
    explicit ScaledRow(double times) : TwoVariableModel(0.0, 0.0, 10.0), scale(times) {}
    double f(double a, double b) const override { return 0.5 * (a * a + b * b); }
    Vec g(double a, double b) const override { return pair(a, b); }
    double c(double a, double b) const override { return scale * (a * a + a + b - 4.0); }
    Vec row(double a, double) const override { return pair(scale * (2.0 * a + 1.0), scale); }
    Vec curvature(double, double, double s, double l) const override {
        return pair(s + 2.0 * scale * l, s);
    }
    double scale;
};

// The phase stops at the first iterate that is feasible to feasibility_tol in the caller's units.
// On a row-scaled solve the row's factor is 1e-6: the solver's units would read an iterate as
// feasible that misses the row by up to 1.
TEST_F(KernelRestoration, APhaseStopsAtItsFirstFeasiblePoint) {
    for (const bool scaled : {false, true}) {
        SCOPED_TRACE(scaled);
        reset();
        Ladder::exhaust_main_elastic = 1;
        SqpOptions o = bent_options(0.25, 60, false);
        o.row_scaling = scaled;
        const double tol = o.common.feasibility_tol;
        const Followed f = follow(ScaledRow(scaled ? 1e8 : 1.0), o);
        ASSERT_EQ(f.paths.size(), 1u);
        const std::vector<double> &path = f.paths.front();
        ASSERT_GE(path.size(), 2u);
        for (std::size_t k = 0; k + 1 < path.size(); ++k) {
            EXPECT_GT(path[k], tol) << "a feasible iterate before the last, " << k;
        }
        EXPECT_LE(path.back(), tol);
        if (scaled) {
            EXPECT_TRUE(std::any_of(path.begin(), path.end() - 1, [](double h) {
                return h <= 1.0;
            })) << "no iterate tells the two units apart";
        }
        EXPECT_EQ(f.result.status, SolveStatus::kOptimal) << f.result.message;
    }
}

// 1 - x0 - 2 x0^2 = 0 from x0 = 0: the step to the edge of a region of 1/2 meets the row, while the
// linearized row is still missed by 1/2 there, so the multiplier in hand is that of an open row
// and the phase's own optimality test fails at the feasible point.
struct ArcRow final : TwoVariableModel {
    ArcRow() : TwoVariableModel(0.0, 0.0, 10.0) {}
    double f(double, double b) const override { return 0.5 * b * b; }
    Vec g(double, double b) const override { return pair(0.0, b); }
    double c(double a, double) const override { return 1.0 - a - 2.0 * a * a; }
    Vec row(double a, double) const override { return pair(-1.0 - 4.0 * a, 0.0); }
    Vec curvature(double, double, double s, double l) const override { return pair(-4.0 * l, s); }
};

TEST_F(KernelRestoration, APhaseEndsAtAFeasiblePointWhateverItsMultipliers) {
    Ladder::exhaust_main_elastic = 1;
    SqpOptions o = bent_options(0.5, 60, false);
    o.advanced.restoration_elastic_seed = false;
    const Followed f = follow(ArcRow(), o);
    ASSERT_EQ(f.paths.size(), 1u);
    ASSERT_EQ(f.paths.front().size(), 2u) << "one step, to the feasible point";
    EXPECT_LE(f.paths.front().back(), o.common.feasibility_tol);
    EXPECT_EQ(f.result.status, SolveStatus::kOptimal) << f.result.message;
}

// The judge alone: at least kFunnelSigma of the promised fall, and a fall.
TEST_F(KernelRestoration, TheJudgeAsksForAShareOfThePromisedFall) {
    hven::detail::RestorationViolationStrategy judge;
    const auto verdict = [&](double h_old, double h_new, double promised) {
        hven::detail::StepContext ctx;
        ctx.f_old = h_old;
        ctx.f_new = h_new;
        ctx.pred_df = promised;
        return judge.judge(ctx);
    };
    const double share = hven::detail::kFunnelSigma;
    EXPECT_EQ(verdict(2.0, 1.0, 1.0), StepVerdict::kAcceptObjectiveStep);
    EXPECT_EQ(verdict(1.0, 1.0 - 2.0 * share, 1.0), StepVerdict::kAcceptObjectiveStep);
    EXPECT_EQ(verdict(1.0, 1.0 - 0.5 * share, 1.0), StepVerdict::kReject);
    EXPECT_EQ(judge.last_reject_cause(), hven::detail::RejectCause::kArmijo);
    EXPECT_EQ(verdict(1.0, 1.0, 1e-320), StepVerdict::kReject); // the share rounds to 0
    EXPECT_EQ(verdict(1.0, 0.5, 0.0), StepVerdict::kReject);
    EXPECT_EQ(verdict(1.0, 0.5, -1.0), StepVerdict::kReject);
    EXPECT_EQ(verdict(1.0, std::numeric_limits<double>::quiet_NaN(), 1.0), StepVerdict::kReject);
    EXPECT_EQ(judge.last_reject_cause(), hven::detail::RejectCause::kNonFinite);
}

} // namespace
