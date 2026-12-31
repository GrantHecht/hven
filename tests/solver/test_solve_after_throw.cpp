// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The solve after one that ended early (core/errors.h: after any throw the solver
// and the Problem stay valid).
//
//  * The model throws once, at any one of the evaluations of a solve: the next solve
//    on the same solver and Problem is the one a new solver makes, bit for bit and
//    counter for counter. Every evaluation is tried, the ones at the start point
//    before the solver's first symbolic analysis included.
//  * The same after an analysis became due again (a moved bound set, a moved
//    transcription option, another Problem in between).
//  * The same after the other ways out: a trace sink or a callback that throws, a
//    stop, a time limit, a non-finite start point.
//
// The interior-point engine used to count its symbolic analysis as done before the
// start point was evaluated; every later solve then threw std::logic_error from the
// factorization ("called before analyze()").

#include <functional>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/errors.h>
#include <hven/core/stop.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/linear/dense_policy.h>
#include <hven/model/problem.h>
#include <hven/sqp/sqp_solver.h>
#include <hven/trace/trace.h>

#include "model/support/hs071_problem.h"
#include "support/iteration_record_eq.h"

namespace {

using hven::CallbackAction;
using hven::EvaluationError;
using hven::IpmOptions;
using hven::IpmPhase;
using hven::IpmResult;
using hven::IpmSolver;
using hven::IterationEvent;
using hven::Problem;
using hven::SolveBudget;
using hven::SolveStatus;
using hven::SqpOptions;
using hven::SqpSolver;
using hven::StopReason;
using hven::linear::DensePolicy;
using hven_model_tests::hs071_start;

enum class Throws { kEvaluationError, kForeign };

// HS071 whose `fire_at`-th evaluation (0-based, all five callbacks in one count) throws.
struct OnceThrowingHs071 : hven_model_tests::Hs071Problem {
    Throws what = Throws::kForeign;
    bool fix_first_variable = false;
    bool nan_objective = false;
    long fire_at = -1;
    mutable long calls = 0;
    mutable int fired = 0;

    void arm(long at) {
        calls = 0;
        fired = 0;
        fire_at = at;
    }
    void call() const {
        if (calls++ != fire_at) {
            return;
        }
        ++fired;
        if (what == Throws::kEvaluationError) {
            throw EvaluationError("cannot evaluate here, once");
        }
        throw std::runtime_error("an exception of the model, once");
    }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        Hs071Problem::bounds(xl, xu, gl, gu);
        if (fix_first_variable) {
            xu[0] = xl[0];
        }
    }
    double eval_f(hven::ConstVecRef x) const override {
        call();
        return nan_objective ? std::numeric_limits<double>::quiet_NaN() : Hs071Problem::eval_f(x);
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        call();
        Hs071Problem::eval_grad_f(x, g);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        call();
        Hs071Problem::eval_g(x, g);
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        call();
        Hs071Problem::eval_jacobian(x, v);
    }
    void eval_hessian(hven::ConstVecRef x, double obj_factor, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        call();
        Hs071Problem::eval_hessian(x, obj_factor, lambda, v);
    }
};

template <class Solver>
using OptionsOf = std::decay_t<decltype(std::declval<const Solver &>().options())>;

template <class Solver> OptionsOf<Solver> quiet(DensePolicy arm) {
    OptionsOf<Solver> o;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.linear.dense_policy = arm;
    return o;
}

bool same_bits(const hven::Vec &a, const hven::Vec &b) { return a.size() == b.size() && a == b; }

