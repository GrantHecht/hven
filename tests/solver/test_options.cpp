// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// M6 W5 T8.3: options as values on both engines.
//
// What this file pins:
//   * validate(const IpmOptions &) refuses everything
//     IpmSolver::Settings::validate() refused -- one representative
//     per refusal class, enumerated from the old body.
//   * set_options() is TRANSACTIONAL on the interior-point engine: a rejected
//     replacement leaves the previous value in force and the solver usable.
//   * set_options() during a solve throws std::logic_error, leaves options()
//     unchanged, and clears the guard so a later solve still works.
//   * ipm_preset() returns a FULL validated value; an unknown name is refused.
//   * The ONE rule for the twelve ATTACH-ONLY fields, which are read once when
//     the program is attached: changing one on an attached solver is refused by
//     name rather than silently ignored -- one representative per type class --
//     and the executable release/replace/re-attach sequence that changes one
//     anyway.
//   * Neither solver object is copyable or movable (static_asserts), and both
//     options values are nothrow-move-assignable, which is what lets
//     SqpSolver::set_options() commit the options after the engine swap.
//   * The in-flight guard clears on an UNWIND as well as on a return, on both
//     engines, and an option replacement does not restart the SQP ledger's QP
//     label sequence.
//
// The SQP half of the same surface is pinned below it, and the hot-handle
// fingerprint lives in tests/warmstart/test_warm_start.cpp beside the kHot chain it
// belongs to.

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/ledger.h>
#include <hven/detail/ipm/ipm_solver_presets.h>
#include <hven/detail/model/fixed_variable_treatment.h>
#include <hven/detail/model/nlp_adapter.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/qp/ssn/ssn_engine.h>
#include <hven/detail/qp/walk/walk_engine.h>
#include <hven/detail/sqp/globalization/funnel.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/ipm/ipm_solver_types.h>
#include <hven/qp/qp_types.h>
#include <hven/solver/common_options.h>
#include <hven/sqp/sqp_solver.h>
#include <hven/sqp/sqp_solver_types.h>

#include "model/support/hs071_problem.h"
#include "model/support/hs_problems.h"

using namespace hven::detail;

namespace {

using hven::CommonOptions;
using hven::IpmAcceptanceMode;
using hven::IpmBarrierGovernorMode;
using hven::IpmFixedVariableTreatment;
using hven::IpmOptions;
using hven::IpmSolver;

constexpr double kInf = std::numeric_limits<double>::infinity();

// The canonical HS071 lives in support/hs071_problem.h, shared with this
// directory's other live-solve suite.
using hven_model_tests::hs071_start;
using hven_model_tests::Hs071Problem;

// Silent, and otherwise default.
IpmOptions quiet() {
    IpmOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    return o;
}

// A value validate() rejects, whichever field the caller is not looking at.
void expect_refused(const IpmOptions &o, const char *field) {
    try {
        hven::validate(o);
        FAIL() << "validate() accepted an options value it must refuse (" << field << ")";
    } catch (const std::invalid_argument &e) {
        EXPECT_NE(std::string(e.what()).find(field), std::string::npos)
            << "the refusal names the wrong field: " << e.what();
    }
}

} // namespace

// ---------------------------------------------------------------------------
// THE SOLVERS ARE MOVABLE HANDLES, NOT COPYABLE
// ---------------------------------------------------------------------------
//
// Both solvers are handles over a heap-allocated private implementation: they
// are movable (the implementation keeps its address, so the cross-references
// inside it survive a move) and not copyable. A moved-from solver may only be
// destroyed or assigned to; tests/solver/test_solver_move.cpp pins the
// behaviour of a move, not just its traits.
//
// These are static_asserts rather than a TEST body deliberately: what is being
// pinned is a compile-time property, and a regression must fail the BUILD.
static_assert(!std::is_copy_constructible_v<hven::SqpSolver>,
              "SqpSolver must not be copy-constructible");
static_assert(!std::is_copy_assignable_v<hven::SqpSolver>, "SqpSolver must not be copy-assignable");
static_assert(std::is_nothrow_move_constructible_v<hven::SqpSolver>,
              "SqpSolver must be nothrow move-constructible");
static_assert(std::is_nothrow_move_assignable_v<hven::SqpSolver>,
              "SqpSolver must be nothrow move-assignable");

static_assert(!std::is_copy_constructible_v<IpmSolver>, "IpmSolver must not be copy-constructible");
static_assert(!std::is_copy_assignable_v<IpmSolver>, "IpmSolver must not be copy-assignable");
static_assert(std::is_nothrow_move_constructible_v<IpmSolver>,
              "IpmSolver must be nothrow move-constructible");
static_assert(std::is_nothrow_move_assignable_v<IpmSolver>,
              "IpmSolver must be nothrow move-assignable");

// The OPTIONS VALUES, by contrast, must move -- and SqpSolver::set_options()
// relies on more than that: it assigns `opts_ = std::move(o)` AFTER the engine
// swap has already committed, so a throwing move assignment there would leave
// the new engine standing beside the old options. This assert is what makes
// that argument checkable: add a field whose move assignment can throw and the
// build fails here, pointing at src/sqp/sqp_solver.cpp's set_options().
static_assert(std::is_nothrow_move_assignable_v<hven::SqpOptions>,
              "SqpSolver::set_options() commits the options after the engine swap on the "
              "strength of this");
static_assert(std::is_nothrow_move_assignable_v<IpmOptions>,
              "IpmSolver::set_options() assigns the value last, after every check");

// ---------------------------------------------------------------------------
// validate(const IpmOptions &): one representative per refusal class of the old
// Settings::validate() body, in that body's own order.
// ---------------------------------------------------------------------------

