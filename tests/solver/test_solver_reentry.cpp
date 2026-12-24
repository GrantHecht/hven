// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// solve() called on a solver from inside its own running solve.
//
//  * It is refused with std::logic_error before any state is touched, on both
//    engines, through every overload, from every place where a solve runs user
//    code: the iteration callback, the KKT hook, the trace sink and the model.
//  * User code that catches the refusal leaves the running solve as it was: the
//    same bits, the same rows, the same work. Uncaught, it leaves solve() like any
//    exception of user code.
//  * The options and the trace sink cannot be changed either, from any of these places.
//  * The solver is usable after every way out of a solve.
//  * Requesting a stop, and running another solver on another Problem, stay legal
//    from inside a callback.

#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/stop.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/problem.h>
#include <hven/sqp/sqp_solver.h>
#include <hven/trace/trace.h>

#include "model/support/hs071_problem.h"

namespace {

using hven::CallbackAction;
using hven::IpmSolver;
using hven::IterationEvent;
using hven::Problem;
using hven::SolveBudget;
using hven::SolveStatus;
using hven::SqpSolver;
using hven::StopReason;
using hven::Vec;
using hven::WarmStart;
using hven_model_tests::hs071_start;

using Action = std::function<void()>;

// Where user code runs during a solve. kBuild is a query of the declaration: every solve
// re-reads it while it lays the problem out, before the engine is entered.
enum class Place {
    kCallback,
    kKktHook,
    kSinkBegin,
    kSinkIter,
    kSinkEnd,
    kBuild,
    kObjective,
    kGradient,
    kConstraints,
    kJacobian,
    kHessian,
    kBounds,
};

template <class Solver> std::vector<Place> places() {
    std::vector<Place> out{Place::kCallback, Place::kSinkBegin,   Place::kSinkIter,
                           Place::kSinkEnd,  Place::kBuild,       Place::kObjective,
                           Place::kGradient, Place::kConstraints, Place::kJacobian,
                           Place::kHessian,  Place::kBounds};
    if constexpr (std::is_same_v<Solver, IpmSolver>) {
        out.push_back(Place::kKktHook);
    }
    return out;
}

// HS071 that calls `action` in the evaluation `at` names.
struct HookedHs071 : hven_model_tests::Hs071Problem {
    Place at = Place::kCallback;
    Action action;

    void call(Place here) const {
        if (action && here == at) {
            action();
        }
    }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        call(Place::kBounds);
        Hs071Problem::bounds(xl, xu, gl, gu);
    }
    double eval_f(hven::ConstVecRef x) const override {
        call(Place::kObjective);
        return Hs071Problem::eval_f(x);
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        call(Place::kGradient);
        Hs071Problem::eval_grad_f(x, g);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        call(Place::kConstraints);
        Hs071Problem::eval_g(x, g);
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        call(Place::kBuild);
        Hs071Problem::hessian_structure(r, c);
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        call(Place::kJacobian);
        Hs071Problem::eval_jacobian(x, v);
    }
    void eval_hessian(hven::ConstVecRef x, double obj_factor, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        call(Place::kHessian);
        Hs071Problem::eval_hessian(x, obj_factor, lambda, v);
    }
};

// min (x - 1)^2 over one free variable: its warm start does not fit HS071.
struct OneVariable : hven::Nlp {
    hven::NlpDimensions dimensions() const override {
        return {.n = 1, .m = 0, .jacobian_nonzeros = 0, .hessian_nonzeros = 1};
    }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef, hven::VecRef) const override {
        xl[0] = -hven_model_tests::kHs071Inf;
        xu[0] = hven_model_tests::kHs071Inf;
    }
    double eval_f(hven::ConstVecRef x) const override { return (x[0] - 1.0) * (x[0] - 1.0); }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = 2.0 * (x[0] - 1.0);
    }
    void eval_g(hven::ConstVecRef, hven::VecRef) const override {}
    void jacobian_structure(hven::IndexVecRef, hven::IndexVecRef) const override {}
    void eval_jacobian(hven::ConstVecRef, hven::VecRef) const override {}
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r[0] = 0;
        c[0] = 0;
    }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v[0] = 2.0 * obj_factor;
    }
};

