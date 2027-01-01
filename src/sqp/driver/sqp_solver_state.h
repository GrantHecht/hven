// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// sqp_solver_state.h -- private to sqp/driver/. The state of one solve (SolveState) and of one
// major iteration (MajorState) of SqpSolverImpl. MajorState has one more member under HVEN_TESTING:
// all files that include this header are compiled with the same setting. The functions that work on
// the state are in the sqp_*.cpp files beside this one.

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

// The two history columns of a SCALED iterate that NO SCALAR RECOVERS, taken
// where the row vectors still exist.
//
// f, stationarity and complementarity are each homogeneous of degree one in the
// objective factor, so the export boundary divides them by `sf` and is done
// (problem_scaling.h's multiplier map). These two are not: `feasibility` is a
// maximum over ROW residuals -- each carrying its OWN factor -- and over BOUND
// violations, which carry none; `violation_l1` sums row residuals the same way.
// A single number computed from them therefore cannot be un-scaled after the
// fact, so both are recomputed here, at the measurement, and carried to the
// export boundary as two doubles.
//
// The arithmetic mirrors evaluate_kkt_over's feasibility fold and
// constraint_violation_l1 exactly, INCLUDING their NaN discipline, so that the
// caller-scale column and the engine-scale one differ only by the factors.
struct CallerScaleRowMeasures {
    double feasibility = 0.0;
    double violation_l1 = 0.0;
    /// The caller-unit stationarity on a column-scaled solve (caller_unit_stationarity,
    /// the ceiling's own measure); NaN when no column is scaled -- the row layer alone
    /// maps stationarity by dividing by the objective factor.
    double stationarity = std::numeric_limits<double>::quiet_NaN();
};

// SqpOptions::equality_basis's per-solve state. `basis` is always sized to the
// model's `me` (the identity when the option is off or nothing is dropped).
struct EqualityBasisState {
    struct Evidence {
        bool valid = false;
        std::uint64_t group = 0;
        std::vector<unsigned char> bytes; // the group's Jacobian values (hash = fast negative)
        Vec x;                            // the iterate it was read at
        Index major = -1;
    };
    bool on = false;
    bool suspect = false;        // the last refresh read a kInconsistent band
    bool refuse_pending = false; // a lift/projection solve failed; the next build carries every row
    detail::InnerFailures *failures = nullptr; // the driver's; where a converted exception is noted
    detail::EqualityBasis basis;
    Index streak = 0;
    Index last_recompute_major = -1;
    Vec row_units;                  // the solve's; every split of the solve is made in them
    std::vector<Evidence> evidence; // |D|, the inconsistency evidence per dropped row
    Vec gap;
    std::vector<detail::EqualityGapBand> band;
    // The split of the last dispatched QP that had one (detail::hold_row_split).
    std::shared_ptr<const detail::RowSplit> asked_split;
};

// ---------------------------------------------------------------------------
// THE SOLVE-SCOPE STATE. ONE instance, owned by
// `solve_impl_body`, initialised IN PLACE by `prepare_solve` -- never a
// returned object, because two of its members are pointers INTO it or into
// something it owns (`full_step_funnel` aims at `strategy`) and a returned
// aggregate would have to be re-pointed after the move.
//
// WHAT IS AND IS NOT IN HERE, from the ownership table
// (docs/notes/2026-09-m6-w5-t6-ownership.md section 2). IN: the ONE
// AUTHORITATIVE MUTABLE INSTANCE of everything that lives for the length of
// the solve. NOT IN, deliberately: the seam, the bridge, the caller input and
// the warm object (BORROWED -- they outlive the solve and are parameters);
// the driver's own engines, trace sink, staged IPQP seed and proximal export
// accumulators (members of SqpSolver, and `record_solve` READS the last of
// those after this body has returned); and every per-major object, which
// dies with its major and joins `MajorState`.
//
// The three NAMED SUB-BUNDLES below are the ownership table's groups L, M and
// N. They are types rather than a flat run because each is written as a unit
// by one piece of code and read as a unit by another.
// ---------------------------------------------------------------------------
// THE REPLAY GUARD'S FINGERPRINT of one failed attempt: two attempts with equal
// fingerprints are the same failure, whatever rung separated them.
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
    // Bitwise on the iterate: a NaN equals itself here, as a replay would reproduce it.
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

// An optimal end, with everything that its return reads.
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

struct SqpSolverImpl::SolveState {
    explicit SolveState(const IpqpOptions &iopts) : ipqp_ladder(iopts) {}

    // THE CHECK AT AN OPTIMAL END (ask_at_end).
    struct EndCheck {
        std::optional<KeptEnd> here; // while the check is asked and has not decided
        std::optional<KeptEnd> kept; // the lowest end that the solve has left, or is leaving
        // The step by which it left that end: the objective there and the fall the step promised.
        std::optional<detail::LeftIterate> left;
        // x is the kept end: the check has a step, and none was accepted yet. A smaller region is
        // then asked, and nothing else may move the solve away from x.
        bool open = false;
        bool at_floor = false; // the region cannot be made smaller
        // What the solve has reached since it left the kept end, at the iterates it stood at.
        struct Since {
            bool lower_point = false; // feasible, and lower than the end as may_leave_again() asks
            double least_f = std::numeric_limits<double>::infinity();
            bool falling = false; // the last major took a step, to a lower f than all before
        };
        Since since;
    };
    EndCheck end;

    // Written where a step is accepted. A rejected step changes nothing here, so a smaller radius
    // may search again, and a rollback puts back what stood before the step. A restoration and the
    // watchdog move the iterate and leave this as it is.
    std::optional<detail::LeftIterate> left_downhill;
    // A SUBPROBLEM AT THIS x WENT DOWN FROM A FIRST-ORDER POINT, and its step was not taken. The
    // first-order test cannot see such a way down: where x passes it, the subproblem is asked
    // before the solve ends (MajorState::passed_before_asking). Until a step is committed or x is
    // another one, and it goes with x where a step is rolled back. A move onto the bounds
    // (try_move_onto_bounds) keeps it on purpose: x moves by no more than the tolerance there, and
    // the way down is still open.
    bool way_down_here = false;
    // Whether the main QP at this iterate asks the kernel to look for a further way down.
    [[nodiscard]] bool looks_for_descent() const {
        return !left_downhill || detail::may_leave_again(ev.f, *left_downhill);
    }

