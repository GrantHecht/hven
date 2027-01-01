// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// Best-so-far and the kStopReturnBest action, on both engines
// (docs/notes/2026-11-m8-ap5-interface-design.md sections 3.3 and 3.6):
//
//   - kStopReturnBest -> the primary point IS best_iterate and
//       returned_best_iterate is set; a stop at an improving IPM point returns
//       that point as best (stop-path tracking). The empty-tracker fallback (the
//       shown point, returned_best_iterate false) is a defence no fixture reaches:
//       the first finite iterate of a caller's solve is always recorded.
//   - armed-and-unfired == unarmed, counter for counter, on a non-converging
//       exit (where best_iterate is built) and through the restoration-entering
//       IPM fixtures; the SQP restoration half is in test_callback.cpp.
//   - snapshot(): a deep copy that survives the event and the solve.
//
// best_iterate is checked against the engines' OWN established best paths: on a
// solve that returns its best (IpmOptions::return_best,
// SqpOptions::return_best_on_max_iterations) the primary fields and best_iterate
// come from different code and must agree bit for bit.

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/core/errors.h>
#include <hven/core/stop.h>
#include <hven/detail/solver/result_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/ipm/ipm_solver_types.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>
#include <hven/solver/solve_result.h>
#include <hven/sqp/sqp_solver.h>
#include <hven/sqp/sqp_solver_types.h>

#include "model/support/hs071_problem.h"
#include "support/build_fp_mode.h"

namespace {

using hven::CallbackAction;
using hven::Index;
using hven::IpmOptions;
using hven::IpmResult;
using hven::IpmSolver;
using hven::IterationEvent;
using hven::IterationPayload;
using hven::IterationSnapshot;
using hven::Problem;
using hven::snapshot;
using hven::SolveBudget;
using hven::SolveResult;
using hven::SolveStatus;
using hven::SqpOptions;
using hven::SqpResult;
using hven::SqpSolver;
using hven::StopReason;
using hven::StopSource;
using hven::Verbosity;
using hven_model_tests::hs071_start;
using hven_model_tests::Hs071Problem;

enum class Engine { kIpm, kSqp };

const char *name(Engine e) { return e == Engine::kIpm ? "ipm" : "sqp"; }

constexpr Engine kEngines[] = {Engine::kIpm, Engine::kSqp};

IpmOptions quiet_ipm() {
    IpmOptions o;
    o.common.verbosity = Verbosity::kSilent;
    return o;
}

SqpOptions quiet_sqp() {
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    return o;
}

bool bit_equal(const Eigen::VectorXd &a, const Eigen::VectorXd &b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (Eigen::Index i = 0; i < a.size(); ++i) {
        if (std::bit_cast<std::uint64_t>(a[i]) != std::bit_cast<std::uint64_t>(b[i])) {
            return false;
        }
    }
    return true;
}

bool same_scalar(double a, double b) {
    return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
}

// An absent member equals only an absent one; present ones compare as above.
bool same_scalar(const std::optional<double> &a, const std::optional<double> &b) {
    return a.has_value() == b.has_value() && (!a || same_scalar(*a, *b));
}

// The invariant of SolveResult::best_iterate, both engines: a returned best implies a
// published one.
void expect_best_invariant(const SolveResult &r) {
    if (r.returned_best_iterate) {
        EXPECT_TRUE(r.best_iterate.has_value()) << r.message;
    }
}

// One solve on a fresh solver of the named engine. `cap` caps the major count
// (0: the default cap); `return_best` turns the engine's own option on; `cb`, when
// engaged, is installed as the iteration callback.
SolveResult solve(Engine e, Index cap, bool return_best,
                  const hven::IterationCallback &cb = nullptr, SolveBudget budget = {}) {
    Problem problem(std::make_shared<Hs071Problem>());
    if (e == Engine::kIpm) {
        IpmOptions o = quiet_ipm();
        o.common.return_best =
            return_best ? hven::ReturnBest::kOnAnyNonOptimal : hven::ReturnBest::kNever;
        if (cap > 0) {
            o.common.max_iterations = cap;
        }
        IpmSolver solver(o);
        if (cb) {
            solver.set_iteration_callback(cb);
        }
        SolveResult r = solver.solve(problem, hs071_start(), {}, budget);
        expect_best_invariant(r);
        return r;
    }
    SqpOptions o = quiet_sqp();
    o.common.return_best = return_best ? hven::ReturnBest::kOnLimit : hven::ReturnBest::kNever;
    if (cap > 0) {
        o.common.max_iterations = cap;
    }
    SqpSolver solver(o);
    if (cb) {
        solver.set_iteration_callback(cb);
    }
    SolveResult r = solver.solve(problem, hs071_start(), {}, budget);
    expect_best_invariant(r);
    return r;
}

const hven::IterationCallback kReadOnly = [](const IterationEvent &) {
    return CallbackAction::kContinue;
};

// The primary point of `r` and `best` are the same point, field for field.
void expect_primary_is(const SolveResult &r, const IterationSnapshot &best) {
    EXPECT_TRUE(bit_equal(r.x, best.x));
    EXPECT_TRUE(bit_equal(r.lambda, best.lambda));
    EXPECT_TRUE(bit_equal(r.z, best.z));
    EXPECT_TRUE(bit_equal(r.g, best.g));
    EXPECT_TRUE(same_scalar(r.f, best.f)) << r.f << " vs " << best.f;
    EXPECT_TRUE(same_scalar(r.stationarity, best.stationarity))
        << r.stationarity << " vs " << best.stationarity;
    EXPECT_TRUE(same_scalar(r.feasibility, best.feasibility))
        << r.feasibility << " vs " << best.feasibility;
    EXPECT_TRUE(same_scalar(r.complementarity, best.complementarity))
        << r.complementarity << " vs " << best.complementarity;
    // The caller-space row views are filled on a best iterate (composed by the engine).
    EXPECT_EQ(best.row_violation.size(), best.g.size());
    ASSERT_EQ(best.z_lower.size(), r.z.size());
    ASSERT_EQ(best.z_upper.size(), r.z.size());
    EXPECT_LE((best.z_lower - best.z_upper - r.z).lpNorm<Eigen::Infinity>(),
              1e-12 * (1.0 + r.z.lpNorm<Eigen::Infinity>()));
    EXPECT_TRUE(best.ipm.has_value() != best.sqp.has_value());
}

} // namespace

