// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// sqp_solver_state.h -- private: the state of one solve (`SolveState`, divided by subject) and of
// one major iteration (`MajorState`), and a few smaller ones. Most functions that work on them are
// in the .cpp files of this folder. `MajorState` and `QpAnswerRoute` have one member more in test
// builds (HVEN_TESTING), so all files that include this header must be compiled with the same
// setting.

#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <hven/detail/sqp/asked_subproblems.h>
#include <hven/detail/sqp/equality_basis.h>
#include <hven/detail/sqp/inner_boundary.h>
#include <hven/detail/sqp/sqp_solver_impl.h>

namespace hven::detail {

// Measures of an iterate of a scaled solve in the caller's units. They are formed while the rows
// are at hand, because each row has a factor of its own. `feasibility` is the largest violation of
// rows and bounds, `violation_l1` the sum over the rows alone. In the sum a NaN survives; in the
// largest violation it may not (caller_scale_row_measures).
struct CallerScaleRowMeasures {
    double feasibility = 0.0;
    double violation_l1 = 0.0;
    /// Only with scaled variables (caller_unit_stationarity), else NaN: a division by the factor of
    /// the objective is enough then.
    double stationarity = std::numeric_limits<double>::quiet_NaN();
};

// SqpOptions::advanced.equality_basis in this solve: the subproblems may leave out equality rows
// that depend on the others. `basis` has the size of the model's equality rows also where it drops
// none.
struct EqualityBasisState {
    struct Evidence {
        bool valid = false;
        std::uint64_t group = 0;
        std::vector<unsigned char> bytes; // rows, columns, values; `group` is their hash
        Vec x;                            // the iterate it was read at
        Index major = -1;
    };
    bool on = false;
    bool suspect = false;        // the last reading found a gap that contradicts the other rows
    bool refuse_pending = false; // the next QP that is built carries every row
    detail::InnerFailures *failures = nullptr; // the solver's list of exceptions caught inside
    detail::EqualityBasis basis;
    Index streak = 0;
    Index last_recompute_major = -1;
    Vec row_units;                  // min(1, row factor) (detail::caller_row_units), for the split
    std::vector<Evidence> evidence; // for each dropped row: where it contradicted the others
    Vec gap;
    std::vector<detail::EqualityGapBand> band;
    // The split that the last dispatched QP with a reduced basis was built with
    // (detail::hold_row_split).
    std::shared_ptr<const detail::RowSplit> asked_split;
};

// What a failed attempt at a subproblem looked like, to see that another way of solving it has
// failed just as the one before (sqp_qp_failure.cpp).
struct RetryFingerprint {
    QpStatus status = QpStatus::kOptimal;
    Index minor_iters = 0;
    Index factorizations = 0;
    Index dep_blocker_terminations = 0;
    Index zero_motion_cap_hits = 0;
    Index stagnation_stops = 0;
    Index certificate_bound_refusals = 0;
    Index certificate_row_refusals = 0;
    Vec x;