    // THE RESTORATION EXIT PAYLOAD, and the ONE authoritative copy of it:
    // `enter_restoration` writes these and the two tagged finish arms
    // (`kFinishRestorationSeed`, `kFinishRestorationQp`) read them.
    // `RestorationOutcome` is a TAG and carries no second copy.
    struct RestorationExit {
        // AT LEAST ONE RESTORATION PHASE HAS RUN in this solve.
        bool used = false;
        // THE PHASES SERVICED SO FAR, and the main loop's accepted-step count at the
        // last resume: a later request is serviced only below
        // `SqpOptions::max_restoration_entries` and only once the loop has accepted a
        // step since that resume (`enter_restoration`).
        Index entries = 0;
        Index accepted_at_resume = 0;
        // The second-order escapes the retained-rows attempt of the CURRENT entry spent,
        // carried to its all-rows attempt (both attempts are one entry, under
        // `max_restoration_escapes`). Written only on the way into the retry.
        Index escapes_carry = 0;
        // The least point of the CURRENT entry, over both attempts.
        LeastPoint least_point;
        // A `restoration_entered` has been emitted whose `restoration_exited` has not: set where
        // the entry is announced, cleared by whichever exit closes it (the all-rows continuation's
        // included), and read by the entry's unwind owner, which closes an entry an exception
        // leaves open.
        bool entry_open = false;
        // Written by `enter_restoration` on the exits it decides, and read
        // only by the caller's two tagged restoration finish arms.
        // The default claims nothing.
        SolveStatus status = SolveStatus::kNumericalError;
        SqpKkt kkt;
        double f = std::numeric_limits<double>::quiet_NaN();
        // TRUE ONLY ON THE EXIT THAT ADOPTS THE SUB-SOLVE'S OWN MULTIPLIERS.
        // The restoration sub-solve runs UNSCALED, on the raw model, so the
        // selectors and the bound prices it hands back are ALREADY in the caller's
        // units; applying the ENGINE->CALLER map to them at the export boundary
        // would divide by `sf` a second time. Passed to `finish`, which skips the
        // map for exactly those blocks. False on every other restoration exit,
        // where the multipliers are the loop's own (or are cleared).
        bool multipliers_are_caller_scale = false;
        // Which restoration exit set `status`, read by the two tagged
        // finish arms beside it, and its words where the exit has any.
        StopReason reason = StopReason::kRestorationNoClaim;
        std::string detail;
        bool moved_x = false;
        // TRUE ON THE ARM THAT CLEARS THE MULTIPLIERS AFTER THE LAST
        // MEASUREMENT: the restoration walked somewhere the
        // main model cannot be measured, so the requesting point is returned
        // with `lambda_e`/`lambda_i` ZEROED -- while `st.resto.kkt` is still
        // the major's own KKT, whose `grad_lag` was folded at the multipliers
        // that have just been discarded. The point's PRIMAL diagnostics are
        // still measured; its dual ones are not, and the stash built at the
        // exit is told so rather than reporting a residual at prices nobody
        // gets back.
        bool duals_cleared = false;
        // A STOP LANDED INSIDE THE RESTORATION PHASE: the exit
        // returns the point restoration was entered from (moved_x false), and the
        // two tagged finish arms say so in the message.
        bool stopped_in_recovery = false;
        // THE SHARED DECLARED DIAGNOSTICS AT THE RESTORED POINT, filled inside
        // `enter_restoration` on the moved_x path and read only there. It is
        // the ONLY place that evaluation exists: `ev_r` is a local of that
        // function, `st.ev` is NOT replaced on this path (only on kResumed),
        // and the two things copied onto this struct today -- `kkt` and `f` --
        // do not carry the constraint blocks the shared diagnostics report.
        DeclaredDiagnosticsStash diag;
    };

    // THE FULL-STEP WATCHDOG SNAPSHOT (ownership doc section 2.2 M). INDEPENDENT
    // copies -- see the members.
    struct FullStepWatchdog {
        // The best iterate seen under the mode, by max(stationarity,
        // feasibility, complementarity) -- the watchdog
        // restores exactly this. `best_ev` is a COPY of the NlpEval already
        // in hand, so a restore costs no model evaluation.
        Vec best_x, best_lambda_e, best_lambda_i;
        NlpEval best_ev;
        double best_residual = std::numeric_limits<double>::infinity();
        // Consecutive majors whose residual GREW, and majors since the last
        // new best -- the two watchdog signals. `prev_residual` is the
        // previous major's reading, +inf before the first (so the first can
        // never register as a growth).
        Index growth_in_a_row = 0;
        Index majors_since_best = 0;
        double prev_residual = std::numeric_limits<double>::infinity();
    };

    // THE BUDGETED-MODE BEST-ITERATE SNAPSHOT (ownership doc section 2.2 N).
    struct BudgetBest {
        // BUDGETED MODE's own best-iterate tracking -- see sqp_solver_types.h's
        // CommonOptions::return_best note for the ordering (feasibility-first:
        // min h, tie-break min f) and why it is a DIFFERENT ranking from
        // the watchdog snapshot just above (that one answers "closest to a KKT point";
        // this one answers "best to hand a continuation driver"). Only
        // maintained when opts_.common.return_best is set -- a
        // common.return_best == kNever solve touches none of this. `kkt` is a COPY of the
        // `kkt` already computed this pass, so tracking costs no extra model or KKT evaluation.
        Vec x, lambda_e, lambda_i;
        SqpKkt kkt;
        // The violation of the rows and bounds, in the caller's units.
        double h = std::numeric_limits<double>::infinity();
        double f = std::numeric_limits<double>::infinity();
        // THE SHARED DECLARED DIAGNOSTICS OF THIS POINT, taken here because
        // this is the last moment its evaluation is in hand: by the time the
        // budget-best exit runs, `st.ev` has moved on to a later iterate. Four
        // doubles and two vector copies, on the improving passes only.
        DeclaredDiagnosticsStash diag;
        // THE SAME POINT AS best_iterate WILL REPORT IT: the caller's
        // units and variables, mapped where it was captured, with the four row
        // blocks beside it for Problem's row-space map. `snap_row` is its index in
        // `history`, so the push of that row can add the step taken from it.
        IterationSnapshot snap;
        Vec rows_lambda_e, rows_lambda_i, rows_ce, rows_ci;
        Index snap_row = -1;
        bool snap_valid = false;
    };

