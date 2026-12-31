// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_trace_v1_contract.cpp -- M8 TR-A: the trace-v1 contract on both engines.
//   V1  row timing (the step fields describe the step LEAVING the point; the exit rows have none;
//       the IPM callback event for point k+1 carries row k's step -- identity 5)
//   V2  the IPM step norm is written with only a sink attached (no callback)
//   V3  the IPM soc / watchdog / rolled_back flags against their counters
//   V4  the running factorization count
//   identities 1, 2, 3 and 5 on the four-problem battery
//   proof 3: counters, statuses and points are the same with nothing attached, with the JSON sink
//   and the kDetail console, and with a callback on top.

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <memory>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/solver_counters.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>
#include <hven/sqp/sqp_solver.h>
#include <hven/trace/json_lines_trace_sink.h>

#include "qp/support/witness_view.h"
#include "solver/support/iteration_record_eq.h"
#include "support/console_capture.h"
#include "support/ipm_v020_search.h"
#include "support/sqp_walk.h"
#include "trace/support/trace_battery.h"

namespace {

using hven::test_support::with_sqp_walk;

using namespace hven;
using namespace hven_trace_tests;

enum class Engine { kIpm, kSqp };

const char *name(Engine e) { return e == Engine::kIpm ? "ipm" : "sqp"; }

struct RunResult {
    SolveStatus status = SolveStatus::kNumericalError;
    Index iterations = 0;
    Vec x;
    WorkCounters work;
    std::optional<IpmCounters> ipm_counters;
    std::optional<SqpCounters> sqp_counters;
    IpmConvergence ipm_convergence;
    SqpConvergence sqp_convergence;
    bool returned_best = false;
    struct EventCopy {
        Index iteration = 0;
        double stationarity = 0, complementarity = 0;
        std::optional<double> step_norm;
    };
    std::vector<EventCopy> events;
    std::vector<std::optional<IpmIterationInfo>> ipm_infos;
    std::vector<std::optional<SqpIterationInfo>> sqp_infos;
};

struct Attach {
    TraceSink *sink = nullptr;
    bool callback = false;
    IterationPayload payload = IterationPayload::kScalars;
    Verbosity verbosity = Verbosity::kSilent;
    std::FILE *console = nullptr;
    bool walk = false; ///< The SQP subproblems by the active-set walk, not the default engine.
};

RunResult do_run(Engine engine, const BatteryCase &c, const Attach &a) {
    Problem problem(c.make());
    RunResult out;
    const auto record = [&out](const IterationEvent &e) {
        const RunResult::EventCopy copy{e.iteration, e.stationarity, e.complementarity,
                                        e.step_norm};
        out.ipm_infos.push_back(e.ipm);
        out.sqp_infos.push_back(e.sqp);
        out.events.push_back(copy);
        return CallbackAction::kContinue;
    };
    if (engine == Engine::kIpm) {
        IpmOptions o;
        o.common.verbosity = a.verbosity;
        IpmSolver solver(o);
        solver.attach_trace(a.sink);
        if (a.callback) {
            solver.set_iteration_callback(record, a.payload);
        }
        const IpmResult r = solver.solve(problem, c.start());
        out.status = r.status;
        out.iterations = r.iterations;
        out.x = r.x;
        out.work = r.work;
        out.ipm_counters = r.counters;
        out.ipm_convergence = r.convergence;
        out.returned_best = r.returned_best_iterate;
    } else {
        SqpOptions o;
        o.common.verbosity = a.verbosity;
        SqpSolver solver(a.walk ? with_sqp_walk(o) : o);
        solver.attach_trace(a.sink);
        if (a.callback) {
            solver.set_iteration_callback(record, a.payload);
        }
        const SqpResult r = solver.solve(problem, c.start());
        out.status = r.status;
        out.iterations = r.iterations;
        out.x = r.x;
        out.work = r.work;
        out.sqp_counters = r.counters;
        out.sqp_convergence = r.convergence;
        out.returned_best = r.returned_best_iterate;
    }
    return out;
}

bool bit_equal(double a, double b) {
    return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
}

template <class Counters> void expect_same_counters(const Counters &a, const Counters &b);

template <> void expect_same_counters<IpmCounters>(const IpmCounters &a, const IpmCounters &b) {
#define HVEN_CMP(f, absent, doc) EXPECT_EQ(a.f, b.f) << #f;
    HVEN_IPM_COUNTERS_FIELDS(HVEN_CMP)
#undef HVEN_CMP
    EXPECT_EQ(a.diagnostics.experimental, b.diagnostics.experimental) << "experimental";
}

template <> void expect_same_counters<SqpCounters>(const SqpCounters &a, const SqpCounters &b) {
#define HVEN_CMP(f, absent, doc) EXPECT_EQ(a.f, b.f) << #f;
    HVEN_SQP_COUNTERS_FIELDS(HVEN_CMP)
#undef HVEN_CMP
#define HVEN_CMP(f, absent, doc) EXPECT_EQ(a.diagnostics.f, b.diagnostics.f) << #f;
    HVEN_SQP_DIAGNOSTIC_COUNTERS_FIELDS(HVEN_CMP)
#undef HVEN_CMP
#define HVEN_CMP(f, absent, doc) EXPECT_EQ(a.diagnostics.ssn.f, b.diagnostics.ssn.f) << "ssn." #f;
    HVEN_SSN_COUNTERS_FIELDS(HVEN_CMP)
#undef HVEN_CMP
#define HVEN_CMP(f, absent, doc)                                                                   \
    EXPECT_EQ(a.diagnostics.ipqp.f, b.diagnostics.ipqp.f) << "ipqp." #f;
    HVEN_IPQP_COUNTERS_FIELDS(HVEN_CMP)
#undef HVEN_CMP
#define HVEN_CMP(f, absent, doc)                                                                   \
    EXPECT_EQ(hven::test::witness_view(a.diagnostics.experimental).f,                              \
              hven::test::witness_view(b.diagnostics.experimental).f)                              \
        << "witness." #f;
    HVEN_TEST_WITNESS_VIEW(HVEN_CMP)
#undef HVEN_CMP
#define HVEN_CMP(f, absent, doc)                                                                   \
    EXPECT_EQ(a.diagnostics.terminal_certificate.f, b.diagnostics.terminal_certificate.f)          \
        << "terminal_certificate." #f;
    HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS(HVEN_CMP)
#undef HVEN_CMP
}

void expect_same_run(const RunResult &a, const RunResult &b) {
    EXPECT_EQ(a.status, b.status);
    EXPECT_EQ(a.iterations, b.iterations);
    ASSERT_EQ(a.x.size(), b.x.size());
    for (Eigen::Index i = 0; i < a.x.size(); ++i) {
        EXPECT_TRUE(bit_equal(a.x[i], b.x[i])) << "x[" << i << "]";
    }
    if (a.ipm_counters) {
        expect_same_counters(*a.ipm_counters, *b.ipm_counters);
    }
    if (a.sqp_counters) {
        expect_same_counters(*a.sqp_counters, *b.sqp_counters);
    }
}

// Masks the informational wall-clock keys (spec 2.2 rule 3) so streams compare byte for byte.
std::string mask_wall(const std::string &s) {
    static const std::regex re(
        "\"(wall_seconds|total_seconds|preprocessing_seconds|evaluation_seconds|kkt_seconds|print_"
        "seconds|solver_initialization_seconds|other_seconds|analysis_seconds|phase_seconds|"
        "elapsed_seconds)\":[-+0-9.eE]+");
    return std::regex_replace(s, re, "\"$1\":0");
}

// --- identities 1, 2, 3 on the battery -------------------------------------

TEST(TraceV1Contract, TheIterLinesAreTheIterationsAndTheLastRowsAgreeWithTheResult) {
    for (Engine e : {Engine::kIpm, Engine::kSqp}) {
        for (const BatteryCase &c : battery()) {
            SCOPED_TRACE(std::string(name(e)) + " " + c.name);
            CaptureSink sink;
            const RunResult r = do_run(e, c, {.sink = &sink});
            ASSERT_EQ(sink.begins.size(), 1U);
            ASSERT_EQ(sink.ends.size(), 1U);
            ASSERT_TRUE(sink.begins[0].ipm.has_value() == (e == Engine::kIpm));
            ASSERT_TRUE(sink.begins[0].sqp.has_value() == (e == Engine::kSqp));
            // Identity 1.
            EXPECT_EQ(sink.depth0_rows(), r.iterations + (e == Engine::kSqp ? 1 : 0))
                << "IPM: one row per counted iteration; SQP: row 0 is the start point";
            // Exactly one engine block per row, the right one.
            for (const CapturedRow &row : sink.rows) {
                EXPECT_EQ(row.record.ipm.has_value(), e == Engine::kIpm);
                EXPECT_EQ(row.record.sqp.has_value(), e == Engine::kSqp);
            }
            ASSERT_FALSE(sink.rows.empty());
            const IterationRecord *last = nullptr;
            for (const CapturedRow &row : sink.rows) {
                if (row.depth == 0) {
                    last = &row.record;
                }
            }
            ASSERT_NE(last, nullptr);
            // Identity 3.
            EXPECT_LE(last->factorizations, r.work.factorizations);
            // Identity 2: asserted where the result describes the last iterate. The IPM engine
            // measures its row and its result in one place; the SQP result re-measures on the
            // caller's model, so it is compared to a tolerance.
            if (!r.returned_best) {
                if (e == Engine::kIpm) {
                    EXPECT_EQ(last->feasibility_caller, r.ipm_convergence.feasibility);
                    EXPECT_EQ(last->stationarity_caller, r.ipm_convergence.stationarity);
                    EXPECT_EQ(last->complementarity_caller, r.ipm_convergence.complementarity);
                } else {
                    const double tol = 1e-9;
                    EXPECT_NEAR(last->stationarity_caller, r.sqp_convergence.stationarity,
                                tol * (1.0 + std::abs(r.sqp_convergence.stationarity)));
                    EXPECT_NEAR(last->feasibility_caller, r.sqp_convergence.feasibility,
                                tol * (1.0 + std::abs(r.sqp_convergence.feasibility)));
                }
            }
        }
    }
}

// --- identity 5 (SQP) and V1 (IPM) -------------------------------------------

TEST(TraceV1Contract, SqpEventAndRowAgreeRowForRow) {
    for (const BatteryCase &c : battery()) {
        SCOPED_TRACE(c.name);
        CaptureSink sink;
        const RunResult r =
            do_run(Engine::kSqp, c,
                   {.sink = &sink, .callback = true, .payload = IterationPayload::kDiagnostics});
        std::vector<const IterationRecord *> d0;
        for (const CapturedRow &row : sink.rows) {
            if (row.depth == 0) {
                d0.push_back(&row.record);
            }
        }
        ASSERT_EQ(r.events.size(), d0.size()) << "one event per depth-0 row";
        for (std::size_t k = 0; k < d0.size(); ++k) {
            const IterationRecord &row = *d0[k];
            const RunResult::EventCopy &ev = r.events[k];
            EXPECT_EQ(ev.iteration, row.iteration);
            if (row.step_norm) {
                ASSERT_TRUE(ev.step_norm.has_value());
                EXPECT_TRUE(bit_equal(*ev.step_norm, *row.step_norm));
            }
            ASSERT_TRUE(r.sqp_infos[k].has_value());
            const SqpIterationInfo &info = *r.sqp_infos[k];
            ASSERT_TRUE(row.sqp.has_value());
            EXPECT_EQ(info.qp_solved, row.sqp->qp_solved);
            EXPECT_TRUE(bit_equal(info.trust_radius, row.sqp->trust_radius));
            EXPECT_EQ(info.elastic, row.sqp->elastic);
            EXPECT_EQ(info.trust_region_binding, row.sqp->trust_region_binding);
            EXPECT_EQ(info.step_limit_binding, row.sqp->step_limit_binding);
            EXPECT_EQ(info.active_set_size, row.sqp->active_set_size);
            EXPECT_EQ(info.qp_second_order, row.sqp->qp_second_order);
            // O5: the event's block IS the record's block, member for member.
            EXPECT_TRUE(hven::test::same_block(info, *row.sqp)) << "row " << k;
        }
    }
}

TEST(TraceV1Contract, V1TheIpmRowIsThePointPlusTheStepThatReachedItAndTheEventIsTheSameRow) {
    for (const BatteryCase &c : battery()) {
        SCOPED_TRACE(c.name);
        CaptureSink sink;
        const RunResult r = do_run(Engine::kIpm, c, {.sink = &sink, .callback = true});
        std::vector<const IterationRecord *> rows;
        for (const CapturedRow &row : sink.rows) {
            rows.push_back(&row.record);
        }
        ASSERT_EQ(r.events.size(), rows.size()) << "one event per row";
        ASSERT_GE(rows.size(), 2U);
        ASSERT_EQ(r.status, SolveStatus::kOptimal);
        // The first row of the phase: nothing reached it, every step member is absent.
        const IterationRecord &first = *rows.front();
        EXPECT_FALSE(first.step_norm.has_value());
        EXPECT_FALSE(first.accepted.has_value());
        EXPECT_FALSE(first.soc.has_value());
        EXPECT_FALSE(first.watchdog.has_value());
        ASSERT_TRUE(first.ipm.has_value());
        EXPECT_FALSE(first.ipm->alpha_primal.has_value());
        EXPECT_FALSE(first.ipm->line_search_trials.has_value());
        EXPECT_FALSE(first.ipm->regularization_dual.has_value());
        EXPECT_FALSE(first.diagnostics.ipm->merit.has_value());
        EXPECT_FALSE(first.diagnostics.ipm->alpha_scale.has_value());
        // The final row of an Optimal solve was reached by a step and has none leaving it: its
        // step members are present, its one "next step" fact (the barrier objective at the next
        // mu) is not.
        const IterationRecord &final_row = *rows.back();
        EXPECT_TRUE(final_row.step_norm.has_value());
        EXPECT_TRUE(final_row.ipm->alpha_primal.has_value());
        EXPECT_FALSE(final_row.diagnostics.ipm->barrier_objective_next_mu.has_value());
        // Event k IS record k: the same step members and the same `ipm` block, bit for bit.
        for (std::size_t k = 0; k < rows.size(); ++k) {
            const IterationRecord &row = *rows[k];
            ASSERT_TRUE(r.ipm_infos[k].has_value());
            EXPECT_EQ(r.events[k].iteration, row.iteration);
            EXPECT_TRUE(hven::test::same_value(r.events[k].step_norm, row.step_norm)) << k;
            EXPECT_TRUE(hven::test::same_block(*r.ipm_infos[k], *row.ipm)) << "row " << k;
            if (row.step_norm) {
                // alpha_primal is the length taken: the line search's scale times the
                // fraction-to-the-boundary maximum, both reported in the diagnostics. So is
                // alpha_dual; under ipm.undamped_bound_multiplier_step (the default since 0.2.1)
                // the multipliers of a step that moved the point take the boundary maximum itself.
                const IpmIterationDiagnostics &d = *row.diagnostics.ipm;
                ASSERT_TRUE(d.alpha_scale && d.alpha_primal_boundary && d.alpha_dual_boundary);
                EXPECT_TRUE(
                    bit_equal(*row.ipm->alpha_primal, *d.alpha_scale * *d.alpha_primal_boundary));
                EXPECT_TRUE(
                    bit_equal(*row.ipm->alpha_dual, *d.alpha_scale > 0.0
                                                        ? *d.alpha_dual_boundary
                                                        : *d.alpha_scale * *d.alpha_dual_boundary));
            }
        }
    }
}

TEST(TraceV1Contract, V2TheIpmStepNormIsWrittenWithOnlyASinkAttached) {
    for (const BatteryCase &c : battery()) {
        SCOPED_TRACE(c.name);
        CaptureSink sink;
        (void)do_run(Engine::kIpm, c, {.sink = &sink});
        int stepped = 0;
        for (const CapturedRow &row : sink.rows) {
            if (row.record.step_norm) {
                EXPECT_TRUE(std::isfinite(*row.record.step_norm));
                EXPECT_GE(*row.record.step_norm, 0.0);
                ++stepped;
            }
        }
        EXPECT_GT(stepped, 0) << "non-vacuous: some row has a step leaving it";
    }
}

// --- V3: the flags against their counters --------------------------------------

struct Maratos final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl.setConstant(-inf);
        xu.setConstant(inf);
        gl << 0.0;
        gu << 0.0;
    }
    double eval_f(hven::ConstVecRef x) const override {
        return 2.0 * (x[0] * x[0] + x[1] * x[1] - 1.0) - x[0];
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g << 4.0 * x[0] - 1.0, 4.0 * x[1];
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g << x[0] * x[0] + x[1] * x[1] - 1.0;
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        v << 2.0 * x[0], 2.0 * x[1];
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        v << 4.0 * obj_factor + 2.0 * lambda[0], 4.0 * obj_factor + 2.0 * lambda[0];
    }
    std::string name() const override { return "Maratos"; }
};