    static RetryFingerprint of(const QpSolution &qs) {
        RetryFingerprint f;
        f.status = qs.status;
        f.minor_iters = qs.counters.minor_iters;
        f.factorizations = qs.counters.factorizations;
        f.dep_blocker_terminations = qs.counters.diagnostics.dep_blocker_terminations;
        f.zero_motion_cap_hits = qs.counters.diagnostics.zero_motion_cap_hits;
        f.stagnation_stops = qs.counters.diagnostics.stagnation_stops;
        f.certificate_bound_refusals = qs.counters.diagnostics.certificate_bound_refusals;
        f.certificate_row_refusals = qs.counters.diagnostics.certificate_row_refusals;
        f.x = qs.x;
        return f;
    }
    // x by its bits: a NaN can be equal to itself, +0.0 and -0.0 differ.
    bool operator==(const RetryFingerprint &o) const {
        return status == o.status && minor_iters == o.minor_iters &&
               factorizations == o.factorizations &&
               dep_blocker_terminations == o.dep_blocker_terminations &&
               zero_motion_cap_hits == o.zero_motion_cap_hits &&
               stagnation_stops == o.stagnation_stops &&
               certificate_bound_refusals == o.certificate_bound_refusals &&
               certificate_row_refusals == o.certificate_row_refusals && x.size() == o.x.size() &&
               (x.size() == 0 ||
                std::memcmp(x.data(), o.x.data(),
                            static_cast<std::size_t>(x.size()) * sizeof(double)) == 0);
    }
};

// An optimal end as it is put back where the solve returns to it (`put_back_end`).
struct SqpSolverImpl::KeptEnd {
    Vec x, lambda_e, lambda_i;
    NlpEval ev;
    SqpKkt kkt;
    SqpMajorRow row;
    QpSolution seed;
    bool have_seed = false;
    QpProblem qp; // the last subproblem before the check: the exported structure is read from it
    bool qp_built = false;
    double delta = 0.0;
    double last_dual_mu = 0.0;
    std::optional<FunnelStrategy> funnel;
    SecondOrderCheckState infeasibility_second_order = SecondOrderCheckState::kNotRun;
    bool moved_onto_bounds = false;
};

// The check at an optimal end (ask_at_end).
struct SqpSolverImpl::EndCheck {
    std::optional<KeptEnd> here; // while the check is asked and has not decided
    std::optional<KeptEnd> kept; // the lowest end that the solve has left, or is leaving
    // The step by which it left that end: the objective there and the fall the step promised.
    std::optional<detail::LeftIterate> left;
    // x is the kept end: the check has a step, and none was accepted yet. A smaller region is then
    // asked.
    bool open = false;
    bool at_floor = false; // the region cannot be made smaller
    // What the solve has reached since it left the kept end, at the iterates it stood at.
    struct Since {
        bool lower_point = false; // feasible, and lower than the end as may_leave_again() asks
        double least_f = std::numeric_limits<double>::infinity();
        bool falling = false; // the last of these had a lower f than all before it
    };
    Since since;
};

// What a restoration leaves for the end of the solve. enter_restoration and the functions it calls
// write it, and partly read it again; end_after_restoration reads the rest. The RestorationOutcome
// that enter_restoration returns says only which way to go.
struct SqpSolverImpl::RestorationState {
    // A restoration was admitted in this solve. Set before its phase runs.
    bool used = false;
    // How many were admitted, and how many steps the solve had accepted when it last resumed after
    // one. The first needs room below `max_restoration_entries`; each later one also a step
    // accepted since (detail::restoration_entry_admissible).
    Index entries = 0;
    Index accepted_at_resume = 0;
    // One restoration can work in two passes: with the independent equality rows, then with all.
    // The escapes along negative curvature that the first pass has used, for the limit
    // `max_restoration_escapes` of both.
    Index escapes_carry = 0;
    // Of the restoration in progress, over both passes.
    LeastPoint least_point;
    // The beginning of a restoration was reported (MessageKind::kRestorationEntered) and its end
    // not yet. If an exception leaves it open, enter_restoration closes it.
    bool entry_open = false;
    // How the solve ends if it does not resume, with the measures of the point handed back.
    SolveStatus status = SolveStatus::kNumericalError;
    SqpKkt kkt;
    double f = std::numeric_limits<double>::quiet_NaN();
    // The multipliers handed back are those of the phase, which scales no rows and no objective:
    // `finish` must not divide them by the factors of this solve. False where the multipliers are
    // the solve's own, or 0.
    bool multipliers_are_caller_scale = false;
    // Why it ended so, and more words where there are any.
    StopReason reason = StopReason::kRestorationNoClaim;
    std::string detail;
    // The point handed back is one that the restoration has found: the one its phase handed back,
    // or that of least violation (`least_point`). False where the solve hands back the point it had
    // asked for a restoration at. The answer of the last QP does not describe a point from the
    // restoration, so the exported warm start gets no working set for it (end_after_restoration).
    bool moved_x = false;
    // The multipliers were set to 0 after `kkt` was measured, since the phase left no point that
    // can be used. The stationarity and complementarity in `kkt` are those of the old multipliers,
    // so the shared diagnostics of the result leave them out.
    bool duals_cleared = false;
    // The phase was stopped, and the solve was put back at the point before it. The best point can
    // still be returned instead.
    bool stopped_in_recovery = false;
    // The reported measures of the point handed back; only if `moved_x`. They are taken inside the
    // restoration, where that point was evaluated: `iterate.ev` stays the evaluation of the point
    // before.
    DeclaredDiagnosticsStash diag;
};

// Watches the full steps after a warm start: the best point so far, and the two signs that they do
// not converge (kWarmResidualGrowthMax, kWarmFullStepWindow).
struct SqpSolverImpl::FullStepWatchdog {
    // Best by the largest of stationarity, feasibility and complementarity. At either sign the
    // solve goes back to it; `best_ev` is a copy, so that this needs no evaluation.
    Vec best_x, best_lambda_e, best_lambda_i;
    NlpEval best_ev;
    double best_residual = std::numeric_limits<double>::infinity();
    // Infinite before the first iteration, which therefore never counts as growth.
    Index growth_in_a_row = 0;
    Index majors_since_best = 0;
    double prev_residual = std::numeric_limits<double>::infinity();
};

// The best point so far, for CommonOptions::return_best and for SqpResult::best_iterate.
struct SqpSolverImpl::BudgetBest {
    // Kept only while `RecordState::best_armed`. Which point is better: detail::best_improves, and
    // in the solver of a restoration phase detail::restoration_best_improves. Not the measure of
    // FullStepWatchdog. Keeping it needs no evaluation.
    Vec x, lambda_e, lambda_i;
    SqpKkt kkt;
    // The violation is MajorState::caller_violation; f as the solve scales it.
    double h = std::numeric_limits<double>::infinity();
    double f = std::numeric_limits<double>::infinity();
    // The reported measures, taken with the point: later its evaluation is gone.
    DeclaredDiagnosticsStash diag;
    // The point as `best_iterate` reports it, in the caller's units and variables, with the values
    // of its rows. `snap_row` is its index in the history: when that row is pushed, its facts are
    // added.
    IterationSnapshot snap;
    Vec rows_lambda_e, rows_lambda_i, rows_ce, rows_ci;
    Index snap_row = -1;
    bool snap_valid = false;
};

// The iterate before the last accepted step. A step is accepted on f and the constraints; that the
// gradient, a Jacobian or the Hessian is not finite at the new point (the Hessian of |t|^p with 1 <
// p < 2 at t = 0) shows only afterwards. The step is then taken back, if `valid`, if the radius has
// room to shrink, and not during the full steps after a warm start (roll_back_nonfinite_step).
struct SqpSolverImpl::NonfiniteRollback {
    bool valid = false;
    Vec x, lambda_e, lambda_i;
    NlpEval ev;
    // The radius of the step, before it grew, and the length of the step of the subproblem: the
    // radius is made smaller from them (rejected_radius).
    double delta = 0.0;
    double step_inf = std::numeric_limits<double>::quiet_NaN();
    Index rejections_at_iterate = 0;
    Index counted_run_at_iterate = 0;
    // As they were before the step.
    std::optional<detail::LeftIterate> left_downhill;
    bool way_down_here = false;
    bool moved_onto_bounds = false;
    EndCheck::Since since_end;
    // The evaluation of the trial point had failed already and is counted (a zero step is accepted
    // all the same).
    bool counted = false;
};

// The row of the history that was pushed last, the engine that solved its QP and the point it was
// measured at. For the report only: the next row tells of the attempt that led to its point, and
// how long the way to it was.
struct SqpSolverImpl::PushedRow {
    SqpMajorRow row;
    QpTraceMode mode = QpTraceMode::kWalk;
    Vec point;
};

// The current point, its evaluation, its trust region, and what has been seen or tried at it.
struct SqpSolverImpl::IterateState {
    // Where the kernel engine's last step along negative curvature started. Changed where such a
    // step is accepted, and put back where the step is taken back; a rejected step leaves it, so
    // that a smaller radius may search again. Restoration and the watchdog leave it too.
    std::optional<detail::LeftIterate> left_downhill;
    // A subproblem found a way down from this iterate, which passes the first-order test, and its
    // step was not taken. That test cannot see such a way, so the subproblem is asked before the
    // solve ends here, if the limits and the radius allow it (MajorState::passed_before_asking).
    // Cleared when a step is accepted, also one that leaves x as it was, where the watchdog goes
    // back, and where a restoration hands over its point. A move onto the bounds
    // (`try_move_onto_bounds`) keeps it.
    bool way_down_here = false;
    // The last accepted step was no longer than the tolerance and left x bit for bit as it was: a
    // sign that the multipliers of the QP will not improve either (fit_standing_prices).
    bool x_stood = false;
    bool moved_onto_bounds = false;
    Vec x, lambda_e, lambda_i;
    NlpEval ev;
    // `ev` is not the evaluation of `x`: the derivatives are just being evaluated, or a restoration
    // has handed back a point without its evaluation. record_interrupted_solve reports no `z` then.
    bool ev_lags_x = false;
    // No step was accepted, no restoration has moved x and `try_move_onto_bounds` has made no move:
    // an evaluation that fails here is reported as one at the start point. Comparing x with x0
    // would not do: a step taken back can end at x0 again.
    bool at_start = true;
    // What the model said when the derivatives in `ev` failed. Set where an evaluation becomes
    // `ev`, used where the step is taken back or the solve ends.
    std::string derivative_failure;
    double delta = 0.0;
    Index rejections_at_iterate = 0;
    // The same for the histogram of rejected steps. A step that is taken back counts above, where
    // the acceptance strategy reads it, but not here: no test of a step has rejected it.
    Index counted_run_at_iterate = 0;
    NonfiniteRollback rollback;
    // Whether the kernel engine may look for a step along negative curvature at this iterate.
    [[nodiscard]] bool looks_for_descent() const {
        return !left_downhill || detail::may_leave_again(ev.f, *left_downhill);
    }
};

struct QuasiNewtonState {
    // Both are made at the first subproblem, and never under kExact. `bridge` refers to `model`. It
    // brings a QP with the quasi-Newton matrix into the form an engine takes: a larger sparse QP,
    // or for the kernel engine a diagonal with a low-rank part. `skip_streak` counts the updates
    // refused in a row, for whatever reason.
    std::unique_ptr<detail::QnModel> model;
    std::optional<detail::QnLiftBridge> bridge;
    Index skip_streak = 0;
};

// The current QP and what is needed to solve or repeat it.
struct SqpSolverImpl::SubproblemState {
    explicit SubproblemState(const IpqpOptions &iopts) : ipqp_ladder(iopts) {}