    // ---- solve invariants, written once by prepare_solve ------------------
    Index n = 0;
    bool ssn_mode = false;
    // THE EFFECTIVE MAJOR CAP FOR THIS SOLVE:
    // min(SolveBudget::max_iterations, opts_.max_iter) when the caller named
    // one, opts_.max_iter otherwise. min() and not max(): a caller may tighten
    // this engine's own limit and never loosen it. Read at all THREE sites that
    // used to read opts_.max_iter -- the exit conjunction, the restoration
    // REFUSAL and the restoration sub-driver's budget -- so a capped solve
    // cannot enter restoration it has no budget for, and cannot spend past the
    // caller's ceiling once it is in one. Equal to opts_.max_iter on every call
    // that names no budget, which is what makes this trajectory-neutral by
    // construction on every existing path.
    Index eff_max_iter = 0;
    // THE WORK AND TIME LIMITS (CommonOptions::max_factorizations and
    // time_limit_seconds), read at the same exit conjunction as the cap. The
    // clock starts at solve entry; the factorization count is
    // `out.counters.factorizations`, restoration sub-solves folded in.
    std::chrono::steady_clock::time_point limit_clock_start{};
    std::optional<std::chrono::steady_clock::time_point> kernel_deadline;
    // Which limit ended the solve, if one did; SolveStatus::kOptimal means none.
    SolveStatus limit_exit = SolveStatus::kOptimal;
    // THE CALLER-UNIT GUARD'S REFUSAL WINDOW (and its stasis rule):
    // detail::RefusalWindow, fed each refused major's guard measure and x. The
    // stall exit (`guard_stalled`) fires only on kRefusalStallWindow refusals that each left x
    // unchanged to rounding level with the measure not falling by kRefusalStallFactor; moving
    // x restarts the window, and so does the entry of an elastic/restoration phase
    // (enter_restoration).
    detail::RefusalWindow guard_window;
    // THE MAIN QPs ASKED SINCE THE LAST JUDGED STEP (asked_subproblems.h), and whether the solve
    // ended because one came up again.
    detail::AskedSubproblems asked;
    // PRICES ESTIMATED AGAIN (fit_standing_prices): whether the last commit was an unjudged step
    // that left x as it was, and the points already tried.
    bool x_stood = false;
    std::vector<Vec> prices_fitted_at;
    // The same after a refusal in the caller's units: the last x and multipliers it was taken at.
    // The two never ask at the same point and multipliers: that one needs the engine's stationarity
    // to fail, this one needs it to pass.
    Vec polish_x, polish_lambda_e, polish_lambda_i;
    // THE MOVE ONTO THE BOUNDS (try_move_onto_bounds): the last x and multipliers it was tried
    // at, and whether the returned point is a moved one.
    Vec bound_move_x, bound_move_lambda_e, bound_move_lambda_i;
    bool moved_onto_bounds = false;
    // A COPY, taken once, and NOT a reference into the seam: `finish` puts the
    // seam back to the identity for the length of one evaluation, and a
    // reference would alias the member being overwritten. Empty and free when
    // the solve is unscaled -- both factor blocks are then empty vectors.
    detail::ProblemScaling solve_scaling;
    StartLevel resolved_level = StartLevel::kCold;
    bool warm_state_ingest = false;

    // ---- the output ------------------------------------------------------
    SqpResult out;

    // ---- the iterate, its multipliers and their evaluation ----------------
    Vec x, lambda_e, lambda_i;
    NlpEval ev;
    // `ev` is not `x`'s evaluation: the commit's derivative refresh is in flight,
    // or a restoration exit reported `x_r` without one. Read only by
    // record_interrupted_solve, which then leaves `z` unmeasured.
    bool ev_lags_x = false;

    // ---- evaluation failure and the stop reason --------------------
    // True until the first commit (or a restoration return) moves the iterate:
    // an evaluation failure while it holds is a failure AT THE START POINT. A
    // flag, not a comparison with the start point: a rollback that lands back
    // on x0 restores an iterate the solve has already stepped from.
    bool at_start = true;
    // The model's own words for a derivative failure of the bundle `ev` holds,
    // for the iterate measurement (or subproblem guard) that meets it; written
    // exactly where a bundle becomes `ev` and consumed by the rollback or the
    // exit that follows.
    std::string derivative_failure;
    // The reason and detail an exit inside run_major decided, for the caller's
    // switch to publish (kFinishManual, kFinishQpFailure).
    StopReason exit_reason = StopReason::kNone;
    std::string exit_detail;

    // ---- the globalization strategy, by POINTER IDENTITY ------------------
    // Moved in from the caller and never re-wrapped: `full_step_funnel` below
    // is a non-owning pointer AT this object, so replacing it would dangle.
    std::unique_ptr<GlobalizationStrategy> strategy;