// On the v0.2.0 search the correction is a recovery link after a rejected step, so its wins are
// recovery_depth_histogram[0]. The default search runs it inside the line search
// (V3TheDefaultSearchsSocRowsAreItsAcceptedCorrections).
TEST(TraceV1Contract, V3TheSocFlagIsTheRowsWhoseStepASecondOrderCorrectionWon) {
    IpmOptions o = hven::test_support::ipm_v020_search();
    o.advanced.max_second_order_corrections = 4;
    IpmSolver solver(o);
    CaptureSink sink;
    solver.attach_trace(&sink);
    Problem problem(std::make_shared<Maratos>());
    Vec x0(2);
    x0 << std::cos(0.5), std::sin(0.5);
    const IpmResult r = solver.solve(problem, x0);
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    ASSERT_GT(r.counters.soc_steps, 0) << "non-vacuous: the correction ran";
    Index soc_rows = 0;
    Index watchdog_rows = 0;
    Index rolled_back_rows = 0;
    for (const CapturedRow &row : sink.rows) {
        soc_rows += row.record.soc.value_or(false) ? 1 : 0;
        watchdog_rows += row.record.watchdog.value_or(false) ? 1 : 0;
        rolled_back_rows += row.record.rolled_back ? 1 : 0;
    }
    EXPECT_GT(soc_rows, 0);
    EXPECT_EQ(soc_rows, r.counters.recovery_depth_histogram[0]) << "SOC resolved those rejections";
    EXPECT_LE(soc_rows, r.counters.soc_steps);
    EXPECT_LE(watchdog_rows, r.counters.watchdog_activations);
    EXPECT_LE(rolled_back_rows, r.counters.nonfinite_step_rollbacks);
}