// ---------------------------------------------------------------------------
// KStopReturnBest.
// ---------------------------------------------------------------------------

TEST(BestIterate, T7aAStopReturnBestOnTheFirstEventReturnsThatPointAsBest) {
    for (const Engine e : kEngines) {
        SCOPED_TRACE(name(e));
        std::optional<IterationSnapshot> first;
        const SolveResult r = solve(e, 0, false, [&](const IterationEvent &ev) {
            if (ev.iteration != 0) {
                return CallbackAction::kContinue;
            }
            first = snapshot(ev);
            return CallbackAction::kStopReturnBest;
        });
        ASSERT_TRUE(first.has_value());
        EXPECT_EQ(r.status, SolveStatus::kInterrupted);
        EXPECT_EQ(r.stop_reason, StopReason::kCallbackStop);
        EXPECT_TRUE(r.returned_best_iterate) << r.message;
        EXPECT_FALSE(r.returned_pre_restoration_point);
        ASSERT_TRUE(r.best_iterate.has_value());
        const IterationSnapshot &best = *r.best_iterate;
        // The stop-path tracking: the first event's point is the best, on the IPM
        // although the ordinary tracker had not yet run.
        EXPECT_EQ(best.iteration, 0);
        EXPECT_FALSE(best.recovering);
        EXPECT_TRUE(bit_equal(best.x, first->x));
        EXPECT_TRUE(bit_equal(best.lambda, first->lambda));
        EXPECT_TRUE(bit_equal(best.z, first->z));
        EXPECT_TRUE(same_scalar(best.f, first->f));
        EXPECT_EQ(best.g.size(), 2);
        expect_primary_is(r, best);
        EXPECT_NE(r.message.find("returned the best iterate"), std::string::npos) << r.message;
    }
}

TEST(BestIterate, T7bAStopReturnBestAfterSeveralEventsReturnsTheBestOfThem) {
    for (const Engine e : kEngines) {
        SCOPED_TRACE(name(e));
        std::vector<IterationSnapshot> seen;
        const SolveResult r = solve(e, 0, false, [&](const IterationEvent &ev) {
            seen.push_back(snapshot(ev));
            return ev.iteration == 3 ? CallbackAction::kStopReturnBest : CallbackAction::kContinue;
        });
        ASSERT_EQ(r.status, SolveStatus::kInterrupted);
        ASSERT_TRUE(r.returned_best_iterate) << r.message;
        ASSERT_TRUE(r.best_iterate.has_value());
        expect_primary_is(r, *r.best_iterate);
        // The best is a delivered iterate: its point is one event's point.
        bool found = false;
        for (const IterationSnapshot &s : seen) {
            if (s.iteration == r.best_iterate->iteration && bit_equal(s.x, r.best_iterate->x)) {
                found = true;
                // And it carries that event's own scalars.
                EXPECT_TRUE(same_scalar(s.f, r.best_iterate->f));
                EXPECT_TRUE(same_scalar(s.step_norm, r.best_iterate->step_norm));
                EXPECT_EQ(s.ipm.has_value(), r.best_iterate->ipm.has_value());
                EXPECT_EQ(s.sqp.has_value(), r.best_iterate->sqp.has_value());
            }
        }
        EXPECT_TRUE(found) << "best_iterate is not the point of any delivered event";
    }
}

TEST(BestIterate, AStopReturnBestOnTheConvergingRowLosesToConvergence) {
    for (const Engine e : kEngines) {
        SCOPED_TRACE(name(e));
        const SolveResult reference = solve(e, 0, false, kReadOnly);
        ASSERT_EQ(reference.status, SolveStatus::kOptimal);
        const Index last = reference.iterations;
        const SolveResult r = solve(e, 0, false, [&](const IterationEvent &ev) {
            return ev.iteration >= last ? CallbackAction::kStopReturnBest
                                        : CallbackAction::kContinue;
        });
        EXPECT_EQ(r.status, SolveStatus::kOptimal);
        EXPECT_FALSE(r.returned_best_iterate);
        EXPECT_FALSE(r.best_iterate.has_value());
        EXPECT_TRUE(bit_equal(r.x, reference.x));
    }
}

// ---------------------------------------------------------------------------
// best_iterate against the engines' own return-best exit.
// ---------------------------------------------------------------------------

TEST(BestIterate, BestIterateEqualsThePrimaryPointOnTheEnginesOwnReturnBestExit) {
    for (const Engine e : kEngines) {
        for (const Index cap : {2, 3}) {
            SCOPED_TRACE(std::string(name(e)) + " cap " + std::to_string(cap));
            const SolveResult r = solve(e, cap, true);
            ASSERT_EQ(r.status, SolveStatus::kIterationLimit);
            ASSERT_TRUE(r.returned_best_iterate) << r.message;
            ASSERT_TRUE(r.best_iterate.has_value())
                << "the return-best option arms the tracker with no callback and no token";
            expect_primary_is(r, *r.best_iterate);
            EXPECT_FALSE(r.best_iterate->recovering);
        }
    }
}