    // ---- the subproblem and the seeds ------------------------------------
    QpProblem qp;
    // Per variable of `qp`: bit 1 / bit 2 set where the caller step limit, not the declared box,
    // is the lower / upper side. Empty while the limit is off.
    std::vector<std::uint8_t> step_limit_sides;
    bool subproblem_is_stale = true;
    // WARM-START POPULATION. Three pieces of state
    // `make_warm_start` (below) reads at every exit, none of which
    // otherwise has a home in this loop:
    //   qp_built        true once `qp` holds a REAL subproblem (false
    //                   only before the very first one is ever built --
    //                   an immediate convergence at iter 0, a zero
    //                   budget, or the non-finite-x0 exit). On the FIRST
    //                   TWO of those, make_warm_start hashes the laid
    //                   structure instead of `qp`, without a model call;
    //                   see AssemblyEvalSeam::subproblem_structure_hash
    //                   for why the two hashes agree. THE THIRD IS
    //                   THE EXCEPTION: the non-finite-x0 exit passes a
    //                   null probe and emits a COLD object (valid =
    //                   false, hash 0) -- it stands at a point the model
    //                   could not evaluate, which is not a hand-off any
    //                   later solve may be fed. See THE UNEVALUABLE EXIT,
    //                   in the same note.
    //   last_dual_mu    the EFFECTIVE dual_mu the most recently attempted
    //                   subproblem was solved with (row.mu's own value,
    //                   mirrored out here so every exit -- not only the
    //                   row that computed it -- can read it). Starts at
    //                   the engine's own default, which is exactly what
    //                   it would resolve to if no subproblem ever runs.
    //                   The value is the dual_regularization the subproblem
    //                   was DISPATCHED at: the walk may lower its effective
    //                   value within the solve (QpCounters::
    //                   ascent_footprint_rungs > 0), so the subproblem
    //                   exited at a smaller mu than recorded and the
    //                   warm-start stamp over-states the footprint, which is
    //                   the safe direction.
    //   resto.moved_x   true iff `enter_restoration` actually moved
    //                   `x` to a RESTORED point (the
    //                   "not feasible enough" outcome). On every other
    //                   restoration outcome x is untouched, so the
    //                   CURRENT trial's own QP solution still describes
    //                   the region around the x a restoration-related
    //                   exit is about to report; on this one outcome it
    //                   does not, and make_warm_start is told to fall
    //                   back to "no activity known" rather than attribute
    //                   a stale working set to a point it does not
    //                   describe. Reset at the top of every
    //                   enter_restoration() call, since one solve may
    //                   call it more than once (a resumed restoration
    //                   followed by a second request).
    bool qp_built = false;
    QpSolution seed;
    bool have_seed = false;
    bool crash_pending = false;
    // Armed by `crash_pending` above and read at the first subproblem.
    QpSolution crash_seed;

    // ---- radius, prices, budgets and retry counts -------------------------
    double delta = 0.0;
    // THE PROBE BUDGET'S SSN CHARGE.
    //
    // WHY IT EXISTS. The probe budget (the 4-argument solve()'s
    // own THE PROBE BUDGET note, clause 5) is denominated in
    // `qp_minor_iters`, and an SSN-solved subproblem contributes ZERO to
    // that counter by design (ssn_result_to_qp_solution's counter-mapping
    // note -- the currency every published figure in this repository is
    // quoted in must not be corrupted, and that separation stands
    // unchanged). Without this accumulator the budget could not
    // trip at all under kSsn: a failed warm probe could spend up to
    // `max_iter` subproblems times the SSN's own hard budget of 25
    // factorizations each and still report 0 against its budget, silently
    // voiding the failed-proposal detector in the one mode it matters.
    //
    // THE CURRENCY IS FACTORIZATIONS, the ONE quantity both kernels agree on --
    // ssn_result_to_qp_solution carries it across for exactly that reason.
    // What is charged is every factorization a kSsn subproblem paid that
    // the walk currency cannot see: the SSN kernel's own, plus the tier-3
    // refinement's. The walk's share of a HANDED-OFF subproblem is NOT
    // charged here -- it already lands in `qp_minor_iters`, and charging it
    // twice would make a hand-off cost more than the same subproblem solved
    // by the walk from the start.
    //
    // ONE MINOR IS NOT ONE FACTORIZATION and this does not claim it is. The
    // budget is a STOPPING RULE on a probe, not a published figure, so it
    // needs a currency that grows with work rather than one commensurable
    // across kernels. `SqpCounters::qp_minor_iters` is untouched by this
    // accumulator: it is a separate local, added only inside the budget
    // test.
    //
    // IDENTICALLY ZERO AT kWalk -- written only inside the `ssn_mode`
    // branch of the dispatch -- so the budget test below reduces to the
    // plain `qp_minor_iters` expression.
    Index ssn_budget_charge = 0;
    // THE SAME ACCUMULATOR FOR THE INTERIOR-POINT TIER, kept SEPARATE rather
    // than folded into the one above so a reader of either mode's budget stop
    // can see which kernel bought it. Both are identically zero at kWalk --
    // each is written only inside its own arm of the dispatch -- so the
    // budget test below still reduces to the plain `qp_minor_iters`
    // expression at the shipped default.
    Index ipqp_budget_charge = 0;
    Index rejections_at_iterate = 0;
    // GL-0: the run position the rejection histogram reads -- consecutive rejections at the
    // iterate that COUNT toward rejected_steps. rejections_at_iterate also advances on a
    // non-finite rollback (which is not a counted rejection) and feeds the strategy, so it
    // cannot serve the histogram.
    Index counted_run_at_iterate = 0;
    // CONSECUTIVE failed subproblems, reset by any solve that reaches
    // kOptimal. Caps the shrink-retry of SUBPROBLEM FAILURE ROUTING at one
    // attempt per failure, so a subproblem that fails the same way at the
    // shrunken radius propagates instead of halving forever.
    Index qp_failures_in_a_row = 0;
    // THE RETRY LADDER: the rungs used since a subproblem was last answered (a RetryRung bit set),
    // the rung the NEXT walk solve applies (R3/R4 change the engine or the override, once), and
    // the last routed attempt's fingerprint for the replay guard. Reset with
    // `qp_failures_in_a_row`, also where x stays.
    std::uint8_t retry_rungs_used = 0;
    RetryRung pending_rung = RetryRung::kNone;
    bool retry_fp_valid = false;
    RetryFingerprint retry_fp;
    // Whether this major's walk solve started from a seed with a non-empty working set, or from the
    // start made for a warm start without one (R2's condition), recorded at the dispatch.
    bool last_solve_warm_nonempty = false;
    double last_dual_mu = 0.0;