// The 0.2.1 default (ipm.line_search_alpha_min) tries the correction right after the first trial is
// rejected, inside the line search: a won correction is an accepted step, counted by
// ipm.second_order_corrections_accepted, and the recovery chain never sees a rejection.
TEST(TraceV1Contract, V3TheDefaultSearchsSocRowsAreItsAcceptedCorrections) {
    IpmSolver solver{IpmOptions{}};
    CaptureSink sink;
    solver.attach_trace(&sink);
    Problem problem(std::make_shared<Maratos>());
    Vec x0(2);
    x0 << std::cos(0.5), std::sin(0.5);
    const IpmResult r = solver.solve(problem, x0);
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    const Index accepted =
        r.counters.diagnostics.experimental.get("ipm.second_order_corrections_accepted");
    ASSERT_GT(accepted, 0) << "non-vacuous: a correction won";
    Index soc_rows = 0;
    for (const CapturedRow &row : sink.rows)
        soc_rows += row.record.soc.value_or(false) ? 1 : 0;
    EXPECT_EQ(soc_rows, accepted);
    EXPECT_LE(soc_rows, r.counters.soc_steps);
    EXPECT_EQ(r.counters.recovery_depth_histogram[0], 0);
}

// --- V4: the running factorization count ----------------------------------------