TEST(Options, IpmValidateRefusesWhatSettingsValidateRefused) {
    {
        // pos_int
        IpmOptions o;
        o.common.max_iterations = 0;
        expect_refused(o, "common.max_iterations");
    }
    {
        // the non-negative family (max_refac / max_ls_iters / max_soc /
        // ls_extended_iters / max_feas_rest share one condition and message)
        IpmOptions o;
        o.advanced.max_restoration_entries = -1;
        expect_refused(o, "advanced.max_restoration_entries");
    }
    {
        // combination guard 1: funnel/filter above an adaptive-only governor
        IpmOptions o;
        o.advanced.acceptance_mode = IpmAcceptanceMode::kFunnel;
        o.advanced.barrier_governor_mode = IpmBarrierGovernorMode::kClassicAdaptive;
        o.advanced.never_monotone = false;
        expect_refused(o, "advanced.acceptance_mode");
    }
    {
        // combination guard 2: never_monotone against the monitored governor
        IpmOptions o;
        o.advanced.never_monotone = true;
        o.advanced.barrier_governor_mode = IpmBarrierGovernorMode::kMonitored;
        expect_refused(o, "advanced.never_monotone");
    }
    {
        // pos_finite
        IpmOptions o;
        o.common.optimality_tol = std::numeric_limits<double>::quiet_NaN();
        expect_refused(o, "common.optimality_tol");
    }
    {
        // cross-field: convergence tol above its acceptable tol
        IpmOptions o;
        o.termination.acceptable_equality_tol = o.common.feasibility_tol / 10.0;
        expect_refused(o, "termination.acceptable_equality_tol");
    }
    {
        // cross-field: acceptable tol above its divergence tol
        IpmOptions o;
        o.termination.divergence_stationarity_tol =
            o.termination.acceptable_stationarity_tol / 10.0;
        expect_refused(o, "termination.acceptable_stationarity_tol");
    }
    {
        // barrier ordering: min_mu above max_mu
        IpmOptions o;
        o.barrier_min = 10.0 * o.barrier_max;
        expect_refused(o, "barrier_min");
    }
    {
        // barrier ordering: init_mu outside [min_mu, max_mu]
        IpmOptions o;
        o.barrier_initial = 10.0 * o.barrier_max;
        expect_refused(o, "barrier_initial");
    }
    {
        // in_open_unit
        IpmOptions o;
        o.fraction_to_boundary = 1.0;
        expect_refused(o, "fraction_to_boundary");
    }
    {
        // greater_than
        IpmOptions o;
        o.advanced.backtrack_divisor = 1.0;
        expect_refused(o, "advanced.backtrack_divisor");
    }
    {
        // in_open_interval
        IpmOptions o;
        o.bound_interval_push = 0.5;
        expect_refused(o, "bound_interval_push");
    }
    {
        // in_closed_interval
        IpmOptions o;
        o.bound_relax_factor = 2.0 * hven::detail::kMaxBoundRelaxFactor;
        expect_refused(o, "bound_relax_factor");
    }
    {
        // check_fixed_variable_treatment (a closed-set enum still reaches the
        // struct as a plain field)
        IpmOptions o;
        o.fixed_variable_treatment = static_cast<IpmFixedVariableTreatment>(42);
        expect_refused(o, "fixed_variable_treatment");
    }
    {
        // the QP integer family: non-negative
        IpmOptions o;
        o.linear.max_refinement_steps = -1;
        expect_refused(o, "linear.max_refinement_steps");
    }
    {
        // objective scale
        IpmOptions o;
        o.objective_scale = -1.0;
        expect_refused(o, "objective_scale");
    }
    {
        // the two fields that MOVED into CommonOptions keep the conditions
        // qp_threads_ and print_level_ faced.
        IpmOptions o;
        o.common.threads = 0;
        expect_refused(o, "common.threads");
    }
    {
        IpmOptions o;
        o.common.verbosity = static_cast<hven::Verbosity>(7);
        expect_refused(o, "common.verbosity");
    }
    // And the shipped default is accepted.
    EXPECT_NO_THROW(hven::validate(IpmOptions{}));
}

// The defaults each engine's `common` carries. Silent on BOTH engines (owner
// decision 4); the iteration cap and thread count are each engine's own.
// M8 AP-5 G7 (E4): one worker preset name for both engines -- one backend thread and
// silent output, every other field carried through.
TEST(Options, WorkerOptionsPreparesEitherEngineTheSameWay) {
    hven::IpmOptions ipm;
    ipm.common.threads = 7;
    ipm.common.verbosity = hven::Verbosity::kIterations;
    ipm.common.max_iterations = 123;
    const hven::IpmOptions iw = hven::worker_options(ipm);
    EXPECT_EQ(iw.common.threads, 1);
    EXPECT_EQ(iw.common.verbosity, hven::Verbosity::kSilent);
    EXPECT_EQ(iw.common.max_iterations, 123);

    hven::SqpOptions sqp;
    sqp.common.threads = 7;
    sqp.common.verbosity = hven::Verbosity::kIterations;
    sqp.common.max_iterations = 123;
    sqp.qp_mode = hven::QpMode::kSsn;
    const hven::SqpOptions sw = hven::worker_options(sqp);
    EXPECT_EQ(sw.common.threads, 1);
    EXPECT_EQ(sw.common.verbosity, hven::Verbosity::kSilent);
    EXPECT_EQ(sw.common.max_iterations, 123);
    EXPECT_EQ(sw.qp_mode, hven::QpMode::kSsn);
    EXPECT_NO_THROW(hven::validate(sw));
}

TEST(Options, CommonDefaultsAreEachEnginesOwn) {
    using hven::Verbosity;
    EXPECT_EQ(CommonOptions{}.threads, 0);
    EXPECT_EQ(CommonOptions{}.verbosity, Verbosity::kSilent);
    EXPECT_EQ(CommonOptions{}.max_iterations, 100);
    EXPECT_EQ(CommonOptions{}.optimality_tol, 1e-6);
    EXPECT_EQ(CommonOptions{}.feasibility_tol, 1e-6);
    EXPECT_FALSE(CommonOptions{}.max_factorizations.has_value());
    EXPECT_FALSE(CommonOptions{}.time_limit_seconds.has_value());
    EXPECT_EQ(CommonOptions{}.infinite_bound, 1e20);
    EXPECT_EQ(CommonOptions{}.start_level, hven::StartLevel::kWarm);

    EXPECT_EQ(IpmOptions{}.common.threads, HVEN_DEFAULT_IPM_THREADS);
    EXPECT_EQ(IpmOptions{}.common.verbosity, Verbosity::kSilent);
    EXPECT_EQ(IpmOptions{}.common.max_iterations, 1000);
    EXPECT_EQ(IpmOptions{}.common.start_level, hven::StartLevel::kWarm);
}