struct HookedSink : hven::TraceSink {
    Place at = Place::kCallback;
    Action action;
    int begins = 0;
    int rows = 0;
    int ends = 0;
    int aborts = 0;

    void call(Place here) const {
        if (action && here == at) {
            action();
        }
    }
    void on_solve_begin(const hven::SolveBeginTraceEvent &) override {
        ++begins;
        call(Place::kSinkBegin);
    }
    void on_iter(const hven::IterTraceEvent &) override {
        ++rows;
        call(Place::kSinkIter);
    }
    void on_solve_end(const hven::SolveEndTraceEvent &) override {
        ++ends;
        call(Place::kSinkEnd);
    }
    void on_solve_abort() noexcept override { ++aborts; }
};

// One solver, its problem and its sink, with `action` run at every visit of `at`.
template <class Solver> struct Rig {
    std::shared_ptr<HookedHs071> nlp = std::make_shared<HookedHs071>();
    Problem problem{nlp};
    HookedSink sink;
    Solver solver;
    std::vector<Vec> event_points;

    void arm(Place at, Action user) {
        // Not again from inside itself: were the call it makes not refused, the
        // second solve would visit the same place.
        Action action;
        if (user) {
            action = [user, inside = std::make_shared<bool>(false)] {
                if (*inside) {
                    return;
                }
                *inside = true;
                struct Leave {
                    bool &flag;
                    ~Leave() { flag = false; }
                } leave{*inside};
                user();
            };
        }
        nlp->at = at;
        nlp->action = action;
        sink.at = at;
        sink.action = action;
        solver.attach_trace(&sink);
        solver.set_iteration_callback([this, at, action](const IterationEvent &e) {
            event_points.push_back(e.x);
            event_points.push_back(e.lambda);
            if (action && at == Place::kCallback) {
                action();
            }
            return CallbackAction::kContinue;
        });
        if constexpr (std::is_same_v<Solver, IpmSolver>) {
            if (at == Place::kKktHook) {
                solver.set_kkt_hook([action](auto &&...) {
                    if (action) {
                        action();
                    }
                    return 0;
                });
            }
        }
    }
    void disarm() {
        nlp->action = nullptr;
        sink.action = nullptr;
        solver.attach_trace(nullptr);
        solver.clear_iteration_callback();
        if constexpr (std::is_same_v<Solver, IpmSolver>) {
            solver.clear_kkt_hook();
        }
    }
};

template <class Result> void expect_same_solve(const Result &got, const Result &want) {
    EXPECT_EQ(got.status, want.status);
    EXPECT_EQ(got.stop_reason, want.stop_reason);
    EXPECT_EQ(got.message, want.message);
    EXPECT_EQ(got.iterations, want.iterations);
    EXPECT_EQ(got.history.size(), want.history.size());
    EXPECT_EQ(got.f, want.f);
    EXPECT_EQ(got.x, want.x);
    EXPECT_EQ(got.lambda, want.lambda);
    EXPECT_EQ(got.z, want.z);
    EXPECT_EQ(got.work.objective_evals, want.work.objective_evals);
    EXPECT_EQ(got.work.gradient_evals, want.work.gradient_evals);
    EXPECT_EQ(got.work.constraint_evals, want.work.constraint_evals);
    EXPECT_EQ(got.work.jacobian_evals, want.work.jacobian_evals);
    EXPECT_EQ(got.work.hessian_evals, want.work.hessian_evals);
    EXPECT_EQ(got.work.factorizations, want.work.factorizations);
}