TEST(BestIterate, AnArmedSolveWithTheOptionOffReportsTheSameBestWithoutSubstituting) {
    for (const Engine e : kEngines) {
        for (const Index cap : {2, 3}) {
            SCOPED_TRACE(std::string(name(e)) + " cap " + std::to_string(cap));
            const SolveResult with_option = solve(e, cap, true);
            const SolveResult armed = solve(e, cap, false, kReadOnly);
            ASSERT_EQ(armed.status, SolveStatus::kIterationLimit);
            EXPECT_FALSE(armed.returned_best_iterate);
            ASSERT_TRUE(armed.best_iterate.has_value());
            ASSERT_TRUE(with_option.best_iterate.has_value());
            // The same tracker, whatever armed it.
            EXPECT_EQ(armed.best_iterate->iteration, with_option.best_iterate->iteration);
            EXPECT_TRUE(bit_equal(armed.best_iterate->x, with_option.best_iterate->x));
            EXPECT_TRUE(bit_equal(armed.best_iterate->lambda, with_option.best_iterate->lambda));
            EXPECT_TRUE(bit_equal(armed.best_iterate->z, with_option.best_iterate->z));
            EXPECT_TRUE(bit_equal(armed.best_iterate->g, with_option.best_iterate->g));
            // And the primary is the last iterate, not the substitution.
            expect_primary_is(with_option, *armed.best_iterate);
        }
    }
}

TEST(BestIterate, ATokenAloneArmsTheTracker) {
    for (const Engine e : kEngines) {
        SCOPED_TRACE(name(e));
        StopSource source; // never requested
        SolveBudget budget;
        budget.stop = source.token();
        const SolveResult r = solve(e, 3, false, nullptr, budget);
        ASSERT_EQ(r.status, SolveStatus::kIterationLimit);
        ASSERT_TRUE(r.best_iterate.has_value());
        EXPECT_FALSE(r.returned_best_iterate);
        // The same best as the option's, scalars included (the step that reached it is
        // taken when a token alone arms the tracker, with no callback installed).
        const SolveResult with_option = solve(e, 3, true);
        const SolveResult with_callback = solve(e, 3, false, kReadOnly);
        ASSERT_TRUE(with_option.best_iterate.has_value());
        ASSERT_TRUE(with_callback.best_iterate.has_value());
        for (const SolveResult *other : {&with_option, &with_callback}) {
            EXPECT_EQ(r.best_iterate->iteration, other->best_iterate->iteration);
            EXPECT_TRUE(same_scalar(r.best_iterate->step_norm, other->best_iterate->step_norm));
            EXPECT_TRUE(bit_equal(r.best_iterate->x, other->best_iterate->x));
        }
        if (e == Engine::kIpm && r.best_iterate->iteration > 0) {
            ASSERT_TRUE(r.best_iterate->step_norm.has_value()) << "a step reached it";
            EXPECT_GT(*r.best_iterate->step_norm, 0.0) << "a step reached it";
        }
    }
}

TEST(BestIterate, NothingIsTrackedAndNothingReportedWhenNothingIsArmed) {
    for (const Engine e : kEngines) {
        SCOPED_TRACE(name(e));
        const SolveResult r = solve(e, 3, false);
        ASSERT_EQ(r.status, SolveStatus::kIterationLimit);
        EXPECT_FALSE(r.best_iterate.has_value());
    }
}

TEST(BestIterate, AnOptimalSolveCarriesNoBestIterate) {
    for (const Engine e : kEngines) {
        SCOPED_TRACE(name(e));
        const SolveResult r = solve(e, 0, true, kReadOnly);
        ASSERT_EQ(r.status, SolveStatus::kOptimal);
        EXPECT_FALSE(r.best_iterate.has_value());
        EXPECT_FALSE(r.returned_best_iterate);
    }
}

TEST(BestIterate, ATokenStopReturnsTheCurrentPointAndReportsTheBestSeparately) {
    for (const Engine e : kEngines) {
        SCOPED_TRACE(name(e));
        StopSource source;
        SolveBudget budget;
        budget.stop = source.token();
        std::vector<IterationSnapshot> seen;
        const SolveResult r = solve(
            e, 0, false,
            [&](const IterationEvent &ev) {
                seen.push_back(snapshot(ev));
                if (ev.iteration == 3) {
                    source.request_stop();
                }
                return CallbackAction::kContinue;
            },
            budget);
        ASSERT_EQ(r.status, SolveStatus::kInterrupted);
        EXPECT_EQ(r.stop_reason, StopReason::kStopRequested);
        EXPECT_FALSE(r.returned_best_iterate);
        ASSERT_FALSE(seen.empty());
        EXPECT_TRUE(bit_equal(r.x, seen.back().x)) << "a token stop returns the current iterate";
        ASSERT_TRUE(r.best_iterate.has_value());
        EXPECT_LE(r.best_iterate->iteration, seen.back().iteration);
    }
}

// ---------------------------------------------------------------------------
// Armed-and-unfired is the unarmed solve where best_iterate is built.
// ---------------------------------------------------------------------------

TEST(BestIterate, T9ATrackerArmedByACallbackAndATokenMovesNoCounter) {
    for (const Engine e : kEngines) {
        for (const Index cap : {2, 4, 0}) {
            SCOPED_TRACE(std::string(name(e)) + " cap " + std::to_string(cap));
            const SolveResult plain = solve(e, cap, false);
            StopSource source;
            SolveBudget budget;
            budget.stop = source.token();
            const SolveResult armed = solve(e, cap, false, kReadOnly, budget);
            EXPECT_EQ(armed.status, plain.status);
            EXPECT_EQ(armed.stop_reason, plain.stop_reason);
            EXPECT_EQ(armed.message, plain.message);
            EXPECT_EQ(armed.iterations, plain.iterations);
            EXPECT_EQ(armed.work.objective_evals, plain.work.objective_evals);
            EXPECT_EQ(armed.work.gradient_evals, plain.work.gradient_evals);
            EXPECT_EQ(armed.work.constraint_evals, plain.work.constraint_evals);
            EXPECT_EQ(armed.work.jacobian_evals, plain.work.jacobian_evals);
            EXPECT_EQ(armed.work.hessian_evals, plain.work.hessian_evals);
            EXPECT_EQ(armed.work.factorizations, plain.work.factorizations);
            EXPECT_TRUE(bit_equal(armed.x, plain.x));
            EXPECT_TRUE(bit_equal(armed.lambda, plain.lambda));
            EXPECT_TRUE(bit_equal(armed.z, plain.z));
            EXPECT_TRUE(bit_equal(armed.g, plain.g));
            EXPECT_TRUE(same_scalar(armed.f, plain.f));
            EXPECT_TRUE(same_scalar(armed.stationarity, plain.stationarity));
            EXPECT_TRUE(same_scalar(armed.feasibility, plain.feasibility));
            EXPECT_TRUE(same_scalar(armed.complementarity, plain.complementarity));
            EXPECT_EQ(armed.best_iterate.has_value(), plain.status != SolveStatus::kOptimal &&
                                                          plain.status != SolveStatus::kAcceptable);
        }
    }
}