    // ---- the interior-point tier's per-solve state ------------------------
    // THE SECTION 6.1 ESCAPE LADDER, ONE PER SQP SOLVE AND OWNED HERE: K = 3 consecutive
    // escapes retire the tier for the REMAINDER of this solve, a decision no single
    // subproblem's own solve can observe. Constructed unconditionally -- four integers.
    IpqpEscapeLadder ipqp_ladder;
    // THE SYMBOLIC HOIST'S KEY, A PER-SQP-SOLVE LOCAL and not a member: that is what makes
    // the "one symbolic analysis per SQP solve" rule true by construction. An OPTIMISATION
    // key only -- `IpqpKktLayout::sync` is the guard; cross-solve reuse is not attempted.
    std::optional<StructureEpoch> ipqp_analysis_epoch;

    // ---- the SSN proximal carry, spent once -------------------------------
    double ssn_prox_ingested = 0.0;

    // ---- funnel state ---------------------------------------------------------
    bool funnel_started = false;

    // ---- the non-finite step rollback --------------------------
    // THE ITERATE THE LAST COMMIT LEFT, kept until the first subproblem built at the
    // committed point passes the finiteness guard. A model can be finite in f, c and
    // the gradient at a trial point and still have a non-finite Hessian or Jacobian
    // there (a |t|^p term, 1 < p < 2, at t = 0 exactly: YORKNET's pipe flows); the
    // strategy judged the trial on values alone, so that is first seen here. Moved,
    // not copied, at the commit; `valid` only between that commit and the guard.
    struct NonfiniteRollback {
        bool valid = false;
        Vec x, lambda_e, lambda_i;
        NlpEval ev;
        // The radius the committed step was taken under, BEFORE any growth, and that
        // step's ||d||inf (the subproblem's step: MajorRow::step_norm), which
        // sqp.trust_region_shrink_to_step shrinks from.
        double delta = 0.0;
        double step_inf = std::numeric_limits<double>::quiet_NaN();
        Index rejections_at_iterate = 0;
        Index counted_run_at_iterate = 0;
        std::optional<detail::LeftIterate> left_downhill; // before the step
        bool way_down_here = false;                       // the same
        bool moved_onto_bounds = false;                   // the same
        EndCheck::Since since_end;                        // before the step
        bool counted = false; // a zero step: its trial evaluation failed and is counted
    };
    NonfiniteRollback rollback;

    // ---- push accounting: the exactly-once invariant itself ----------------
    // THE PUSH INVARIANT, GUARDED. A later change moved the verdict
    // block's single push into its branches, so "exactly one row per major" is
    // no longer true by construction.
    //
    // `rows_pushed` counts what `push_history` pushed; `rows_at_major_entry`
    // is its value when the current major began.
    //
    // A branch added later that returns or continues without pushing trips the
    // check below.
    Index rows_pushed = 0;
    // I19-1, report-only: the solve's running QP counters as of the previous pushed row, so a row
    // reports the work charged since. `row_work_base_*` also advance past a restoration phase's
    // folded work (a depth-1 solve's own rows carry it); `row_delta_base_fact` does not.
    Index row_work_base_minor = 0;
    Index row_work_base_fact = 0;
    Index row_delta_base_fact = 0;
    Index rows_at_major_entry = 0;
    // REPORT-ONLY: the row pushed before the one being pushed (this solve, this depth),
    // the tier that solved its QP and the engine point it was measured at. The record builder
    // reads the attempt that ended at the new row's point from it, and push_history measures the
    // displacement between the two points. Nothing in the iteration reads it.
    struct PushedRow {
        SqpMajorRow row;
        QpTraceMode mode = QpTraceMode::kWalk;
        Vec point;
    };
    std::optional<PushedRow> prev_pushed;
    // Terminal records pushed (at most one, on the exit that ends this (sub-)solve): the
    // exactly-once check of the last major counts it beside the major's own row.
    Index terminal_rows = 0;

    // ---- the previous major's activity carry -------------------------------
    // THE PREVIOUS MAJOR'S QP ACTIVE SET, and the slack scratch.
    // EMPTY here, which IS the empty set `SqpMajorRow::active_set_delta` has the
    // first reporting major count against; a non-reporting major leaves them.
    std::vector<bool> prev_ineq_active;
    std::vector<BoundState> prev_bound_state;
    Vec activity_slack;

    // ---- the full-step mode's funnel, by POINTER IDENTITY -------------------
    // FULL-STEP-FIRST. See this header's FULL-STEP-FIRST WARM RULE note
    // for every decision below; only the state is here.
    //
    // NON-NULL IFF THE MODE IS ARMED, and it is the SAME object
    // `strategy` owns -- the loop's mirror of the strategy's own mode
    // flag. A POINTER rather than a bool because the watchdog needs the
    // funnel's WIDTH to clamp its re-base, and because one piece of
    // state that answers both "is the mode on" and "on which funnel"
    // cannot disagree with itself. Cleared exactly where the strategy's
    // own flag is (the watchdog exit and a restoration resume, both via
    // resume_from_restoration).
    FunnelStrategy *full_step_funnel = nullptr;