TEST(TraceV1Contract, V4TheFactorizationCountIsMonotoneAndBoundedByTheWork) {
    for (Engine e : {Engine::kIpm, Engine::kSqp}) {
        for (const BatteryCase &c : battery()) {
            SCOPED_TRACE(std::string(name(e)) + " " + c.name);
            CaptureSink sink;
            const RunResult r = do_run(e, c, {.sink = &sink, .walk = true});
            Index prev = 0;
            for (const CapturedRow &row : sink.rows) {
                if (row.depth != 0) {
                    continue;
                }
                EXPECT_GE(row.record.factorizations, prev);
                prev = row.record.factorizations;
            }
            EXPECT_GT(prev, 0);
            if (e == Engine::kIpm) {
                // Every row a step reached counts the factorization that step was computed on.
                Index before = -1;
                for (const CapturedRow &row : sink.rows) {
                    if (row.record.step_norm && before >= 0) {
                        EXPECT_GT(row.record.factorizations, before);
                    }
                    before = row.record.factorizations;
                }
            }
            EXPECT_LE(prev, r.work.factorizations);
        }
    }
}

// --- V4 exact: each stepped row's count grows by 1 + its inertia corrections (rider 13) ---------

// Two equal-in-span rows make the KKT matrix singular without regularization, so the inertia
// ladder runs on most iterations with varying counts.
struct DuplicateRows final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {2, 2, 4, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl.setConstant(-inf);
        xu.setConstant(inf);
        gl << 1.0, 2.0;
        gu << 1.0, 2.0;
    }
    double eval_f(hven::ConstVecRef x) const override {
        return (x[0] - 1.0) * (x[0] - 1.0) + (x[1] - 2.0) * (x[1] - 2.0);
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g << 2.0 * (x[0] - 1.0), 2.0 * (x[1] - 2.0);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g << x[0] + x[1], 2.0 * x[0] + 2.0 * x[1];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0, 1, 1;
        c << 0, 1, 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override {
        v << 1.0, 1.0, 2.0, 2.0;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v << 2.0 * obj_factor, 2.0 * obj_factor;
    }
    std::string name() const override { return "DuplicateRows"; }
};

TEST(TraceV1Contract, V4ExactAStepRowsFactorizationCountGrowsByOnePlusItsInertiaCorrections) {
    struct Case {
        const char *name;
        std::shared_ptr<hven::Nlp> nlp;
        Vec start;
    };
    std::vector<Case> cases;
    cases.push_back({"duplicate_rows", std::make_shared<DuplicateRows>(), vec2(3.0, -1.0)});
    for (const BatteryCase &c : battery()) {
        cases.push_back({c.name, c.make(), c.start()});
    }
    Index max_corrections_seen = 0;
    Index distinct_corrections = 0;
    std::vector<Index> seen_values;
    for (const Case &c : cases) {
        SCOPED_TRACE(c.name);
        Problem problem(c.nlp);
        IpmOptions o;
        o.common.verbosity = Verbosity::kSilent;
        IpmSolver solver(o);
        CaptureSink sink;
        solver.attach_trace(&sink);
        const IpmResult r = solver.solve(problem, c.start);
        ASSERT_TRUE(r.status == SolveStatus::kOptimal || r.status == SolveStatus::kAcceptable);
        for (std::size_t k = 1; k < sink.rows.size(); ++k) {
            const IterationRecord &row = sink.rows[k].record;
            const IterationRecord &prev = sink.rows[k - 1].record;
            if (!row.step_norm || !row.ipm || !row.ipm->inertia_corrections || !prev.ipm ||
                row.ipm->phase != prev.ipm->phase) {
                continue;
            }
            const Index corrections = *row.ipm->inertia_corrections;
            EXPECT_EQ(row.factorizations - prev.factorizations, 1 + corrections) << "row " << k;
            max_corrections_seen = std::max(max_corrections_seen, corrections);
            if (std::find(seen_values.begin(), seen_values.end(), corrections) ==
                seen_values.end()) {
                seen_values.push_back(corrections);
            }
        }
    }
    distinct_corrections = static_cast<Index>(seen_values.size());
    EXPECT_GT(max_corrections_seen, 0) << "non-vacuous: some row's ladder ran";
    EXPECT_GE(distinct_corrections, 2) << "non-vacuous: the corrections vary across rows";
}