// ---------------------------------------------------------------------------
// set_options() on the interior-point engine
// ---------------------------------------------------------------------------

TEST(Options, IpmSetOptionsIsTransactional) {
    IpmSolver solver(quiet());
    const int good_iters = 123;
    {
        IpmOptions o = solver.options();
        o.common.max_iterations = good_iters;
        solver.set_options(std::move(o));
    }
    ASSERT_EQ(solver.options().common.max_iterations, good_iters);

    IpmOptions bad = solver.options();
    bad.common.max_iterations = 0;
    bad.common.optimality_tol = 1.0e-9;
    EXPECT_THROW(solver.set_options(bad), std::invalid_argument);

    // Neither field moved: the value is taken whole or not at all.
    EXPECT_EQ(solver.options().common.max_iterations, good_iters);
    EXPECT_EQ(solver.options().common.optimality_tol, IpmOptions{}.common.optimality_tol);
}

// EVERY FIELD IS ACCEPTED, and the transcription-time twelve are not silently
// inert (M6 W5 T8.4).
//
// T8.3's rule was a REFUSAL: twelve fields were read exactly once, inside
// set_qp_params(), which ran from set_nlp(), so changing one on an attached
// solver would have been silently inert until the next attach. There is no
// attachment now -- the program is an argument of solve() and set_qp_params()
// runs from the solve that transcribes -- so the refusal has nothing to refuse
// against and is gone. What replaced it is a staleness mark: the change is
// taken, and the analysis laid under the old value stops counting as this
// program's.
TEST(Options, IpmEveryBackendFieldIsAcceptedAndTakesEffectAtTheNextSolve) {
    // M6 W5 T8.9: the program is transcribed once, here, and handed to every
    // solve below as an argument -- the wrapper's lazy transcribe() is gone.
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    ASSERT_NE(program, nullptr);
    IpmSolver solver;
    {
        IpmOptions o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        // The fields are the sparse backend's, conditional_reproducibility among them,
        // which requires kNever: the sparse arm on purpose (M8 DN-3 flip).
        o.linear.dense_policy = hven::linear::DensePolicy::kNever;
        solver.set_options(std::move(o));
    }
    hven::IpmResult result = solver.solve(hven::detail::problem_ref(*program), hs071_start());
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);

    // Each edit is applied to the value in force, attempted alone, ACCEPTED,
    // and required to invalidate the analysis. qp_matching is left out and
    // pinned on its own below, with the live re-transcription.
    // WRITTEN, CHECKED, AND PUT BACK. The change is asserted accepted and
    // asserted to have invalidated the analysis; then the previous value is
    // restored and a solve re-establishes the precondition for the next field.
    //
    // The restore is not tidiness: a value the backend refuses at transcription
    // would make every later step of this test throw out of set_qp_params()
    // instead of testing what it is for.
    const auto accepts = [&](const char *field, auto edit) {
        ASSERT_TRUE(solver.kkt_pattern_is_analyzed(hven::detail::problem_ref(*program)))
            << "precondition for " << field;
        const IpmOptions before = solver.options();
        IpmOptions changed = before;
        edit(changed);
        EXPECT_NO_THROW(solver.set_options(changed)) << field;
        EXPECT_FALSE(solver.kkt_pattern_is_analyzed(hven::detail::problem_ref(*program)))
            << "a transcription-time change must not leave the old analysis standing: " << field;
        solver.set_options(before);
        result = solver.solve(hven::detail::problem_ref(*program), hs071_start());
        ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);
    };

    accepts("qp_ref_steps", [](IpmOptions &o) { o.linear.max_refinement_steps = 1; }); // int
    accepts("qp_ord", [](IpmOptions &o) {                                              // enum
        o.linear.ordering = hven::IpmOrdering::kMinimumDegree;
    });
    accepts("cnr_mode",
            [](IpmOptions &o) { o.linear.conditional_reproducibility = true; }); // the CNR flag
#ifdef USE_ACCELERATE_SPARSE
    // UNOBSERVED on this box: this is declared and read only on an
    // Accelerate build, and nothing here has run on Mac hardware.
    accepts("accel_zero_tolerance", [](IpmOptions &o) { o.linear.accelerate_zero_tol = 1e-12; });
#endif

    // A value the backend does accept, left in force and carried through a live
    // re-transcription -- so this test shows the whole route, not only the
    // staleness mark. qp_matching is inert on BOTH backends at the value
    // written (MKL reads it as `weighted_matching = qp_matching != 0`,
    // Accelerate does not read it at all), so the re-transcription cannot throw
    // out of set_qp_params() on either.
    {
        const hven::Index analyses_before = result.kkt_analyses_total;
        IpmOptions changed = solver.options();
        changed.linear.weighted_matching = changed.linear.weighted_matching != 0 ? 0 : 1;
        EXPECT_NO_THROW(solver.set_options(changed));
        EXPECT_FALSE(solver.kkt_pattern_is_analyzed(hven::detail::problem_ref(*program)));
        result = solver.solve(hven::detail::problem_ref(*program), hs071_start());
        ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);
        EXPECT_EQ(result.kkt_analyses_total, analyses_before + 1);
        EXPECT_EQ(result.counters.symbolic_analyses, 1);
        EXPECT_EQ(solver.options().linear.weighted_matching, changed.linear.weighted_matching);
        EXPECT_TRUE(solver.kkt_pattern_is_analyzed(hven::detail::problem_ref(*program)));
    }

    // THE COUNTER-EXAMPLE, unchanged: a PER-SOLVE field is accepted too and
    // does NOT invalidate the analysis -- fixed_variable_treatment excepted,
    // which changes the problem's dimensions and is part of the identity token.
    IpmOptions ok = solver.options();
    ok.common.max_iterations = 77;
    EXPECT_NO_THROW(solver.set_options(std::move(ok)));
    EXPECT_EQ(solver.options().common.max_iterations, 77);
    EXPECT_TRUE(solver.kkt_pattern_is_analyzed(hven::detail::problem_ref(*program)))
        << "a per-solve field does not touch the analysis";

    IpmOptions treatment = solver.options();
    treatment.fixed_variable_treatment = IpmFixedVariableTreatment::kMakeConstraint;
    EXPECT_NO_THROW(solver.set_options(std::move(treatment)));
    EXPECT_FALSE(solver.kkt_pattern_is_analyzed(hven::detail::problem_ref(*program)))
        << "the treatment is part of the identity token: a change re-analyses";
}