    // ---- the iteration callback's own state -------------------
    // THE LATCH. Set when the shared per-iteration callback returns kStop --
    // at this driver's own dispatch, or through the forwarder the restoration
    // sub-driver is handed -- and read at the exit conjunction, which is
    // already the one place a major decides to stop BEFORE building a
    // subproblem. So a stop never buys another QP, whichever push site the
    // event that carried it belonged to.
    bool interrupted = false;
    // THE CALL'S STOP TOKEN (SolveBudget::stop), kept on the solve
    // state so `enter_restoration` can forward it into the restoration sub-solve.
    StopToken stop_token;
    // THE LATCH WAS SET BY THE TOKEN, not by a callback: the restoration
    // sub-solve returned kInterrupted with no callback stop latched on this
    // driver. Always set together with `interrupted`; selects
    // StopReason::kStopRequested at the four restoration-return sites.
    bool token_interrupt = false;
    // THE LATCH CAME FROM A CALLBACK'S kStopReturnBest: the exit
    // returns the best iterate when the tracker holds one. Meaningful only with
    // `interrupted` and not `token_interrupt`; cleared where the latch is.
    bool stop_return_best = false;
    // THE BEST TRACKER IS ARMED, latched at the solve's entry: a
    // callback that uninstalls itself mid-solve does not stop the tracking.
    bool best_armed = false;
    // THE CALLER-UNIT GUARD'S STALL EXIT (StopReason::kCallerStationarityStalled): whether the
    // point it stopped at passes the guard at the effective
    // `termination.acceptable_stationarity_tol` (the larger of it and `common.optimality_tol`,
    // effective_acceptable_tolerances). The acceptable label reads it for that exit IN PLACE OF
    // the engine stationarity, which the scaled test already passed there and which therefore
    // says nothing. Set at the exit.
    bool caller_guard_acceptable = false;
    // THE RESTORATION ORDER'S INCUMBENT, on the sub-driver only: the parent
    // violation of the last captured point, or of the phase's start before any capture. NaN
    // until the first measured pass sets it.
    double resto_best_parent_h = std::numeric_limits<double>::quiet_NaN();
    // THE RELATIVE END TEST'S REFUSALS, on the sub-driver only: how many in a row, and the original
    // violation at the last one that found a fall.
    int end_refusals = 0;
    double end_refusal_h = std::numeric_limits<double>::infinity();
    // A PHASE'S LAST STEP LEFT THE POINT AS IT WAS, in every digit, with the radius free; and the
    // multipliers it started from. Where the step's own are the same, the next subproblem is the
    // last one again. Where they are new, the Hessian of the Lagrangian is new too, and the phase
    // can still move; so it can after a step that moves the point and only counts as no motion.
    bool stepped_zero = false;
    Vec zero_step_lambda_e, zero_step_lambda_i;
    // EVENTS FIRED, beside `rows_pushed` and for the same reason: the identity
    // `events_fired == rows_pushed` is what proves nothing but `push_history`
    // fires the callback, exactly as `rows_pushed == history.size()` proves
    // nothing but `push_history` pushes. A LOCAL of the solve, deliberately NOT
    // a field on SqpCounters -- the callback is not a counted quantity, and a
    // new counter would move every trace golden file that carries the counters
    // object.
    Index events_fired = 0;

    // ---- SqpOptions::equality_basis ----------------------------------------
    EqualityBasisState eqb;

    // ---- the three named sub-bundles ----------------------------------------
    RestorationExit resto;
    FullStepWatchdog fs;
    BudgetBest mb;
    // THE BEST AS IT STOOD BEFORE THE PASS THAT IMPROVED IT.
    // `mb` and this swap on every improving pass, so a rollback of the point that
    // pass recorded (roll_back_nonfinite_step) puts the previous best back. Valid
    // only while the major's `mb_improved` flag (MajorState) is set.
    BudgetBest mb_before;

    // ---- SqpOptions::hessian_mode == kLbfgsDamped -------------
    // Both engaged at the first subproblem build and never under kExact; `qn_bridge`
    // borrows `qn`. `qn_skip_streak` counts refused updates in a row, whatever the reason.
    std::unique_ptr<detail::QnModel> qn;
    std::optional<detail::QnLiftBridge> qn_bridge;
    Index qn_skip_streak = 0;
};

// ---------------------------------------------------------------------------
// THE PER-MAJOR BUNDLE. One major's own state: the
// measurement of the iterate it starts from, the history row it will emit, the
// dispatch's answer and the two ownership flags that say which kernel produced
// it, and the trial and SOC objects the acceptance test judges. It dies with
// the major, nothing in `SolveState` references it, and no reference to it
// escapes.
//
// BUILT AT THE LOOP TOP AS OF CUT (c), which is what lets `run_major` return a
// `MajorOutcome` and leave the caller holding everything a terminal exit or an
// accepted commit still has to read. Cut (b) built it AT THE DISPATCH for the
// construction-timing reason the ownership table names
// (docs/notes/2026-09-m6-w5-t6-ownership.md section 10.2), and that reason is
// discharged rather than waived: NOTHING BELOW EVALUATES ANYTHING WHEN IT IS
// CONSTRUCTED. `ev_trial` is the one member a model call ever fills, and it is
// default-constructed here and ASSIGNED at the same point the call has always
// been made -- after the early exits -- so no evaluation moves earlier and no
// counter moves at all. The rest are empty vectors, empty optionals and
// scalars.
// ---------------------------------------------------------------------------
struct SqpSolverImpl::MajorState {
    // ---- THE FOUR ROUTING OUTPUTS, FIRST AND IN THEIR ORIGINAL ORDER --------
    // THE ORDER IS LOAD-BEARING, and it is the only thing about this struct
    // that is. `route_through_ssn_tier` does not change when members are added, and
    // it reaches `mj.qs` and `mj.walk_owns_this_qp` through member offsets: with
    // later additions placed FIRST, `qs` left offset 0, `mov %rbx,%rdi`
    // became `lea 0x118(%rbx),%rdi` at three sites, and an untouched function
    // gained two instructions for no reason anyone chose. Keeping these four
    // first keeps every offset they use identical and that
    // arm byte-identical. Later members are appended below.
    //
    // THE WALK IS THE LAST BRANCH, NEVER THE ORDINARY SUCCESSOR,
    // and `walk_owns_this_qp` is what says so. This initializer is SAFE rather
    // than convenient: an unhandled mode falls to the walk, not to a default
    // kOptimal `qs`.
    QpSolution qs;
    // RUNG A's REPORT, BESIDE `qs` BECAUSE IT IS PART OF THIS ANSWER: engaged
    // only when the certified fallback's elastic rung owns `qs`, and consumed by
    // the elastic branch after the dispatch.
    std::optional<ElasticLadderReport> fallback_report;
    // The interior-point tier's status at the escape that entered the fallback: the ladder row's
    // `main_status` on that route. Read only while `fallback_report` is engaged.
    QpStatus fallback_main_status = QpStatus::kOptimal;
    bool walk_owns_this_qp = true;
    // WHICH KERNEL PRODUCED THIS ROW'S STEP, for `SqpMajorRow::mu` alone: true iff
    // the IPQP tier's own answer, or the SSN warm grade's, is the step -- both
    // run at `opts_.qp.dual_regularization`. Every walk subproblem under kIpqp keeps
    // `row.mu`'s adaptive value.
    bool ipqp_chain_owns_the_step = false;
    // The kernel was asked for this subproblem and gave no answer: `qs` is a failed subproblem with
    // the kernel's last point.
    bool kernel_failed = false;
    // The kernel's point was reached along negative curvature (KernelQpAnswer::fall_since_left).
    std::optional<double> fall_since_left;
    std::optional<QpSolution> left_end; // KernelQpAnswer's; see take_left_end
    // The failed end of this major's main QP with a proof; for the first rung of its ladder.
    std::optional<detail::kernel::KernelStart> infeasible_end;
    // x has passed the first-order test, and the subproblem is asked first
    // (SolveState::way_down_here). `converged` is false meanwhile. Where this major gives no step
    // and does not go on, whatever the reason, the solve ends optimal at x (solve_impl's loop).
    bool passed_before_asking = false;
    // The subproblem of this major is that of ask_at_end().
    bool end_check = false;