// `solver`'s next solve of `problem` against a new solver's solve of the same Problem.
// @p form_built false: the throw may have come while the Problem built the engine's form
// of itself, whose evaluations are then the next solve's; they are not compared.
// Returns the solve of `solver`.
template <class Solver>
auto expect_a_new_solvers_solve(Solver &solver, Problem &problem, bool form_built = true) {
    std::decay_t<decltype(solver.last_result())> got;
    EXPECT_NO_THROW(got = solver.solve(problem, hs071_start()));
    Solver fresh(solver.options());
    const auto want = fresh.solve(problem, hs071_start());
    EXPECT_EQ(want.status, SolveStatus::kOptimal) << want.message;
    EXPECT_EQ(got.status, want.status) << got.message;
    EXPECT_EQ(got.iterations, want.iterations);
    EXPECT_TRUE(same_bits(got.x, want.x));
    EXPECT_TRUE(same_bits(got.lambda, want.lambda));
    EXPECT_TRUE(same_bits(got.z, want.z));
    EXPECT_TRUE(same_bits(got.g, want.g));
    EXPECT_EQ(got.f, want.f);
    EXPECT_EQ(got.work.factorizations, want.work.factorizations);
    if (form_built) {
        EXPECT_EQ(got.work.objective_evals, want.work.objective_evals);
        EXPECT_EQ(got.work.gradient_evals, want.work.gradient_evals);
        EXPECT_EQ(got.work.constraint_evals, want.work.constraint_evals);
        EXPECT_EQ(got.work.jacobian_evals, want.work.jacobian_evals);
        EXPECT_EQ(got.work.hessian_evals, want.work.hessian_evals);
    }
    EXPECT_EQ(got.history.size(), want.history.size());
    if (got.history.size() == want.history.size()) {
        for (std::size_t i = 0; i < got.history.size(); ++i) {
            EXPECT_TRUE(hven::test::same_record(got.history[i], want.history[i])) << "row " << i;
        }
    }
    return got;
}

template <class Solver> class SolveAfterThrow : public ::testing::Test {};
using Engines = ::testing::Types<IpmSolver, SqpSolver>;
TYPED_TEST_SUITE(SolveAfterThrow, Engines);

// Throws once at evaluation 0, 1, 2, ... of a new solver's first solve, until a solve
// makes no such evaluation. With @p form_built evaluation 0 is the start point's; without
// it the Problem is new too, and its first evaluations build the engine's form of it.
template <class Solver>
void sweep(const OptionsOf<Solver> &options, Throws what, bool form_built = true) {
    long at = 0;
    for (;; ++at) {
        SCOPED_TRACE(testing::Message() << "evaluation " << at);
        auto nlp = std::make_shared<OnceThrowingHs071>();
        nlp->what = what;
        Problem problem(nlp);
        if (form_built) {
            (void)Solver(options).solve(problem, hs071_start());
        }
        Solver solver(options);
        nlp->arm(at);
        try {
            (void)solver.solve(problem, hs071_start());
        } catch (const std::exception &) {
        }
        if (nlp->fired == 0) {
            break;
        }
        expect_a_new_solvers_solve(solver, problem, form_built);
        if (testing::Test::HasFailure()) {
            return;
        }
    }
    // More evaluations than the start point has, whatever number of iterations this build takes.
    EXPECT_GT(at, 8) << "the sweep did not get past the start point";
}

TYPED_TEST(SolveAfterThrow, OneThrowAtAnyEvaluationLeavesTheNextSolveANewSolversSolve) {
    for (const DensePolicy arm : {DensePolicy::kAlways, DensePolicy::kNever}) {
        for (const Throws what : {Throws::kEvaluationError, Throws::kForeign}) {
            SCOPED_TRACE(testing::Message() << (arm == DensePolicy::kNever ? "sparse" : "dense")
                                            << ", exception " << static_cast<int>(what));
            sweep<TypeParam>(quiet<TypeParam>(arm), what);
            sweep<TypeParam>(quiet<TypeParam>(arm), what, /*form_built=*/false);
        }
    }
}

// A second phase re-initializes from the first one's point: its first evaluation is an
// analyzed solver's.
TEST(SolveAfterThrowIpm, OneThrowAtAnyEvaluationOfATwoPhaseSolve) {
    IpmOptions options = quiet<IpmSolver>(DensePolicy::kNever);
    options.phases = {IpmPhase::kSolve, IpmPhase::kOptimize};
    sweep<IpmSolver>(options, Throws::kEvaluationError);
    sweep<IpmSolver>(options, Throws::kForeign);
}