// The T8.3 pin this replaced -- Options.IpmAnAttachOnlyFieldChangesThroughRelease
// ReplaceReattach, which executed the release() -> set_options() -> set_nlp()
// recovery sequence the refusal pointed at -- is GONE with the three methods it
// used. There is no attachment to release and no re-attach to make, and the
// case it covered (a transcription-time field changed on a solver that had
// already transcribed) is the qp_matching leg of the test above, which now ends
// in a live re-transcription rather than in a recovery dance.

// A replacement from inside the solve is a logic_error, the options do not
// move, and the guard clears on the unwind so the next solve still runs.
TEST(Options, IpmSetOptionsDuringASolveThrowsLogicError) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    IpmSolver solver;
    {
        IpmOptions o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    const IpmOptions before = solver.options();

    int attempts = 0;
    bool saw_logic_error = false;
    IpmSolver *engine = &solver;
    // M6 W5 T8.6: the shared iteration callback, in place of the late callback
    // this test used to arm. Same assertions, same solve.
    engine->set_iteration_callback([&](const hven::IterationEvent &) {
        ++attempts;
        IpmOptions o = engine->options();
        o.common.max_iterations = 3;
        try {
            engine->set_options(std::move(o));
        } catch (const std::logic_error &) {
            saw_logic_error = true;
        }
        return hven::CallbackAction::kContinue;
    });

    ASSERT_EQ(solver.solve(hven::detail::problem_ref(*program), hs071_start()).status,
              hven::SolveStatus::kOptimal);
    ASSERT_GT(attempts, 0);
    EXPECT_TRUE(saw_logic_error);
    EXPECT_EQ(solver.options().common.max_iterations, before.common.max_iterations);

    // The guard cleared on the way out: a replacement between calls works, and
    // so does the next solve.
    IpmOptions after = solver.options();
    after.common.max_iterations = 400;
    EXPECT_NO_THROW(solver.set_options(std::move(after)));
    EXPECT_EQ(solver.options().common.max_iterations, 400);
    engine->clear_iteration_callback();
    EXPECT_EQ(solver.solve(hven::detail::problem_ref(*program), hs071_start()).status,
              hven::SolveStatus::kOptimal);
}

// THE SAME GUARD, CLEARED ON AN UNWIND RATHER THAN A RETURN (fix round 1). The
// test above catches its logic_error INSIDE the hook, so the solve returns
// normally and the guard's destructor runs on an ordinary exit. This one lets
// the exception LEAVE the solve, which is the path the RAII guard exists for:
// run_phase_sequence() unwinds, SolveInFlightGuard's destructor clears the
// flag, and the solver is usable again.
TEST(Options, IpmTheInFlightGuardClearsWhenAnExceptionLeavesTheSolve) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    IpmSolver solver;
    {
        IpmOptions o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    IpmSolver *engine = &solver;
    engine->set_iteration_callback([](const hven::IterationEvent &) -> hven::CallbackAction {
        throw std::logic_error("a hook that leaves the solve by throwing");
    });
    EXPECT_THROW(solver.solve(hven::detail::problem_ref(*program), hs071_start()),
                 std::logic_error);
    engine->clear_iteration_callback();

    // The guard did not survive the unwind: a replacement is accepted and the
    // next solve runs.
    IpmOptions after = engine->options();
    after.common.max_iterations = 400;
    EXPECT_NO_THROW(engine->set_options(std::move(after)));
    EXPECT_EQ(engine->options().common.max_iterations, 400);
    EXPECT_EQ(solver.solve(hven::detail::problem_ref(*program), hs071_start()).status,
              hven::SolveStatus::kOptimal);
}

// ---------------------------------------------------------------------------
// Presets
// ---------------------------------------------------------------------------

TEST(Options, PresetsReturnFullValues) {
    // Every shipped preset name produces a value validate() accepts, and the
    // value is FULL -- every field outside the preset's nine is the default.
    for (const auto &entry : hven::detail::kInteriorPointSolverPresets) {
        const IpmOptions o = hven::ipm_preset(entry.name_);
        EXPECT_NO_THROW(hven::validate(o)) << "preset " << entry.name_;
        EXPECT_EQ(o.advanced.acceptance_mode, entry.fields_.acceptance_mode_) << entry.name_;
        EXPECT_EQ(o.advanced.merit_penalty_rule, entry.fields_.merit_penalty_rule_) << entry.name_;
        EXPECT_EQ(o.advanced.barrier_governor_mode, entry.fields_.barrier_governor_) << entry.name_;
        EXPECT_EQ(o.advanced.never_monotone, entry.fields_.never_monotone_) << entry.name_;
        EXPECT_EQ(o.advanced.restoration_mode, entry.fields_.restoration_mode_) << entry.name_;
        EXPECT_EQ(o.advanced.inertia_mode, entry.fields_.inertia_mode_) << entry.name_;
        EXPECT_EQ(o.advanced.max_second_order_corrections, entry.fields_.max_soc_) << entry.name_;
        EXPECT_EQ(o.advanced.max_extended_backtracks, entry.fields_.ls_extended_iters_)
            << entry.name_;
        EXPECT_EQ(o.advanced.watchdog, entry.fields_.watchdog_) << entry.name_;
        // Outside the nine, a default value.
        EXPECT_EQ(o.common.max_iterations, IpmOptions{}.common.max_iterations) << entry.name_;
        EXPECT_EQ(o.common.verbosity, IpmOptions{}.common.verbosity) << entry.name_;
    }
}

TEST(Options, AnUnknownIpmPresetIsRefusedAndListsTheValidNames) {
    try {
        hven::ipm_preset("no-such-preset");
        FAIL() << "an unknown preset name must be refused";
    } catch (const std::invalid_argument &e) {
        const std::string what(e.what());
        EXPECT_NE(what.find("no-such-preset"), std::string::npos);
        EXPECT_NE(what.find(hven::detail::kInteriorPointSolverPresets[0].name_), std::string::npos);
    }
}

// ---------------------------------------------------------------------------
// The SQP engine's half of the same surface
// ---------------------------------------------------------------------------