    // Under kWalk, the QPs whose step was not judged, since one was judged last or a restoration
    // resumed: to see that one comes up again. Also whether the one further solve that is allowed
    // then, with nothing kept from earlier QPs, was used (asked_subproblems.h).
    detail::AskedSubproblems asked;
    QpProblem qp;
    // For each variable of `qp`, bit 1 where its lower and bit 2 where its upper side is the
    // caller's step limit and not a bound. Empty without a limit.
    std::vector<std::uint8_t> step_limit_sides;
    bool subproblem_is_stale = true;
    // False until the first subproblem is built. The structure hash of the exported warm start then
    // comes from the patterns of the seam, without a call of the model; a start that cannot be
    // evaluated exports none (make_warm_start).
    bool qp_built = false;
    QpSolution seed;
    bool have_seed = false;
    bool crash_pending = false;
    // The working set estimated at the first subproblem, if `crash_pending`.
    QpSolution crash_seed;
    // Failed subproblems in a row. Compared with `max_consecutive_qp_failures` before the failure
    // at hand is counted; not every failure is counted (retry_failed_subproblem). Set anew together
    // with the four members below.
    Index qp_failures_in_a_row = 0;
    // The ways already used, as a set of bits; the one that the next solve uses, once; the last
    // failure.
    std::uint8_t retry_rungs_used = 0;
    RetryRung pending_rung = RetryRung::kNone;
    bool retry_fp_valid = false;
    RetryFingerprint retry_fp;
    // The last solve of the active-set engine or the kernel engine was given a start that names
    // active rows or bounds, or the kernel one that was made for it. What the engine kept of it is
    // not known here.
    bool last_solve_warm_nonempty = false;
    // Counts the failures in a row of the interior-point engine, as route_through_ipqp_tier
    // classifies them; a second solve of the same QP with a smaller radius is left out. After
    // `ipqp_retire_after` the engine is not asked again for a subproblem of this solve.
    IpqpEscapeLadder ipqp_ladder;
    // The structure at the last solve of the interior-point engine: while it is the same, the
    // engine may keep its symbolic analysis.
    std::optional<StructureEpoch> ipqp_analysis_epoch;
    double ssn_prox_ingested = 0.0;
    EqualityBasisState eqb;
    QuasiNewtonState quasi_newton;
};

// Everything that can stop the solve before its goal, and the reason it gave.
struct SqpSolverImpl::LimitState {
    // The smaller of `opts_.common.max_iterations` and the budget of the call, which can only
    // tighten it. The iterations of a restoration count too: none is begun with nothing left for
    // it, and none gets more than is left.
    Index eff_max_iter = 0;
    // For `CommonOptions::time_limit_seconds`. The limit of factorizations is compared with the
    // counter of the solve, which includes those of a restoration.
    std::chrono::steady_clock::time_point limit_clock_start{};
    std::optional<std::chrono::steady_clock::time_point> kernel_deadline;
    // Which limit ended the solve, if one did; SolveStatus::kOptimal means none.
    SolveStatus limit_exit = SolveStatus::kOptimal;
    // Counts the ends that were refused because stationarity or complementarity fails its tolerance
    // in the caller's units. It starts anew where x moved or the measure fell enough
    // (`RefusalWindow`); after kRefusalStallWindow more refusals the solve ends
    // (MajorState::guard_stalled).
    detail::RefusalWindow guard_window;
    // For the ends kFinishManual and kFinishQpFailure: why, decided inside run_major.
    StopReason exit_reason = StopReason::kNone;
    std::string exit_detail;
    // Factorizations of the semismooth-Newton engine and of the refinement of its answers, added to
    // `qp_minor_iters` where the limit SolveBudget::max_minor_iterations is tested: the iterations
    // of that engine are not in `qp_minor_iters`. A factorization is not worth one iteration of the
    // active-set engine; the limit only needs a number that grows with the work.
    Index ssn_budget_charge = 0;
    // The same for the interior-point engine, where it solves the main subproblem.
    Index ipqp_budget_charge = 0;
    // A callback, here or in a restoration, or the stop token during a restoration has asked to
    // stop. Read before a subproblem is built.
    bool interrupted = false;
    // Of the call; a restoration gets it too.
    StopToken stop_token;
    // It was the token, not a callback. Set together with `interrupted`.
    bool token_interrupt = false;
    // The callback asked for the best point (kStopReturnBest). Means nothing without `interrupted`,
    // or with `token_interrupt`.
    bool stop_return_best = false;
};

// Where a repair was tried already. `prices_fitted_at` has every x at which fit_standing_prices
// made an estimate; the two below have the last point and multipliers only, so the same ones can
// come back after others.
struct SqpSolverImpl::RepairsTried {
    std::vector<Vec> prices_fitted_at;
    // Where the multipliers were estimated last because the test in the caller's units had refused
    // them (polish_stationarity_multipliers). fit_standing_prices does not meet it at the same
    // point and multipliers: that one needs the engine's test of stationarity to fail, this one to
    // pass.
    Vec polish_x, polish_lambda_e, polish_lambda_i;
    // Where try_move_onto_bounds tried last.
    Vec bound_move_x, bound_move_lambda_e, bound_move_lambda_i;
};

// The result, the best point kept for it, and what is reported of the way to it.
struct SqpSolverImpl::RecordState {
    SqpResult out;
    // The regularization of the multipliers that the active-set engine is given for the last QP,
    // for the exported warm start; also where another engine has solved it, and SqpMajorRow::mu can
    // then differ. The active-set engine can lower it while it solves (`ascent_footprint_rungs`).
    double last_dual_mu = 0.0;
    // To check that each iteration pushes one row of the history, or two where the second is a
    // terminal row (`terminal_rows`): rows pushed so far, and when the iteration began.
    Index rows_pushed = 0;
    // The counters as they were when the last row was pushed, so that a row reports the work since.
    // The first two also skip the work of a restoration, which has rows of its own; the third does
    // not.
    Index row_work_base_minor = 0;
    Index row_work_base_fact = 0;
    Index row_delta_base_fact = 0;
    Index rows_at_major_entry = 0;
    std::optional<PushedRow> prev_pushed;
    // Rows pushed for the end of a solve after a failed attempt (record_final_attempt).
    Index terminal_rows = 0;
    // The active set of the last QP that reported one, for SqpMajorRow::active_set_delta; empty at
    // the start, which is what the first is compared with. `activity_slack` is a work array.
    std::vector<bool> prev_ineq_active;
    std::vector<BoundState> prev_bound_state;
    Vec activity_slack;
    // Whether the best point is kept. Decided once at the start: a callback that is taken out
    // during the solve changes nothing.
    bool best_armed = false;
    // For the end StopReason::kCallerStationarityStalled: its point is stationary in the caller's
    // units to the looser tolerance `acceptable_stationarity_tol`. That end is reported as
    // acceptable only with it.
    bool caller_guard_acceptable = false;
    // Calls of the iteration callback for rows of this solve; push_history checks that it is
    // `rows_pushed` after each, if there is a callback. Not in SqpCounters, because it counts no
    // work.
    Index events_fired = 0;
    BudgetBest best;
    // `best` before the last improvement. Put back where the step to the improving point is taken
    // back; valid only while MajorState::best_improved.
    BudgetBest previous_best;
};

// The acceptance strategy and the full steps after a warm start.
struct SqpSolverImpl::GlobalizationState {
    // Never replaced during a solve: `full_step_funnel` points at it.
    std::unique_ptr<GlobalizationStrategy> strategy;
    bool funnel_started = false;
    // The strategy itself while full steps are taken after a warm start
    // (SqpOptions::advanced.warm_full_step), else null. Who ends them calls resume_from_restoration
    // on the strategy too, which ends them there.
    FunnelStrategy *full_step_funnel = nullptr;
    FullStepWatchdog full_step_watchdog;
};

// Only for the solver of a restoration phase. "The parent" is the solve that asked for the phase.
struct SqpSolverImpl::AsRestorationState {
    // The parent's violation at the best point so far, at first at the start of the phase. NaN
    // before the first iteration.
    double resto_best_parent_h = std::numeric_limits<double>::quiet_NaN();
    // How often in a row the phase was not allowed to end, though it passes its own test, since the
    // parent's violation last fell by a relative 1e-6, and that violation (phase_may_end_here).
    int end_refusals = 0;
    double end_refusal_h = std::numeric_limits<double>::infinity();
    // The last step was no longer than the tolerance and left x as it was, with no side of the
    // region active, and the multipliers it started from. If these stand still too, nothing is
    // gained by going on and the phase may end. If not, the Hessian of the Lagrangian can be
    // another, and the phase can still move.
    bool stepped_zero = false;
    Vec zero_step_lambda_e, zero_step_lambda_i;
};

// The state of one solve. prepare_solve fills it in place, and it is never moved: during the solve
// the solver keeps a pointer to `iterate.ev` (dual_sign_ev_). Not in it is what outlives the solve:
// the engines, the seam, the input of the call, and what record_solve still exports after it.
struct SqpSolverImpl::SolveState {
    explicit SolveState(const IpqpOptions &iopts) : subproblem(iopts) {}

