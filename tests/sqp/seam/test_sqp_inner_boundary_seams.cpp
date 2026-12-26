// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_sqp_inner_boundary_seams.cpp -- an exception thrown from inside EACH of the calls the
// SQP driver makes into a QP engine, the equality basis or the quasi-Newton lift
// (detail/sqp/inner_boundary.h), in the main solve and in a restoration sub-solve, before the call
// starts and after it has finished, once and at every call. Compiled only into hven_sqp_seam_tests:
// no small problem makes a sound engine throw at a chosen place (docs/testing.md).
//
// What must hold every time: nothing leaves solve(); the message says what happened; the solve
// never claims infeasibility (every problem here has a solution); and where it claims an optimum,
// it is the problem's.

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/errors.h>
#include <hven/detail/linear/fault_injection.h>
#include <hven/detail/linear/non_finite_values.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/qp/qp_dump_writer.h>
#include <hven/detail/sqp/inner_boundary.h>
#include <hven/detail/sqp/kernel_qp_adapter.h>
#include <hven/detail/sqp/kernel_qp_adapter_seam.h>
#include <hven/detail/sqp/ladder_testing.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/sqp/sqp_solver_types.h>
#include <hven/trace/trace.h>

#include "../src/kkt/numeric_refusal.h"
#include "sqp/support/two_variable_models.h"

using namespace hven::detail;