TEST(BestIterate, T9TheReturnBestOptionOutcomeDoesNotDependOnAnAttachedCallback) {
    for (const Engine e : kEngines) {
        SCOPED_TRACE(name(e));
        const SolveResult alone = solve(e, 3, true);
        const SolveResult attached = solve(e, 3, true, kReadOnly);
        EXPECT_EQ(attached.status, alone.status);
        EXPECT_EQ(attached.iterations, alone.iterations);
        EXPECT_EQ(attached.returned_best_iterate, alone.returned_best_iterate);
        EXPECT_TRUE(bit_equal(attached.x, alone.x));
        EXPECT_TRUE(bit_equal(attached.lambda, alone.lambda));
        EXPECT_TRUE(same_scalar(attached.f, alone.f));
        ASSERT_TRUE(alone.best_iterate.has_value());
        ASSERT_TRUE(attached.best_iterate.has_value());
        EXPECT_TRUE(bit_equal(attached.best_iterate->x, alone.best_iterate->x));
    }
}

// ---------------------------------------------------------------------------
// A deep copy.
// ---------------------------------------------------------------------------

TEST(BestIterate, T12ASnapshotOutlivesTheEventAndTheSolveAndMatchesTheEvent) {
    for (const Engine e : kEngines) {
        SCOPED_TRACE(name(e));
        struct Pair {
            IterationSnapshot snap;
            Eigen::VectorXd x, lambda, z;
            double f, stationarity;
        };
        std::vector<Pair> pairs;
        const SolveResult r = solve(e, 0, false, [&](const IterationEvent &ev) {
            pairs.push_back({snapshot(ev), ev.x, ev.lambda, ev.z, ev.f, ev.stationarity});
            return CallbackAction::kContinue;
        });
        ASSERT_EQ(r.status, SolveStatus::kOptimal);
        ASSERT_FALSE(pairs.empty());
        for (const Pair &p : pairs) {
            EXPECT_EQ(p.snap.x.size(), 4);
            EXPECT_TRUE(bit_equal(p.snap.x, p.x));
            EXPECT_TRUE(bit_equal(p.snap.lambda, p.lambda));
            EXPECT_TRUE(bit_equal(p.snap.z, p.z));
            EXPECT_TRUE(same_scalar(p.snap.f, p.f));
            EXPECT_TRUE(same_scalar(p.snap.stationarity, p.stationarity));
            EXPECT_EQ(p.snap.g.size(), 0) << "an event carries no row values";
        }
    }
}

TEST(BestIterate, T12ASnapshotOfAScalarsOnlyEventHasNoVectors) {
    Problem problem(std::make_shared<Hs071Problem>());
    IpmSolver solver(quiet_ipm());
    std::vector<IterationSnapshot> seen;
    solver.set_iteration_callback(
        [&](const IterationEvent &ev) {
            seen.push_back(snapshot(ev));
            return CallbackAction::kContinue;
        },
        IterationPayload::kScalars);
    const IpmResult r = solver.solve(problem, hs071_start());
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    ASSERT_FALSE(seen.empty());
    for (const IterationSnapshot &s : seen) {
        EXPECT_EQ(s.x.size(), 0);
        EXPECT_EQ(s.lambda.size(), 0);
        EXPECT_EQ(s.z.size(), 0);
        EXPECT_TRUE(std::isnan(s.stationarity));
        EXPECT_TRUE(s.ipm.has_value());
    }
}

// ---------------------------------------------------------------------------
// Further best-iterate pins.
// ---------------------------------------------------------------------------

namespace {

// HS071 with x3 fixed: the interior-point engine solves the reduced space and
// expands the point back. Rows stay interleaved (the inequality is row 0, the
// equality row 1).
struct FixedHs071 final : Hs071Problem {
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        Hs071Problem::bounds(xl, xu, gl, gu);
        xl[2] = xu[2] = 3.5;
    }
};

Eigen::VectorXd fixed_start() {
    Eigen::VectorXd x = hs071_start();
    x[2] = 3.5;
    return x;
}

// min 1e10 (a constant) s.t. x0 + x1 = 1: every iterate's objective is exactly
// the old "nothing recorded" sentinel.
struct ConstantObjective final : hven::Nlp {
    hven::NlpDimensions dimensions() const override {
        return {.n = 2, .m = 1, .jacobian_nonzeros = 2, .hessian_nonzeros = 2};
    }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl << -10.0, -10.0;
        xu << 10.0, 10.0;
        gl << 1.0;
        gu << 1.0;
    }
    double eval_f(hven::ConstVecRef) const override { return 1.0e10; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override { g.setZero(); }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g << x[0] + x[1]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v.setOnes(); }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef, hven::VecRef v) const override {
        v.setZero();
    }
};