// --- rider 3: the row's multiplier maxima are in the caller's units ------------------------

TEST(TraceV1Contract, TheRowMaximumMultipliersAreOnTheCallersObjectiveScale) {
    double ratio_checked = 0.0;
    for (const double scale : {1.0, 7.0}) {
        SCOPED_TRACE(scale);
        Problem problem(std::make_shared<Hs071Problem>());
        IpmOptions o;
        o.common.verbosity = Verbosity::kSilent;
        o.objective_scale = scale;
        IpmSolver solver(o);
        CaptureSink sink;
        solver.attach_trace(&sink);
        const IpmResult r = solver.solve(problem, hs071_start());
        ASSERT_EQ(r.status, SolveStatus::kOptimal);
        ASSERT_FALSE(r.returned_best_iterate);
        ASSERT_FALSE(sink.rows.empty());
        const IterationRecord &last = sink.rows.back().record;
        ASSERT_TRUE(last.ipm.has_value());
        // HS071's rows: g0 is the lower-bounded product (an inequality), g1 the equality.
        const double ineq = std::abs(r.lambda[0]);
        const double eq = std::abs(r.lambda[1]);
        EXPECT_NEAR(last.diagnostics.ipm->max_multiplier_ineq, ineq, 1e-6 * (1.0 + ineq));
        EXPECT_NEAR(last.diagnostics.ipm->max_multiplier_eq, eq, 1e-6 * (1.0 + eq));
        ratio_checked += scale;
    }
    EXPECT_EQ(ratio_checked, 8.0);
}

// --- rider 4: a row no step left carries no barrier objective ------------------------------

TEST(TraceV1Contract, ARowNoStepLeftNeverCarriesABarrierObjectiveEvenAtANonzeroBarrierTerm) {
    Problem problem(std::make_shared<Hs071Problem>());
    // The v0.2.0 search: the fixture needs the poisoned factorization to end the solve, and the
    // 0.2.1 default recovers from it.
    IpmOptions o = hven::test_support::ipm_v020_search();
    o.common.verbosity = Verbosity::kSilent;
    IpmSolver solver(o);
    // The matrix goes non-finite at iteration 3: its factorization fails and no direction
    // exists, so the iteration's row has no step while the barrier term (slacks and bounds) is
    // far from zero.
    solver.set_kkt_hook([](int iter, double, const Eigen::Ref<const Eigen::VectorXd> &, double,
                           const Eigen::Ref<const Eigen::VectorXd> &,
                           const Eigen::Ref<const Eigen::VectorXd> &,
                           Eigen::SparseMatrix<double, Eigen::RowMajor> &kkt) {
        if (iter == 3) {
            for (Eigen::Index k = 0; k < kkt.nonZeros(); ++k) {
                kkt.valuePtr()[k] = std::numeric_limits<double>::quiet_NaN();
            }
        }
        return 0;
    });
    CaptureSink sink;
    solver.attach_trace(&sink);
    const IpmResult r = solver.solve(problem, hs071_start());
    ASSERT_NE(r.status, SolveStatus::kOptimal) << "premise: the poisoned factorization hurt";
    // The barrier objective is reported AT a row's point under the barrier parameter of the step
    // that LEFT it, so it is present exactly when the next record of the phase was reached by a
    // line-searched step.
    Index no_step_rows = 0;
    for (std::size_t k = 0; k < sink.rows.size(); ++k) {
        const IterationRecord &row = sink.rows[k].record;
        ASSERT_TRUE(row.ipm.has_value());
        const bool next_stepped = k + 1 < sink.rows.size() &&
                                  sink.rows[k + 1].record.ipm->phase == row.ipm->phase &&
                                  sink.rows[k + 1].record.iteration == row.iteration + 1 &&
                                  sink.rows[k + 1].record.step_norm.has_value();
        if (!next_stepped) {
            ++no_step_rows;
            EXPECT_FALSE(row.diagnostics.ipm->barrier_objective_next_mu.has_value())
                << "iter " << row.iteration;
        } else {
            EXPECT_TRUE(row.diagnostics.ipm->barrier_objective_next_mu.has_value())
                << "iter " << row.iteration;
        }
    }
    EXPECT_GT(no_step_rows, 0) << "non-vacuous: a row no step left exists";
}

// --- rider 11: both engines report the same census on the same problem ---------------------

struct MixedRows final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {2, 4, 8, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -5.0, -inf;
        xu << inf, 5.0;
        // equality; lower-bounded; upper-bounded; range
        gl << 1.0, 0.0, -inf, -1.0;
        gu << 1.0, inf, 3.0, 2.0;
    }
    double eval_f(hven::ConstVecRef x) const override {
        return (x[0] - 2.0) * (x[0] - 2.0) + (x[1] - 1.0) * (x[1] - 1.0);
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g << 2.0 * (x[0] - 2.0), 2.0 * (x[1] - 1.0);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g << x[0] + x[1], x[0], x[1], x[0] - x[1];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0, 1, 1, 2, 2, 3, 3;
        c << 0, 1, 0, 1, 0, 1, 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override {
        v << 1.0, 1.0, 1.0, 0.0, 0.0, 1.0, 1.0, -1.0;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v << 2.0 * obj_factor, 2.0 * obj_factor;
    }
    std::string name() const override { return "MixedRows"; }
};