    // --- fixed for the solve ---
    Index n = 0;
    bool ssn_mode = false;
    // A copy, because `finish` may take the scaling off the seam for one evaluation. Without
    // scaling its blocks are empty.
    detail::ProblemScaling solve_scaling;
    StartLevel resolved_level = StartLevel::kCold;
    bool warm_state_ingest = false;

    // --- the groups ---
    IterateState iterate;
    SubproblemState subproblem;
    LimitState limits;
    RepairsTried repairs_tried;
    RecordState record;
    GlobalizationState globalization;
    EndCheck end_check;
    RestorationState restoration;
    AsRestorationState as_restoration;
};

// The state of one iteration: the measures of the iterate it starts from, its row of the history,
// the answer of its QP and the trial point. It is made before run_major is called, because the end
// of a solve and the acceptance of a step still read it afterwards. Nothing may refer to it once
// the iteration is over.
struct SqpSolverImpl::MajorState {
    // --- the answer of the QP ---
    // `walk_owns_this_qp` starts as true, so that a QpMode nobody handles goes to the active-set
    // engine and an empty `qs` is never taken for an answer. `qs` to `walk_owns_this_qp` stay first
    // and in this order: another order can change the machine code of route_through_ssn_tier.
    QpSolution qs;
    // Set if `qs` is the answer of an elastic QP that was solved after the interior-point engine
    // had failed.
    std::optional<ElasticLadderReport> fallback_report;
    // The status with which that engine had failed. Read it only with `fallback_report`.
    QpStatus fallback_main_status = QpStatus::kOptimal;
    bool walk_owns_this_qp = true;
    // The step is that of the interior-point engine, or of the semismooth-Newton engine started
    // from it. For SqpMajorRow::mu, which then reports `opts_.qp.dual_regularization`; the engines
    // themselves can use another value.
    bool ipqp_chain_owns_the_step = false;
    // The kernel engine was asked and has no usable answer: `qs` is a failed subproblem.
    bool kernel_failed = false;
    // See KernelQpAnswer::fall_since_left: the step goes along negative curvature.
    std::optional<double> fall_since_left;
    std::optional<QpSolution> left_end; // the optimal end that step has left (take_left_end)
    // Where the kernel engine proved the QP infeasible. Can be offered as the start of the first
    // elastic QP.
    std::optional<detail::kernel::KernelStart> infeasible_end;
    // x passes the first-order test, but the subproblem is to be solved before the solve ends
    // (IterateState::way_down_here); until then `converged` is false. If run_major ends the solve
    // instead of going on, `solve_impl_body` ends it at x as converged.
    bool passed_before_asking = false;
    // The subproblem of this iteration is the one of ask_at_end().
    bool is_end_check = false;