// Every field of `best` equals the event snapshot's, lambda and z included.
void expect_snapshot_equals(const IterationSnapshot &best, const IterationSnapshot &ev) {
    EXPECT_EQ(best.iteration, ev.iteration);
    EXPECT_TRUE(bit_equal(best.x, ev.x));
    EXPECT_TRUE(bit_equal(best.lambda, ev.lambda));
    EXPECT_TRUE(bit_equal(best.z, ev.z));
    if (hven::test_support::kSaferFast) {
        EXPECT_NEAR(best.f, ev.f, 1e-14 * std::abs(ev.f)); // equal to rounding
    } else {
        EXPECT_TRUE(same_scalar(best.f, ev.f)) << best.f << " vs " << ev.f;
    }
    EXPECT_TRUE(same_scalar(best.stationarity, ev.stationarity));
    EXPECT_TRUE(same_scalar(best.feasibility, ev.feasibility));
    EXPECT_TRUE(same_scalar(best.complementarity, ev.complementarity));
    EXPECT_TRUE(same_scalar(best.step_norm, ev.step_norm));
    // The caller-space row views, where the event carried them (a kAll event).
    if (ev.g.size() != 0 || ev.z_lower.size() != 0) {
        EXPECT_TRUE(bit_equal(best.g, ev.g));
        EXPECT_TRUE(bit_equal(best.row_violation, ev.row_violation));
        EXPECT_TRUE(bit_equal(best.z_lower, ev.z_lower));
        EXPECT_TRUE(bit_equal(best.z_upper, ev.z_upper));
    }
    ASSERT_EQ(best.ipm.has_value(), ev.ipm.has_value());
    ASSERT_EQ(best.sqp.has_value(), ev.sqp.has_value());
    if (best.ipm && ev.ipm) {
        EXPECT_EQ(best.ipm->phase, ev.ipm->phase);
        // Two division sites under the build's relaxed floating-point mode (the
        // sanitizer builds round them one ulp apart): equal to rounding.
        EXPECT_NEAR(best.ipm->mu, ev.ipm->mu, 1e-14 * std::abs(ev.ipm->mu))
            << "iteration " << best.iteration;
        EXPECT_TRUE(same_scalar(best.ipm->alpha_primal, ev.ipm->alpha_primal));
        EXPECT_TRUE(same_scalar(best.ipm->alpha_dual, ev.ipm->alpha_dual));
        EXPECT_TRUE(same_scalar(best.ipm->regularization_primal, ev.ipm->regularization_primal));
        EXPECT_TRUE(same_scalar(best.ipm->regularization_dual, ev.ipm->regularization_dual));
        EXPECT_EQ(best.ipm->inertia_corrections, ev.ipm->inertia_corrections);
        EXPECT_EQ(best.ipm->line_search_trials, ev.ipm->line_search_trials);
    }
    if (best.sqp && ev.sqp) {
        EXPECT_EQ(best.sqp->depth, ev.sqp->depth);
        EXPECT_TRUE(same_scalar(best.sqp->trust_radius, ev.sqp->trust_radius));
        EXPECT_TRUE(same_scalar(best.sqp->violation_l1, ev.sqp->violation_l1));
        EXPECT_TRUE(same_scalar(best.sqp->regularization_dual, ev.sqp->regularization_dual));
        EXPECT_EQ(best.sqp->qp_solved, ev.sqp->qp_solved);
        EXPECT_EQ(best.sqp->qp_status, ev.sqp->qp_status);
        EXPECT_EQ(best.sqp->qp_minor_iterations, ev.sqp->qp_minor_iterations);
        EXPECT_EQ(best.sqp->active_set_size, ev.sqp->active_set_size);
        EXPECT_EQ(best.sqp->verdict, ev.sqp->verdict);
        EXPECT_EQ(best.sqp->elastic, ev.sqp->elastic);
    }
}

const IterationSnapshot *event_at(const std::vector<IterationSnapshot> &seen, Index iteration) {
    for (const IterationSnapshot &s : seen) {
        if (s.iteration == iteration) {
            return &s;
        }
    }
    return nullptr;
}

} // namespace

// A return-best solve that ends kAcceptable substitutes the best, so the
// result must publish it.
TEST(BestIterate, AnAcceptableReturnBestSolvePublishesTheBestItSubstituted) {
    Problem problem(std::make_shared<Hs071Problem>());
    IpmOptions o = quiet_ipm();
    o.common.return_best = hven::ReturnBest::kOnAnyNonOptimal;
    o.common.optimality_tol = 1.0e-16;
    o.common.feasibility_tol = 1.0e-16;
    o.termination.complementarity_tol = 1.0e-16;
    o.termination.acceptable_iterations = 2;
    IpmSolver solver(o);
    const IpmResult r = solver.solve(problem, hs071_start());
    ASSERT_EQ(r.status, SolveStatus::kAcceptable) << r.message;
    ASSERT_TRUE(r.returned_best_iterate);
    ASSERT_TRUE(r.best_iterate.has_value());
    expect_primary_is(r, *r.best_iterate);
}

namespace {

// min 100 (x2 - x1^2)^2 + (1 - x1)^2, not defined for x1 > -0.7. With `row`, the row
// 4 x1 + x2 <= 1e6, never active: its columns differ, so column scaling installs factors.
struct RosenbrockBehindAWall final : hven::Nlp {
    explicit RosenbrockBehindAWall(bool row = false) : row(row) {}
    bool row;
    hven::NlpDimensions dimensions() const override { return {2, row ? 1 : 0, row ? 2 : 0, 3}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl.setConstant(-hven::kInfinity);
        xu.setConstant(hven::kInfinity);
        if (row) {
            gl[0] = -hven::kInfinity;
            gu[0] = 1.0e6;
        }
    }
    double eval_f(hven::ConstVecRef x) const override {
        if (x[0] > -0.7) {
            throw hven::EvaluationError("not defined here");
        }
        const double t = x[1] - x[0] * x[0];
        return 100.0 * t * t + (1.0 - x[0]) * (1.0 - x[0]);
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef out) const override {
        const double t = x[1] - x[0] * x[0];
        out << -400.0 * x[0] * t - 2.0 * (1.0 - x[0]), 200.0 * t;
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef out) const override {
        if (row) {
            out[0] = 4.0 * x[0] + x[1];
        }
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        if (row) {
            r << 0, 0;
            c << 0, 1;
        }
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef out) const override {
        if (row) {
            out << 4.0, 1.0;
        }
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1, 1;
        c << 0, 0, 1;
    }
    void eval_hessian(hven::ConstVecRef x, double obj_factor, hven::ConstVecRef,
                      hven::VecRef out) const override {
        out << 1200.0 * x[0] * x[0] - 400.0 * x[1] + 2.0, -400.0 * x[0], 200.0;
        out *= obj_factor;
    }
    std::string name() const override { return "RosenbrockBehindAWall"; }
};

} // namespace