TEST(TraceV1Contract, BothEnginesReportTheSameDeclaredCensusOnTheSameProblem) {
    const Vec x0 = vec2(0.5, 0.5);
    ProblemStatistics stats[2];
    for (int e = 0; e < 2; ++e) {
        Problem problem(std::make_shared<MixedRows>());
        CaptureSink sink;
        if (e == 0) {
            IpmOptions o;
            o.common.verbosity = Verbosity::kSilent;
            IpmSolver solver(o);
            solver.attach_trace(&sink);
            (void)solver.solve(problem, x0);
        } else {
            SqpOptions o;
            o.common.verbosity = Verbosity::kSilent;
            SqpSolver solver(o);
            solver.attach_trace(&sink);
            (void)solver.solve(problem, x0);
        }
        ASSERT_FALSE(sink.begins.empty());
        stats[e] = sink.begins.front().statistics;
    }
    const ProblemStatistics &a = stats[0];
    const ProblemStatistics &b = stats[1];
    EXPECT_EQ(a.equality_rows, 1);
    EXPECT_EQ(a.lower_bounded_rows, 1);
    EXPECT_EQ(a.upper_bounded_rows, 1);
    EXPECT_EQ(a.range_rows, 1);
    EXPECT_EQ(a.constraints, 4);
    EXPECT_EQ(a.variables, 2);
    EXPECT_EQ(a.lower_bounded_variables, 1);
    EXPECT_EQ(a.upper_bounded_variables, 1);
    EXPECT_EQ(a.equality_rows, b.equality_rows);
    EXPECT_EQ(a.lower_bounded_rows, b.lower_bounded_rows);
    EXPECT_EQ(a.upper_bounded_rows, b.upper_bounded_rows);
    EXPECT_EQ(a.range_rows, b.range_rows);
    EXPECT_EQ(a.free_rows, b.free_rows);
    EXPECT_EQ(a.constraints, b.constraints);
    EXPECT_EQ(a.variables, b.variables);
    EXPECT_EQ(a.free_variables, b.free_variables);
    EXPECT_EQ(a.lower_bounded_variables, b.lower_bounded_variables);
    EXPECT_EQ(a.upper_bounded_variables, b.upper_bounded_variables);
    EXPECT_EQ(a.boxed_variables, b.boxed_variables);
    EXPECT_EQ(a.fixed_variables, b.fixed_variables);
    EXPECT_EQ(a.absent_bounds, b.absent_bounds);
}

// --- rider 10: the IPM record's mu is the barrier parameter at the point, caller units ---------

TEST(TraceV1Contract, TheIpmRecordMuIsTheBarrierParameterAtThePointInCallerUnits) {
    for (const BatteryCase &c : battery()) {
        SCOPED_TRACE(c.name);
        CaptureSink sink;
        const RunResult r = do_run(Engine::kIpm, c, {.sink = &sink, .callback = true});
        ASSERT_EQ(r.events.size(), sink.rows.size());
        ASSERT_TRUE(sink.begins.front().ipm.has_value());
        const double initial = sink.begins.front().ipm->barrier_initial;
        const double scale = sink.begins.front().ipm->objective_scale;
        ASSERT_TRUE(r.ipm_infos.front().has_value());
        EXPECT_EQ(r.ipm_infos.front()->mu, initial / scale)
            << "point 0 was evaluated under the start mu";
        for (std::size_t k = 0; k < sink.rows.size(); ++k) {
            const IterationRecord &row = sink.rows[k].record;
            EXPECT_TRUE(bit_equal(r.ipm_infos[k]->mu, row.ipm->mu)) << "event k is record k";
            // Caller units: the engine's value divided by the objective scale.
            EXPECT_TRUE(bit_equal(row.ipm->mu, row.diagnostics.ipm->mu_internal / scale)) << k;
        }
    }
}

// --- proof 3: observation changes no counter ---------------------------------------

TEST(TraceV1Contract, ObservationChangesNoCounterStatusOrPoint) {
    for (Engine e : {Engine::kIpm, Engine::kSqp}) {
        for (const BatteryCase &c : battery()) {
            SCOPED_TRACE(std::string(name(e)) + " " + c.name);
            const RunResult bare = do_run(e, c, {});

            std::ostringstream json;
            JsonLinesTraceSink sink(json);
            std::string console_text;
            RunResult traced;
            {
                // The kDetail console writes to stdout; capture it so the run is quiet.
                hven::testing::StdoutCapture capture;
                traced = do_run(e, c, {.sink = &sink, .verbosity = Verbosity::kDetail});
                console_text = capture.text();
            }
            expect_same_run(bare, traced);
            EXPECT_GT(sink.lines_written(), 0);
            EXPECT_NE(console_text.find("exit "), std::string::npos) << console_text;

            std::ostringstream json2;
            JsonLinesTraceSink sink2(json2);
            const RunResult both =
                do_run(e, c, {.sink = &sink2, .callback = true, .payload = IterationPayload::kAll});
            expect_same_run(bare, both);
            EXPECT_EQ(mask_wall(json.str()), mask_wall(json2.str()))
                << "the console and the callback change no byte of the trace";
        }
    }
}

// --- the JSON stream's own shape ------------------------------------------------------

TEST(TraceV1Contract, TheStreamIsV1WithContiguousSeqAndOneSidPerSolve) {
    for (Engine e : {Engine::kIpm, Engine::kSqp}) {
        const BatteryCase &c = battery()[2];
        SCOPED_TRACE(name(e));
        std::ostringstream json;
        JsonLinesTraceSink sink(json);
        const RunResult r1 = do_run(e, c, {.sink = &sink});
        const RunResult r2 = do_run(e, c, {.sink = &sink});
        std::istringstream in(json.str());
        std::string line;
        long long seq = 0;
        long long iter_lines_sid1 = 0;
        long long iter_lines_sid2 = 0;
        int begins = 0;
        int ends = 0;
        while (std::getline(in, line)) {
            ++seq;
            ASSERT_EQ(line.rfind("{\"v\":1,\"ev\":\"", 0), 0U) << line;
            EXPECT_NE(line.find("\"seq\":" + std::to_string(seq) + ",\"sid\":"), std::string::npos)
                << line;
            EXPECT_NE(line.find(std::string("\"eng\":\"") + name(e) + "\""), std::string::npos)
                << line;
            // The quoted token: the counter name ipm.curvature_tests_unknown_pivots contains the
            // bare word and is in the schema.
            EXPECT_EQ(line.find("\"unknown\""), std::string::npos) << line;
            const bool sid1 = line.find(",\"sid\":1,") != std::string::npos;
            const bool sid2 = line.find(",\"sid\":2,") != std::string::npos;
            EXPECT_TRUE(sid1 || sid2) << line;
            if (line.find("\"ev\":\"iter\"") != std::string::npos) {
                (sid1 ? iter_lines_sid1 : iter_lines_sid2) += 1;
            }
            begins += line.find("\"ev\":\"solve.begin\"") != std::string::npos ? 1 : 0;
            ends += line.find("\"ev\":\"solve.end\"") != std::string::npos ? 1 : 0;
        }
        EXPECT_EQ(begins, 2);
        EXPECT_EQ(ends, 2);
        const Index extra = e == Engine::kSqp ? 1 : 0;
        EXPECT_EQ(iter_lines_sid1, r1.iterations + extra);
        EXPECT_EQ(iter_lines_sid2, r2.iterations + extra);
    }
}