    // ---- the iterate this major starts from ------------------------------
    // Re-taken by the full-step watchdog when it restores an earlier point, so
    // the row and the convergence test describe where the driver is standing.
    SqpKkt kkt;
    // THE ROW THIS MAJOR EMITS, measured in the space the solve runs in;
    // `push_history` maps a COPY of it into the caller's units.
    SqpMajorRow row;
    // THE ARM THAT OWNS THIS ROW'S QP, for `sqp.major` alone -- the configured
    // mode until the dispatch corrects it.
    QpTraceMode row_qp_mode = QpTraceMode::kWalk;
    // The two caller-unit measurements the export boundary cannot recompute
    // from a scalar. Untouched, and unread, on an unscaled solve.
    CallerScaleRowMeasures caller_row;
    // True once `caller_row` was measured (a row- or column-scaled solve): the caller-unit
    // feasibility gate of the convergence test is then active.
    bool caller_guard = false;
    // The convergence test's feasibility gates at this major's point (detail::FeasibilityGates).
    detail::FeasibilityGates feasibility_gates() const {
        return {kkt.feasibility, caller_row.feasibility, caller_guard};
    }
    // FeasibilityGates::off_rows at this major's point.
    bool off_rows(double h, double tol) const { return feasibility_gates().off_rows(h, tol); }
    // The violation over all rows and bounds in the caller's units, which the best-iterate order
    // compares and keeps. On an unscaled solve the engine's measure is that one.
    double caller_violation() const {
        return caller_guard ? caller_row.feasibility : kkt.feasibility;
    }
    // This major's step is within the no-motion tolerance and is committed unjudged.
    bool unjudged = false;
    // A caller-unit test of stationarity or complementarity refused a point the scaled test had
    // passed, on this major.
    bool caller_refused = false;
    // The caller-unit gate of rows and bounds refused this major's point; read by the message only.
    bool refused_by_row = false;
    // THE MAIN QP'S SCALAR INPUTS AND ROW SPLIT AS DISPATCHED, which the driver may change before
    // it has left the QP (remember_unjudged_subproblem), whether the kernel was asked for it, and
    // whether a step has been judged since.
    QpSolveOverrides asked_overrides;
    double asked_feasibility_limit = 0.0;
    double asked_optimality_limit = 0.0;
    std::shared_ptr<const detail::RowSplit> asked_split;
    int asked_rung = 0;
    bool kernel_asked = false;
    bool judged = false;
    // THE CONVERGENCE DECISION, preserved because the caller's ordinary
    // terminal exit reports kOptimal or kIterationLimit from it.
    bool converged = false;
    // THE INTERRUPT DECISION, beside it and read by the same arm.
    // Written from the latch AS IT STOOD BEFORE this row's own event fired,
    // which is what makes "a stop returned on the terminal row is a no-op"
    // true: that row's exit and verdict were already decided when the callback
    // saw it.
    //
    // WRITTEN AT FIVE SITES: the exit conjunction, and each of
    // the four push sites that follow an `enter_restoration`. The four are what
    // carry a stop taken INSIDE restoration -- through the forwarder, or as the
    // sub-solve's own kInterrupted -- onto the parent's own restoration-return
    // exit, so the parent reports kInterrupted at the point it holds when
    // restoration returns rather than reporting the restoration phase's verdict
    // as if nothing had stopped it. The `resumed` route needs no site of its
    // own: it goes round the loop and the NEXT major's exit conjunction reads
    // the same latch.
    bool interrupted_exit = false;
    // THIS MAJOR'S BUDGET BLOCK RECORDED ITS POINT as the new best, and swapped the
    // previous best into `SolveState::mb_before`. Per major, so
    // a rollback that fires before the block ran (the gradient route) sees false.
    bool mb_improved = false;
    // THE WHOLE OF WHAT THE EVENT REPORTS, snapshotted by `measure_iterate`
    // ONLY when a callback is installed (widened from the two
    // price blocks to the complete measurement).
    //
    // WHY A SNAPSHOT AND NOT A LIVE READ. Four of the ten push sites sit AFTER
    // an `enter_restoration` call, and that function REPLACES the driver's
    // point before it returns: `st.x = x_r` on both routes, and `st.ev` too on
    // the resumed one. An event that read `st.x`, `st.ev.ce` and `st.ev.ci`
    // live at the push therefore reported the RESTORED point's coordinates and
    // constraint residuals beside the stalled row's `f`, `step_norm`, `radius`,
    // `stationarity` and prices -- one event describing two points, measured on
    // both restoration routes in review. Everything the
    // event says is taken HERE instead, at the one statement where the row is
    // measured, and re-taken with the row when the watchdog restores an earlier
    // iterate.
    //
    // ALREADY IN CALLER UNITS. The engine->caller map (the one `finish` applies
    // to the multipliers it exports) is applied at the snapshot, so the push
    // maps nothing at all.
    //
    // Empty, never written and never read on a solve with no callback.
    Vec event_x;
    // REPORT-ONLY: the engine point the row was measured at (taken by measure_iterate on
    // every solve, re-taken with the row), for the next record's step_norm. Four push sites sit
    // after an enter_restoration that replaced st.x, so the push cannot read the point live.
    Vec row_point;
    Vec event_lambda_e, event_lambda_i, event_z;
    // kConstraints: the two constraint blocks, caller units.
    Vec event_ce, event_ci;
    // True when the kConstraints snapshot was taken at a measured point. The
    // blocks can be empty on a measured point (every row free), so their size
    // says nothing about whether the event should compose its row views.
    bool event_rows_measured = false;
    // The four shared diagnostics of this row, computed at measure time from
    // the measurement `mj.kkt` holds and the prices it was folded at. All four
    // NaN when nothing was measured at the point (the non-finite-start row),
    // which is DeclaredDiagnostics' own default -- a zero would read as a
    // converged residual.
    detail::DeclaredDiagnostics event_diag;
    // True when THIS pass's measure_iterate (the last re-take) computed `event_diag`
    // at a measured point. The best tracker then carries that stored value instead
    // of measuring the same point at the same prices a second time.
    bool event_diag_taken = false;