// The same where a failure exit of the SQP engine returned the best iterate and is then reported
// kAcceptable, because that point passes the acceptable tolerances.
TEST(BestIterate, AFailureExitReportedAcceptablePublishesTheBestItSubstituted) {
    Problem problem(std::make_shared<RosenbrockBehindAWall>());
    SqpOptions o = quiet_sqp();
    o.common.return_best = hven::ReturnBest::kOnAnyNonOptimal;
    o.termination.acceptable_stationarity_tol = 10.0;
    Eigen::VectorXd x0(2);
    x0 << -1.2, 1.0;
    const hven::SqpResult r = SqpSolver(o).solve(problem, x0);
    ASSERT_EQ(r.status, SolveStatus::kAcceptable) << r.message;
    ASSERT_NE(r.message.find("the solve stopped at a point"), std::string::npos) << r.message;
    ASSERT_TRUE(r.returned_best_iterate);
    ASSERT_TRUE(r.best_iterate.has_value());
    EXPECT_EQ(r.best_iterate->f, r.f);
    expect_primary_is(r, *r.best_iterate);

    // Without the substitution an acceptable solve carries no best iterate.
    o.common.return_best = hven::ReturnBest::kNever;
    const hven::SqpResult last = SqpSolver(o).solve(problem, x0);
    ASSERT_EQ(last.status, SolveStatus::kAcceptable) << last.message;
    EXPECT_FALSE(last.returned_best_iterate);
    EXPECT_FALSE(last.best_iterate.has_value());
}

// The same on a column-scaled solve, which also sets the best iterate aside with the exit before
// the label: the result must still hold the best iterate itself.
TEST(BestIterate, AColumnScaledFailureExitReportedAcceptableKeepsTheBestItSubstituted) {
    Problem problem(std::make_shared<RosenbrockBehindAWall>(true));
    SqpOptions o = quiet_sqp();
    o.column_scaling = hven::SqpColumnScaling::kAlways;
    o.common.return_best = hven::ReturnBest::kOnAnyNonOptimal;
    o.termination.acceptable_stationarity_tol = 10.0;
    Eigen::VectorXd x0(2);
    x0 << -1.2, 1.0;
    const hven::SqpResult r = SqpSolver(o).solve(problem, x0);
    ASSERT_TRUE(r.scaling.columns_active) << "PREMISE: the column factors are installed";
    ASSERT_EQ(r.status, SolveStatus::kAcceptable) << r.message;
    ASSERT_NE(r.message.find("the solve stopped at a point"), std::string::npos) << r.message;
    ASSERT_TRUE(r.returned_best_iterate);
    ASSERT_TRUE(r.best_iterate.has_value());
    EXPECT_TRUE(bit_equal(r.x, r.best_iterate->x));
    EXPECT_TRUE(bit_equal(r.lambda, r.best_iterate->lambda));
    EXPECT_TRUE(bit_equal(r.g, r.best_iterate->g));
    EXPECT_EQ(r.best_iterate->f, r.f);
    // The scaled solve measures the bound prices again on the caller's model.
    ASSERT_EQ(r.z.size(), r.best_iterate->z.size());
    EXPECT_LE((r.z - r.best_iterate->z).cwiseAbs().maxCoeff(),
              1e-9 * (1.0 + r.z.cwiseAbs().maxCoeff()));
}

// An iterate whose criterion equals the old sentinel value is a recorded one.
TEST(BestIterate, AnIterateScoringTheOldSentinelValueIsRecorded) {
    Problem problem(std::make_shared<ConstantObjective>());
    IpmOptions o = quiet_ipm();
    IpmSolver solver(o);
    solver.set_iteration_callback(
        [](const IterationEvent &) { return CallbackAction::kStopReturnBest; });
    Eigen::VectorXd x0(2);
    x0 << 5.0, 5.0;
    const IpmResult r = solver.solve(problem, x0);
    ASSERT_EQ(r.status, SolveStatus::kInterrupted) << r.message;
    EXPECT_TRUE(r.returned_best_iterate) << r.message;
    ASSERT_TRUE(r.best_iterate.has_value());
    EXPECT_EQ(r.best_iterate->f, 1.0e10);
}

// Every SQP best_iterate carries sign-correct inequality prices. A wrong-signed
// price at a tracked iterate is not reachable by a small fixture (the tier-3 face
// pricing that produces one needs a wide-window collocation chain: see
// tests/sqp/test_scale_smoke.cpp), so this pins the invariant itself, and
// that a returned best's primary carries exactly the snapshot's prices; the repair's
// own arithmetic is pinned by SqpSolverSignSweep.
TEST(BestIterate, SqpBestIterateInequalityMultipliersAreSignCorrect) {
    for (Index stop_at = 0; stop_at < 8; ++stop_at) {
        const SolveResult r = solve(Engine::kSqp, 0, false, [&](const IterationEvent &ev) {
            return ev.iteration == stop_at ? CallbackAction::kStopReturnBest
                                           : CallbackAction::kContinue;
        });
        if (!r.best_iterate) {
            continue;
        }
        ASSERT_EQ(r.lambda.size(), 2);
        // Row 0 is the lower-bounded inequality: a correctly signed price is <= 0.
        EXPECT_LE(r.best_iterate->lambda[0], 0.0) << "stop at " << stop_at;
        if (r.returned_best_iterate) {
            EXPECT_LE(r.lambda[0], 0.0);
            EXPECT_TRUE(bit_equal(r.lambda, r.best_iterate->lambda));
        }
    }
}