// --- 12b: one record, one meaning, on every IPM carrier ------------------------------------------

// c(x) = x0^2 + x1^2 + 1 = 0 has no real solution: the IPM enters its nested l1 restoration.
struct NoRealRoot final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -inf, -inf;
        xu << inf, inf;
        gl << 0.0;
        gu << 0.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return x[0] + x[1]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override { g << 1.0, 1.0; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = x[0] * x[0] + x[1] * x[1] + 1.0;
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        v << 2.0 * x[0], 2.0 * x[1];
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        v << 2.0 * lambda[0], 2.0 * lambda[0];
    }
    std::string name() const override { return "NoRealRoot"; }
};

struct IpmCarriers {
    IpmResult result;
    std::vector<IterationSnapshot> events;
    std::vector<std::string> iter_lines;
    double objective_scale = 0.0; // read off the stream's solve.begin, not off a record
};

IpmCarriers run_ipm_carriers(const std::shared_ptr<hven::Nlp> &nlp, const Vec &x0, IpmOptions o) {
    o.common.verbosity = Verbosity::kSilent;
    IpmCarriers out;
    std::ostringstream os;
    {
        JsonLinesTraceSink json(os);
        IpmSolver solver(o);
        solver.attach_trace(&json);
        solver.set_iteration_callback(
            [&out](const IterationEvent &e) {
                out.events.push_back(hven::snapshot(e));
                return CallbackAction::kContinue;
            },
            IterationPayload::kVectors);
        Problem problem(nlp);
        out.result = solver.solve(problem, x0);
    }
    std::istringstream is(os.str());
    const std::regex scale_re("\"objective_scale\":([^,}]+)");
    for (std::string line; std::getline(is, line);) {
        if (line.find("\"ev\":\"iter\"") != std::string::npos) {
            out.iter_lines.push_back(line);
        } else if (line.find("\"ev\":\"solve.begin\"") != std::string::npos) {
            std::smatch m;
            if (std::regex_search(line, m, scale_re)) {
                out.objective_scale = std::stod(m[1].str());
            }
        }
    }
    return out;
}

// The record as the trace writes it, from `"iteration":` on (the envelope's `seq` differs).
std::string iter_body(const std::string &line) {
    const std::size_t at = line.find("\"iteration\":");
    return at == std::string::npos ? std::string() : line.substr(at);
}

std::string serialized(const IterationRecord &r) {
    std::ostringstream os;
    {
        JsonLinesTraceSink json(os);
        json.on_iter(IterTraceEvent{r});
    }
    return iter_body(os.str().substr(0, os.str().find('\n')));
}

std::vector<IpmCarriers> one_meaning_solves() {
    std::vector<IpmCarriers> runs;
    runs.push_back(run_ipm_carriers(battery()[0].make(), battery()[0].start(), IpmOptions{}));
    IpmOptions restoring;
    restoring.advanced.restoration_mode = IpmRestorationMode::kL1Nested;
    restoring.advanced.max_restoration_entries = 1;
    runs.push_back(run_ipm_carriers(std::make_shared<NoRealRoot>(), vec2(1.0, 1.0), restoring));
    return runs;
}

TEST(TraceV1Contract, IpmEventHistoryRowAndTraceLineAreOneRecordOnEveryIteration) {
    Index restoration_rows = 0;
    for (const IpmCarriers &c : one_meaning_solves()) {
        const std::vector<IterationRecord> &h = c.result.history;
        ASSERT_GT(h.size(), 3U);
        ASSERT_EQ(c.events.size(), h.size()) << "one event per row";
        ASSERT_EQ(c.iter_lines.size(), h.size()) << "one trace line per row";
        for (std::size_t k = 0; k < h.size(); ++k) {
            SCOPED_TRACE("row " + std::to_string(k));
            const IterationRecord &row = h[k];
            const IterationSnapshot &ev = c.events[k];
            restoration_rows += row.recovering ? 1 : 0;
            // event == history row: the step members and the whole engine block, bit for bit.
            EXPECT_EQ(ev.iteration, row.iteration);
            EXPECT_EQ(ev.recovering, row.recovering);
            EXPECT_TRUE(hven::test::same_value(ev.step_norm, row.step_norm));
            ASSERT_TRUE(ev.ipm.has_value() && row.ipm.has_value());
            EXPECT_TRUE(hven::test::same_block(*ev.ipm, *row.ipm));
            // history row == trace line: the line IS the row's serialization.
            EXPECT_EQ(iter_body(c.iter_lines[k]), serialized(row));
            // A phase's first record: every step member absent, on every carrier.
            const bool first = k == 0 || h[k - 1].ipm->phase != row.ipm->phase;
            if (first) {
                EXPECT_FALSE(row.step_norm || row.accepted || row.soc || row.watchdog);
                EXPECT_FALSE(row.ipm->alpha_primal || row.ipm->alpha_dual ||
                             row.ipm->regularization_primal || row.ipm->regularization_dual ||
                             row.ipm->inertia_corrections || row.ipm->line_search_trials);
                const IpmIterationDiagnostics &d = *row.diagnostics.ipm;
                EXPECT_FALSE(d.alpha_scale || d.alpha_primal_boundary || d.alpha_dual_boundary ||
                             d.regularization_primal_total || d.proximal_primal ||
                             d.perturbed_pivots || d.merit || d.merit_penalty_1 ||
                             d.merit_penalty_2 || d.first_rejected_trial ||
                             d.theta_first_rejected || d.eval_exceptions);
                EXPECT_FALSE(ev.step_norm.has_value());
                EXPECT_NE(c.iter_lines[k].find("\"step_norm\":null"), std::string::npos);
            } else {
                // Every later record was reached by an iteration: its factorization is reported.
                EXPECT_TRUE(row.soc.has_value() && row.watchdog.has_value());
                EXPECT_TRUE(row.ipm->regularization_dual.has_value());
            }
        }
    }
    EXPECT_GT(restoration_rows, 0) << "non-vacuous: the second solve ran restoration rows";
}