    // --- the iterate this iteration starts from ---
    // Measured again where x or the multipliers are replaced within the iteration.
    SqpKkt kkt;
    // In mixed units: the values of the trial point and of the correction are written in the
    // caller's, the rest is in those of the solve, and push_history turns most of it into the
    // caller's in a copy.
    SqpMajorRow row;
    // The engine that solved the QP, for the trace and the history; until it is known, the one that
    // was chosen. After a fallback from the interior-point engine it can still name that one.
    QpTraceMode row_qp_mode = QpTraceMode::kWalk;
    // Only on a scaled solve.
    CallerScaleRowMeasures caller_row;
    // `caller_row` was measured: the convergence test then also asks for feasibility in those
    // units.
    bool caller_guard = false;
    detail::FeasibilityGates feasibility_gates() const {
        return {kkt.feasibility, caller_row.feasibility, caller_guard};
    }
    bool off_rows(double h, double tol) const { return feasibility_gates().off_rows(h, tol); }
    // The violation that is kept with a best point (`BudgetBest::h`).
    double caller_violation() const {
        return caller_guard ? caller_row.feasibility : kkt.feasibility;
    }
    // The step is no longer than the tolerance, with no side of the region active: the strategy
    // does not judge it. It is accepted, or leads to a restoration.
    bool unjudged = false;
    // The point passes the test of the scaled solve, but not that of stationarity or
    // complementarity in the caller's units.
    bool caller_refused = false;
    // The same for the rows and bounds; only the message reads it.
    bool refused_by_row = false;
    // The input of the QP as it was solved, for remember_unjudged_subproblem: the state can have
    // changed by the time it is called. And whether the kernel engine was asked, and whether a step
    // was judged.
    QpSolveOverrides asked_overrides;
    double asked_feasibility_limit = 0.0;
    double asked_optimality_limit = 0.0;
    std::shared_ptr<const detail::RowSplit> asked_split;
    int asked_rung = 0;
    bool kernel_asked = false;
    bool judged = false;
    // The iterate passes the convergence test. A check at the end can still take this back
    // (ask_at_end), and the return can change the status (sqp_termination.cpp).
    bool converged = false;
    // The solve ends because it was asked to stop. Taken before the callback sees the row of this
    // iteration: a stop it returns there comes too late if the solve ends anyway. It is read again
    // after a restoration, and for a step that is about to be committed.
    bool interrupted_exit = false;
    // This iterate became the best point (RecordState::previous_best).
    bool best_improved = false;
    // What the callback will be shown, in the caller's units. Taken where the iterate is measured
    // and not where the row is pushed: a restoration may have moved `st.iterate` in between, and
    // the event would show two points at once. Only the parts that the callback asks for; empty
    // without a callback.
    Vec event_x;
    // The point itself, in the units of the solve, kept apart from `st.iterate` for the same
    // reason: the length of the way to it is reported.
    Vec row_point;
    Vec event_lambda_e, event_lambda_i, event_z;
    Vec event_ce, event_ci;
    // The constraint values were taken at a point that could be measured. Their size does not tell:
    // they can be empty there too.
    bool event_rows_measured = false;
    // NaN where nothing could be measured; a 0 would look converged.
    detail::DeclaredDiagnostics event_diag;
    // `event_diag` was measured; the snapshot of a new best point may use it (caller_point).
    bool event_diag_taken = false;