// A scaled SQP solve (rows and columns) and a reduced, objective-scaled IPM
// solve on interleaved rows: best_iterate equals the matching event's snapshot,
// multipliers and bound prices included, and the primary of a returned best is it.
TEST(BestIterate, SqpScaledBestIterateEqualsItsEventsSnapshot) {
    Problem problem(std::make_shared<Hs071Problem>());
    SqpOptions o = quiet_sqp();
    o.row_scaling = true;
    o.column_scaling = hven::SqpColumnScaling::kAlways;
    for (const Index stop_at : {2, 4}) {
        SqpSolver solver(o);
        std::vector<IterationSnapshot> seen;
        solver.set_iteration_callback(
            [&](const IterationEvent &ev) {
                seen.push_back(snapshot(ev));
                return ev.iteration == stop_at ? CallbackAction::kStopReturnBest
                                               : CallbackAction::kContinue;
            },
            IterationPayload::kAll);
        const SqpResult r = solver.solve(problem, hs071_start());
        ASSERT_EQ(r.status, SolveStatus::kInterrupted) << r.message;
        ASSERT_TRUE(r.returned_best_iterate);
        ASSERT_TRUE(r.best_iterate.has_value());
        const IterationSnapshot *ev = event_at(seen, r.best_iterate->iteration);
        ASSERT_NE(ev, nullptr);
        IterationSnapshot expected = *ev;
        // Row 0 is the inequality (lower-bounded: its caller-sign price is <= 0); the
        // export sign repair clears a wrong-signed one.
        expected.lambda[0] = std::min(expected.lambda[0], 0.0);
        // ONE VALUE FOR ONE POINT: when the primary describes exactly this point (its caller-
        // scale re-measurement reproduced z bit for bit), the snapshot's three diagnostics are
        // the primary's stored values, which may differ from the event's own measurement in the
        // last digits (declared move: they were the event's).
        if (bit_equal(r.z, r.best_iterate->z) && bit_equal(r.g, r.best_iterate->g)) {
            expected.stationarity = r.stationarity;
            expected.feasibility = r.feasibility;
            expected.complementarity = r.complementarity;
            EXPECT_LE(std::abs(r.stationarity - ev->stationarity),
                      1e-9 * (1.0 + std::abs(ev->stationarity)))
                << "the same point measured twice";
        }
        expect_snapshot_equals(*r.best_iterate, expected);
        EXPECT_TRUE(bit_equal(r.x, r.best_iterate->x));
        EXPECT_TRUE(bit_equal(r.lambda, r.best_iterate->lambda));
        // The scaled solve re-measures the primary's bound prices at the caller's scale.
        ASSERT_EQ(r.z.size(), r.best_iterate->z.size());
        EXPECT_LE((r.z - r.best_iterate->z).cwiseAbs().maxCoeff(),
                  1e-9 * (1.0 + r.z.cwiseAbs().maxCoeff()));
        EXPECT_EQ(r.best_iterate->g.size(), 2);
        EXPECT_EQ(r.best_iterate->row_violation.size(), 2);
        EXPECT_EQ(r.best_iterate->z_lower.size(), 4);
    }
}

TEST(BestIterate, IpmReducedObjectiveScaledBestIterateEqualsItsEventsSnapshot) {
    Problem problem(std::make_shared<FixedHs071>());
    IpmOptions o = quiet_ipm();
    o.objective_scale = 7.0;
    for (const Index stop_at : {2, 4}) {
        IpmSolver solver(o);
        std::vector<IterationSnapshot> seen;
        solver.set_iteration_callback(
            [&](const IterationEvent &ev) {
                seen.push_back(snapshot(ev));
                return ev.iteration == stop_at ? CallbackAction::kStopReturnBest
                                               : CallbackAction::kContinue;
            },
            IterationPayload::kAll);
        const IpmResult r = solver.solve(problem, fixed_start());
        ASSERT_EQ(r.status, SolveStatus::kInterrupted) << r.message;
        ASSERT_TRUE(r.returned_best_iterate);
        ASSERT_TRUE(r.best_iterate.has_value());
        EXPECT_EQ(r.best_iterate->x.size(), 4);
        EXPECT_EQ(r.best_iterate->x[2], 3.5);
        const IterationSnapshot *ev = event_at(seen, r.best_iterate->iteration);
        ASSERT_NE(ev, nullptr);
        expect_snapshot_equals(*r.best_iterate, *ev);
        expect_primary_is(r, *r.best_iterate);
    }
}

// A callback that uninstalls itself mid-solve does not stop the tracking.
TEST(BestIterate, ACallbackThatUninstallsItselfStillLeavesTheTrackedBest) {
    Problem problem(std::make_shared<Hs071Problem>());
    // Ipm: the best (smallest equality residual) after the full run, with the
    // callback installed throughout.
    {
        IpmOptions o = quiet_ipm();
        o.common.max_iterations = 5;
        IpmSolver always(o);
        always.set_iteration_callback(kReadOnly);
        const IpmResult full = always.solve(problem, hs071_start());
        ASSERT_TRUE(full.best_iterate.has_value());
        IpmSolver quits(o);
        quits.set_iteration_callback([&quits](const IterationEvent &ev) {
            if (ev.iteration == 0) {
                quits.clear_iteration_callback();
            }
            return CallbackAction::kContinue;
        });
        const IpmResult r = quits.solve(problem, hs071_start());
        ASSERT_EQ(r.status, full.status);
        ASSERT_TRUE(r.best_iterate.has_value());
        EXPECT_EQ(r.best_iterate->iteration, full.best_iterate->iteration);
        EXPECT_TRUE(bit_equal(r.best_iterate->x, full.best_iterate->x));
        EXPECT_GT(full.best_iterate->iteration, 0) << "the best is past the uninstall point";
    }
    {
        SqpOptions o = quiet_sqp();
        o.common.max_iterations = 3;
        SqpSolver always(o);
        always.set_iteration_callback(kReadOnly);
        const SqpResult full = always.solve(problem, hs071_start());
        ASSERT_TRUE(full.best_iterate.has_value());
        SqpSolver quits(o);
        quits.set_iteration_callback([&quits](const IterationEvent &ev) {
            if (ev.iteration == 0) {
                quits.clear_iteration_callback();
            }
            return CallbackAction::kContinue;
        });
        const SqpResult r = quits.solve(problem, hs071_start());
        ASSERT_TRUE(r.best_iterate.has_value());
        EXPECT_EQ(r.best_iterate->iteration, full.best_iterate->iteration);
        EXPECT_TRUE(bit_equal(r.best_iterate->x, full.best_iterate->x));
    }
}