namespace hven {
namespace {

using Ladder = detail::testing::SqpLadderSeam;
using Throw = detail::testing::InnerThrowSeam;
using test_support::CircleProblem;
using test_support::EdgeProblem;
using test_support::LineProblem;
using test_support::LogProblem;
using test_support::TwoVariableModel;
using test_support::ValleyProblem;

struct SeamReset {
    SeamReset() { reset(); }
    ~SeamReset() { reset(); }
    static void reset() {
        Ladder::reset();
        Throw::reset();
    }
};

using AnalyzeFault = linear::detail::testing::AnalyzeFaultInjector;
using FactorizeFault = linear::detail::testing::FactorizeFaultInjector;
using SolveFault = linear::detail::testing::SolveThrowInjector;
struct FactorReset {
    FactorReset() { reset(); }
    ~FactorReset() { reset(); }
    static void reset() {
        AnalyzeFault::active = false;
        FactorizeFault::active = false;
        FactorizeFault::injected_backend_code = -99;
        SolveFault::reset();
    }
};

SqpOptions quiet() {
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    o.common.max_iterations = 200;
    o.column_scaling = SqpColumnScaling::kOff;
    return o;
}

// One solve that reaches the places of `reaches`; `arrange` sets the ladder seam's knobs it needs.
struct Arranged {
    std::string name;
    std::function<std::unique_ptr<TwoVariableModel>()> model;
    SqpOptions options;
    std::function<void()> arrange;
    std::vector<InnerPlace> reaches;
    std::vector<InnerPlace> reaches_in_restoration;
    bool warm = false;   // solve once undisturbed first and start from its answer
    bool kernel = false; // the active-set kernel solves the main subproblems
    bool alone = false;  // and everything else on this route, with no walk behind it
    // The model's solution, given where how the undisturbed solve ends is not asked. A solve that
    // claims a solution must be there.
    std::optional<Vec> solution;
};

std::vector<Arranged> setups() {
    const auto line = [] { return std::make_unique<LineProblem>(0.0, 0.0); };
    const auto circle = [] { return std::make_unique<CircleProblem>(); };
    const auto valley = [] { return std::make_unique<ValleyProblem>(); };
    const auto flat_valley = [] { return std::make_unique<ValleyProblem>(0.0005); };
    const auto none = [] {};
    const auto broken_face = [] { // the refinement's answer is refused: the route goes on
        Ladder::source_route = Ladder::Route::kFace;
        Ladder::source_corruptions = 1;
        Ladder::corrupt_kind = 1;
    };
    const auto failed_walk = [] { Ladder::fail_walk_qps = 1; }; // the elastic ladder opens
    std::vector<Arranged> out;
    out.push_back({"walk", line, quiet(), none, {InnerPlace::kWalk, InnerPlace::kBasis}, {}});
    {
        SqpOptions o = quiet();
        o.advanced.second_order_correction = true;
        out.push_back({"correction", circle, o, none, {InnerPlace::kCorrection}, {}});
    }
    {
        SqpOptions o = quiet();
        o.qp.max_iterations = 1;
        o.advanced.qp_iteration_limit_retry = true;
        out.push_back({"cap retry", line, o, none, {InnerPlace::kCapRetry}, {}});
    }
    {
        SqpOptions o = quiet();
        o.advanced.qp_failure_step = false;
        out.push_back({"elastic", line, o, failed_walk, {InnerPlace::kElasticWalk}, {}});
        o.advanced.elastic_rung_engine = SqpElasticRungEngine::kTier;
        out.push_back(
            {"elastic, interior", line, o, failed_walk, {InnerPlace::kElasticInterior}, {}});
    }
    {
        SqpOptions o = quiet();
        o.qp_mode = QpMode::kSsn;
        out.push_back({"semismooth",
                       line,
                       o,
                       none,
                       {InnerPlace::kSemismooth, InnerPlace::kFaceSemismooth},
                       {}});
        o.advanced.ssn_certify_from_face = true;
        out.push_back({"semismooth, certificate from the face",
                       line,
                       o,
                       none,
                       {InnerPlace::kFaceForCertificate},
                       {}});
        out.push_back({"semismooth, deferred certificate",
                       line,
                       o,
                       broken_face,
                       {InnerPlace::kDeferredCertificate},
                       {}});
    }
    {
        SqpOptions o = quiet();
        o.qp_mode = QpMode::kIpqp;
        out.push_back(
            {"interior", line, o, none, {InnerPlace::kInterior, InnerPlace::kFaceInterior}, {}});
        out.push_back({"interior, warm grade",
                       line,
                       o,
                       broken_face,
                       {InnerPlace::kSemismoothWarmGrade, InnerPlace::kFaceWarmGrade},
                       {}});
        o.advanced.ipqp.max_iterations = 1;
        o.advanced.ipqp.hard_max_iterations = 1;
        out.push_back(
            {"interior, fallback", line, o, none, {InnerPlace::kFallbackWithoutLadder}, {}});
    }
#if defined(HVEN_HAS_QP_KERNEL)
    for (const bool on_circle : {false, true}) {
        Arranged s{on_circle ? "kernel, circle" : "kernel",
                   line,
                   quiet(),
                   none,
                   {InnerPlace::kKernel},
                   {}};
        if (on_circle) {
            s.model = circle;
        }
        s.kernel = true;
        out.push_back(s);
    }
    {
        // Within 0.5 of the start the row cannot be met.
        Arranged s{"kernel, elastic", line, quiet(), none, {InnerPlace::kElasticKernel}, {}};
        s.options.trust_region_initial = 0.5;
        s.kernel = true;
        s.alone = true;
        out.push_back(s);
    }
    {
        Arranged s{
            "kernel, correction", circle, quiet(), none, {InnerPlace::kCorrectionKernel}, {}};
        s.kernel = true;
        s.alone = true;
        out.push_back(s);
    }
#endif
    // THE EQUALITY BASIS IN USE: the row is declared twice, and one of the two is set aside.
    const auto twice = [](auto make) {
        return [make]() -> std::unique_ptr<TwoVariableModel> {
            auto m = make();
            m->row_twice = true;
            return m;
        };
    };
    {
        out.push_back({"row twice",
                       twice(line),
                       quiet(),
                       none,
                       {InnerPlace::kProjection, InnerPlace::kLiftStep},
                       {}});
        // The warm start's split is formed only where the declared structure does not match
        // the recorded one, as on a problem whose rows the split reduces.
        Arranged s{"row twice, warm start",
                   twice(line),
                   quiet(),
                   none,
                   {InnerPlace::kBasisWarmProbe, InnerPlace::kProjectionWarmProbe},
                   {}};
        s.warm = true;
        out.push_back(s);
        SqpOptions o = quiet();
        o.project_start_point = false;
        out.push_back({"row twice, moved point",
                       twice([] { return std::make_unique<EdgeProblem>(); }),
                       o,
                       none,
                       {InnerPlace::kProjectionMovedPoint},
                       {}});
        o = quiet();
        o.advanced.second_order_correction = true;
        out.push_back({"row twice, correction",
                       twice(circle),
                       o,
                       none,
                       {InnerPlace::kProjectionCorrection, InnerPlace::kLiftCorrectionStep},
                       {}});
        // A step against the bound the point is on: its projection is the zero step, and the
        // convergence test is asked whether the point itself is the answer.
        o = quiet();
        o.trust_region_initial = 100.0; // the answer replaced below is not limited by the region
        out.push_back({"row twice, projected zero step",
                       twice([] { return std::make_unique<LineProblem>(10.0, -8.0); }),
                       o,
                       [] {
                           Ladder::replace_optimal_walk_steps = 1;
                           Ladder::replacement_step = {1.0, 0.0};
                       },
                       {InnerPlace::kLiftConvergence},
                       {}});
        o = quiet();
        o.qp_mode = QpMode::kSsn;
        out.push_back({"row twice, semismooth centre",
                       twice([] { return std::make_unique<LogProblem>(); }),
                       o,
                       none,
                       {InnerPlace::kLiftProxCenter},
                       {}});
    }
    // THE QUASI-NEWTON LIFT, built by the screen ahead of the engine's call.
    {
        SqpOptions o = quiet();
        o.hessian_mode = SqpHessianMode::kLbfgsDamped;
        o.advanced.max_lbfgs_full_memory_dimension = 0;
        out.push_back({"lift", line, o, none, {InnerPlace::kQuasiNewton}, {}});
        o.advanced.lbfgs_update_on_reject = true;
        o.advanced.second_order_correction = false; // the trial is rejected, not corrected
        out.push_back(
            {"lift, rejected pair", twice(circle), o, none, {InnerPlace::kLiftRejectedPair}, {}});
        o.advanced.second_order_correction = true;
        out.push_back(
            {"lift, correction", circle, o, none, {InnerPlace::kQuasiNewtonCorrection}, {}});
        o.advanced.second_order_correction = false;
        o.advanced.qp_failure_step = false;
        out.push_back(
            {"lift, elastic", line, o, failed_walk, {InnerPlace::kQuasiNewtonElastic}, {}});
        o.advanced.qp_failure_step = true;
        o.qp.max_iterations = 1;
        o.advanced.qp_iteration_limit_retry = true;
        out.push_back({"lift, cap retry", line, o, none, {InnerPlace::kQuasiNewtonCapRetry}, {}});
    }
    // The restoration sub-solve runs the walk, or the kernel where that is alone. It passes the
    // projection and the lift on its way, where no row is set aside.
    {
        SqpOptions o = quiet();
        o.trust_region_initial = 8.0;
        out.push_back({"restoration",
                       valley,
                       o,
                       none,
                       {},
                       {InnerPlace::kWalk, InnerPlace::kProjection, InnerPlace::kLiftStep}});
        o.advanced.second_order_correction = true;
        // How the undisturbed solve ends is not asked: on this model it turns on the
        // floating-point arithmetic of the build.
        Arranged correction{"restoration, correction", flat_valley, o, none, {},
                            {InnerPlace::kCorrection}};
        correction.solution = (Vec(2) << 5e-7, -2.5e-10).finished();
        out.push_back(correction);
        // A failed subproblem ends the phase; an infeasible one is relaxed first.
        o.advanced.second_order_correction = false;
        out.push_back({"restoration, elastic",
                       valley,
                       o,
                       [] {
                           Ladder::fail_restoration_walk_qps = 1;
                           Ladder::exhaust_restoration_elastic = 1;
                       },
                       {},
                       {InnerPlace::kElasticWalk}});
        o = quiet();
        o.trust_region_initial = 8.0;
        o.qp.max_iterations = 1;
        o.advanced.qp_iteration_limit_retry = true;
        out.push_back({"restoration, cap retry", valley, o, none, {}, {InnerPlace::kCapRetry}});
    }
#if defined(HVEN_HAS_QP_KERNEL)
    {
        SqpOptions o = quiet();
        o.trust_region_initial = 8.0;
        Arranged s{"kernel, restoration", valley, o, none, {}, {InnerPlace::kKernel}};
        s.kernel = true;
        s.alone = true;
        out.push_back(s);
        s.name = "kernel, restoration, elastic";
        s.arrange = [] {
            Ladder::fail_restoration_walk_qps = 1;
            Ladder::exhaust_restoration_elastic = 1;
        };
        s.reaches_in_restoration = {InnerPlace::kElasticKernel};
        out.push_back(s);
        s.name = "kernel, restoration, correction";
        s.model = flat_valley;
        s.arrange = none;
        s.options.advanced.second_order_correction = true;
        s.options.trust_region_initial = 4.0; // from 8 the kernel's phase corrects nothing
        s.reaches_in_restoration = {InnerPlace::kCorrectionKernel};
        s.solution = (Vec(2) << 5e-7, -2.5e-10).finished();
        out.push_back(s);
    }
#endif
    return out;
}

// The kernel's calls of the last solve(), and those of its restorations: each has one end, a
// converted one included.
MainKernelCounts kernel_counts;
std::vector<hven::detail::RestorationRunKernelCounts> phase_counts;
void expect_kernel_sum(const MainKernelCounts &k) {
    EXPECT_EQ(k.asked, k.optimal + k.inexact + k.infeasible + k.refused_stopped + k.refused_limit +
                           k.refused_unproved + k.refused_uncertified + k.refused_basis +
                           k.refused_inexact + k.refused_worse_than_zero + k.refused_other);
}

// `interrupted` receives the solver's partial result when the solve throws.
SqpResult solve(const Arranged &s, TwoVariableModel &model, const std::function<void()> &arm,
                TraceSink *sink = nullptr, SqpResult *interrupted = nullptr) {
    SqpSolver solver(s.options);
    if (s.kernel) {
        SqpSolverAccess::impl(solver).use_active_set_kernel(true, !s.alone);
    }
    SqpResult first;
    if (s.warm) {
        first = solver.solve(problem_ref(model), model.start_point());
        EXPECT_EQ(first.status, SolveStatus::kOptimal);
    }
    SeamReset::reset();
    s.arrange();
    arm();
    solver.attach_trace(sink);
    SqpResult r;
    try {
        r = s.warm ? solver.solve(problem_ref(model), model.start_point(), first.sqp_warm_start)
                   : solver.solve(problem_ref(model), model.start_point());
    } catch (...) {
        if (interrupted != nullptr) {
            *interrupted = solver.last_result();
        }
        throw;
    }
    kernel_counts = SqpSolverAccess::impl(solver).kernel_counts();
    phase_counts = SqpSolverAccess::impl(solver).restoration_kernel_counts();
    return r;
}

// EqualityBasis::reduce writes the subproblem last, and nothing that throws follows.
bool throws_only_before(InnerPlace p) {
    return p == InnerPlace::kProjection || p == InnerPlace::kProjectionMovedPoint ||
           p == InnerPlace::kProjectionWarmProbe;
}

int calls(InnerPlace p, bool nested) {
    return (nested ? Throw::restoration_calls : Throw::calls)[static_cast<std::size_t>(p)];
}

// A solve that says it has a solution has the problem's.
void expect_a_claim_is_right(const Arranged &s, const TwoVariableModel &model, const SqpResult &r,
                             double f_star) {
    if (r.status != SolveStatus::kOptimal && r.status != SolveStatus::kAcceptable) {
        return;
    }
    EXPECT_NEAR(r.f, f_star, 1e-5 * std::max(1.0, std::abs(f_star))) << r.message;
    EXPECT_LE(std::abs(model.eval_ce(r.x)(0)), 1e-6) << r.message;
    if (s.solution) { // the objective alone does not tell the points of a flat valley apart
        EXPECT_NEAR(r.x(0), (*s.solution)(0), 1e-8) << r.message;
        EXPECT_NEAR(r.x(1), (*s.solution)(1), 2e-6) << r.message;
    }
}

struct Outcome {
    int runs = 0;
    std::map<std::string, int> ended;
};

void inject(const Arranged &s, InnerPlace place, bool nested, double f_star, Outcome &out) {
    for (const bool after : {false, true}) {
        if (after && throws_only_before(place)) {
            continue;
        }
        for (const int skip : {0, 1, 2}) {
            for (const int times : {1, -1}) {
                SCOPED_TRACE(::testing::Message()
                             << s.name << ", " << inner_place_name(place) << " (place "
                             << static_cast<int>(place) << (nested ? ", restoration" : "")
                             << (after ? "), after" : "), before") << " call " << skip + 1
                             << (times < 0 ? " and every later one" : ""));
                const SeamReset guard;
                const std::unique_ptr<TwoVariableModel> model = s.model();
                SqpResult r;
                ASSERT_NO_THROW(r = solve(s, *model, [&] {
                                    Throw::place = place;
                                    Throw::in_restoration = nested;
                                    Throw::after_the_call = after;
                                    Throw::skip = skip;
                                    Throw::times = times;
                                    Throw::throw_this = [] {
                                        throw std::invalid_argument("an engine's refusal");
                                    };
                                }));
                if (skip == 0) {
                    ASSERT_GE(Throw::thrown, 1) << "the place is not reached";
                }
                if (Throw::thrown == 0) {
                    EXPECT_EQ(r.message.find("ended in an exception"), std::string::npos);
                    continue;
                }
                ++out.runs;
                ++out.ended[to_string(r.status)];
                EXPECT_NE(r.message.find("ended in an exception"), std::string::npos) << r.message;
                EXPECT_NE(r.message.find("an engine's refusal"), std::string::npos) << r.message;
                EXPECT_NE(r.message.find(inner_place_name(place)), std::string::npos) << r.message;
                EXPECT_NE(r.status, SolveStatus::kInfeasible) << r.message;
                EXPECT_TRUE(r.x.allFinite());
                expect_kernel_sum(kernel_counts);
                Index in_phases = 0;
                for (const auto &run : phase_counts) {
                    expect_kernel_sum(run.main);
                    in_phases += run.main.refused_other;
                }
                const Index converted = place == InnerPlace::kKernel ? Throw::thrown : 0;
                EXPECT_EQ(kernel_counts.refused_other, nested ? 0 : converted);
                EXPECT_EQ(in_phases, nested ? converted : 0);
                expect_a_claim_is_right(s, *model, r, f_star);
            }
        }
    }
}

} // namespace

TEST(SqpInnerBoundarySeam, AnExceptionAtEveryPlaceIsAFailedInnerSolve) {
    std::array<bool, kInnerPlaces> main_seen{};
    std::array<bool, kInnerPlaces> nested_seen{};
    Outcome out;
    for (const Arranged &s : setups()) {
        SCOPED_TRACE(s.name);
        const std::unique_ptr<TwoVariableModel> model = s.model();
        const SqpResult healthy = solve(s, *model, [] {});
        const auto main_calls = Throw::calls;
        const auto nested_calls = Throw::restoration_calls;
        if (!s.solution) {
            ASSERT_EQ(healthy.status, SolveStatus::kOptimal) << healthy.message;
        }
        const double f_star = s.solution ? model->eval_f(*s.solution) : healthy.f;
        expect_a_claim_is_right(s, *model, healthy, f_star);
        ASSERT_EQ(healthy.message.find("ended in an exception"), std::string::npos);
        for (const InnerPlace p : s.reaches) {
            ASSERT_GE(main_calls[static_cast<std::size_t>(p)], 1) << static_cast<int>(p);
            main_seen[static_cast<std::size_t>(p)] = true;
            inject(s, p, /*nested=*/false, f_star, out);
        }
        for (const InnerPlace p : s.reaches_in_restoration) {
            ASSERT_GE(nested_calls[static_cast<std::size_t>(p)], 1) << static_cast<int>(p);
            nested_seen[static_cast<std::size_t>(p)] = true;
            inject(s, p, /*nested=*/true, f_star, out);
        }
    }
    for (int p = 0; p < kInnerPlaces; ++p) {
        const auto place = static_cast<InnerPlace>(p);
#if defined(HVEN_HAS_QP_KERNEL)
        const bool in_build = true;
#else
        const bool in_build = place != InnerPlace::kKernel && place != InnerPlace::kElasticKernel &&
                              place != InnerPlace::kCorrectionKernel;
#endif
        // kFallbackAfterLadder is reached by the direct call in the next test, not by a solve here.
        EXPECT_EQ(main_seen[static_cast<std::size_t>(p)],
                  in_build && place != InnerPlace::kFallbackAfterLadder)
            << p;
        const bool on_the_kernel = place == InnerPlace::kKernel ||
                                   place == InnerPlace::kElasticKernel ||
                                   place == InnerPlace::kCorrectionKernel;
        const bool nested = place == InnerPlace::kWalk || place == InnerPlace::kCapRetry ||
                            place == InnerPlace::kElasticWalk || place == InnerPlace::kCorrection ||
                            place == InnerPlace::kProjection || place == InnerPlace::kLiftStep ||
                            (in_build && on_the_kernel);
        EXPECT_EQ(nested_seen[static_cast<std::size_t>(p)], nested) << p;
    }
    std::string ended;
    for (const auto &[status, n] : out.ended) {
        ended += " " + status + " " + std::to_string(n);
    }
    RecordProperty("runs", out.runs);
    RecordProperty("ended", ended);
}

// A WALK THAT ENDED IN AN EXCEPTION TAKES THE LADDER OF THE WALK'S OWN FAILURE. The same solve with
// the same walk subproblem lost, once to an exception and once to the walk's numerical failure:
// the rungs, the routed failures and the end are the same, bit for bit, where the region held the
// step. Where the step was shorter than half the region the walk's own failure leaves the shrink
// out, and a converted walk, whose step's length is not known, takes it. The start point is
// feasible.
TEST(SqpInnerBoundarySeam, AConvertedWalkIsRetriedAsAFailedOne) {
    const auto line = []() -> std::unique_ptr<TwoVariableModel> {
        return std::make_unique<LineProblem>(1.0, 1.0);
    };
    const auto circle = []() -> std::unique_ptr<TwoVariableModel> {
        return std::make_unique<CircleProblem>();
    };
    Arranged setups[] = {{"line", line, quiet(), [] {}, {}, {}},
                         {"circle", circle, quiet(), [] {}, {}, {}}};
    for (Arranged &s : setups) {
        s.options.trust_region_initial = 0.03125;   // shorter than the first step to the solution
        s.options.advanced.qp_failure_step = false; // a zero step is never offered as a trial
        const SeamReset guard;
        const std::unique_ptr<TwoVariableModel> model = s.model();
        const SqpResult healthy = solve(s, *model, [] {});
        ASSERT_EQ(healthy.status, SolveStatus::kOptimal);
        const int walks = calls(InnerPlace::kWalk, false);
        ASSERT_GE(walks, 1);
        int held = 0;
        int short_steps = 0;
        for (int k = 0; k < walks; ++k) {
            SCOPED_TRACE(::testing::Message() << s.name << ", walk " << k + 1);
            const SqpResult failed = solve(s, *model, [&] {
                Ladder::fail_walk_qps = 1;
                Ladder::pass_walk_qps = k;
                Ladder::as_e2_termination = false;
            });
            ASSERT_EQ(Ladder::forced, 1);
            const int walks_failed = calls(InnerPlace::kWalk, false);
            const SqpResult converted = solve(s, *model, [&] {
                Throw::place = InnerPlace::kWalk;
                Throw::skip = k;
                Throw::throw_this = [] { throw std::logic_error("an engine's refusal"); };
            });
            ASSERT_EQ(Throw::thrown, 1);
            EXPECT_EQ(converted.status, SolveStatus::kOptimal) << converted.message;
            EXPECT_EQ(failed.status, SolveStatus::kOptimal) << failed.message;
            EXPECT_EQ(converted.counters.qp_failures_routed, 1);
            EXPECT_EQ(failed.counters.qp_failures_routed, 1);
            const auto rungs = [](const SqpResult &r) {
                const auto &d = r.counters.diagnostics;
                return std::array<Index, 5>{d.qp_retry_rung_shrink, d.qp_retry_rung_cold,
                                            d.qp_retry_rung_algebra, d.qp_retry_rung_regularization,
                                            d.qp_numerical_exits};
            };
            // How far the missing step would have gone is not known: a smaller region, always.
            EXPECT_EQ(rungs(converted), (std::array<Index, 5>{1, 0, 0, 0, 1}));
            if (failed.counters.diagnostics.qp_retry_rung_shrink == 0) {
                ++short_steps;
                EXPECT_NEAR(converted.f, healthy.f, 1e-8);
                continue;
            }
            ++held;
            EXPECT_EQ(rungs(converted), rungs(failed));
            EXPECT_EQ(calls(InnerPlace::kWalk, false), walks_failed);
            EXPECT_EQ(converted.iterations, failed.iterations);
            EXPECT_EQ(converted.f, failed.f);
            EXPECT_TRUE(converted.x == failed.x);
            EXPECT_TRUE(converted.lambda == failed.lambda);
            EXPECT_EQ(converted.counters.rejected_steps, failed.counters.rejected_steps);
        }
        EXPECT_GE(held, 1) << "premise: the region holds a walk's step";
        EXPECT_GE(short_steps, 1) << "premise: and leaves another one free";
    }
}

// THE DECREASE A CONVERTED WALK'S STEP PREDICTS IS NOT KNOWN. Every walk from the k-th on throws at
// a feasible point: when the rungs are spent the solve ends as the failure it is. Read as a step
// that predicts a decrease of 0 it would end kStalled, at the trust region's floor, which says that
// the model promises nothing more. Nor are two such attempts the same failure repeated.
TEST(SqpInnerBoundarySeam, AWalkThatAlwaysThrowsIsNotAStall) {
    const struct {
        const char *name;
        std::function<std::unique_ptr<TwoVariableModel>()> model;
        bool feasible;
        int skip;
    } arms[] = {
        {"feasible start", [] { return std::make_unique<LineProblem>(1.0, 1.0); }, true, 0},
        {"infeasible start", [] { return std::make_unique<LineProblem>(1.0, 0.0); }, false, 0},
        {"from the second on", [] { return std::make_unique<CircleProblem>(); }, false, 1}};
    for (const auto &[name, make, feasible, skip] : arms) {
        SCOPED_TRACE(name);
        const Arranged s{name, make, quiet(), [] {}, {}, {}};
        const SeamReset guard;
        const std::unique_ptr<TwoVariableModel> model = s.model();
        const SqpResult r = solve(s, *model, [&] {
            Throw::place = InnerPlace::kWalk;
            Throw::skip = skip;
            Throw::times = -1;
            Throw::throw_this = [] { throw std::logic_error("an engine's refusal"); };
        });
        EXPECT_GE(Throw::thrown, 2) << "the ladder ran";
        EXPECT_EQ(r.counters.diagnostics.trust_region_floor_exits, 0);
        EXPECT_EQ(r.counters.diagnostics.qp_retry_replays, 0);
        EXPECT_NE(r.status, SolveStatus::kStalled) << r.message;
        if (feasible) {
            EXPECT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
            EXPECT_EQ(r.stop_reason, StopReason::kSubproblemFailure);
        }
    }
}

// AN EXCEPTION IN THE QUASI-NEWTON LIFT OF THE MAIN SUBPROBLEM says nothing of the model, which is
// finite: the solve ends for the subproblem's sake, with the multipliers it had, or takes the last
// step back; no evaluation of the model is noted as failed.
TEST(SqpInnerBoundarySeam, AConvertedLiftIsNotANonFiniteModel) {
    Arranged s{"lift", [] { return std::make_unique<CircleProblem>(); }, quiet(), [] {}, {}, {}};
    s.options.hessian_mode = SqpHessianMode::kLbfgsDamped;
    s.options.advanced.max_lbfgs_full_memory_dimension = 0;
    const SeamReset guard;
    const std::unique_ptr<TwoVariableModel> model = s.model();
    const SqpResult healthy = solve(s, *model, [] {});
    ASSERT_EQ(healthy.status, SolveStatus::kOptimal);
    ASSERT_GE(calls(InnerPlace::kQuasiNewton, false), 3);
    const struct {
        int skip, times;
        Index rollbacks;
        SolveStatus status;
    } arms[] = {{0, 1, 0, SolveStatus::kNumericalError},
                {1, 1, 1, SolveStatus::kOptimal},
                {1, -1, 1, SolveStatus::kNumericalError},
                {2, -1, 1, SolveStatus::kNumericalError}};
    for (const auto &a : arms) {
        SCOPED_TRACE(::testing::Message() << "from lift " << a.skip + 1 << ", " << a.times);
        struct Sink final : TraceSink {
            std::string failure;
            void on_message(const MessageTraceEvent &e) override {
                if (e.kind == MessageKind::kSubproblemFailure) {
                    failure += e.s.value_or("nothing");
                }
            }
        } sink;
        const SqpResult r = solve(
            s, *model,
            [&] {
                Throw::place = InnerPlace::kQuasiNewton;
                Throw::skip = a.skip;
                Throw::times = a.times;
                Throw::throw_this = [] { throw std::logic_error("an engine's refusal"); };
            },
            &sink);
        EXPECT_EQ(r.status, a.status) << r.message;
        EXPECT_EQ(r.counters.nonfinite_step_rollbacks, a.rollbacks);
        EXPECT_EQ(r.evaluation_errors.count, 0) << r.evaluation_errors.last_message;
        EXPECT_EQ(r.counters.diagnostics.nonfinite_subproblems, 0);
        if (a.status == SolveStatus::kOptimal) {
            EXPECT_NEAR(r.f, healthy.f, 1e-6);
            continue;
        }
        EXPECT_EQ(r.stop_reason, StopReason::kSubproblemFailure);
        EXPECT_EQ(r.counters.diagnostics.qp_numerical_exits, 1);
        EXPECT_EQ(sink.failure, "numerical_error");
        if (a.skip == 2) { // back at the second point, which has a subproblem's prices
            EXPECT_GT(std::abs(r.lambda(0)), 1e-3);
        }
        EXPECT_NE(r.message.find("the QP subproblem failed: quasi-Newton model refused at "),
                  std::string::npos)
            << r.message;
        EXPECT_NE(r.message.find("an engine's refusal"), std::string::npos) << r.message;
    }
}

// A REFUSED PROJECTION OR LIFT OF THE EQUALITY BASIS, whether its own estimate refused it or it
// threw: the basis is given up and the solve goes on with every row.
TEST(SqpInnerBoundarySeam, AConvertedProjectionOrLiftGivesTheBasisUp) {
    const SeamReset guard;
    Arranged s{"row twice",
               [] {
                   auto m = std::make_unique<CircleProblem>();
                   m->row_twice = true;
                   return m;
               },
               quiet(),
               [] {},
               {},
               {}};
    const std::unique_ptr<TwoVariableModel> model = s.model();
    const SqpResult healthy = solve(s, *model, [] {});
    ASSERT_EQ(healthy.status, SolveStatus::kOptimal);
    ASSERT_EQ(healthy.equality_basis.dropped_rows.size(), 1u) << "premise: one row is set aside";
    ASSERT_EQ(healthy.equality_basis.lift_refusals, 0);
    for (const InnerPlace p : {InnerPlace::kProjection, InnerPlace::kLiftStep}) {
        SCOPED_TRACE(static_cast<int>(p));
        const SqpResult r = solve(s, *model, [&] {
            Throw::place = p;
            Throw::throw_this = [] { throw std::logic_error("a refusal"); };
        });
        ASSERT_EQ(Throw::thrown, 1);
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_NEAR(r.f, healthy.f, 1e-8);
        EXPECT_EQ(r.equality_basis.lift_refusals, 1);
        EXPECT_EQ(r.equality_basis.lift_refusal_sites.qp_projection,
                  p == InnerPlace::kProjection ? 1 : 0);
        EXPECT_EQ(r.equality_basis.lift_refusal_sites.commit_lift,
                  p == InnerPlace::kLiftStep ? 1 : 0);
        EXPECT_TRUE(r.equality_basis.dropped_rows.empty());
    }
}

// THE BASIS IN USE CATCHES NOTHING, and a converted call of it is a refused one.
TEST(SqpInnerBoundarySeam, TheBasisPassesOnWhatItsSolvesThrow) {
    const FactorReset factor_guard;
    const SeamReset guard;
    LineProblem model(1.0, 0.5);
    model.row_twice = true;
    const Vec x = model.start_point();
    const SpMatRM Je = model.eval_jac_e(x);
    const Vec be = Vec::LinSpaced(2, 0.5, 1.0);
    EqualityBasis basis;
    basis.compute(Je, model.lower(), model.upper());
    ASSERT_TRUE(basis.reduces());
    const Vec price = Vec::Constant(1, 3.0);
    Vec healthy;
    ASSERT_TRUE(basis.lift(price, healthy));
    ASSERT_EQ(healthy.size(), 2);
    ASSERT_FALSE((healthy.array() == 0.0).any()) << "premise: the lift spreads the multiplier";

    QpProblem qp;
    qp.H = SpMatRM(2, 2);
    qp.g = Vec::Zero(2);
    qp.Ae = Je;
    qp.be = be;
    qp.Ai = SpMatRM(0, 2);
    qp.bi = Vec(0);
    qp.lower = model.lower();
    qp.upper = model.upper();
    Vec out;
    InnerFailures failures;
    double bound = 0.0;
    const auto lift = [&] {
        return inner_lift(InnerPlace::kLiftStep, &failures, basis, price, out, &bound);
    };
    const auto reduce = [&] {
        return inner_reduce(InnerPlace::kProjection, &failures, basis, qp, &bound);
    };
    const auto reduce_rhs = [&] {
        return inner_reduce_rhs(InnerPlace::kProjectionCorrection, &failures, basis, be, Je,
                                model.lower(), out);
    };
    // A failure of the backend.
    SolveFault::active = true;
    EXPECT_THROW((void)lift(), BackendError);
    EXPECT_THROW((void)reduce(), BackendError);
    EXPECT_THROW((void)reduce_rhs(), BackendError);
    EXPECT_EQ(SolveFault::thrown, 3);
    EXPECT_EQ(failures.count, 0);
    SolveFault::reset();

    // Another exception.
    Throw::throw_this = [] { throw std::logic_error("a refusal"); };
    Throw::times = -1;
    Throw::place = InnerPlace::kLiftStep;
    EXPECT_FALSE(lift());
    EXPECT_EQ(bound, std::numeric_limits<double>::infinity());
    ASSERT_EQ(out.size(), 2);
    EXPECT_EQ(out(basis.retained()[0]), 3.0);
    EXPECT_EQ(out(basis.dropped()[0]), 0.0);
    bound = 0.0;
    Throw::place = InnerPlace::kProjection;
    EXPECT_FALSE(reduce());
    EXPECT_EQ(bound, std::numeric_limits<double>::infinity());
    EXPECT_EQ(qp.me(), 2) << "the subproblem is as it was";
    Throw::place = InnerPlace::kProjectionCorrection;
    EXPECT_FALSE(reduce_rhs());
    EXPECT_EQ(failures.count, 3);
    EXPECT_NE(failures.first.find("a refusal"), std::string::npos) << failures.first;
}

// THE SPLIT: numbers the backend refuses drop no row; a failure of the backend is not evidence
// about the rows and leaves as BackendError, with the split as it was.
class SqpInnerBoundaryBasis : public ::testing::Test {
  protected:
    static SpMatRM rows(std::initializer_list<std::initializer_list<double>> r) {
        Mat m(static_cast<Index>(r.size()), static_cast<Index>(r.begin()->size()));
        Index i = 0;
        for (const auto &row : r) {
            Index j = 0;
            for (const double v : row) {
                m(i, j++) = v;
            }
            ++i;
        }
        SpMatRM out = m.sparseView();
        out.makeCompressed();
        return out;
    }
    static void split(EqualityBasis &basis, const SpMatRM &Je,
                      const EqualityBasisTolerances &tol = {}) {
        basis.compute(Je, Vec::Constant(Je.cols(), -10.0), Vec::Constant(Je.cols(), 10.0), tol);
    }
    // Two rows with a Gram matrix to factorize; two empty rows, for which only the lift's system
    // is.
    const SpMatRM two_rows = rows({{1.0, 1.0, 0.0}, {0.0, 1.0, 1.0}});
    const SpMatRM empty_rows = SpMatRM(2, 3);
    // The third row is the first plus the second.
    const SpMatRM dependent =
        rows({{1.0, 1.0, 0.0, 0.0}, {0.0, 1.0, 1.0, 0.0}, {1.0, 2.0, 1.0, 0.0}});
    const FactorReset factor_guard;
};

TEST_F(SqpInnerBoundaryBasis, OnlyNumbersTheBackendRefusesRefuseTheSplit) {
#ifdef USE_ACCELERATE_SPARSE
    const std::vector<int> numbers = {-1, -2, linear::kDenseSingular,
                                      linear::detail::kNonFiniteValues};
    const std::vector<int> failures = {-3, -4, linear::kDenseFallbackAnalyzeFailed, -99};
#else
    const std::vector<int> numbers = {-4, -7, linear::kDenseSingular,
                                      linear::detail::kNonFiniteValues};
    const std::vector<int> failures = {-1, -2, -3, -5, -6, -8, linear::kDenseFallbackAnalyzeFailed,
                                       -99};
#endif
    const struct {
        const SpMatRM &Je;
        EqualityBasisVerdict healthy;
        EqualityBasisRefusal refused;
    } cases[] = {
        {two_rows, EqualityBasisVerdict::kFullRank, EqualityBasisRefusal::kCertificate},
        {empty_rows, EqualityBasisVerdict::kReduced, EqualityBasisRefusal::kLift},
    };
    for (const auto &c : cases) {
        SCOPED_TRACE(static_cast<int>(c.refused));
        EqualityBasis healthy;
        split(healthy, c.Je);
        ASSERT_EQ(healthy.verdict(), c.healthy);
        FactorizeFault::active = true;
        for (const int code : numbers) {
            SCOPED_TRACE(code);
            FactorizeFault::injected_backend_code = code;
            EqualityBasis basis;
            EXPECT_NO_THROW(split(basis, c.Je));
            EXPECT_EQ(basis.verdict(), EqualityBasisVerdict::kUndecidable);
            EXPECT_EQ(basis.refusal(), c.refused);
            EXPECT_EQ(basis.retained().size(), 2u);
        }
        for (const int code : failures) {
            SCOPED_TRACE(code);
            FactorizeFault::injected_backend_code = code;
            EqualityBasis basis;
            try {
                split(basis, c.Je);
                ADD_FAILURE() << "the backend's failure was swallowed";
            } catch (const BackendError &e) {
                EXPECT_NE(std::string(e.what()).find("(code " + std::to_string(code) + ")"),
                          std::string::npos)
                    << e.what();
            }
            EXPECT_EQ(basis.verdict(), EqualityBasisVerdict::kNotComputed);
        }
        FactorizeFault::active = false;
    }
}

TEST_F(SqpInnerBoundaryBasis, AFailedAnalysisOrSolveLeavesTheSplit) {
    for (const SpMatRM *Je : {&two_rows, &empty_rows}) {
        AnalyzeFault::active = true;
        EqualityBasis basis;
        EXPECT_THROW(split(basis, *Je), BackendError);
        EXPECT_EQ(basis.verdict(), EqualityBasisVerdict::kNotComputed);
        AnalyzeFault::active = false;
    }
    // Every solve of the split in turn: the certificate's probes, the null basis, the coefficients
    // with their refinement, and the probe of the lift's system.
    constexpr int kMany = 1000;
    SolveFault::active = true;
    SolveFault::pass = kMany;
    EqualityBasis basis;
    split(basis, dependent);
    ASSERT_EQ(basis.verdict(), EqualityBasisVerdict::kReduced);
    const int solves = kMany - SolveFault::pass;
    ASSERT_GE(solves, 7)
        << "two probes, two null-basis steps, two for the coefficients, the lift's";
    for (int at = 0; at < solves; ++at) {
        SCOPED_TRACE(at);
        SolveFault::pass = at;
        SolveFault::thrown = 0;
        EqualityBasis again;
        EXPECT_THROW(split(again, dependent), BackendError);
        EXPECT_EQ(SolveFault::thrown, 1);
        EXPECT_EQ(again.verdict(), EqualityBasisVerdict::kNotComputed);
    }
}

// Real numbers the certificate does not accept, without an injected failure.
TEST_F(SqpInnerBoundaryBasis, NumbersAloneRefuseWithoutAnException) {
    EqualityBasis basis;
    EqualityBasisTolerances tol;
    tol.gap_ratio = 1e10; // the upper shift is the unit diagonal itself: a pivot of zero
    EXPECT_NO_THROW(split(basis, rows({{1.0, 0.0}, {0.0, 1.0}}), tol));
    EXPECT_EQ(basis.verdict(), EqualityBasisVerdict::kUndecidable);
    EXPECT_EQ(basis.refusal(), EqualityBasisRefusal::kCertificate);
    EXPECT_NO_THROW(split(basis, rows({{1.0, 1.0}, {1.0, 1.0 + 1e-6}})));
    EXPECT_EQ(basis.verdict(), EqualityBasisVerdict::kUndecidable);
    EXPECT_EQ(basis.refusal(), EqualityBasisRefusal::kSpectrum);
}

// The same failure under solve(): it leaves as BackendError, and the partial result is finished.
TEST_F(SqpInnerBoundaryBasis, AFailedBackendInTheSplitLeavesTheSolve) {
    const SeamReset guard;
    LineProblem model(0.0, 0.0);
    model.row_twice = true;
    SqpSolver solver(quiet());
    AnalyzeFault::active = true;
    EXPECT_THROW((void)solver.solve(problem_ref(model), model.start_point()), BackendError);
    EXPECT_EQ(solver.last_result().status, SolveStatus::kInterrupted);
    EXPECT_EQ(solver.last_result().stop_reason, StopReason::kException);
    EXPECT_EQ(solver.last_result().x.size(), 2);
}

// THE PLACE NO SOLVE HERE REACHES, by a direct call: the interior-point engine's escape carries
// evidence, the elastic ladder answers nothing (each of its rungs is broken by the ladder seam),
// and the cold walk behind it throws.
TEST(SqpInnerBoundarySeam, TheWalkAfterAnUnusableLadder) {
    const SeamReset guard;
    QpProblem qp;
    qp.H = SpMatRM(2, 2);
    qp.H.insert(0, 0) = 1.0;
    qp.H.insert(1, 1) = 1.0;
    qp.H.makeCompressed();
    qp.g = Vec::Zero(2);
    qp.Ae = SpMatRM(1, 2);
    qp.Ae.insert(0, 0) = 1.0;
    qp.Ae.insert(0, 1) = 1.0;
    qp.Ae.makeCompressed();
    qp.be = Vec::Constant(1, 2.0);
    qp.Ai = SpMatRM(0, 2);
    qp.bi = Vec(0);
    qp.lower = Vec::Constant(2, -10.0);
    qp.upper = Vec::Constant(2, 10.0);
    IpqpInfeasibilityEvidence evidence;
    evidence.fired = true;
    evidence.dual_norm_start = 1.0;
    for (const bool throws : {false, true}) {
        SeamReset::reset();
        Ladder::corrupt_elastic_rungs = 100;
        if (throws) {
            Throw::place = InnerPlace::kFallbackAfterLadder;
            Throw::throw_this = [] { throw std::logic_error("an engine's refusal"); };
        }
        const SqpOptions opts;
        QpEngine engine(opts.qp, 0, linear::DensePolicy::kNever, QpExperimental{});
        SqpCounters counters;
        SqpMajorRow row;
        std::optional<ElasticLadderReport> report;
        SqpFallbackVerdictTraceEvent verdict;
        InnerFailures failures;
        const QpSolution qs = certified_feasibility_fallback(
            engine, qp, NlpEval{}, nullptr, evidence, QpSolveOverrides{}, opts,
            std::numeric_limits<double>::infinity(), counters, row, report, verdict, nullptr,
            nullptr, nullptr, nullptr, &failures);
        ASSERT_EQ(calls(InnerPlace::kFallbackAfterLadder, false), 1);
        EXPECT_EQ(verdict.verdict, SqpTraceFallbackVerdict::kRungB);
        EXPECT_EQ(qs.status, throws ? QpStatus::kNumericalError : QpStatus::kOptimal);
        EXPECT_EQ(failures.count, throws ? 1 : 0);
        EXPECT_EQ(engine.hot_state() == nullptr, throws);
    }
}

// THE MARK DECIDES, NOT THE TYPE. The caller's sink throws a CallersError out of the interior-point
// engine and it passes (test_inner_boundary.cpp, one test per place the sink is called at); here
// the engine throws an exception of that very type while the same kind of sink is attached, and it
// is converted. The third solve shows that the mark of an earlier solve is not kept. The
// interior-point engine of the elastic rungs has no sink.
TEST(SqpInnerBoundarySeam, AnEnginesExceptionOfTheCallersTypeIsConverted) {
    struct CallersError : std::runtime_error {
        using std::runtime_error::runtime_error;
    };
    struct Sink final : TraceSink {
        bool armed = false;
        int seen = 0;
        void on_ipqp_iter(const IpqpIterTraceEvent &) override {
            ++seen;
            if (armed) {
                throw CallersError("from the sink");
            }
        }
    };
    SqpOptions o = quiet();
    o.qp_mode = QpMode::kIpqp;
    const LineProblem model(0.0, 0.0);
    Sink sink;
    SqpSolver solver(o);
    solver.attach_trace(&sink);
    const auto run = [&](bool from_engine) {
        SeamReset::reset();
        if (from_engine) {
            Throw::place = InnerPlace::kInterior;
            Throw::after_the_call = true; // the engine ran and the sink was called
            Throw::throw_this = [] { throw CallersError("from the engine"); };
        }
        return solver.solve(problem_ref(model), model.start_point());
    };
    const SeamReset guard;
    const SqpResult converted = run(true);
    EXPECT_GE(sink.seen, 1);
    EXPECT_NE(converted.message.find("from the engine"), std::string::npos) << converted.message;
    sink.armed = true;
    EXPECT_THROW((void)run(false), CallersError);
    sink.armed = false;
    const SqpResult after = run(true);
    EXPECT_NE(after.message.find("from the engine"), std::string::npos) << after.message;
}

// WHAT PASSES, PASSES AT EVERY PLACE, through the same helper.
TEST(SqpInnerBoundarySeam, ABackendErrorAnAllocationFailureAndADumpErrorPassEverywhere) {
    for (const Arranged &s : setups()) {
        const auto check = [&](InnerPlace p, bool nested) {
            SCOPED_TRACE(::testing::Message() << s.name << ", place " << static_cast<int>(p));
            SqpResult partial;
            const auto throwing = [&](std::function<void()> what) {
                const std::unique_ptr<TwoVariableModel> model = s.model();
                partial = {};
                (void)solve(
                    s, *model,
                    [&] {
                        Throw::place = p;
                        Throw::in_restoration = nested;
                        Throw::throw_this = std::move(what);
                    },
                    nullptr, &partial);
            };
            const SeamReset guard;
            EXPECT_THROW(throwing([] { throw BackendError("backend"); }), BackendError);
            // The interrupted solve's result is finished: its exit, the exception's text, a point.
            EXPECT_EQ(partial.status, SolveStatus::kInterrupted);
            EXPECT_EQ(partial.stop_reason, StopReason::kException);
            EXPECT_NE(partial.message.find("backend"), std::string::npos) << partial.message;
            ASSERT_EQ(partial.x.size(), 2);
            EXPECT_TRUE(partial.x.allFinite());
            EXPECT_THROW(throwing([] { throw std::bad_alloc(); }), std::bad_alloc);
            EXPECT_THROW(throwing([] { throw QpDumpError("dump"); }), QpDumpError);
        };
        for (const InnerPlace p : s.reaches) {
            check(p, false);
        }
        for (const InnerPlace p : s.reaches_in_restoration) {
            check(p, true);
        }
    }
}

// ... BUT NOT THE REFUSAL OF A MATRIX FOR ITS NUMBERS, a BackendError too: at every place that a
// solve reaches it is a failed inner solve. (The place none reaches: test_inner_boundary.cpp.)
TEST(SqpInnerBoundarySeam, ARefusedMatrixIsAFailedInnerSolveEverywhere) {
    std::array<bool, kInnerPlaces> seen{};
    for (const Arranged &s : setups()) {
        const auto check = [&](InnerPlace p, bool nested) {
            SCOPED_TRACE(::testing::Message() << s.name << ", place " << static_cast<int>(p));
            const SeamReset guard;
            const std::unique_ptr<TwoVariableModel> model = s.model();
            SqpResult r;
            EXPECT_NO_THROW(r = solve(s, *model, [&] {
                                Throw::place = p;
                                Throw::in_restoration = nested;
                                Throw::throw_this = [] { throw NumericRefusal("a zero pivot"); };
                            }));
            EXPECT_EQ(Throw::thrown, 1);
            EXPECT_NE(r.message.find("ended in an exception"), std::string::npos) << r.message;
            EXPECT_NE(r.message.find("a zero pivot"), std::string::npos) << r.message;
            EXPECT_NE(r.status, SolveStatus::kInterrupted);
            EXPECT_NE(r.status, SolveStatus::kInfeasible);
            seen[static_cast<std::size_t>(p)] = true;
        };
        for (const InnerPlace p : s.reaches) {
            check(p, false);
        }
        for (const InnerPlace p : s.reaches_in_restoration) {
            check(p, true);
        }
    }
    for (int p = 0; p < kInnerPlaces; ++p) {
        const auto place = static_cast<InnerPlace>(p);
#if defined(HVEN_HAS_QP_KERNEL)
        const bool in_build = true;
#else
        const bool in_build = place != InnerPlace::kKernel && place != InnerPlace::kElasticKernel &&
                              place != InnerPlace::kCorrectionKernel;
#endif
        EXPECT_EQ(seen[static_cast<std::size_t>(p)],
                  in_build && place != InnerPlace::kFallbackAfterLadder)
            << p;
    }
}

// The same out of the walk's own factorization: the backend's code decides. The injector is
// faithful for the first factorization of a session. That is the walk's first one on the sparse
// arm; on the dense arm it is the platform's retake of a matrix that every dense attempt has read
// as singular.
TEST(SqpInnerBoundarySeam, TheBackendsCodeDecidesWhatAWalksFactorizationThrows) {
    using DenseFault = linear::detail::testing::DenseFactorizeFaultInjector;
    struct DenseReset {
        ~DenseReset() { DenseFault::active = false; }
    };
    const FactorReset factor_guard;
    const DenseReset dense_guard;
    const SeamReset guard;
    const LineProblem model(1.0, 0.5);
    const Vec x = model.start_point();
    QpProblem qp;
    qp.H = model.eval_hess(x, 1.0, Vec::Zero(1), Vec(0));
    qp.g = model.eval_grad(x);
    qp.Ae = model.eval_jac_e(x);
    qp.be = -model.eval_ce(x);
    qp.Ai = SpMatRM(0, 2);
    qp.bi = Vec(0);
    qp.lower = model.lower();
    qp.upper = model.upper();
#ifdef USE_ACCELERATE_SPARSE
    const std::vector<int> numbers = {-1, -2, linear::detail::kNonFiniteValues};
    const std::vector<int> failures = {-3, -4, linear::kDenseFallbackAnalyzeFailed, -99};
#else
    const std::vector<int> numbers = {-4, -7, linear::detail::kNonFiniteValues};
    const std::vector<int> failures = {-1, -2, -3, -5, -6, -8, linear::kDenseFallbackAnalyzeFailed,
                                       -99};
#endif
    for (const bool dense : {false, true}) {
        const auto run = [&](int code, bool refused) {
            SCOPED_TRACE(::testing::Message() << "dense " << dense << ", code " << code);
            QpEngine engine(QpOptions{}, 0,
                            dense ? linear::DensePolicy::kAuto : linear::DensePolicy::kNever,
                            QpExperimental{});
            InnerFailures f;
            const auto walk = [&] {
                return inner_walk(InnerPlace::kWalk, &f, engine, nullptr, qp,
                                  [&] { return engine.solve(qp); });
            };
            FactorizeFault::injected_backend_code = code;
            FactorizeFault::active = true;
            DenseFault::pass = 0;
            DenseFault::active = dense;
            std::string text;
            bool passed = false;
            try {
                EXPECT_EQ(walk().status, QpStatus::kNumericalError);
                text = f.first;
            } catch (const BackendError &e) {
                EXPECT_EQ(dynamic_cast<const NumericRefusal *>(&e), nullptr);
                text = e.what();
                passed = true;
            }
            EXPECT_EQ(DenseFault::pass < 0, dense) << "premise: the arm that was asked for";
            EXPECT_EQ(passed, !refused);
            EXPECT_EQ(f.count, refused ? 1 : 0);
            EXPECT_NE(text.find(code == linear::detail::kNonFiniteValues
                                    ? "the matrix has a NaN or an infinite entry"
                                    : "backend error " + std::to_string(code)),
                      std::string::npos)
                << text;
            // The engine is as good as new.
            FactorizeFault::active = false;
            DenseFault::active = false;
            EXPECT_EQ(walk().status, QpStatus::kOptimal);
        };
        for (const int code : numbers) {
            run(code, true);
        }
        for (const int code : failures) {
            run(code, false);
        }
    }
}

// A PHASE THAT IS LEFT BY AN EXCEPTION hands over the texts of what it converted before: the
// phase's correction is converted, and its next model evaluation throws.
TEST(SqpInnerBoundarySeam, AnInterruptedRestorationKeepsTheTextOfItsConversion) {
    const SeamReset guard;
    ValleyProblem model(0.0005);
    SqpOptions o = quiet();
    o.trust_region_initial = 8.0;
    o.advanced.second_order_correction = true;
    SqpSolver solver(o);
    Throw::place = InnerPlace::kCorrection;
    Throw::in_restoration = true;
    Throw::throw_this = [] { throw std::invalid_argument("an engine's refusal"); };
    struct CallersError : std::runtime_error {
        using std::runtime_error::runtime_error;
    };
    bool same_phase = false;
    model.on_evaluation = [&same_phase](test_support::Evaluation) {
        if (Throw::thrown > 0) {
            same_phase = Ladder::sub_driver_depth > 0;
            throw CallersError("the caller's own");
        }
    };
    EXPECT_THROW((void)solver.solve(problem_ref(model), model.start_point()), CallersError);
    ASSERT_TRUE(same_phase) << "premise: the evaluation is the phase's";
    const std::string message = solver.last_result().message;
    EXPECT_NE(message.find("the caller's own"), std::string::npos) << message;
    EXPECT_NE(message.find("1 inner solve ended in an exception"), std::string::npos) << message;
    EXPECT_NE(message.find("an engine's refusal"), std::string::npos) << message;
}

// THE TEXTS ARE ONE SOLVE'S.
TEST(SqpInnerBoundarySeam, TheNextSolveOnTheSameSolverHasNoTextOfTheLast) {
    const SeamReset guard;
    const LineProblem model(0.0, 0.0);
    SqpSolver solver(quiet());
    Throw::place = InnerPlace::kWalk;
    Throw::throw_this = [] { throw std::invalid_argument("an engine's refusal"); };
    const SqpResult first = solver.solve(problem_ref(model), model.start_point());
    EXPECT_NE(first.message.find("ended in an exception"), std::string::npos) << first.message;
    Throw::reset();
    const SqpResult second = solver.solve(problem_ref(model), model.start_point());
    EXPECT_EQ(second.status, SolveStatus::kOptimal);
    EXPECT_EQ(second.message.find("ended in an exception"), std::string::npos) << second.message;
}

#if defined(HVEN_HAS_QP_KERNEL)
// A CONVERTED KERNEL CALL HAS NO ANSWER, whatever the kernel had finished: the solve counts what it
// counts when the kernel had not begun.
TEST(SqpInnerBoundarySeam, AConvertedKernelCallCountsNoneOfItsWork) {
    const auto run = [](int calls_thrown, bool after) {
        const SeamReset guard;
        const CircleProblem model;
        SqpSolver solver(quiet());
        SqpSolverAccess::impl(solver).use_active_set_kernel(true);
        Throw::place = InnerPlace::kKernel;
        Throw::after_the_call = after;
        Throw::times = calls_thrown;
        Throw::throw_this = [] { throw std::invalid_argument("an engine's refusal"); };
        const SqpResult r = solver.solve(problem_ref(model), model.start_point());
        EXPECT_EQ(r.status, SolveStatus::kOptimal);
        return std::pair{r, SqpSolverAccess::impl(solver).kernel_counts()};
    };
    const auto undisturbed = run(0, false);
    ASSERT_GE(undisturbed.second.factorizations, 1) << "premise: the kernel's calls have work";
    const auto [before, before_counts] = run(-1, false);
    const auto [after, after_counts] = run(-1, true);
    EXPECT_GE(after_counts.asked, 1);
    EXPECT_EQ(after_counts.refused_other, after_counts.asked);
    EXPECT_EQ(after_counts.iterations, 0);
    EXPECT_EQ(after_counts.factorizations, 0);
    EXPECT_EQ(after.counters.qp_minor_iters, before.counters.qp_minor_iters);
    EXPECT_EQ(after.counters.factorizations, before.counters.factorizations);
    EXPECT_EQ(after.iterations, before.iterations);
}
#endif

// UNDER THE QUASI-NEWTON LIFT every engine call goes through the bridge, whose stored lifts are
// dropped with the engine's state.
TEST(SqpInnerBoundarySeam, UnderTheQuasiNewtonLift) {
    const struct {
        QpMode mode;
        std::vector<InnerPlace> places;
    } arms[] = {{QpMode::kWalk, {InnerPlace::kWalk}},
                {QpMode::kSsn, {InnerPlace::kSemismooth, InnerPlace::kFaceSemismooth}},
                {QpMode::kIpqp, {InnerPlace::kInterior, InnerPlace::kFaceInterior}}};
    for (const auto &arm : arms) {
        for (const InnerPlace p : arm.places) {
            for (const bool after : {false, true}) {
                SCOPED_TRACE(::testing::Message() << inner_place_name(p) << ", after " << after);
                Arranged s{"lift",  [] { return std::make_unique<LineProblem>(0.0, 0.0); },
                           quiet(), [] {},
                           {},      {}};
                s.options.qp_mode = arm.mode;
                s.options.hessian_mode = SqpHessianMode::kLbfgsDamped;
                s.options.advanced.max_lbfgs_full_memory_dimension = 0;
                const SeamReset guard;
                const std::unique_ptr<TwoVariableModel> model = s.model();
                SqpResult r;
                ASSERT_NO_THROW(r = solve(s, *model, [&] {
                                    Throw::place = p;
                                    Throw::after_the_call = after;
                                    Throw::skip = 1;
                                    Throw::throw_this = [] { throw std::logic_error("refusal"); };
                                }));
                ASSERT_EQ(Throw::thrown, 1);
                EXPECT_NE(r.message.find("refusal"), std::string::npos) << r.message;
                EXPECT_NE(r.status, SolveStatus::kInfeasible);
                if (r.status == SolveStatus::kOptimal) {
                    EXPECT_NEAR(r.x(0), 1.5, 1e-5);
                }
            }
        }
    }
}

#if defined(HVEN_HAS_QP_KERNEL)
// THE KERNEL AND THEN THE WALK BEHIND IT FAIL ON EVERY SUBPROBLEM: nothing is left to solve with,
// and the solve ends with a status that claims nothing. The kernel's exception comes from inside
// the adapter here, the walk's from its own place.
TEST(SqpInnerBoundarySeam, TheKernelAndTheWalkBehindItBothFail) {
    using KernelSeam = detail::testing::KernelQpAdapterSeam;
    Arranged s{"kernel and walk",
               [] { return std::make_unique<LineProblem>(0.0, 0.0); },
               quiet(),
               [] {},
               {},
               {}};
    s.kernel = true;
    s.options.advanced.qp_failure_step = false;
    const SeamReset guard;
    struct KernelReset {
        ~KernelReset() { KernelSeam::reset(); }
    } kernel_guard;
    const std::unique_ptr<TwoVariableModel> model = s.model();
    SqpResult r;
    ASSERT_NO_THROW(r = solve(s, *model, [&] {
                        KernelSeam::on_result = [](int, kernel::KernelResult &) {
                            throw std::runtime_error("the kernel's exception");
                        };
                        Ladder::corrupt_elastic_rungs = 1000;
                        Throw::place = InnerPlace::kWalk;
                        Throw::times = -1;
                        Throw::throw_this = [] { throw std::logic_error("the walk's exception"); };
                    }));
    EXPECT_GE(Throw::thrown, 1);
    EXPECT_GE(kernel_counts.asked, 1);
    EXPECT_EQ(kernel_counts.refused_other, kernel_counts.asked);
    expect_kernel_sum(kernel_counts);
    EXPECT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
    EXPECT_NE(r.message.find("the kernel's exception"), std::string::npos) << r.message;
}

// The labels of the last answer are not kept over a converted exception: the seed that starts the
// undisturbed kernel warm does not do so afterwards.
TEST(SqpInnerBoundarySeam, TheKernelStartsAnewAfterAnException) {
    QpProblem qp;
    qp.H = SpMatRM(2, 2);
    qp.H.insert(0, 0) = 1.0;
    qp.H.insert(1, 1) = 1.0;
    qp.H.makeCompressed();
    qp.g = Vec::Constant(2, -1.0);
    qp.Ae = SpMatRM(0, 2);
    qp.be = Vec(0);
    qp.Ai = SpMatRM(1, 2);
    qp.Ai.insert(0, 0) = 1.0;
    qp.Ai.insert(0, 1) = 1.0;
    qp.Ai.makeCompressed();
    qp.bi = Vec::Ones(1);
    qp.lower = Vec::Constant(2, -10.0);
    qp.upper = Vec::Constant(2, 10.0);
    for (const bool throws : {false, true}) {
        SCOPED_TRACE(throws);
        KernelQpAdapter kernel(QpOptions{});
        InnerFailures failures;
        const auto ask = [&](const QpSolution *seed) {
            return inner_kernel(InnerPlace::kKernel, &failures, kernel,
                                [&] { return kernel.solve({.qp = qp, .seed = seed}); });
        };
        const KernelQpAnswer first = ask(nullptr);
        ASSERT_TRUE(first.usable());
        if (throws) {
            const KernelQpAnswer refused =
                inner_kernel(InnerPlace::kKernel, &failures, kernel, []() -> KernelQpAnswer {
                    throw std::runtime_error("an engine's refusal");
                });
            EXPECT_FALSE(refused.usable());
            EXPECT_EQ(refused.solution.status, QpStatus::kNumericalError);
        }
        ASSERT_TRUE(ask(&first.solution).usable());
        EXPECT_EQ(failures.count, throws ? 1 : 0);
        EXPECT_EQ(kernel.counters().warm, throws ? 0 : 1);
        EXPECT_EQ(kernel.counters().seeded, throws ? 1 : 0);
    }
}
#endif // HVEN_HAS_QP_KERNEL

} // namespace hven