template <class Solver> std::string refusal() {
    return std::is_same_v<Solver, IpmSolver>
               ? "IpmSolver::solve: a solve is in flight on this solver; another may only be "
                 "started between calls"
               : "SqpSolver::solve: a solve is in flight on this driver; another may only be "
                 "started between calls";
}

// Every way to spell solve() on this engine.
template <class Solver, class Result>
std::vector<std::function<void(Solver &, Problem &)>> overloads(const Result &previous) {
    std::vector<std::function<void(Solver &, Problem &)>> out;
    out.push_back([](Solver &s, Problem &p) { (void)s.solve(p, hs071_start()); });
    out.push_back([](Solver &s, Problem &p) {
        (void)s.solve(p, hs071_start(), SolveBudget{.max_iterations = 2});
    });
    out.push_back([warm = previous.warm_start](Solver &s, Problem &p) {
        (void)s.solve(p, hs071_start(), warm, SolveBudget{});
    });
    if constexpr (std::is_same_v<Solver, SqpSolver>) {
        out.push_back([warm = previous.sqp_warm_start](Solver &s, Problem &p) {
            (void)s.solve(p, hs071_start(), warm);
        });
    }
    return out;
}

template <class Solver> class SolverReentry : public ::testing::Test {};
using Engines = ::testing::Types<IpmSolver, SqpSolver>;
TYPED_TEST_SUITE(SolverReentry, Engines);

// At every visit of every place, every overload is refused, on the running solve's
// Problem and on another one, and the running solve is the undisturbed one.
TYPED_TEST(SolverReentry, EveryOverloadIsRefusedEverywhereAndTheRunningSolveGoesOnUnharmed) {
    Rig<TypeParam> first;
    const auto previous = first.solver.solve(first.problem, hs071_start());
    ASSERT_EQ(previous.status, SolveStatus::kOptimal);
    const auto calls = overloads<TypeParam>(previous);

    for (const Place at : places<TypeParam>()) {
        SCOPED_TRACE(::testing::Message() << "place " << static_cast<int>(at));
        Rig<TypeParam> undisturbed;
        int visits = 0;
        undisturbed.arm(at, [&visits] { ++visits; });
        const auto want = undisturbed.solver.solve(undisturbed.problem, hs071_start());
        ASSERT_EQ(want.status, SolveStatus::kOptimal);
        ASSERT_GT(visits, 0) << "vacuous: the place was never visited";

        Rig<TypeParam> rig;
        Problem other(std::make_shared<hven_model_tests::Hs071Problem>());
        int refused = 0;
        rig.arm(at, [&] {
            for (const auto &call : calls) {
                for (Problem *p : {&rig.problem, &other}) {
                    try {
                        call(rig.solver, *p);
                        ADD_FAILURE() << "a second solve ran on the solver in flight";
                    } catch (const std::logic_error &e) {
                        EXPECT_EQ(e.what(), refusal<TypeParam>());
                        ++refused;
                    }
                }
            }
        });
        const auto got = rig.solver.solve(rig.problem, hs071_start());
        EXPECT_EQ(refused, visits * 2 * static_cast<int>(calls.size()));
        expect_same_solve(got, want);
        EXPECT_EQ(rig.event_points, undisturbed.event_points);
        EXPECT_EQ(rig.sink.begins, 1);
        EXPECT_EQ(rig.sink.rows, undisturbed.sink.rows);
        EXPECT_EQ(rig.sink.ends, 1);
        EXPECT_EQ(rig.sink.aborts, 0);
        EXPECT_EQ(rig.solver.last_result().status, typename std::decay_t<decltype(got)>{}.status);

        // And the solver is free again.
        rig.disarm();
        EXPECT_EQ(rig.solver.solve(rig.problem, hs071_start()).status, SolveStatus::kOptimal);
    }
}