    // --- the trial point, its judgement and the second-order correction ---
    // `ev_trial` has values only, until refresh_derivatives_at is called on it. Where the corrected
    // step is committed instead, `ev_soc` is the next evaluation.
    Vec x_trial;
    NlpEval ev_trial;
    StepContext ctx;
    // The second-order correction. `soc_applied`: its point is accepted in the place of `x_trial`.
    // Without it the members below may hold a correction that was rejected.
    bool soc_applied = false;
    NlpEval ev_soc;
    QpSolution qs_soc;
    Vec x_soc;
    // What the model said if the derivatives at the corrected point failed; goes with `ev_soc`.
    std::string soc_derivative_failure;

    // The step is that of an elastic QP and is not known to meet the linearized rows to the
    // tolerance.
    bool relaxed_step_open = false;

    // The step is the last point of a failed subproblem, or its projection onto the bounds: if it
    // is accepted, the multipliers stay as they are and the radius does not grow.
    bool failure_step = false;

    // The derivatives at the rejected trial point failed and are counted in `evaluation_errors`: a
    // restoration that is offered the same point must not count them again.
    bool trial_derivatives_counted = false;

    // With `interrupted_exit`: it was the stop token, not a callback. A token never makes the solve
    // return the best point in the place of the last (`returns_best_point`).
    bool token_exit = false;
    // The refusals in the caller's units have come to their limit (LimitState::guard_window).
    bool guard_stalled = false;
    // Which test refused it, for the message.
    bool guard_stall_stationarity = false;
    bool guard_stall_complementarity = false;
    // The same QP came up again although one was already solved with nothing kept: the solve ends,
    // or the restoration phase does.
    bool repeated_qp = false;
    // The restoration phase makes too little progress for its work (RestorationStallWindow).
    bool resto_stalled = false;
#ifdef HVEN_TESTING
    // The active-set engine that solved the QP. The test hook SqpLadderSeam::fail_walk_qps, which
    // makes that solve fail, must drop what the engine has kept.
    const QpEngine *walk_engine = nullptr;
#endif
};

// An iterate in the caller's units (caller_point).
struct SqpSolverImpl::PointInCallerUnits {
    Vec x, lambda_e, lambda_i, z, ce, ci;
    detail::DeclaredDiagnostics diag;
};

// Which failures lead to the elastic QP without a proof that the linearized constraints are
// infeasible.
struct SqpSolverImpl::ElasticReasonsWithoutProof {
    bool e2_termination_to_elastic = false;
    bool bound_refusal_to_elastic = false;
    bool rungs_exhausted_to_elastic = false;
};

// What happened between the answer of the QP engine and the trial point.
struct SqpSolverImpl::QpAnswerRoute {
    bool elastic_applied = false;
    // A larger penalty weight is taken to bring nothing more
    // (ElasticLadderReport::weight_exhausted).
    bool elastic_weight_exhausted = false;
    bool rho0_ceiling_hit = false;
    bool projected_zero_commit = false;
    bool projected_zero_refused = false;
    // The projected step is committed as it is, not replaced by zero.
    bool keep_projected_step = false;
    ElasticReasonsWithoutProof without_proof; ///< set by choose_failure_route
    std::optional<SqpElasticLadderRow> ladder_row;
    bool failure_step_offered = false;
    bool failure_step_rejected = false;
#ifdef HVEN_TESTING
    bool seam_exhaust_elastic = false;
#endif
};

// The result of judge_step.
struct SqpSolverImpl::TrialJudgement {
    StepVerdict verdict;
    detail::RejectCause reject_cause;
    bool zero_elastic_exhaustion;
};

} // namespace hven::detail
