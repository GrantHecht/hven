// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_inner_boundary.cpp -- which exceptions pass the SQP driver's inner boundary and which
// become a failed inner solve (detail/sqp/inner_boundary.h), what a converted call leaves in its
// engine, and that whatever the caller's own code throws reaches the caller unchanged. The
// injection at each of the places is in seam/test_sqp_inner_boundary_seams.cpp.

#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <new>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <typeinfo>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/errors.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/qp/qp_dump_writer.h>
#include <hven/detail/sqp/inner_boundary.h>
#include <hven/detail/sqp/quasi_newton/lbfgs_damped.h>
#include <hven/detail/sqp/quasi_newton/qn_lift_bridge.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/sqp/sqp_solver_types.h>
#include <hven/trace/trace.h>

#include "../src/kkt/numeric_refusal.h"
#include "sqp/support/two_variable_models.h"

using namespace hven::detail;

namespace hven {
namespace {

using test_support::CircleProblem;
using test_support::Evaluation;
using test_support::LineProblem;
using test_support::TwoVariableModel;

// What the caller's code throws. A std::runtime_error on purpose: were the TYPE to decide, the
// boundary would convert it.
struct CallersError : std::runtime_error {
    explicit CallersError(int t) : std::runtime_error("the caller's own words"), token(t) {}
    int token;
};

SqpOptions quiet() {
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    o.column_scaling = SqpColumnScaling::kOff;
    return o;
}

// min 1/2 |x|^2 - x0  s.t.  x0 + x1 = 2,  x0 <= 1,  |x| <= 10. Solution (1, 1).
QpProblem small_qp() {
    QpProblem qp;
    qp.H = SpMatRM(2, 2);
    qp.H.insert(0, 0) = 1.0;
    qp.H.insert(1, 1) = 1.0;
    qp.H.makeCompressed();
    qp.g = Vec(2);
    qp.g << -1.0, 0.0;
    qp.Ae = SpMatRM(1, 2);
    qp.Ae.insert(0, 0) = 1.0;
    qp.Ae.insert(0, 1) = 1.0;
    qp.Ae.makeCompressed();
    qp.be = Vec::Constant(1, 2.0);
    qp.Ai = SpMatRM(1, 2);
    qp.Ai.insert(0, 0) = 1.0;
    qp.Ai.makeCompressed();
    qp.bi = Vec::Constant(1, 1.0);
    qp.lower = Vec::Constant(2, -10.0);
    qp.upper = Vec::Constant(2, 10.0);
    return qp;
}

template <class Error> std::string text_of(const Error &e, InnerFailures *f = nullptr) {
    const std::optional<std::string> text =
        inner_call(InnerPlace::kWalk, f, nullptr, [&] { throw e; });
    return text.value_or("(returned)");
}

} // namespace

// THE LIST. What passes, passes as its own type; everything else derived from std::exception is
// converted, with its text.
TEST(InnerBoundary, TheListOfWhatPasses) {
    EXPECT_THROW((void)text_of(BackendError("backend")), BackendError);
    EXPECT_THROW((void)text_of(std::bad_alloc()), std::bad_alloc);
    EXPECT_THROW((void)text_of(QpDumpError("dump")), QpDumpError);
    EXPECT_THROW((void)text_of(7), int); // nothing in the library throws one

    EXPECT_EQ(text_of(std::runtime_error("a")), "a");
    EXPECT_EQ(text_of(std::invalid_argument("b")), "b");
    EXPECT_EQ(text_of(std::logic_error("c")), "c");
    EXPECT_EQ(text_of(CallersError(1)), "the caller's own words"); // the type alone does not pass
    EXPECT_FALSE(inner_call(InnerPlace::kWalk, nullptr, nullptr, [] {}).has_value());
}

// AT EVERY PLACE, of the two that are BackendErrors one is converted and one passes.
TEST(InnerBoundary, EveryPlaceTellsARefusedMatrixFromAFailedBackend) {
    static_assert(std::is_base_of_v<BackendError, NumericRefusal>);
    for (int p = 0; p < kInnerPlaces; ++p) {
        SCOPED_TRACE(p);
        const auto place = static_cast<InnerPlace>(p);
        InnerFailures f;
        std::optional<std::string> text;
        EXPECT_NO_THROW(
            text = inner_call(place, &f, nullptr, [] { throw NumericRefusal("a zero pivot"); }));
        EXPECT_EQ(text.value_or("(returned)"), "a zero pivot");
        EXPECT_EQ(f.count, 1);
        EXPECT_EQ(f.first, std::string(inner_place_name(place)) + ": a zero pivot");
        EXPECT_THROW((void)inner_call(place, &f, nullptr, [] { throw BackendError("no memory"); }),
                     BackendError);
        EXPECT_EQ(f.count, 1);
    }
}

TEST(InnerBoundary, TheMessageClauseCountsAndNamesTheFirst) {
    InnerFailures f;
    EXPECT_EQ(f.clause(), "");
    (void)text_of(std::runtime_error("one"), &f);
    EXPECT_EQ(f.clause(), "1 inner solve ended in an exception (the QP subproblem: one)");
    InnerFailures sub;
    sub.note(InnerPlace::kCorrection, "two");
    sub.note(InnerPlace::kCorrection, "three");
    InnerFailures first_in_sub;
    first_in_sub.fold(sub);
    f.fold(sub);
    EXPECT_EQ(f.clause(),
              "3 inner solves ended in an exception (the first: the QP subproblem: one)");
    EXPECT_EQ(first_in_sub.clause(), "2 inner solves ended in an exception (the first: the "
                                     "second-order correction: two)");
}

TEST(InnerBoundary, EveryPlaceHasWords) {
    for (int p = 0; p < kInnerPlaces; ++p) {
        EXPECT_STRNE(inner_place_name(static_cast<InnerPlace>(p)), "an inner solve") << p;
    }
    EXPECT_STREQ(inner_place_name(static_cast<InnerPlace>(kInnerPlaces)), "an inner solve");
}

// AFTER A CONVERTED WALK THE NEXT SOLVE IS COLD. The engine finished a solve, so it holds a factor
// it would reuse; the exception came after that. The control is the same second solve without the
// exception, which reuses it.
TEST(InnerBoundary, AConvertedWalkLeavesNothingToReuse) {
    const QpProblem qp = small_qp();
    const auto second_solve = [&](bool converted) {
        QpEngine engine(QpOptions{}, 0, linear::DensePolicy::kNever, QpExperimental{});
        InnerFailures f;
        const QpSolution first =
            inner_walk(InnerPlace::kWalk, &f, engine, nullptr, qp, [&]() -> QpSolution {
                QpSolution s = engine.solve(qp, QpSolveOverrides{});
                EXPECT_EQ(s.status, QpStatus::kOptimal);
                if (converted) {
                    throw std::logic_error("after the solve");
                }
                return s;
            });
        EXPECT_EQ(f.count, converted ? 1 : 0);
        EXPECT_EQ(first.status, converted ? QpStatus::kNumericalError : QpStatus::kOptimal);
        // A walk's failed answer has an iterate; a converted one's is a zero step that says so.
        EXPECT_EQ(first.x.size(), 2);
        EXPECT_EQ(first.x.isZero(0.0), converted);
        EXPECT_EQ(first.x_stands_in, converted);
        EXPECT_EQ(first.lambda_e.size(), 1);
        EXPECT_EQ(first.lambda_i.size(), 1);
        EXPECT_EQ(first.z.size(), 2);
        EXPECT_EQ(engine.hot_state() == nullptr, converted);
        QpSolution seed = engine.solve(qp, QpSolveOverrides{});
        EXPECT_EQ(seed.status, QpStatus::kOptimal);
        return seed.counters.symbolic_analyses;
    };
    EXPECT_EQ(second_solve(false), 0) << "premise: without the exception the analysis is reused";
    EXPECT_GE(second_solve(true), 1);
}

TEST(InnerBoundary, AConvertedSemismoothSolveLeavesNothingToReuse) {
    const QpProblem qp = small_qp();
    const auto second_solve = [&](bool converted) {
        SsnEngine engine(QpOptions{}, 0, linear::DensePolicy::kNever);
        SsnOptions sopts;
        sopts.defer_certification = converted; // a pending certificate must go too
        SsnResult res;
        inner_ssn(InnerPlace::kSemismooth, nullptr, engine, nullptr, res, [&] {
            engine.solve(qp, SsnStart{}, sopts, &res);
            EXPECT_EQ(res.status, QpStatus::kOptimal);
            EXPECT_EQ(engine.has_deferred_certification(), converted);
            if (converted) {
                throw std::logic_error("after the solve");
            }
        });
        EXPECT_FALSE(engine.has_deferred_certification());
        EXPECT_FALSE(res.certification_deferred);
        EXPECT_EQ(res.status, converted ? QpStatus::kNumericalError : QpStatus::kOptimal);
        EXPECT_EQ(res.escape_reason, converted ? SsnEscape::kSingular : SsnEscape::kNone);
        EXPECT_EQ(res.counters.ssn_escapes, converted ? 1 : 0);
        EXPECT_EQ(res.counters.ssn_escape_singular, converted ? 1 : 0);
        EXPECT_EQ(res.escape_detail, converted ? "after the solve" : "");
        SsnResult second;
        engine.solve(qp, SsnStart{}, SsnOptions{}, &second);
        EXPECT_EQ(second.status, QpStatus::kOptimal);
        return second;
    };
    const SsnResult warm = second_solve(false);
    EXPECT_EQ(warm.symbolic_analyses, 0) << "premise: without the exception it is reused";
    const SsnResult cold = second_solve(true);
    EXPECT_GE(cold.symbolic_analyses, 1);
    EXPECT_GE(cold.pattern_rebuilds, 1);
}

TEST(InnerBoundary, AConvertedInteriorPointSolveLeavesNothingToReuse) {
    const QpProblem qp = small_qp();
    const auto second_solve = [&](bool converted) {
        IpqpEngine engine(QpOptions{});
        const IpqpOptions iopts;
        const IpqpResult first =
            inner_ipqp(InnerPlace::kInterior, nullptr, engine, nullptr, [&]() -> IpqpResult {
                IpqpResult r = engine.solve(qp, nullptr, iopts, QpSolveOverrides{});
                EXPECT_EQ(r.status, QpStatus::kOptimal);
                EXPECT_NE(engine.warm_carry(), nullptr);
                if (converted) {
                    throw std::logic_error("after the solve");
                }
                return r;
            });
        EXPECT_EQ(first.status, converted ? QpStatus::kNumericalError : QpStatus::kOptimal);
        EXPECT_EQ(first.escape_reason, converted ? IpqpEscape::kNumerical : IpqpEscape::kNone);
        EXPECT_EQ(first.counters.ipqp_escapes, converted ? 1 : 0);
        EXPECT_EQ(first.counters.ipqp_escape_numerical, converted ? 1 : 0);
        EXPECT_EQ(engine.warm_carry() == nullptr, converted);
        const IpqpResult second = engine.solve(qp, engine.warm_carry(), iopts, QpSolveOverrides{});
        EXPECT_EQ(second.status, QpStatus::kOptimal);
        return second;
    };
    const IpqpResult warm = second_solve(false);
    EXPECT_EQ(warm.counters.ipqp_symbolic_analyses, 0) << "premise: it is reused";
    EXPECT_NE(warm.restart_grade, IpqpRestartGrade::kCold);
    const IpqpResult cold = second_solve(true);
    EXPECT_GE(cold.counters.ipqp_symbolic_analyses, 1);
    EXPECT_EQ(cold.restart_grade, IpqpRestartGrade::kCold);
}

// One escape in the counters, one escape line in the trace: also for an answer the boundary wrote.
TEST(InnerBoundary, AConvertedInteriorPointSolveTracesItsEscape) {
    class CountEscapes : public TraceSink {
      public:
        void on_ipqp_escape(const IpqpEscapeTraceEvent &event) override {
            ++lines;
            reason = event.reason;
        }
        int lines = 0;
        IpqpTraceEscapeReason reason = IpqpTraceEscapeReason::kBudget;
    };
    CountEscapes sink;
    IpqpEngine engine(QpOptions{});
    engine.attach_trace(&sink);
    const IpqpResult r =
        inner_ipqp(InnerPlace::kInterior, nullptr, engine, nullptr,
                   []() -> IpqpResult { throw std::logic_error("before the solve"); });
    EXPECT_EQ(r.counters.ipqp_escapes, 1);
    EXPECT_EQ(sink.lines, 1);
    EXPECT_EQ(sink.reason, IpqpTraceEscapeReason::kNumerical);
}

// A DEFERRED CERTIFICATE THAT COULD NOT BE READ IS WITHDRAWN. The answer reads kOptimal on the
// condition that the certificate is read later; the read throws (the engine itself refuses: the
// certificate was dropped behind the answer's back). Left as it was, the answer would stand as
// kOptimal with a check that never ran.
TEST(InnerBoundary, AnUnreadDeferredCertificateWithdrawsTheAnswer) {
    const QpProblem qp = small_qp();
    SsnEngine engine(QpOptions{}, 0, linear::DensePolicy::kNever);
    SsnOptions sopts;
    sopts.defer_certification = true;
    SsnResult res;
    engine.solve(qp, SsnStart{}, sopts, &res);
    ASSERT_EQ(res.status, QpStatus::kOptimal);
    ASSERT_TRUE(res.certification_deferred);
    engine.discard_deferred_certification();

    InnerFailures f;
    inner_deferred_certificate(&f, engine, res);
    EXPECT_EQ(f.count, 1);
    EXPECT_EQ(res.status, QpStatus::kNumericalError);
    EXPECT_EQ(res.escape_reason, SsnEscape::kSingular);
    EXPECT_FALSE(res.certification_deferred);
    EXPECT_EQ(res.counters.ssn_escapes, 1);
    EXPECT_NE(res.escape_detail.find("no deferred certification is pending"), std::string::npos);
    // The engine's structure went with the answer: the next solve analyzes again. (Reused without
    // the exception: the premise of AConvertedSemismoothSolveLeavesNothingToReuse.)
    SsnResult second;
    engine.solve(qp, SsnStart{}, SsnOptions{}, &second);
    EXPECT_EQ(second.status, QpStatus::kOptimal);
    EXPECT_GE(second.symbolic_analyses, 1);
}

// The lifts are keyed on the subproblem, so a slot that was kept shows when the model moves without
// the invalidation the driver would order: it still holds the old model.
TEST(InnerBoundary, AConvertedCallDropsTheQuasiNewtonLifts) {
    const QpProblem qp = small_qp();
    const auto kept = [&](const std::function<void(QnLiftBridge &)> &between) {
        LbfgsDamped model(2, 1.5);
        QnLiftBridge bridge(model, 2);
        const Mat before = Mat(bridge.lift_of(qp).H);
        const Vec s = Vec::Unit(2, 0);
        const double sigma = model.sigma();
        (void)model.update(s, 5.0 * s, 1.0);
        EXPECT_NE(model.sigma(), sigma) << "premise: the model moves";
        between(bridge);
        const Mat after = Mat(bridge.lift_of(qp).H);
        return before.rows() == after.rows() && before == after;
    };
    const auto fail = [] { throw std::logic_error("thrown"); };
    EXPECT_TRUE(kept([](QnLiftBridge &) {})) << "premise: the slot is served";
    EXPECT_FALSE(kept([&](QnLiftBridge &bridge) {
        const QpEngine engine(QpOptions{}, 0, linear::DensePolicy::kNever, QpExperimental{});
        (void)inner_walk(InnerPlace::kWalk, nullptr, engine, &bridge, qp, [&]() -> QpSolution {
            fail();
            return {};
        });
    }));
    EXPECT_FALSE(kept([&](QnLiftBridge &bridge) {
        SsnEngine engine(QpOptions{}, 0, linear::DensePolicy::kNever);
        SsnResult res;
        inner_ssn(InnerPlace::kSemismooth, nullptr, engine, &bridge, res, fail);
    }));
    EXPECT_FALSE(kept([&](QnLiftBridge &bridge) {
        IpqpEngine engine(QpOptions{});
        (void)inner_ipqp(InnerPlace::kInterior, nullptr, engine, &bridge, [&]() -> IpqpResult {
            fail();
            return {};
        });
    }));
    EXPECT_FALSE(kept([&](QnLiftBridge &bridge) {
        QpProblem wrong = qp;
        wrong.be = Vec::Zero(2);
        InnerFailures f;
        EXPECT_EQ(inner_lift_of(InnerPlace::kQuasiNewton, &f, bridge, wrong), nullptr);
        EXPECT_EQ(f.count, 1);
    }));
}

// One function writes the semismooth engine's failed answer, for the engine itself and for the
// boundary: the escape is counted once, and only the marked formulation of the report is kept.
TEST(InnerBoundary, AFailedSemismoothAnswerIsWrittenOnce) {
    SsnResult answer;
    answer.status = QpStatus::kOptimal;
    answer.second_order.value = QpSecondOrder::kConvex;
    answer.second_order.diagnostics.convexity_basis = QpConvexityBasis::kStructural;
    answer.second_order.diagnostics.formulation = QpFormulation::kQuasiNewtonMixedLift;
    detail::QpSecondOrderReport kept;
    kept.diagnostics.formulation = QpFormulation::kQuasiNewtonMixedLift;

    SsnEngine::write_failed_answer(&answer, "the first");
    EXPECT_EQ(answer.status, QpStatus::kNumericalError);
    EXPECT_EQ(answer.escape_reason, SsnEscape::kSingular);
    EXPECT_EQ(answer.escape_detail, "the first");
    EXPECT_EQ(answer.counters.ssn_escapes, 1);
    EXPECT_EQ(answer.counters.ssn_escape_singular, 1);
    EXPECT_TRUE(answer.second_order == kept);

    // An answer that has escaped and was counted keeps its reason and its count.
    answer.escape_reason = SsnEscape::kIndefinite;
    SsnEngine::write_failed_answer(&answer, "the second");
    EXPECT_EQ(answer.escape_reason, SsnEscape::kIndefinite);
    EXPECT_EQ(answer.escape_detail, "the second");
    EXPECT_EQ(answer.counters.ssn_escapes, 1);
    EXPECT_EQ(answer.counters.ssn_escape_singular, 1);

    EXPECT_THROW(SsnEngine::write_failed_answer(nullptr, "nowhere"), std::invalid_argument);
}

// A SPLIT THAT THREW DROPS NO ROW. compute() refuses bounds of the wrong size by an exception.
TEST(InnerBoundary, ABasisThatThrewIsUndecidable) {
    const QpProblem qp = small_qp();
    EqualityBasis basis;
    InnerFailures f;
    inner_basis(InnerPlace::kBasis, &f, basis, qp.Ae, Vec(1), Vec(1));
    EXPECT_EQ(f.count, 1);
    EXPECT_EQ(basis.verdict(), EqualityBasisVerdict::kUndecidable);
    EXPECT_EQ(basis.refusal(), EqualityBasisRefusal::kCertificate);
    EXPECT_FALSE(basis.reduces());
    EXPECT_EQ(basis.me(), 1);
    EXPECT_EQ(basis.retained(), std::vector<Index>{0});
    EXPECT_EQ(basis.jacobian_hash(), EqualityBasis::hash_jacobian(qp.Ae));
}

// ---------------------------------------------------------------------------------------------
// THE CALLER'S OWN EXCEPTIONS, one test per kind of code the caller supplies. Each arrives as the
// type it was thrown as, with its text and its token, and the solver works afterwards.
// ---------------------------------------------------------------------------------------------
namespace {

void expect_the_callers_error(const std::function<void()> &solve, int token) {
    try {
        solve();
        ADD_FAILURE() << "nothing was thrown";
    } catch (const std::exception &e) {
        ASSERT_TRUE(typeid(e) == typeid(CallersError)) << e.what();
        EXPECT_STREQ(e.what(), "the caller's own words");
        EXPECT_EQ(static_cast<const CallersError &>(e).token, token);
    }
}

void model_evaluation(Evaluation kind) {
    for (const QpMode mode : {QpMode::kWalk, QpMode::kSsn, QpMode::kIpqp}) {
        for (const int nth : {1, 2}) {
            SCOPED_TRACE(nth);
            CircleProblem model;
            int seen = 0;
            model.on_evaluation = [&](Evaluation e) {
                if (e == kind && ++seen == nth) {
                    throw CallersError(100 + nth);
                }
            };
            SqpOptions o = quiet();
            o.qp_mode = mode;
            SqpSolver solver(o);
            expect_the_callers_error(
                [&] { (void)solver.solve(problem_ref(model), model.start_point()); }, 100 + nth);
            model.on_evaluation = nullptr;
            const SqpResult again = solver.solve(problem_ref(model), model.start_point());
            EXPECT_EQ(again.status, SolveStatus::kOptimal) << again.message;
        }
    }
}

} // namespace

TEST(InnerBoundaryCallers, TheObjective) { model_evaluation(Evaluation::kValue); }
TEST(InnerBoundaryCallers, TheGradient) { model_evaluation(Evaluation::kGradient); }
TEST(InnerBoundaryCallers, TheConstraints) { model_evaluation(Evaluation::kEqualities); }
TEST(InnerBoundaryCallers, TheJacobian) { model_evaluation(Evaluation::kJacobian); }
TEST(InnerBoundaryCallers, TheHessian) { model_evaluation(Evaluation::kHessian); }

TEST(InnerBoundaryCallers, TheIterationCallback) {
    for (const int at : {0, 1}) {
        CircleProblem model;
        SqpSolver solver(quiet());
        solver.set_iteration_callback([&](const IterationEvent &e) -> CallbackAction {
            if (e.iteration == at) {
                throw CallersError(200 + at);
            }
            return CallbackAction::kContinue;
        });
        expect_the_callers_error(
            [&] { (void)solver.solve(problem_ref(model), model.start_point()); }, 200 + at);
    }
}

TEST(InnerBoundaryCallers, TheStrategyFactory) {
    SqpOptions o = quiet();
    o.advanced.make_strategy = []() -> std::unique_ptr<GlobalizationStrategy> {
        throw CallersError(300);
    };
    CircleProblem model;
    SqpSolver solver(o);
    expect_the_callers_error([&] { (void)solver.solve(problem_ref(model), model.start_point()); },
                             300);
}

// THE TRACE SINK, called by the driver itself and, at five places, from inside the interior-point
// QP engine: there the exception crosses the boundary, and the engine's mark lets it pass.
namespace {

enum class SinkEvent {
    kBegin,
    kMode,
    kIter,
    kIpqpIter,
    kIpqpReg,
    kIpqpRestart,
    kIpqpCertify,
    kIpqpEscape
};

struct ThrowingSink final : TraceSink {
    SinkEvent at = SinkEvent::kIter;
    bool armed = true;
    int seen = 0;
    void see(SinkEvent e) {
        if (armed && e == at) {
            ++seen;
            throw CallersError(400 + static_cast<int>(at));
        }
    }
    void on_solve_begin(const SolveBeginTraceEvent &) override { see(SinkEvent::kBegin); }
    void on_qp_mode(const QpModeTraceEvent &) override { see(SinkEvent::kMode); }
    void on_iter(const IterTraceEvent &) override { see(SinkEvent::kIter); }
    void on_ipqp_iter(const IpqpIterTraceEvent &) override { see(SinkEvent::kIpqpIter); }
    void on_ipqp_reg(const IpqpRegTraceEvent &) override { see(SinkEvent::kIpqpReg); }
    void on_ipqp_restart(const IpqpRestartTraceEvent &) override { see(SinkEvent::kIpqpRestart); }
    void on_ipqp_certify(const IpqpCertifyTraceEvent &) override { see(SinkEvent::kIpqpCertify); }
    void on_ipqp_escape(const IpqpEscapeTraceEvent &) override { see(SinkEvent::kIpqpEscape); }
};

void sink_event(SinkEvent at, bool lifted) {
    SCOPED_TRACE(lifted ? "quasi-Newton lift" : "exact Hessian");
    SqpOptions o = quiet();
    o.qp_mode = QpMode::kIpqp;
    if (lifted) {
        o.hessian_mode = SqpHessianMode::kLbfgsDamped;
        o.advanced.max_lbfgs_full_memory_dimension = 0;
    }
    if (at == SinkEvent::kIpqpEscape) { // the engine runs out of iterations and says so
        o.advanced.ipqp.max_iterations = 1;
        o.advanced.ipqp.hard_max_iterations = 1;
    }
    LineProblem model(0.0, 0.0);
    ThrowingSink sink;
    sink.at = at;
    SqpSolver solver(o);
    solver.attach_trace(&sink);
    expect_the_callers_error([&] { (void)solver.solve(problem_ref(model), model.start_point()); },
                             400 + static_cast<int>(at));
    EXPECT_EQ(sink.seen, 1);
    sink.armed = false;
    const SqpResult again = solver.solve(problem_ref(model), model.start_point());
    EXPECT_EQ(again.status, SolveStatus::kOptimal) << again.message;
    EXPECT_EQ(again.message.find("ended in an exception"), std::string::npos) << again.message;
}

} // namespace

TEST(InnerBoundaryCallers, TheTraceSinkCalledByTheDriver) {
    for (const SinkEvent e : {SinkEvent::kBegin, SinkEvent::kMode, SinkEvent::kIter}) {
        sink_event(e, false);
    }
}
TEST(InnerBoundaryCallers, TheTraceSinkAtAnInteriorIteration) {
    sink_event(SinkEvent::kIpqpIter, false);
    sink_event(SinkEvent::kIpqpIter, true);
}
TEST(InnerBoundaryCallers, TheTraceSinkAtARegularizationChange) {
    sink_event(SinkEvent::kIpqpReg, false);
    sink_event(SinkEvent::kIpqpReg, true);
}
TEST(InnerBoundaryCallers, TheTraceSinkAtARestart) {
    sink_event(SinkEvent::kIpqpRestart, false);
    sink_event(SinkEvent::kIpqpRestart, true);
}
TEST(InnerBoundaryCallers, TheTraceSinkAtACertificate) {
    sink_event(SinkEvent::kIpqpCertify, false);
    sink_event(SinkEvent::kIpqpCertify, true);
}
TEST(InnerBoundaryCallers, TheTraceSinkAtAnEscape) {
    sink_event(SinkEvent::kIpqpEscape, false);
    sink_event(SinkEvent::kIpqpEscape, true);
}

// A DUMP FILE THAT CANNOT BE WRITTEN reaches the caller: the dump was asked for.
TEST(InnerBoundaryCallers, ADumpThatCannotBeWritten) {
    const std::filesystem::path file =
        std::filesystem::temp_directory_path() /
        ("hven_inner_boundary_" + std::to_string(std::random_device{}()));
    {
        std::ofstream(file) << "not a directory";
    }
    SqpOptions o = quiet();
    o.advanced.qp_dump_directory = (file / "dumps").string();
    o.advanced.qp_dump_policy = QpDumpPolicy::kAll;
    LineProblem model(0.0, 0.0);
    SqpSolver solver(o);
    try {
        (void)solver.solve(problem_ref(model), model.start_point());
        ADD_FAILURE() << "nothing was thrown";
    } catch (const std::runtime_error &e) {
        EXPECT_NE(std::string(e.what()).find("QP dump"), std::string::npos) << e.what();
    }
    std::filesystem::remove(file);
}

} // namespace hven