namespace {

using hven::SqpOptions;
using hven::SqpSolver;

// Whatever the driver reads at construction, at the SQP engine's own defaults.
SqpOptions sqp_default() { return SqpOptions{}; }

} // namespace

// The SQP engine's `common` defaults are the struct's own: 0 threads (leave the
// backend alone), silent, 100 iterations, kWarm.
TEST(Options, SqpCommonDefaultsAreTheStructsOwn) {
    const SqpOptions o;
    EXPECT_EQ(o.common.threads, 0);
    EXPECT_EQ(o.common.verbosity, hven::Verbosity::kSilent);
    EXPECT_EQ(o.common.max_iterations, 100);
    EXPECT_EQ(o.common.start_level, hven::StartLevel::kWarm);
}

TEST(Options, SqpValidateRefusesTheCommonFieldsAndWhatItAlwaysRefused) {
    {
        SqpOptions o;
        o.common.max_iterations = -1;
        // The pre-T8.3 spelling was a one-line forwarder onto this same body;
        // T8.10 removed it, so there is one name and one call to make.
        EXPECT_THROW(hven::validate(o), std::invalid_argument);
    }
    {
        SqpOptions o;
        o.common.threads = -1;
        try {
            hven::validate(o);
            FAIL() << "a negative thread count must be refused";
        } catch (const std::invalid_argument &e) {
            EXPECT_NE(std::string(e.what()).find("common.threads"), std::string::npos);
        }
    }
    {
        SqpOptions o;
        o.common.verbosity = static_cast<hven::Verbosity>(-1);
        try {
            hven::validate(o);
            FAIL() << "an out-of-range verbosity must be refused";
        } catch (const std::invalid_argument &e) {
            EXPECT_NE(std::string(e.what()).find("common.verbosity"), std::string::npos);
        }
    }
    EXPECT_NO_THROW(hven::validate(SqpOptions{}));
}

TEST(Options, SqpPresetsReturnFullValues) {
    const SqpOptions d = hven::sqp_preset("default");
    EXPECT_NO_THROW(hven::validate(d));
    EXPECT_EQ(d.common.max_iterations, SqpOptions{}.common.max_iterations);
    EXPECT_EQ(d.common.optimality_tol, SqpOptions{}.common.optimality_tol);
    EXPECT_EQ(d.common.verbosity, SqpOptions{}.common.verbosity);
    try {
        hven::sqp_preset("no-such-preset");
        FAIL() << "an unknown preset name must be refused";
    } catch (const std::invalid_argument &e) {
        const std::string what(e.what());
        EXPECT_NE(what.find("no-such-preset"), std::string::npos);
        EXPECT_NE(what.find("default"), std::string::npos);
    }
}

TEST(Options, SqpSetOptionsIsTransactional) {
    SqpSolver d(sqp_default());
    {
        SqpOptions o = d.options();
        o.common.max_iterations = 42;
        d.set_options(std::move(o));
    }
    ASSERT_EQ(d.options().common.max_iterations, 42);

    SqpOptions bad = d.options();
    bad.common.max_iterations = -1;
    bad.common.optimality_tol = 1.0e-9;
    EXPECT_THROW(d.set_options(bad), std::invalid_argument);
    EXPECT_EQ(d.options().common.max_iterations, 42);
    EXPECT_EQ(d.options().common.optimality_tol, SqpOptions{}.common.optimality_tol);

    // The old engines are still in force too: the driver solves.
    const auto p = hven::test_support::make_hs(7);
    EXPECT_NO_THROW(d.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point()));
}

// The replacement is refused while a solve is in flight -- reached through
// SqpOptions::make_strategy, which the driver calls once per solve from inside
// solve_impl. The options do not move and the guard clears on the way out.
TEST(Options, SqpSetOptionsDuringASolveThrowsLogicError) {
    SqpSolver d(sqp_default());
    bool attempted = false;
    bool refused = false;
    {
        SqpOptions o = d.options();
        o.advanced.make_strategy = [&]() -> std::unique_ptr<hven::detail::GlobalizationStrategy> {
            attempted = true;
            SqpOptions replacement = d.options();
            replacement.common.max_iterations = 5;
            try {
                d.set_options(std::move(replacement));
            } catch (const std::logic_error &) {
                refused = true;
            }
            return std::make_unique<hven::detail::FunnelStrategy>();
        };
        d.set_options(std::move(o));
    }
    const auto p = hven::test_support::make_hs(7);
    const auto sol = d.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    (void)sol;
    ASSERT_TRUE(attempted) << "the strategy factory never ran";
    EXPECT_TRUE(refused) << "a replacement under an in-flight solve must be a logic_error";
    EXPECT_EQ(d.options().common.max_iterations, SqpOptions{}.common.max_iterations);

    // The guard cleared: a replacement between calls goes through, AND so does
    // the next solve -- the IPM pin above asserts both and this one now does
    // too (fix round 1).
    SqpOptions after = d.options();
    after.advanced.make_strategy = {};
    after.common.max_iterations = 11;
    EXPECT_NO_THROW(d.set_options(std::move(after)));
    EXPECT_EQ(d.options().common.max_iterations, 11);
    EXPECT_NO_THROW(d.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point()));
}

// THE SAME GUARD, CLEARED ON AN UNWIND RATHER THAN A RETURN (fix round 1), the
// SQP half of the IPM pin above: the hook throws OUT of the solve, solve_impl
// unwinds, SolveInFlightGuard's destructor clears the flag, and the driver is
// usable again.
TEST(Options, SqpTheInFlightGuardClearsWhenAnExceptionLeavesTheSolve) {
    SqpSolver d(sqp_default());
    {
        SqpOptions o = d.options();
        o.advanced.make_strategy = []() -> std::unique_ptr<hven::detail::GlobalizationStrategy> {
            throw std::logic_error("a hook that leaves the solve by throwing");
        };
        d.set_options(std::move(o));
    }
    const auto p = hven::test_support::make_hs(7);
    EXPECT_THROW(d.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point()),
                 std::logic_error);

    SqpOptions after = d.options();
    after.advanced.make_strategy = {};
    after.common.max_iterations = 11;
    EXPECT_NO_THROW(d.set_options(std::move(after)));
    EXPECT_EQ(d.options().common.max_iterations, 11);
    EXPECT_NO_THROW(d.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point()));
}

