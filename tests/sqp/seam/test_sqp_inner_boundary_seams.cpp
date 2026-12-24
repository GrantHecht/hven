// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_sqp_inner_boundary_seams.cpp -- an exception thrown from inside EACH of the eighteen calls
// the SQP driver makes into a QP engine or the equality basis (detail/sqp/inner_boundary.h), in
// the main solve and in a restoration sub-solve, before the engine starts and after it has
// finished, once and at every call. Compiled only into hven_sqp_seam_tests: no small problem makes
// a sound engine throw at a chosen place (docs/testing.md).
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
#include <hven/detail/model/problem_access.h>
#include <hven/detail/qp/qp_dump_writer.h>
#include <hven/detail/sqp/inner_boundary.h>
#include <hven/detail/sqp/kernel_qp_adapter.h>
#include <hven/detail/sqp/kernel_qp_adapter_seam.h>
#include <hven/detail/sqp/ladder_testing.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/sqp/sqp_solver_types.h>
#include <hven/trace/trace.h>

#include "sqp/support/two_variable_models.h"

using namespace hven::detail;

namespace hven {
namespace {

using Ladder = detail::testing::SqpLadderSeam;
using Throw = detail::testing::InnerThrowSeam;
using test_support::CircleProblem;
using test_support::LineProblem;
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
    // The problem's optimal value, given where the undisturbed solve does not end there.
    std::optional<double> optimum;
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
        Arranged s{"warm start", line, quiet(), none, {InnerPlace::kBasisWarmProbe}, {}};
        s.warm = true;
        out.push_back(s);
    }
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
#endif
    // The restoration sub-solve always runs the walk, without an equality basis: four places.
    {
        SqpOptions o = quiet();
        o.trust_region_initial = 8.0;
        out.push_back({"restoration", valley, o, none, {}, {InnerPlace::kWalk}});
        o.advanced.second_order_correction = true;
        Arranged correction{"restoration, correction", flat_valley, o, none, {},
                            {InnerPlace::kCorrection}};
        correction.optimum = ValleyProblem::kOptimum;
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
    return out;
}

// The kernel's calls of the last solve(): each has one end, a converted one included.
MainKernelCounts kernel_counts;
void expect_kernel_sum() {
    const MainKernelCounts &k = kernel_counts;
    EXPECT_EQ(k.asked, k.optimal + k.inexact + k.infeasible + k.refused_stopped + k.refused_limit +
                           k.refused_unproved + k.refused_uncertified + k.refused_basis +
                           k.refused_inexact + k.refused_worse_than_zero + k.refused_other);
}

SqpResult solve(const Arranged &s, TwoVariableModel &model, const std::function<void()> &arm,
                TraceSink *sink = nullptr) {
    SqpSolver solver(s.options);
    if (s.kernel) {
        SqpSolverAccess::impl(solver).use_active_set_kernel(true);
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
    SqpResult r = s.warm
                      ? solver.solve(problem_ref(model), model.start_point(), first.sqp_warm_start)
                      : solver.solve(problem_ref(model), model.start_point());
    kernel_counts = SqpSolverAccess::impl(solver).kernel_counts();
    return r;
}

int calls(InnerPlace p, bool nested) {
    return (nested ? Throw::restoration_calls : Throw::calls)[static_cast<std::size_t>(p)];
}

struct Outcome {
    int runs = 0;
    std::map<std::string, int> ended;
};

void inject(const Arranged &s, InnerPlace place, bool nested, double f_star, Outcome &out) {
    for (const bool after : {false, true}) {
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
                expect_kernel_sum();
                EXPECT_EQ(kernel_counts.refused_other,
                          place == InnerPlace::kKernel ? Throw::thrown : 0);
                if (r.status == SolveStatus::kOptimal || r.status == SolveStatus::kAcceptable) {
                    EXPECT_NEAR(r.f, f_star, 1e-5 * std::max(1.0, std::abs(f_star))) << r.message;
                    EXPECT_LE(std::abs(model->eval_ce(r.x)(0)), 1e-6) << r.message;
                }
            }
        }
    }
}

} // namespace

TEST(SqpInnerBoundarySeam, AnExceptionAtEveryPlaceIsAFailedInnerSolve) {
    std::array<bool, 18> main_seen{};
    std::array<bool, 18> nested_seen{};
    Outcome out;
    for (const Arranged &s : setups()) {
        SCOPED_TRACE(s.name);
        const std::unique_ptr<TwoVariableModel> model = s.model();
        const SqpResult healthy = solve(s, *model, [] {});
        const auto main_calls = Throw::calls;
        const auto nested_calls = Throw::restoration_calls;
        ASSERT_EQ(healthy.status == SolveStatus::kOptimal, !s.optimum) << healthy.message;
        const double f_star = s.optimum.value_or(healthy.f);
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
    for (int p = 0; p < 18; ++p) {
        const auto place = static_cast<InnerPlace>(p);
#if defined(HVEN_HAS_QP_KERNEL)
        const bool in_build = true;
#else
        const bool in_build = place != InnerPlace::kKernel;
#endif
        // kFallbackAfterLadder is reached by the direct call in the next test, not by a solve here.
        EXPECT_EQ(main_seen[static_cast<std::size_t>(p)],
                  in_build && place != InnerPlace::kFallbackAfterLadder)
            << p;
        const bool nested = place == InnerPlace::kWalk || place == InnerPlace::kCapRetry ||
                            place == InnerPlace::kElasticWalk || place == InnerPlace::kCorrection;
        EXPECT_EQ(nested_seen[static_cast<std::size_t>(p)], nested) << p;
    }
    std::string ended;
    for (const auto &[status, n] : out.ended) {
        ended += " " + status + " " + std::to_string(n);
    }
    RecordProperty("runs", out.runs);
    RecordProperty("ended", ended);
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
            const auto throwing = [&](std::function<void()> what) {
                const std::unique_ptr<TwoVariableModel> model = s.model();
                (void)solve(s, *model, [&] {
                    Throw::place = p;
                    Throw::in_restoration = nested;
                    Throw::throw_this = std::move(what);
                });
            };
            const SeamReset guard;
            EXPECT_THROW(throwing([] { throw BackendError("backend"); }), BackendError);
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
    expect_kernel_sum();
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
            return inner_kernel(&failures, kernel,
                                [&] { return kernel.solve({.qp = qp, .seed = seed}); });
        };
        const KernelQpAnswer first = ask(nullptr);
        ASSERT_TRUE(first.usable());
        if (throws) {
            const KernelQpAnswer refused = inner_kernel(&failures, kernel, []() -> KernelQpAnswer {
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
