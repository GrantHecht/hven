// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// THE BACKEND-FAILURE HALF OF THE EXCEPTION CONTRACT, THROUGH THE PUBLIC HANDLES
// (M8 B5 riders, R3 + R11). core/errors.h: a factorization failure the engine
// can report is a status; one it cannot is a BackendError, which propagates out
// of `solve` with the interrupted solve kept in last_result().
//
// No real backend fails on HS071, so the failures are injected through the
// linear layer's existing HVEN_TESTING seam (docs/testing.md), at the scope each
// injector is faithful for:
//   * AnalyzeFaultInjector is faithful in every scenario: it raises the
//     symbolic phase's failure instead of the backend call and before the new
//     session replaces the live one.
//   * FactorizeFaultInjector is faithful only on a session that has never
//     factorized successfully -- here, a fresh solver's very first (initial) KKT
//     factorization.
//   * SolveThrowInjector is faithful at any solve: it raises what the session
//     raises, in the place of the session's solve.
//
// Compiled into hven_solver_seam_tests, which recompiles the whole library with
// HVEN_TESTING and does not link hven::hven.

#include <exception>
#include <memory>
#include <stdexcept>
#include <string>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/core/errors.h>
#include <hven/detail/linear/fault_injection.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/ipm/ipm_solver_types.h>
#include <hven/model/problem.h>
#include <hven/sqp/sqp_solver.h>
#include <hven/sqp/sqp_solver_types.h>
#include <hven/trace/trace.h>

#include "model/support/hs071_problem.h"
#include "support/sqp_walk.h"