// THE LEDGER LABEL SEQUENCE CONTINUES ACROSS A REBUILD (A3; fix round 1).
//
// set_options() replaces the QpEngine, and a fresh engine's own solve_counter_
// starts at 0 -- so without the carry the QP records after a replacement would
// restart at `<prefix>_qp_0` beside the one already in the ledger, and two
// different subproblems would share a label. The carry is exact rather than
// merely sufficient because QpEngine advances that counter ONLY inside its
// `ledger_ != nullptr` branch: with no ledger attached both engines sit at 0.
//
// The pin is over the WHOLE sequence, not a count: every label is
// `<prefix>_qp_<i>` for its own position i, and all of them are distinct.
TEST(Options, SqpAnOptionReplacementDoesNotRestartTheLedgerLabelSequence) {
    SqpSolver d(sqp_default());
    hven::Ledger ledger;
    d.attach_ledger(&ledger, "chain");

    const auto p = hven::test_support::make_hs(7);

    d.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    const std::size_t after_first = ledger.records().size();
    ASSERT_GT(after_first, 0u) << "the fixture must produce QP records to pin";

    d.set_options(d.options()); // the identical-options rebuild
    d.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    const std::size_t after_second = ledger.records().size();
    ASSERT_GT(after_second, after_first);

    SqpOptions changed = d.options(); // and a CHANGED-options rebuild
    changed.qp.max_schur_border_dimension = d.options().qp.max_schur_border_dimension + 1;
    d.set_options(std::move(changed));
    d.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    const std::size_t after_third = ledger.records().size();
    ASSERT_GT(after_third, after_second);

    std::vector<std::string> labels;
    labels.reserve(ledger.records().size());
    for (const auto &rec : ledger.records()) {
        labels.push_back(rec.label);
    }
    for (std::size_t i = 0; i < labels.size(); ++i) {
        EXPECT_EQ(labels[i], "chain_qp_" + std::to_string(i))
            << "the label sequence restarted or skipped at position " << i;
    }
    std::vector<std::string> sorted = labels;
    std::sort(sorted.begin(), sorted.end());
    EXPECT_EQ(std::distance(sorted.begin(), std::unique(sorted.begin(), sorted.end())),
              static_cast<std::ptrdiff_t>(labels.size()))
        << labels.size() << " QP records across three solves and two rebuilds must carry "
        << labels.size() << " distinct labels";
}

// ---------------------------------------------------------------------------
// The hot-handle options fingerprint (M6 W5 T8.3)
// ---------------------------------------------------------------------------