// The pattern a solve laid and nobody analyzed is not an analyzed one, and the solve
// that analyzes it counts the analysis.
TEST(SolveAfterThrowIpm, AnUnfinishedAnalysisIsNotReportedAsOne) {
    for (const DensePolicy arm : {DensePolicy::kAlways, DensePolicy::kNever}) {
        auto nlp = std::make_shared<OnceThrowingHs071>();
        Problem problem(nlp);
        (void)IpmSolver(quiet<IpmSolver>(arm)).solve(problem, hs071_start()); // builds the form
        IpmSolver solver(quiet<IpmSolver>(arm));
        nlp->arm(0);
        EXPECT_THROW((void)solver.solve(problem, hs071_start()), std::runtime_error);
        EXPECT_FALSE(solver.kkt_pattern_is_analyzed(problem));
        IpmResult next;
        ASSERT_NO_THROW(next = solver.solve(problem, hs071_start()));
        EXPECT_EQ(next.counters.symbolic_analyses, 1);
        EXPECT_TRUE(solver.kkt_pattern_is_analyzed(problem));
        EXPECT_EQ(solver.solve(problem, hs071_start()).counters.symbolic_analyses, 0);
    }
}

// The solver has solved before, and something made its analysis stale. The throw lands
// at each of the evaluations of the start point.
TEST(SolveAfterThrowIpm, OneThrowBeforeARepeatedAnalysis) {
    enum class Stale { kFixedVariable, kOption, kOtherProblem, kForced };
    for (const Stale stale :
         {Stale::kFixedVariable, Stale::kOption, Stale::kOtherProblem, Stale::kForced}) {
        for (const DensePolicy arm : {DensePolicy::kAlways, DensePolicy::kNever}) {
            for (long at = 0; at < 4; ++at) {
                SCOPED_TRACE(testing::Message() << "stale " << static_cast<int>(stale) << ", arm "
                                                << static_cast<int>(arm) << ", evaluation " << at);
                auto nlp = std::make_shared<OnceThrowingHs071>();
                Problem problem(nlp);
                Problem other(std::make_shared<OnceThrowingHs071>());
                IpmSolver solver(quiet<IpmSolver>(arm));
                ASSERT_EQ(solver.solve(problem, hs071_start()).status, SolveStatus::kOptimal);
                IpmOptions options = solver.options();
                switch (stale) {
                case Stale::kFixedVariable:
                    nlp->fix_first_variable = true;
                    break;
                case Stale::kOption:
                    // Read when the factorization is configured, on every backend.
                    options.linear.pivot_perturbation_exponent += 1;
                    solver.set_options(options);
                    break;
                case Stale::kOtherProblem:
                    ASSERT_EQ(solver.solve(other, hs071_start()).status, SolveStatus::kOptimal);
                    break;
                case Stale::kForced:
                    options.linear.force_analysis = true;
                    solver.set_options(options);
                    break;
                }
                nlp->arm(at);
                EXPECT_THROW((void)solver.solve(problem, hs071_start()), std::runtime_error);
                ASSERT_EQ(nlp->fired, 1);
                const auto next = expect_a_new_solvers_solve(solver, problem);
                // The count is of patterns laid: a forced analysis lays none.
                EXPECT_EQ(next.counters.symbolic_analyses, stale == Stale::kForced ? 0 : 1);
                // The Problem in between is served as well.
                expect_a_new_solvers_solve(solver, other, /*form_built=*/false);
            }
        }
    }
}

// Two solvers on one Problem. The factorization refuses the second one's options, which happens
// after its pattern was laid over the first one's.
TEST(SolveAfterThrowIpm, ARefusedFactorizationSetupLeavesTheProblemsOtherSolver) {
    for (const DensePolicy arm : {DensePolicy::kAlways, DensePolicy::kNever, DensePolicy::kAuto}) {
        SCOPED_TRACE(static_cast<int>(arm));
        Problem problem(std::make_shared<OnceThrowingHs071>());
        IpmSolver first(quiet<IpmSolver>(arm));
        ASSERT_EQ(first.solve(problem, hs071_start()).status, SolveStatus::kOptimal);
        IpmOptions refused = quiet<IpmSolver>(arm);
#ifdef USE_ACCELERATE_SPARSE
        refused.linear.max_refinement_steps = 1;
#else
        refused.linear.matrix_scaling = true;
        refused.linear.weighted_matching = false;
#endif
        EXPECT_THROW((void)IpmSolver(refused).solve(problem, hs071_start()), std::invalid_argument);
        expect_a_new_solvers_solve(first, problem);
    }
}