// The options and the trace sink are fixed for the whole solve, also while it reads the
// model's declaration and in the solve-end event: a change is refused at every visit of
// every place, nothing of it takes effect, and it is accepted once the solve is over.
TYPED_TEST(SolverReentry, OptionsAndTraceSinkCannotChangeDuringTheWholeSolve) {
    const std::string refused = std::is_same_v<TypeParam, IpmSolver>
                                    ? ": a solve is in flight on this solver; "
                                    : ": a solve is in flight on this driver; ";
    for (const Place at : places<TypeParam>()) {
        SCOPED_TRACE(::testing::Message() << "place " << static_cast<int>(at));
        Rig<TypeParam> undisturbed;
        int visits = 0;
        undisturbed.arm(at, [&visits] { ++visits; });
        const auto want = undisturbed.solver.solve(undisturbed.problem, hs071_start());
        ASSERT_EQ(want.status, SolveStatus::kOptimal);
        ASSERT_GT(visits, 0) << "vacuous: the place was never visited";

        Rig<TypeParam> rig;
        const double infinite_bound = rig.solver.options().common.infinite_bound;
        auto changed = rig.solver.options();
        changed.common.infinite_bound = 10.0 * infinite_bound;
        changed.common.max_iterations = 1;
        HookedSink replacement;
        int options_refused = 0;
        int sink_refused = 0;
        rig.arm(at, [&] {
            try {
                rig.solver.set_options(changed);
                ADD_FAILURE() << "the options changed during a solve";
            } catch (const std::logic_error &e) {
                EXPECT_NE(std::string(e.what()).find("set_options" + refused), std::string::npos)
                    << e.what();
                ++options_refused;
            }
            try {
                rig.solver.attach_trace(&replacement);
                ADD_FAILURE() << "the trace sink changed during a solve";
            } catch (const std::logic_error &e) {
                EXPECT_NE(std::string(e.what()).find("attach_trace" + refused), std::string::npos)
                    << e.what();
                ++sink_refused;
            }
        });
        const auto got = rig.solver.solve(rig.problem, hs071_start());
        EXPECT_EQ(options_refused, visits);
        EXPECT_EQ(sink_refused, visits);
        expect_same_solve(got, want);
        EXPECT_EQ(rig.event_points, undisturbed.event_points);
        EXPECT_EQ(rig.sink.begins, 1);
        EXPECT_EQ(rig.sink.rows, undisturbed.sink.rows);
        EXPECT_EQ(rig.sink.ends, 1);
        EXPECT_EQ(replacement.begins + replacement.rows + replacement.ends, 0);
        EXPECT_EQ(rig.solver.options().common.infinite_bound, infinite_bound);

        rig.disarm();
        rig.solver.set_options(changed);
        rig.solver.attach_trace(&replacement);
        EXPECT_EQ(rig.solver.solve(rig.problem, hs071_start()).status,
                  SolveStatus::kIterationLimit);
        EXPECT_EQ(replacement.ends, 1);
        rig.solver.attach_trace(nullptr);
    }
}

// Uncaught, the refusal is an exception of user code: unchanged, with the interrupted
// solve's own partial result in last_result(), and the next solve is clean.
TYPED_TEST(SolverReentry, AnUncaughtRefusalLeavesTheSolveLikeAnyExceptionOfUserCode) {
    for (const Place at : places<TypeParam>()) {
        SCOPED_TRACE(::testing::Message() << "place " << static_cast<int>(at));
        Rig<TypeParam> rig;
        // Solved once first: what an exception leaves of a solver's first solve is another
        // test's subject.
        (void)rig.solver.solve(rig.problem, hs071_start());
        rig.arm(at, [&rig] { (void)rig.solver.solve(rig.problem, hs071_start()); });
        try {
            (void)rig.solver.solve(rig.problem, hs071_start());
            FAIL() << "the refusal did not leave solve()";
        } catch (const std::logic_error &e) {
            EXPECT_EQ(e.what(), refusal<TypeParam>());
        }
        EXPECT_EQ(rig.solver.last_result().status, SolveStatus::kInterrupted);
        EXPECT_EQ(rig.solver.last_result().stop_reason, StopReason::kException);
        EXPECT_NE(rig.solver.last_result().message.find("a solve is in flight"), std::string::npos)
            << rig.solver.last_result().message;

        rig.disarm();
        Rig<TypeParam> undisturbed;
        const auto want = undisturbed.solver.solve(undisturbed.problem, hs071_start());
        const auto got = rig.solver.solve(rig.problem, hs071_start());
        EXPECT_EQ(got.status, want.status);
        EXPECT_EQ(got.iterations, want.iterations);
        EXPECT_LT((got.x - want.x).template lpNorm<Eigen::Infinity>(), 1e-12);
    }
}