// EVERY field of QpOptions, plus the thread count, must move the hash. A field
// left out is a hole in the hot-handle reuse gate: an engine built under one
// value would adopt a K0 factorized under another. This test flips each of the
// fields ALONE from a default value and requires the fingerprint to move;
// add a field to QpOptions and this test is where the omission surfaces.
TEST(Options, TheOptionsFingerprintCoversEveryQpOptionsField) {
    using hven::QpOptions;
    using hven::QpWorkingSetAlgebra;
    using hven::detail::options_fingerprint;

    const QpOptions base;
    const std::uint64_t h0 = options_fingerprint(base, hven::detail::QpExperimental{}, 0);

    // Stable: the same value hashes the same, every time and from an
    // independently constructed struct.
    EXPECT_EQ(options_fingerprint(base, hven::detail::QpExperimental{}, 0), h0);
    EXPECT_EQ(options_fingerprint(QpOptions{}, hven::detail::QpExperimental{}, 0), h0);

    const auto moved = [&](auto edit) {
        QpOptions o = base;
        edit(o);
        return options_fingerprint(o, hven::detail::QpExperimental{}, 0) != h0;
    };
    EXPECT_TRUE(moved([](QpOptions &o) { o.primal_regularization *= 2.0; })) << "primal_delta";
    EXPECT_TRUE(moved([](QpOptions &o) { o.dual_regularization *= 2.0; })) << "dual_mu";
    EXPECT_TRUE(moved([](QpOptions &o) { o.feasibility_tol *= 2.0; })) << "feas_tol";
    EXPECT_TRUE(moved([](QpOptions &o) { o.optimality_tol *= 2.0; })) << "opt_tol";
    EXPECT_TRUE(moved([](QpOptions &o) { o.max_iterations = o.max_iterations.value_or(0) + 1; }))
        << "max_iter";
    EXPECT_TRUE(moved([](QpOptions &o) { o.max_schur_border_dimension += 1; })) << "schur_cap";
    EXPECT_TRUE(moved([](QpOptions &o) { o.schur_condition_max *= 2.0; })) << "schur_cond_max";
    EXPECT_TRUE(moved([](QpOptions &o) {
        o.working_set_algebra = QpWorkingSetAlgebra::kRefactorize;
    })) << "ws_algebra";
    EXPECT_TRUE(moved([](QpOptions &o) { o.trust_region_radius = 1.0; })) << "tr_radius";
    EXPECT_TRUE(moved([](QpOptions &o) { o.independent_working_set = false; }))
        << "independent_working_set";
    EXPECT_TRUE(moved([](QpOptions &o) { o.hessian_known_convex = true; }))
        << "hessian_known_convex";
    EXPECT_TRUE(moved([](QpOptions &o) { o.degeneracy_repair_key = true; }))
        << "degeneracy_repair_key";
    EXPECT_TRUE(moved([](QpOptions &o) { o.degeneracy_drop_band = true; }))
        << "degeneracy_drop_band";
    EXPECT_TRUE(moved([](QpOptions &o) { o.degeneracy_ratio_band = true; }))
        << "degeneracy_ratio_band";
    EXPECT_TRUE(moved([](QpOptions &o) { o.degeneracy_exchange_band = true; }))
        << "degeneracy_exchange_band";
    EXPECT_TRUE(moved([](QpOptions &o) { o.degeneracy_perturbation = true; }))
        << "degeneracy_perturbation";
    EXPECT_TRUE(moved([](QpOptions &o) { o.converged_refinement = true; }))
        << "converged_refinement";
    EXPECT_TRUE(moved([](QpOptions &o) { o.strict_row_certificate = true; }))
        << "strict_row_certificate";
    EXPECT_TRUE(moved([](QpOptions &o) { o.stationarity_witness_reading = true; }))
        << "stationarity_witness_reading";

    // And the thread count, which is not a QpOptions field but IS part of what a
    // factorization was built under. Carried and not applied by the SQP engine
    // until T8.8; hashed from T8.3 so this pin's meaning does not change then.
    EXPECT_NE(options_fingerprint(base, hven::detail::QpExperimental{}, 1), h0) << "threads";
    EXPECT_NE(options_fingerprint(base, hven::detail::QpExperimental{}, 2),
              options_fingerprint(base, hven::detail::QpExperimental{}, 1))
        << "threads";

    // EVERY resolved experimental member (generated from the registry's QP table): each
    // single-member flip moves the fingerprint away from the default's, and the single-member
    // flips' fingerprints are pairwise distinct (the fold carries each member's id).
    std::vector<std::pair<std::string, std::uint64_t>> flips;
    [[maybe_unused]] const auto flip = [](auto &v) {
        using V = std::remove_cvref_t<decltype(v)>;
        if constexpr (std::is_same_v<V, bool>)
            v = !v;
        else if constexpr (std::is_enum_v<V>)
            v = static_cast<V>(static_cast<long long>(v) + 1);
        else
            v = v + 1;
    };
#define HVEN_TEST_FLIP(i, m, def, ab, r, s, d)                                                     \
    {                                                                                              \
        hven::detail::QpExperimental e;                                                            \
        flip(e.m);                                                                                 \
        flips.emplace_back(#m, options_fingerprint(base, e, 0));                                   \
    }
    HVEN_EXPERIMENTAL_QP_OPTIONS(HVEN_TEST_FLIP)
#undef HVEN_TEST_FLIP
    for (std::size_t a = 0; a < flips.size(); ++a) {
        EXPECT_NE(flips[a].second, h0) << flips[a].first;
        for (std::size_t b = a + 1; b < flips.size(); ++b)
            EXPECT_NE(flips[a].second, flips[b].second) << flips[a].first << " " << flips[b].first;
    }
}

// ---------------------------------------------------------------------------
// TU-0: the qp block's validation and the tuning levers' predicates
// ---------------------------------------------------------------------------

namespace {

// `edit` is applied to a default SqpOptions; the result must be refused, and the message must
// name `field`.
template <typename Edit> void expect_sqp_refused(const char *field, Edit edit) {
    SqpOptions o;
    edit(o);
    try {
        hven::validate(o);
        FAIL() << field << ": expected a refusal";
    } catch (const std::invalid_argument &e) {
        EXPECT_NE(std::string(e.what()).find(field), std::string::npos) << e.what();
    }
}

template <typename Edit> void expect_sqp_accepted(const char *field, Edit edit) {
    SqpOptions o;
    edit(o);
    EXPECT_NO_THROW(hven::validate(o)) << field;
}

constexpr double kNanValue = std::numeric_limits<double>::quiet_NaN();
constexpr double kInfValue = std::numeric_limits<double>::infinity();

} // namespace

TEST(Options, SqpValidateRefusesTheQpBlocksIllFormedFields) {
    // dual_regularization / primal_regularization: finite and >= 0 (0 is the off state).
    for (const double bad : {-1e-300, kNanValue, kInfValue}) {
        expect_sqp_refused("qp.dual_regularization",
                           [&](SqpOptions &o) { o.qp.dual_regularization = bad; });
        expect_sqp_refused("qp.primal_regularization",
                           [&](SqpOptions &o) { o.qp.primal_regularization = bad; });
    }
    expect_sqp_accepted("dual 0", [](SqpOptions &o) { o.qp.dual_regularization = 0.0; });
    expect_sqp_accepted("primal 0", [](SqpOptions &o) { o.qp.primal_regularization = 0.0; });
    expect_sqp_accepted("dual tiny", [](SqpOptions &o) { o.qp.dual_regularization = 1e-300; });

    // feasibility_tol / optimality_tol: finite and > 0.
    for (const double bad : {0.0, -1e-9, kNanValue, kInfValue}) {
        expect_sqp_refused("qp.feasibility_tol",
                           [&](SqpOptions &o) { o.qp.feasibility_tol = bad; });
        expect_sqp_refused("qp.optimality_tol", [&](SqpOptions &o) { o.qp.optimality_tol = bad; });
    }
    expect_sqp_accepted("feas tiny", [](SqpOptions &o) { o.qp.feasibility_tol = 1e-300; });
    expect_sqp_accepted("opt tiny", [](SqpOptions &o) { o.qp.optimality_tol = 1e-300; });

    // schur_condition_max: finite and >= 1.
    for (const double bad : {0.999999, 0.0, -1.0, kNanValue, kInfValue}) {
        expect_sqp_refused("qp.schur_condition_max",
                           [&](SqpOptions &o) { o.qp.schur_condition_max = bad; });
    }
    expect_sqp_accepted("cond 1", [](SqpOptions &o) { o.qp.schur_condition_max = 1.0; });

    // max_schur_border_dimension: >= 0. Zero is legal (the border is never admitted).
    expect_sqp_refused("qp.max_schur_border_dimension",
                       [](SqpOptions &o) { o.qp.max_schur_border_dimension = -1; });
    expect_sqp_accepted("border 0", [](SqpOptions &o) { o.qp.max_schur_border_dimension = 0; });

    // working_set_algebra: an enumerator.
    expect_sqp_refused("qp.working_set_algebra", [](SqpOptions &o) {
        o.qp.working_set_algebra = static_cast<hven::QpWorkingSetAlgebra>(2);
    });
    expect_sqp_refused("qp.working_set_algebra", [](SqpOptions &o) {
        o.qp.working_set_algebra = static_cast<hven::QpWorkingSetAlgebra>(-1);
    });
    expect_sqp_accepted("algebra refactorize", [](SqpOptions &o) {
        o.qp.working_set_algebra = hven::QpWorkingSetAlgebra::kRefactorize;
    });

    // trust_region_radius: >= 0 or +inf, never NaN.
    for (const double bad : {-1e-300, -kInfValue, kNanValue}) {
        expect_sqp_refused("qp.trust_region_radius",
                           [&](SqpOptions &o) { o.qp.trust_region_radius = bad; });
    }
    expect_sqp_accepted("radius 0", [](SqpOptions &o) { o.qp.trust_region_radius = 0.0; });
    expect_sqp_accepted("radius inf", [](SqpOptions &o) { o.qp.trust_region_radius = kInfValue; });
}

TEST(Options, SqpValidateRefusesTheTuningLeversOutOfRange) {
    using hven::SqpTrustRegionGrowth;
    // trust_region_growth: enumerators 0..2.
    for (const int bad : {-1, 3}) {
        expect_sqp_refused("advanced.trust_region_growth", [&](SqpOptions &o) {
            o.advanced.trust_region_growth = static_cast<SqpTrustRegionGrowth>(bad);
        });
    }
    for (const auto g :
         {SqpTrustRegionGrowth::kRatio, SqpTrustRegionGrowth::kRatioOrFeasibilityStep,
          SqpTrustRegionGrowth::kAnyAccepted}) {
        expect_sqp_accepted("growth", [&](SqpOptions &o) { o.advanced.trust_region_growth = g; });
    }

    // ssn_farkas_residual_tol: in (0, 1), open at both ends.
    for (const double bad : {0.0, 1.0, -1e-6, 2.0, kNanValue, kInfValue}) {
        expect_sqp_refused("advanced.ssn_farkas_residual_tol",
                           [&](SqpOptions &o) { o.advanced.ssn_farkas_residual_tol = bad; });
    }
    for (const double ok : {1e-300, 0.999999}) {
        expect_sqp_accepted("farkas",
                            [&](SqpOptions &o) { o.advanced.ssn_farkas_residual_tol = ok; });
    }

    // ssn_uncertain_tol: in [0, 1).
    for (const double bad : {-1e-12, 1.0, 1.5, kNanValue, kInfValue}) {
        expect_sqp_refused("advanced.ssn_uncertain_tol",
                           [&](SqpOptions &o) { o.advanced.ssn_uncertain_tol = bad; });
    }
    for (const double ok : {0.0, 0.999999}) {
        expect_sqp_accepted("uncertain", [&](SqpOptions &o) { o.advanced.ssn_uncertain_tol = ok; });
    }

    // ssn_levenberg_marquardt_scale: finite and > 0.
    for (const double bad : {0.0, -1.0, kNanValue, kInfValue}) {
        expect_sqp_refused("advanced.ssn_levenberg_marquardt_scale",
                           [&](SqpOptions &o) { o.advanced.ssn_levenberg_marquardt_scale = bad; });
    }
    expect_sqp_accepted("c tiny",
                        [](SqpOptions &o) { o.advanced.ssn_levenberg_marquardt_scale = 1e-300; });
    expect_sqp_accepted("c huge",
                        [](SqpOptions &o) { o.advanced.ssn_levenberg_marquardt_scale = 1e300; });

    // ssn_levenberg_marquardt_exponent: in [1, 2].
    for (const double bad : {0.999999, 2.000001, 0.0, kNanValue, kInfValue, -kInfValue}) {
        expect_sqp_refused("advanced.ssn_levenberg_marquardt_exponent", [&](SqpOptions &o) {
            o.advanced.ssn_levenberg_marquardt_exponent = bad;
        });
    }
    for (const double ok : {1.0, 1.5, 2.0}) {
        expect_sqp_accepted(
            "exponent", [&](SqpOptions &o) { o.advanced.ssn_levenberg_marquardt_exponent = ok; });
    }

    // elastic_rho_initial_headroom_rungs: integer in [1, 6].
    for (const int bad : {-1, 0, 7}) {
        expect_sqp_refused("advanced.elastic_rho_initial_headroom_rungs", [&](SqpOptions &o) {
            o.advanced.elastic_rho_initial_headroom_rungs = bad;
        });
    }
    for (const int ok : {1, 6}) {
        expect_sqp_accepted(
            "headroom", [&](SqpOptions &o) { o.advanced.elastic_rho_initial_headroom_rungs = ok; });
    }

    // adaptive_dual_regularization_max: finite, in [1e-12, 1].
    for (const double bad : {1e-13, 0.0, -1e-8, 1.000001, kNanValue, kInfValue}) {
        expect_sqp_refused("advanced.adaptive_dual_regularization_max", [&](SqpOptions &o) {
            o.advanced.adaptive_dual_regularization_max = bad;
        });
    }
    for (const double ok : {1e-12, 1e-8, 1.0}) {
        expect_sqp_accepted(
            "mu max", [&](SqpOptions &o) { o.advanced.adaptive_dual_regularization_max = ok; });
    }

    // The two bools have no refusable value.
    expect_sqp_accepted("bools", [](SqpOptions &o) {
        o.row_scaling_power_of_two = true;
        o.advanced.restoration_elastic_seed = false;
    });
}

TEST(Options, SqpTheTuningLeversDefaultToTheirOldConstants) {
    const SqpOptions o;
    EXPECT_EQ(o.advanced.trust_region_growth, hven::SqpTrustRegionGrowth::kRatio);
    EXPECT_EQ(o.advanced.ssn_farkas_residual_tol, hven::detail::kSsnFarkasResidualTol);
    EXPECT_EQ(o.advanced.ssn_uncertain_tol, hven::detail::kSsnUncertainEnter);
    EXPECT_EQ(o.advanced.ssn_levenberg_marquardt_scale, hven::detail::kSsnLmSigmaC);
    EXPECT_EQ(o.advanced.ssn_levenberg_marquardt_exponent, 2.0);
    EXPECT_TRUE(o.advanced.restoration_elastic_seed);
    EXPECT_EQ(o.advanced.elastic_rho_initial_headroom_rungs, 1);
    EXPECT_EQ(o.advanced.adaptive_dual_regularization_max, kAdaptiveMuMax);
    EXPECT_FALSE(o.row_scaling_power_of_two);
    // The SsnOptions defaults the SQP engine forwards onto agree with the same constants.
    const SsnOptions s;
    EXPECT_EQ(s.farkas_residual_tol, o.advanced.ssn_farkas_residual_tol);
    EXPECT_EQ(s.uncertain_tol, o.advanced.ssn_uncertain_tol);
    EXPECT_EQ(s.lm_sigma_c, o.advanced.ssn_levenberg_marquardt_scale);
    EXPECT_EQ(s.lm_sigma_exponent, o.advanced.ssn_levenberg_marquardt_exponent);
}