// ONE VALUE FOR ONE POINT. A best iterate that describes exactly the primary point (x, lambda, z
// and g bit for bit) carries the primary's three diagnostics; any other keeps its own. The SQP's
// snapshot is measured at the engine's prices before the export's sign repair while the primary
// is measured at the repaired prices it returns, so on a returned best the two could differ by
// more than rounding where the repair moved a price (no small fixture reaches one: see
// SqpBestIterateInequalityMultipliersAreSignCorrect); the carry is what makes them one value.
TEST(BestIterate, TheReturnedPointsDiagnosticsAreOneStoredValue) {
    SolveResult r;
    r.x = Eigen::Vector2d(1.0, 2.0);
    r.lambda = Eigen::VectorXd::Constant(1, -0.5);
    r.z = Eigen::Vector2d(0.0, 3.0);
    r.g = Eigen::VectorXd::Constant(1, 4.0);
    r.stationarity = 1e-3;
    r.feasibility = 2e-4;
    r.complementarity = 3e-5;
    IterationSnapshot best;
    best.x = r.x;
    best.lambda = r.lambda;
    best.z = r.z;
    best.g = r.g;
    best.stationarity = 9e-3; // a measurement at other prices
    best.feasibility = 2e-4;
    best.complementarity = 7e-5;
    r.best_iterate = best;
    hven::detail::carry_returned_point_diagnostics(r);
    EXPECT_TRUE(same_scalar(r.best_iterate->stationarity, r.stationarity));
    EXPECT_TRUE(same_scalar(r.best_iterate->feasibility, r.feasibility));
    EXPECT_TRUE(same_scalar(r.best_iterate->complementarity, r.complementarity));
    // A different point, multiplier or bound price: two measurements, both kept.
    for (int which = 0; which < 3; ++which) {
        SolveResult other = r;
        other.best_iterate = best;
        Eigen::VectorXd &v = which == 0   ? other.best_iterate->x
                             : which == 1 ? other.best_iterate->lambda
                                          : other.best_iterate->z;
        v[0] = std::nextafter(v[0], 1e300);
        hven::detail::carry_returned_point_diagnostics(other);
        EXPECT_TRUE(same_scalar(other.best_iterate->stationarity, 9e-3)) << which;
        EXPECT_TRUE(same_scalar(other.best_iterate->complementarity, 7e-5)) << which;
    }
    // One point has one row value, the result's, whatever the multipliers are; a row the result has
    // no value for keeps its own.
    const double measured = std::nextafter(4.0, 5.0);
    for (const bool same_prices : {true, false}) {
        SolveResult other = r;
        other.best_iterate = best;
        other.best_iterate->g[0] = measured;
        if (!same_prices)
            other.best_iterate->lambda[0] = -0.25;
        hven::detail::carry_returned_point_diagnostics(other);
        EXPECT_EQ(other.best_iterate->g[0], 4.0);
        EXPECT_TRUE(same_scalar(other.best_iterate->stationarity, same_prices ? 1e-3 : 9e-3));
    }
    SolveResult unmeasured = r;
    unmeasured.best_iterate = best;
    unmeasured.g[0] = std::numeric_limits<double>::quiet_NaN();
    hven::detail::carry_returned_point_diagnostics(unmeasured);
    EXPECT_EQ(unmeasured.best_iterate->g[0], 4.0);
    EXPECT_TRUE(same_scalar(unmeasured.best_iterate->stationarity, 9e-3));
    // No best iterate: nothing to carry.
    SolveResult none = r;
    none.best_iterate.reset();
    hven::detail::carry_returned_point_diagnostics(none);
    EXPECT_FALSE(none.best_iterate.has_value());
}

// End to end, both engines: a returned best and the primary are one value (the carry runs in the
// public solve); a best that is not the returned point keeps its own event's measurement.
TEST(BestIterate, AReturnedBestAndThePrimaryAgreeAndAnUnreturnedBestKeepsItsOwn) {
    for (const Engine e : kEngines) {
        SCOPED_TRACE(name(e));
        const SolveResult returned = solve(e, 3, true);
        ASSERT_TRUE(returned.returned_best_iterate && returned.best_iterate) << returned.message;
        EXPECT_TRUE(same_scalar(returned.stationarity, returned.best_iterate->stationarity));
        EXPECT_TRUE(same_scalar(returned.complementarity, returned.best_iterate->complementarity));
        EXPECT_TRUE(same_scalar(returned.feasibility, returned.best_iterate->feasibility));
        std::vector<IterationSnapshot> seen;
        const SolveResult kept = solve(e, 3, false, [&](const IterationEvent &ev) {
            seen.push_back(snapshot(ev));
            return CallbackAction::kContinue;
        });
        ASSERT_FALSE(kept.returned_best_iterate);
        ASSERT_TRUE(kept.best_iterate.has_value()) << kept.message;
        const IterationSnapshot *ev = event_at(seen, kept.best_iterate->iteration);
        ASSERT_NE(ev, nullptr);
        EXPECT_TRUE(same_scalar(kept.best_iterate->stationarity, ev->stationarity));
        EXPECT_TRUE(same_scalar(kept.best_iterate->complementarity, ev->complementarity));
    }
}