// THE CONVENTION PIN: record k's step_norm is the displacement of the iterates the callback
// reports, ||x_k - x_(k-1)||_inf, for every accepted step (computed independently of the engine's
// own step arithmetic, so a record reading the row it leaves instead of the row it reaches fails).
TEST(TraceV1Contract, IpmStepNormIsTheDisplacementBetweenTheReportedIterates) {
    Index pinned = 0;
    Index pinned_in_restoration = 0;
    for (const IpmCarriers &c : one_meaning_solves()) {
        const std::vector<IterationRecord> &h = c.result.history;
        for (std::size_t k = 1; k < h.size(); ++k) {
            const IterationRecord &row = h[k];
            if (h[k - 1].ipm->phase != row.ipm->phase || !row.accepted.value_or(false) ||
                row.rolled_back) {
                continue;
            }
            SCOPED_TRACE("row " + std::to_string(k));
            ASSERT_TRUE(row.step_norm.has_value());
            const Vec &x1 = c.events[k].x;
            const Vec &x0 = c.events[k - 1].x;
            ASSERT_EQ(x1.size(), x0.size());
            const double moved = (x1 - x0).lpNorm<Eigen::Infinity>();
            const double size =
                1.0 + std::max(x1.lpNorm<Eigen::Infinity>(), x0.lpNorm<Eigen::Infinity>());
            EXPECT_NEAR(*row.step_norm, moved, 8.0 * std::numeric_limits<double>::epsilon() * size);
            ++pinned;
            pinned_in_restoration += row.recovering ? 1 : 0;
        }
    }
    EXPECT_GT(pinned, 5) << "non-vacuous";
    EXPECT_GT(pinned_in_restoration, 0) << "non-vacuous: restoration steps are pinned too";
}

// Units: `ipm.mu` is the caller's (the engine value over the objective scale the stream's
// solve.begin declares), the first record's is the start value, and alpha is the length taken.
TEST(TraceV1Contract, IpmMuIsInCallerUnitsAndAlphaIsTheLengthTaken) {
    // The v0.2.0 search: this case takes shortened steps there (the alpha check is non-vacuous)
    // and none under the 0.2.1 default.
    IpmOptions o = hven::test_support::ipm_v020_search();
    o.objective_scale = 8.0;
    const IpmCarriers c = run_ipm_carriers(battery()[0].make(), battery()[0].start(), o);
    ASSERT_EQ(c.objective_scale, 8.0) << "premise: the solve ran scaled";
    const std::vector<IterationRecord> &h = c.result.history;
    ASSERT_GT(h.size(), 3U);
    EXPECT_EQ(h[0].ipm->mu, o.barrier_initial / 8.0) << "point 0 was evaluated under the start mu";
    Index alphas = 0;
    for (const IterationRecord &row : h) {
        EXPECT_EQ(row.ipm->mu, row.diagnostics.ipm->mu_internal / 8.0);
        if (row.ipm->alpha_primal) {
            const IpmIterationDiagnostics &d = *row.diagnostics.ipm;
            EXPECT_EQ(*row.ipm->alpha_primal, *d.alpha_scale * *d.alpha_primal_boundary);
            EXPECT_EQ(*row.ipm->alpha_dual, *d.alpha_scale * *d.alpha_dual_boundary);
            EXPECT_LE(*row.ipm->alpha_primal, 1.0);
            alphas += *d.alpha_scale < 1.0 || *d.alpha_primal_boundary < 1.0 ? 1 : 0;
        }
    }
    EXPECT_GT(alphas, 0) << "non-vacuous: some step was shortened";
}

// rolled_back is STATE: it sits on the record AT the restored point -- the point the previous
// record already described -- and does not shift with the step members. The gradient is
// non-finite the first time the iterate crosses x0 > 1.2 (the line search reads f and c only, so
// the step is accepted and the committed point's evaluation fails): the step is rolled back.
struct GradientHole final : hven::Nlp {
    mutable int holes = 1;
    hven::NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -inf, -inf;
        xu << inf, inf;
        gl << 3.0;
        gu << 3.0;
    }
    double eval_f(hven::ConstVecRef x) const override {
        return (x[0] - 2.0) * (x[0] - 2.0) + (x[1] - 1.0) * (x[1] - 1.0);
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g << 2.0 * (x[0] - 2.0), 2.0 * (x[1] - 1.0);
        if (x[0] > 1.2 && holes > 0) {
            --holes;
            g[0] = std::numeric_limits<double>::quiet_NaN();
        }
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g[0] = x[0] + x[1]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v << 1.0, 1.0; }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v << 2.0 * obj_factor, 2.0 * obj_factor;
    }
    std::string name() const override { return "GradientHole"; }
};

TEST(TraceV1Contract, IpmRolledBackIsOnTheRecordAtTheRestoredPoint) {
    const IpmCarriers c = run_ipm_carriers(std::make_shared<GradientHole>(), vec2(0.0, 0.0), {});
    const std::vector<IterationRecord> &h = c.result.history;
    ASSERT_GE(c.result.counters.nonfinite_step_rollbacks, 1) << "premise: a step was rolled back";
    Index flagged = 0;
    for (std::size_t k = 0; k < h.size(); ++k) {
        if (!h[k].rolled_back) {
            continue;
        }
        ++flagged;
        ASSERT_GT(k, 0U);
        // The record AT the restored point: the same x the previous record reported.
        EXPECT_EQ((c.events[k].x - c.events[k - 1].x).lpNorm<Eigen::Infinity>(), 0.0) << k;
    }
    EXPECT_EQ(flagged, c.result.counters.nonfinite_step_rollbacks);
}

} // namespace