    // ---- the trial point, its judgement, and the SOC correction -----------
    // `ev_trial` is VALUES ONLY until an acceptance upgrades it in place; on a
    // promoted SOC correction it is never upgraded at all and `ev_soc` becomes
    // the next iterate's evaluation instead.
    Vec x_trial;
    NlpEval ev_trial;
    StepContext ctx;
    // The three SOC objects are filled iff `soc_applied`.
    bool soc_applied = false;
    NlpEval ev_soc;
    QpSolution qs_soc;
    Vec x_soc;
    // The model's own words when the promoted correction's derivatives threw;
    // it travels with `ev_soc` and becomes the iterate's at the commit.
    std::string soc_derivative_failure;

    // The step in hand is an elastic ladder's and still misses linearized rows.
    bool relaxed_step_open = false;

    // THE ACCEPTED TRIAL IS A FAILED SUBPROBLEM'S OWN STEP: the
    // commit keeps the multipliers and does not grow the radius.
    bool failure_step = false;

    // THE REJECTED TRIAL'S DERIVATIVES FAILED IN THE UPDATE-ON-REJECT READ and are in
    // evaluation_errors: the same trial offered to restoration is not a second rejection.
    bool trial_derivatives_counted = false;

    // THE STOP TOKEN, NOT THE CALLBACK, ENDED THIS MAJOR: set with
    // `interrupted_exit` at the exit conjunction, and at the post-push poll of
    // an accepted step, when `SolveBudget::stop` was found requested and no
    // callback stop was latched. Selects StopReason::kStopRequested over
    // kCallbackStop and nothing else.
    bool token_exit = false;
    bool guard_stalled = false;
    // Which caller-unit test refused the major the stall exit ended on (its stop detail).
    bool guard_stall_stationarity = false;
    bool guard_stall_complementarity = false;
    bool repeated_qp = false;
    // THE PHASE'S STALL WINDOW FIRED at the last measured pass.
    bool resto_stalled = false;
#ifdef HVEN_TESTING
    // The walk engine this major's walk ran on (solve_with_walk), for the ladder seam's stand-in
    // for that walk's own failed exit (SqpLadderSeam::fail_walk_qps), which invalidates its cache.
    const QpEngine *walk_engine = nullptr;
#endif
};

// The iterate in the caller's units (SqpSolverImpl::caller_point).
struct SqpSolverImpl::CallerPoint {
    Vec x, lambda_e, lambda_i, z, ce, ci;
    detail::DeclaredDiagnostics diag;
};

// How a major came to the answer of its subproblem, from the QP engine's answer to the trial point.
struct SqpSolverImpl::QpAnswerRoute {
    bool elastic_applied = false;
    // ElasticLadderReport::weight_exhausted of this major's own ladder. A step from the certified
    // fallback's ladder (mj.fallback_report) leaves this FALSE even when that ladder was
    // exhausted: conservative by design -- that route shrinks the radius as it always did.
    bool elastic_weight_exhausted = false;
    bool rho0_ceiling_hit = false;
    bool projected_zero_commit = false;
    bool projected_zero_refused = false;
    // The projected step is committed as it is, not replaced by zero.
    bool keep_projected_step = false;
    // Which failure opens the elastic tier without a proof that the linearization is infeasible.
    bool e2_termination_to_elastic = false;
    bool bound_refusal_to_elastic = false;
    bool rungs_exhausted_to_elastic = false;
    std::optional<SqpElasticLadderRow> ladder_row;
    bool failure_step_offered = false;
    bool failure_step_rejected = false;
#ifdef HVEN_TESTING
    bool seam_exhaust_elastic = false;
#endif
};

// What the judgement of a trial step hands to the act on it (SqpSolverImpl::judge_step).
struct SqpSolverImpl::TrialJudgement {
    StepVerdict verdict;
    detail::RejectCause reject_cause;
    bool zero_elastic_exhaustion;
};

} // namespace hven::detail