struct AnalysisThrowingSink : hven::TraceSink {
    void on_solve_begin(const hven::SolveBeginTraceEvent &) override {
        if (at_begin) {
            throw std::runtime_error("an exception of the sink");
        }
    }
    void on_ipm_kkt_analysis(const hven::IpmKktAnalysisTraceEvent &) override {
        if (!at_begin) {
            throw std::runtime_error("an exception of the sink");
        }
    }
    bool at_begin = false;
};

TYPED_TEST(SolveAfterThrow, TheOtherWaysOutOfAFirstSolve) {
    using Act = std::function<void(TypeParam &, Problem &, OnceThrowingHs071 &)>;
    const auto start = hs071_start();
    struct Way {
        const char *name;
        Act act;
    };
    std::vector<Way> ways{
        {"a stop requested before the solve",
         [&](TypeParam &s, Problem &p, OnceThrowingHs071 &) {
             hven::StopSource source;
             source.request_stop();
             SolveBudget budget;
             budget.stop = source.token();
             EXPECT_EQ(s.solve(p, start, budget).status, SolveStatus::kInterrupted);
         }},
        {"a callback stop at the first event",
         [&](TypeParam &s, Problem &p, OnceThrowingHs071 &) {
             s.set_iteration_callback([](const IterationEvent &) { return CallbackAction::kStop; });
             EXPECT_EQ(s.solve(p, start).status, SolveStatus::kInterrupted);
             s.clear_iteration_callback();
         }},
        {"a callback that throws at the first event",
         [&](TypeParam &s, Problem &p, OnceThrowingHs071 &) {
             s.set_iteration_callback([](const IterationEvent &) -> CallbackAction {
                 throw std::runtime_error("an exception of the callback");
             });
             EXPECT_THROW((void)s.solve(p, start), std::runtime_error);
             s.clear_iteration_callback();
         }},
        {"a time limit",
         [&](TypeParam &s, Problem &p, OnceThrowingHs071 &) {
             const auto before = s.options();
             auto limited = before;
             limited.common.time_limit_seconds = 1e-9;
             s.set_options(limited);
             EXPECT_EQ(s.solve(p, start).status, SolveStatus::kTimeLimit);
             s.set_options(before);
         }},
        {"a non-finite objective at the start point",
         [&](TypeParam &s, Problem &p, OnceThrowingHs071 &nlp) {
             nlp.nan_objective = true;
             EXPECT_EQ(s.solve(p, start).stop_reason, StopReason::kNonFiniteStart);
             nlp.nan_objective = false;
         }},
        {"a sink that throws at the beginning", [&](TypeParam &s, Problem &p, OnceThrowingHs071 &) {
             AnalysisThrowingSink sink;
             sink.at_begin = true;
             s.attach_trace(&sink);
             EXPECT_THROW((void)s.solve(p, start), std::runtime_error);
             s.attach_trace(nullptr);
         }}};
    if constexpr (std::is_same_v<TypeParam, IpmSolver>) {
        ways.push_back({"a sink that throws at the analysis",
                        [&](TypeParam &s, Problem &p, OnceThrowingHs071 &) {
                            AnalysisThrowingSink sink;
                            s.attach_trace(&sink);
                            EXPECT_THROW((void)s.solve(p, start), std::runtime_error);
                            s.attach_trace(nullptr);
                        }});
    }
    for (const DensePolicy arm : {DensePolicy::kAlways, DensePolicy::kNever}) {
        for (const Way &way : ways) {
            SCOPED_TRACE(testing::Message()
                         << way.name << (arm == DensePolicy::kNever ? ", sparse" : ", dense"));
            auto nlp = std::make_shared<OnceThrowingHs071>();
            Problem problem(nlp);
            TypeParam solver(quiet<TypeParam>(arm));
            way.act(solver, problem, *nlp);
            expect_a_new_solvers_solve(solver, problem, /*form_built=*/false);
        }
    }
}

} // namespace