namespace {

using hven::test_support::with_sqp_walk;

using hven::BackendError;
using hven::Index;
using hven::IpmOptions;
using hven::IpmResult;
using hven::IpmSolver;
using hven::Problem;
using hven::QpMode;
using hven::SolveStatus;
using hven::SqpOptions;
using hven::SqpSolver;
using hven::StopReason;
using hven::Verbosity;
using hven::linear::detail::testing::AnalyzeFaultInjector;
using hven::linear::detail::testing::FactorizeFaultInjector;
using hven::linear::detail::testing::SolveThrowInjector;
using hven_model_tests::hs071_start;
using hven_model_tests::Hs071Problem;

// Process-global statics: disarmed by a guard, so a failed assertion never
// leaves the next test running under an injected fault.
struct BackendSeamArmedAnalyze {
    explicit BackendSeamArmedAnalyze(int code) {
        AnalyzeFaultInjector::injected_backend_code = code;
        AnalyzeFaultInjector::active = true;
    }
    ~BackendSeamArmedAnalyze() { AnalyzeFaultInjector::active = false; }
};

struct BackendSeamArmedFactorize {
    explicit BackendSeamArmedFactorize(int code) {
        FactorizeFaultInjector::injected_backend_code = code;
        FactorizeFaultInjector::active = true;
    }
    ~BackendSeamArmedFactorize() { FactorizeFaultInjector::active = false; }
};

// Every linear solve after the first `pass` ones fails.
struct BackendSeamArmedSolve {
    explicit BackendSeamArmedSolve(int pass) {
        SolveThrowInjector::reset();
        SolveThrowInjector::pass = pass;
        SolveThrowInjector::active = true;
    }
    ~BackendSeamArmedSolve() { SolveThrowInjector::reset(); }
};

// The injectors sit in the platform session's adapter, so these fixtures run on
// the sparse arm on purpose: kNever explicitly (M8 DN-3 flip; HS071's KKT patterns
// are below both engines' kAuto thresholds and would never reach the platform).
IpmOptions backend_seam_ipm() {
    IpmOptions o;
    o.common.verbosity = Verbosity::kSilent;
    o.linear.dense_policy = hven::linear::DensePolicy::kNever;
    return o;
}

SqpOptions backend_seam_sqp() {
    SqpOptions o = with_sqp_walk();
    o.common.verbosity = Verbosity::kSilent;
    o.linear.dense_policy = hven::linear::DensePolicy::kNever;
    return o;
}

// The interior-point engine's initial KKT factorization CAN be reported: a
// failed symbolic analysis there is a status, never the linear layer's
// "solve before a successful factorize()" precondition error.
TEST(BackendErrorSeam, AFailedInitialAnalysisIsAStatusOnTheInteriorPointEngine) {
    Problem problem(std::make_shared<Hs071Problem>());
    IpmSolver solver(backend_seam_ipm());
    IpmResult r;
    {
        const BackendSeamArmedAnalyze armed(-2);
        ASSERT_NO_THROW(r = solver.solve(problem, hs071_start()));
    }
    EXPECT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
    EXPECT_EQ(r.stop_reason, StopReason::kNone);
    EXPECT_NE(r.message.find("initial KKT factorization failed"), std::string::npos) << r.message;
    EXPECT_EQ(r.work.factorizations, 0) << "the analysis failed, so nothing was factorized";
    // Not left claiming the analysis: the next solve analyzes afresh and converges.
    const IpmResult again = solver.solve(problem, hs071_start());
    EXPECT_EQ(again.status, SolveStatus::kOptimal) << again.message;
}

// The same failed analysis, and the trace sink told of it throws: no status is formed,
// and the failed analysis is still not counted as done.
TEST(BackendErrorSeam, ASinkThatThrowsOnAFailedInitialAnalysisLeavesTheSolverUsable) {
    struct Sink : hven::TraceSink {
        void on_ipm_kkt_analysis(const hven::IpmKktAnalysisTraceEvent &) override {
            throw std::runtime_error("an exception of the sink");
        }
    } sink;
    Problem problem(std::make_shared<Hs071Problem>());
    IpmSolver solver(backend_seam_ipm());
    solver.attach_trace(&sink);
    {
        const BackendSeamArmedAnalyze armed(-2);
        EXPECT_THROW((void)solver.solve(problem, hs071_start()), std::runtime_error);
    }
    solver.attach_trace(nullptr);
    IpmResult again;
    ASSERT_NO_THROW(again = solver.solve(problem, hs071_start()));
    EXPECT_EQ(again.status, SolveStatus::kOptimal) << again.message;
}

// A numeric refusal of that first factorization (the injector's one faithful
// scenario: a session that never factorized) is the same status.
TEST(BackendErrorSeam, AFailedInitialFactorizationIsAStatusOnTheInteriorPointEngine) {
    Problem problem(std::make_shared<Hs071Problem>());
    IpmSolver solver(backend_seam_ipm());
    IpmResult r;
    {
        const BackendSeamArmedFactorize armed(-4);
        ASSERT_NO_THROW(r = solver.solve(problem, hs071_start()));
    }
    EXPECT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
    EXPECT_NE(r.message.find("initial KKT factorization failed"), std::string::npos) << r.message;
    EXPECT_NE(last_ran_phase(r)->kkt_factor_status, hven::IpmKktFactorStatus::kSuccess);
    EXPECT_EQ(r.work.factorizations, 1);
}

// The SQP's KKT factor reports a backend failure as a BackendError, which no
// status can carry: it propagates out of `solve` through the handle, and
// last_result() holds the interrupted solve.
TEST(BackendErrorSeam, ABackendErrorSurfacesThroughTheSqpHandleIntoLastResult) {
    Problem problem(std::make_shared<Hs071Problem>());
    SqpSolver solver(backend_seam_sqp());
    bool caught = false;
    {
        const BackendSeamArmedAnalyze armed(-2);
        try {
            (void)solver.solve(problem, hs071_start());
        } catch (const BackendError &e) {
            caught = true;
            EXPECT_NE(std::string(e.what()).find("backend error -2"), std::string::npos)
                << e.what();
        }
    }
    ASSERT_TRUE(caught) << "a BackendError, through the handle";
    const auto &partial = solver.last_result();
    EXPECT_EQ(partial.status, SolveStatus::kInterrupted);
    EXPECT_EQ(partial.stop_reason, StopReason::kException);
    EXPECT_NE(partial.message.find("interrupted by an exception that escaped the solve"),
              std::string::npos)
        << partial.message;
    EXPECT_NE(partial.message.find("backend error -2"), std::string::npos) << partial.message;
    ASSERT_EQ(partial.x.size(), 4);
    // THE BASIC GUARANTEE: injector disarmed, the same solver converges.
    EXPECT_EQ(solver.solve(problem, hs071_start()).status, SolveStatus::kOptimal);
}

// A factorization that the backend refuses for the matrix's numbers is another matter: the QP
// subproblem has failed, and `solve` returns. Without the equality basis, which would refuse or
// throw before the first subproblem.
TEST(BackendErrorSeam, AMatrixRefusedForItsNumbersIsAFailedSubproblemOfTheSqpEngine) {
    Problem problem(std::make_shared<Hs071Problem>());
    SqpOptions options = backend_seam_sqp();
    options.advanced.equality_basis = false;
#ifdef USE_ACCELERATE_SPARSE
    const std::string refused = "-2"; // SparseMatrixIsSingular
#else
    const std::string refused = "-4"; // a zero pivot
#endif
    {
        SqpSolver solver(options);
        hven::SqpResult r;
        {
            const BackendSeamArmedFactorize armed(std::stoi(refused));
            ASSERT_NO_THROW(r = solver.solve(problem, hs071_start()));
        }
        EXPECT_NE(r.status, SolveStatus::kInterrupted) << r.message;
        EXPECT_NE(r.status, SolveStatus::kInfeasible) << r.message;
        EXPECT_NE(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_NE(r.message.find("ended in an exception"), std::string::npos) << r.message;
        EXPECT_NE(r.message.find("backend error " + refused), std::string::npos) << r.message;
        EXPECT_EQ(solver.solve(problem, hs071_start()).status, SolveStatus::kOptimal);
    }
    SqpSolver solver(options);
    {
        const BackendSeamArmedFactorize armed(-99); // no backend's code
        EXPECT_THROW((void)solver.solve(problem, hs071_start()), BackendError);
    }
    EXPECT_EQ(solver.last_result().status, SolveStatus::kInterrupted);
    EXPECT_EQ(solver.solve(problem, hs071_start()).status, SolveStatus::kOptimal);
}

// What one solve did whose linear solves fail from number `pass` on.
enum class FailedSolveEnd {
    kNotReached,   ///< It has no more than `pass` linear solves.
    kBackendError, ///< The failure left `solve` as a BackendError.
    kReturned,     ///< An engine's own guard answered the failure, and `solve` returned.
};

// One solve with the failure from solve number `pass` on, and everything that must hold whatever
// the end: the type and the text, the interrupted solve in last_result(), no converted inner
// solve, and a solver that converges to the same point afterwards. `factorizations` is what the
// interrupted solve reports.
template <class Solver>
FailedSolveEnd solve_with_failed_solves(Solver &solver, int pass, Index &factorizations) {
    Problem problem(std::make_shared<Hs071Problem>());
    FailedSolveEnd end = FailedSolveEnd::kNotReached;
    {
        const BackendSeamArmedSolve armed(pass);
        try {
            const auto r = solver.solve(problem, hs071_start());
            if (SolveThrowInjector::thrown > 0) {
                end = FailedSolveEnd::kReturned;
                EXPECT_EQ(r.message.find("ended in an exception"), std::string::npos)
                    << "a backend failure was answered as a failed subproblem: " << r.message;
            }
        } catch (const BackendError &e) {
            end = FailedSolveEnd::kBackendError;
            EXPECT_EQ(std::string(e.what()), SolveThrowInjector::kText);
        } catch (const std::exception &e) {
            ADD_FAILURE() << "not a BackendError: " << e.what();
        }
    }
    if (end == FailedSolveEnd::kBackendError) {
        const auto &partial = solver.last_result();
        EXPECT_EQ(partial.status, SolveStatus::kInterrupted);
        EXPECT_EQ(partial.stop_reason, StopReason::kException);
        EXPECT_NE(partial.message.find(SolveThrowInjector::kText), std::string::npos)
            << partial.message;
        EXPECT_EQ(partial.x.size(), 4);
        EXPECT_TRUE(partial.x.allFinite());
        EXPECT_GT(partial.work.objective_evals, 0);
        factorizations = partial.work.factorizations;
    }
    const auto again = solver.solve(problem, hs071_start());
    EXPECT_EQ(again.status, SolveStatus::kOptimal) << again.message;
    EXPECT_NEAR(again.f, 17.0140173, 1e-5);
    return end;
}

TEST(BackendErrorSeam, AFailedSolveLeavesTheInteriorPointEngineAsABackendError) {
    IpmSolver solver(backend_seam_ipm());
    int failed = 0;
    for (;; ++failed) {
        SCOPED_TRACE(failed);
        Index factorizations = 0;
        const FailedSolveEnd end = solve_with_failed_solves(solver, failed, factorizations);
        if (end == FailedSolveEnd::kNotReached || HasFailure()) {
            break;
        }
        ASSERT_EQ(end, FailedSolveEnd::kBackendError) << "this engine has no guard of its own";
        EXPECT_GT(factorizations, 0) << "last_result() counts the work spent";
    }
    EXPECT_GE(failed, 5) << "at least one solve in each iteration";
}

// No step of a failed solve, nor of the one before it, is taken: the interrupted result holds the
// last iterate reported before the failure, bit for bit (the start point where none was).
TEST(BackendErrorSeam, AFailedSolveAppliesNoStepOnTheInteriorPointEngine) {
    IpmSolver solver(backend_seam_ipm());
    hven::Vec last;
    solver.set_iteration_callback([&last](const hven::IterationEvent &event) {
        last = event.x;
        return hven::CallbackAction::kContinue;
    });
    int failed = 0;
    for (;; ++failed) {
        SCOPED_TRACE(failed);
        Problem problem(std::make_shared<Hs071Problem>());
        last = hs071_start();
        bool threw = false;
        {
            const BackendSeamArmedSolve armed(failed);
            try {
                (void)solver.solve(problem, hs071_start());
                EXPECT_EQ(SolveThrowInjector::thrown, 0) << "a failure the solve kept to itself";
            } catch (const BackendError &) {
                threw = true;
            }
        }
        if (!threw) {
            break;
        }
        const auto &partial = solver.last_result();
        ASSERT_EQ(partial.x.size(), last.size());
        EXPECT_TRUE((partial.x.array() == last.array()).all())
            << partial.x.transpose() << " / " << last.transpose();
    }
    EXPECT_GE(failed, 5) << "at least one solve in each iteration";
}

// The QP engines run inside the driver's inner boundary (detail/sqp/inner_boundary.h), which lets
// a BackendError pass and answers any other exception as a failed subproblem. Some places of the
// engines guard a solve of their own and go on without it; there `solve` returns.
TEST(BackendErrorSeam, AFailedSolveLeavesTheSqpEngineAsABackendErrorAndIsNoFailedSubproblem) {
    for (const QpMode mode : {QpMode::kWalk, QpMode::kSsn, QpMode::kIpqp}) {
        SCOPED_TRACE(static_cast<int>(mode));
        SqpOptions options = backend_seam_sqp();
        options.qp_mode = mode;
        SqpSolver solver(options);
        int left = 0;
        for (int pass = 0;; ++pass) {
            SCOPED_TRACE(pass);
            Index factorizations = 0;
            const FailedSolveEnd end = solve_with_failed_solves(solver, pass, factorizations);
            if (end == FailedSolveEnd::kNotReached || HasFailure()) {
                break;
            }
            left += end == FailedSolveEnd::kBackendError ? 1 : 0;
        }
        if (HasFailure()) {
            return;
        }
        EXPECT_GE(left, 5);
    }
}

// A KNOWN GAP, pinned as it is: last_result() is to hold the work spent, but a subproblem engine's
// counters reach the solve's only when it returns. The walk or IPQP that this failure leaves has
// factorized once and 0 is reported; in the SSN mode the SSN engine's own is there and the walk's
// after it is missing. Without the equality basis, whose own solves would fail first.
TEST(BackendErrorSeam, AnInterruptedSqpSolveDoesNotCountTheLeftEnginesFactorizations) {
    for (const QpMode mode : {QpMode::kWalk, QpMode::kSsn, QpMode::kIpqp}) {
        SCOPED_TRACE(static_cast<int>(mode));
        SqpOptions options = backend_seam_sqp();
        options.qp_mode = mode;
        options.advanced.equality_basis = false;
        SqpSolver solver(options);
        Index factorizations = -1;
        EXPECT_EQ(solve_with_failed_solves(solver, 0, factorizations),
                  FailedSolveEnd::kBackendError);
        EXPECT_EQ(factorizations, mode == QpMode::kSsn ? 1 : 0);
    }
}

} // namespace