// The mark is dropped on every way out of a solve: an exception of a callback, a sink
// or the model, and a refused argument, before and after the engine is entered.
TYPED_TEST(SolverReentry, TheSolverIsUsableAfterEveryWayOut) {
    Rig<TypeParam> undisturbed;
    const auto want = undisturbed.solver.solve(undisturbed.problem, hs071_start());

    Rig<TypeParam> rig;
    const auto expect_usable = [&] {
        rig.disarm();
        const auto got = rig.solver.solve(rig.problem, hs071_start());
        EXPECT_EQ(got.status, want.status);
        EXPECT_EQ(got.iterations, want.iterations);
        EXPECT_LT((got.x - want.x).template lpNorm<Eigen::Infinity>(), 1e-12);
    };
    for (const Place at : places<TypeParam>()) {
        SCOPED_TRACE(::testing::Message() << "place " << static_cast<int>(at));
        rig.arm(at, [] { throw std::runtime_error("user code"); });
        EXPECT_THROW((void)rig.solver.solve(rig.problem, hs071_start()), std::runtime_error);
        expect_usable();
    }
    EXPECT_THROW((void)rig.solver.solve(rig.problem, Vec::Ones(3)), std::invalid_argument);
    expect_usable();
    EXPECT_THROW(
        (void)rig.solver.solve(rig.problem, hs071_start(), SolveBudget{.max_iterations = 0}),
        std::invalid_argument);
    expect_usable();
    // A warm start of another declaration: refused inside the engine's own entry.
    Problem narrow(std::make_shared<OneVariable>());
    const WarmStart alien = rig.solver.solve(narrow, Vec::Zero(1)).warm_start;
    EXPECT_THROW((void)rig.solver.solve(rig.problem, hs071_start(), alien), std::invalid_argument);
    expect_usable();
}

// What a callback may do: request a stop on the solve's own token, and run another
// solver on another Problem.
TYPED_TEST(SolverReentry, AStopRequestAndAnotherSolverOnAnotherProblemStayLegal) {
    Rig<TypeParam> undisturbed;
    undisturbed.arm(Place::kCallback, nullptr);
    const auto want = undisturbed.solver.solve(undisturbed.problem, hs071_start());

    Rig<TypeParam> rig;
    TypeParam second;
    Problem other(std::make_shared<hven_model_tests::Hs071Problem>());
    rig.arm(Place::kCallback,
            [&] { EXPECT_EQ(second.solve(other, hs071_start()).status, SolveStatus::kOptimal); });
    expect_same_solve(rig.solver.solve(rig.problem, hs071_start()), want);
    EXPECT_EQ(rig.event_points, undisturbed.event_points);

    hven::StopSource source;
    rig.arm(Place::kCallback, [&] {
        EXPECT_THROW((void)rig.solver.solve(rig.problem, hs071_start()), std::logic_error);
        source.request_stop();
    });
    const auto stopped =
        rig.solver.solve(rig.problem, hs071_start(), SolveBudget{.stop = source.token()});
    EXPECT_EQ(stopped.status, SolveStatus::kInterrupted);
    EXPECT_EQ(stopped.stop_reason, StopReason::kStopRequested);
}

} // namespace
