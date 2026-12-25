// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// ladder_testing.h — the SQP driver's ladder seam.
// Compiles to nothing unless HVEN_TESTING is defined, which only the standalone
// hven_sqp_seam_tests executable does (docs/testing.md, the sixth seam).

#ifdef HVEN_TESTING

#include <cstddef>
#include <limits>
#include <vector>

#include <hven/core/types.h>
#include <hven/detail/qp/qp_problem.h>

namespace hven::detail::testing {

/// Ends the TOP-LEVEL driver's next `fail_walk_qps` kOptimal walk subproblems as
/// the engine's own N3 exit does: status kNumericalError, multipliers cleared,
/// the iterate kept, the walk's border cache invalidated (QpEngine::invalidate_hot_state). It
/// stands in for a QP the engine does not solve (the DALLASM major-1 QP at a feasible point, the
/// dependency-blocker terminations of larger problems), which no small model reproduces. The
/// restoration sub-driver is
/// touched by `fail_restoration_walk_qps` and `exhaust_restoration_elastic`, and by the walk-cap
/// knobs
/// (`off_rows_rungs`, `off_rows_inloop_rungs`, `report_reads_slacks_only`), which apply to any
/// caller's elastic ladder, the sub-driver's included.
struct SqpLadderSeam {
    /// How many walk subproblems to end kNumericalError; 0 = off.
    static inline int fail_walk_qps = 0;
    /// How many kOptimal walk subproblems to let through before the first forced exit.
    static inline int pass_walk_qps = 0;
    /// Non-empty: the forced exit's iterate is the step to THIS point (engine variables), a walk
    /// that stopped somewhere other than the optimum. Empty: the solved
    /// optimum is kept, as before.
    static inline std::vector<double> forced_point;
    /// Only once the solve's one restoration has resumed (the DALLASM shape).
    static inline bool only_after_resume = false;
    /// Stamp the exit as a dependency-blocker termination (`dep_blocker_terminations` = 1).
    static inline bool as_e2_termination = true;
    /// Stamp the exit as a certificate bound-half refusal (`certificate_bound_refusals` = 1).
    static inline bool as_bound_refusal = false;
    /// Stamp the exit as a certificate row-half refusal (`certificate_row_refusals` = 1).
    static inline bool as_row_refusal = false;
    /// Stamp the exit as a stagnation stop (`stagnation_stops` = 1).
    static inline bool as_stagnation_stop = false;
    /// Zero the exit's minor and factorization counts, so two forced exits at the same
    /// forced point carry equal fingerprints (the replay guard's fixture).
    static inline bool as_replay = false;
    /// Spell the forced exit kIterationLimit instead of kNumericalError (the other solver
    /// failure the no-restoration-at-a-feasible-point rule covers).
    static inline bool as_iteration_limit = false;
    /// How many of the TOP-LEVEL driver's elastic ladders end unusable (the ladder's own report
    /// is discarded, as for `exhaust_restoration_elastic` on the sub-driver); 0 = off.
    static inline int exhaust_main_elastic = 0;
    /// How many exits were forced (read by the test).
    static inline int forced = 0;
    /// THE RESTORATION SUB-DRIVER'S OWN: how many of ITS kOptimal walk
    /// subproblems to end kNumericalError the same way (multipliers cleared, the iterate
    /// kept, no dependency-blocker stamp); 0 = off. The knobs above never touch the sub-driver.
    static inline int fail_restoration_walk_qps = 0;
    /// How many of the sub-driver's kOptimal walk subproblems to let through BEFORE
    /// `fail_restoration_walk_qps` starts failing them, so a phase can take steps (and capture
    /// points) before its curvature switch. 0 = off.
    static inline int pass_restoration_walk_qps = 0;
    /// Of those forced exits, how many instead read kInfeasible and have their elastic
    /// ladder end unusable: the exhausted tier whose nested
    /// restoration request is refused. 0 = off.
    static inline int exhaust_restoration_elastic = 0;
    /// Stamp the sub-driver's forced exits as certificate row-half refusals
    /// (`certificate_row_refusals` = 1).
    static inline bool restoration_as_row_refusal = false;
    /// The capture-limit fixture: > 0 lets the restoration order capture at most this many
    /// points per solve; later improvements leave the incumbent where it is. 0 = off.
    static inline int restoration_capture_limit = 0;
    /// How many points the restoration order captured (read by the test).
    static inline int restoration_captures = 0;
    /// How many restoration sub-driver exits were forced (read by the test).
    static inline int forced_restoration = 0;
    /// WALK CAP: how many elastic ladders (any caller, either rung engine) have their
    /// FINAL kOptimal rung replaced by the shape the uncapped footprint excuse produced --
    /// the original block at the rung's p_ref (a zero step), every slack 0, status kOptimal,
    /// the relaxed rows left violated; 0 = off.
    static inline int off_rows_rungs = 0;
    /// WALK CAP: the ladder's report judges `closed`/`reduced` on the slacks alone, the
    /// verdict before the rung-residual bound, so the driver's zero-step guard has a fixture.
    static inline bool report_reads_slacks_only = false;
    /// WALK CAP: as `off_rows_rungs`, but each of the next N kOptimal rungs is replaced
    /// as the ladder runs, before its closure test, not only the final one; 0 = off.
    static inline int off_rows_inloop_rungs = 0;
    /// How many rungs `off_rows_rungs` / `off_rows_inloop_rungs` replaced (read by the test).
    static inline int off_rows_forced = 0;
    /// THE STEP'S ORIGIN (0.2.3): SqpMajorRow::kernel_step of each row of the TOP-LEVEL driver's
    /// history, in its order, since the last reset (read by the test).
    static inline std::vector<bool> kernel_steps;
    /// ZERO-STEP AGREEMENT: > 0 adds +this to column 2 and -this to column 4 (column 0 alone on a
    /// QP of at most 5 columns) of every kOptimal walk step of the restoration sub-driver that
    /// the walk itself reads as NO MOTION (inf-norm within qp_no_motion_tol): a noise step, net
    /// zero in the penalty objective, the rounding residue a platform other than the reference
    /// leaves where the reference leaves exactly 0. Multipliers are kept; 0 = off.
    static inline double perturb_restoration_walk_step = 0.0;
    /// How many restoration walk steps were perturbed (read by the test).
    static inline int perturbed_restoration_steps = 0;
    /// THE TRIAL'S BOX (v0.2.2): the next `replace_optimal_walk_steps` kOptimal walk steps of the
    /// TOP-LEVEL driver's main subproblem are replaced by `replacement_step` (engine variables),
    /// status and multipliers kept: a step that crosses a bound by a chosen amount, which no
    /// engine produces on demand (its crossings are its rounding's). 0 = off.
    static inline int replace_optimal_walk_steps = 0;
    static inline std::vector<double> replacement_step;
    /// How many steps were replaced (read by the test).
    static inline int replaced_optimal_walk_steps = 0;
    /// The same for the elastic tier: the step of the next `replace_elastic_answers` usable
    /// elastic answers of the TOP-LEVEL driver is replaced by `replacement_step`, multipliers
    /// kept: before the projection test where the violation is within feas_tol, on adoption
    /// above it. 0 = off.
    static inline int replace_elastic_answers = 0;
    /// How many elastic answers were replaced (read by the test).
    static inline int replaced_elastic_answers = 0;

    /// THE SLACK RESET'S REFUSALS (2026-12 restoration speed): one record per reset trial the
    /// phase funnel judged acceptable but the parent-violation test refused, taken by the
    /// restoration sub-driver. `before` is the funnel width the judgement started from,
    /// `judged` the width right after it, `after` the width once the refusal has been settled.
    /// A refusal that does not put the judgement back leaves after == judged != before.
    struct ResetRefusal {
        double before;
        double judged;
        double after;
    };
    static inline std::vector<ResetRefusal> reset_refusals;
    /// Refuse every slack-reset trial the phase funnel judged acceptable, as the parent-violation
    /// test does for a trial that does not lower the parent's violation -- the one fault path no
    /// small fixture takes (it needs a trial the funnel accepts on the wrapper's own measures
    /// while the parent violation rises). Off by default.
    static inline bool refuse_slack_reset = false;
    /// Judge every slack-reset trial with a non-positive predicted decrease (what a nonconvex
    /// phase QP's step carries), so the phase funnel reads it as an h-TYPE trial and an
    /// acceptance moves the funnel width (Eq. (13)); a feasible-start f-type acceptance does not,
    /// and no small fixture's phase step has pred_df <= 0. Off by default.
    static inline bool reset_judged_h_type = false;

    /// THE OPTIMAL-ANSWER GUARD's injector (v0.2.1): break the next `corrupt_optimal_qps` kOptimal
    /// answers of the TOP-LEVEL driver's main subproblem (whichever kernel answered; not the
    /// certified fallback's), the next `corrupt_soc_qps` kOptimal SOC re-solves of the top-level
    /// driver, and the next `corrupt_elastic_rungs` kOptimal elastic rungs of any caller, after the
    /// kernel returned and before the driver's guard reads them, as `corrupt_kind` says: 1 x(0) is
    /// NaN; 2 x one entry too long; 3 lambda_e(0) is NaN; 4 lambda_i one entry too long; 5 the last
    /// entry of x is NaN. Each is an answer no kernel is known to return; 0 = off.
    static inline int corrupt_optimal_qps = 0;
    static inline int corrupt_soc_qps = 0;
    static inline int corrupt_elastic_rungs = 0;
    static inline int corrupt_kind = 1;
    /// How many answers were broken (read by the test).
    static inline int corrupted = 0;

    /// THE ANSWER GUARD AT THE SOURCE (v0.2.1 repair): where a kernel's answer enters the
    /// driver. Each call site names its route (`current_route`, set just before the kernel call,
    /// so the quasi-Newton lift bridge knows whose answer it un-lifts); the injector breaks the
    /// next `source_corruptions` answers of `source_route` that the driver would read as solved
    /// (a walk kOptimal/kInexact, an SSN kOptimal exit without escape, an IPQP exit without escape
    /// or at the budget, a face refinement's kOptimal/kInexact), after the kernel returned and
    /// before the source guard reads them, as `corrupt_kind` says (kinds 1-5 above; 6: NaN in the
    /// LAST entry of the lifted step, an auxiliary of the mixed lift, only when the answer has
    /// one). `source_lifted`: break the answer inside the lift bridge, in the kernel's lifted
    /// dimensions, instead of at the call site. `source_in_restoration`: only answers of a
    /// restoration sub-driver (otherwise only the top-level driver's). `source_skip`: let that
    /// many eligible answers through first. `source_with_export`: also report the first kFree
    /// column of a walk answer at its lower bound as a certified export (QpSolution::
    /// bound_exports), the activity a would-be optimal exit can carry. Kinds for the bound prices
    /// and the activity (repair round 2): 7 z one entry too long; 8 z(0) is NaN; 9 bound_state one
    /// entry short.
    enum class Route {
        kNone,
        kWalk,
        kSsn,
        kIpqp,
        kCapRetry,
        kFallback,
        kElastic,
        kSoc,
        kFace,
    };
    static inline Route current_route = Route::kNone;
    static inline Route source_route = Route::kNone;
    static inline int source_corruptions = 0;
    static inline int source_skip = 0;
    static inline bool source_lifted = false;
    static inline bool source_in_restoration = false;
    static inline bool source_with_export = false;
    /// The restoration sub-drivers running (maintained by the parent around the sub-solve).
    static inline int sub_driver_depth = 0;

    /// The source injector: breaks `a` when it is eligible (see above). `lifted_n` is the
    /// un-lifted variable count inside the bridge (kind 6 needs an auxiliary beyond it), -1 at a
    /// call site. Returns whether it broke `a`.
    template <class Answer> static bool corrupt_at_source(Answer &a, bool lifted, long lifted_n) {
        if (source_corruptions <= 0 || current_route != source_route || lifted != source_lifted ||
            (sub_driver_depth > 0) != source_in_restoration || !would_be_read_as_solved(a)) {
            return false;
        }
        if (corrupt_kind == 6 && !(lifted_n >= 0 && a.x.size() > lifted_n)) {
            return false;
        }
        if ((corrupt_kind == 8 && a.z.size() == 0) ||
            (corrupt_kind == 9 && a.bound_state.empty())) {
            return false;
        }
        if (source_skip > 0) {
            --source_skip;
            return false;
        }
        --source_corruptions;
        ++corrupted;
        if constexpr (requires { a.bound_exports; }) {
            if (source_with_export) {
                for (std::size_t i = 0; i < a.bound_state.size(); ++i) {
                    if (a.bound_state[i] == BoundState::kFree) {
                        a.bound_state[i] = BoundState::kAtLower;
                        a.bound_exports.push_back(static_cast<Index>(i));
                        break;
                    }
                }
            }
        }
        const double nan = std::numeric_limits<double>::quiet_NaN();
        switch (corrupt_kind) {
        case 1:
            a.x(0) = nan;
            break;
        case 2:
            a.x.conservativeResize(a.x.size() + 1);
            a.x(a.x.size() - 1) = 0.0;
            break;
        case 3:
            a.lambda_e(0) = nan;
            break;
        case 4:
            a.lambda_i.conservativeResize(a.lambda_i.size() + 1);
            a.lambda_i(a.lambda_i.size() - 1) = 0.0;
            break;
        case 5:
        case 6:
            a.x(a.x.size() - 1) = nan;
            break;
        case 7:
            a.z.conservativeResize(a.z.size() + 1);
            a.z(a.z.size() - 1) = 0.0;
            break;
        case 8:
            a.z(0) = nan;
            break;
        case 9:
            a.bound_state.pop_back();
            break;
        default:
            break;
        }
        return true;
    }

  private:
    template <class Answer> static bool would_be_read_as_solved(const Answer &a) {
        if constexpr (requires { a.bound_exports; }) { // QpSolution
            return a.status == QpStatus::kOptimal || a.status == QpStatus::kInexact;
        } else if constexpr (requires { a.declined_pinned; }) { // IpqpResult
            return !a.declined_pinned && (a.escape_reason == decltype(a.escape_reason)::kNone ||
                                          a.escape_reason == decltype(a.escape_reason)::kBudget);
        } else { // SsnResult
            return a.status == QpStatus::kOptimal &&
                   a.escape_reason == decltype(a.escape_reason)::kNone;
        }
    }

  public:
    static void reset() {
        corrupt_optimal_qps = 0;
        corrupt_soc_qps = 0;
        corrupt_elastic_rungs = 0;
        corrupt_kind = 1;
        corrupted = 0;
        current_route = Route::kNone;
        source_route = Route::kNone;
        source_corruptions = 0;
        source_skip = 0;
        source_lifted = false;
        source_in_restoration = false;
        source_with_export = false;
        sub_driver_depth = 0;
        reset_refusals.clear();
        refuse_slack_reset = false;
        reset_judged_h_type = false;
        fail_walk_qps = 0;
        pass_walk_qps = 0;
        forced_point.clear();
        only_after_resume = false;
        as_e2_termination = true;
        as_bound_refusal = false;
        as_row_refusal = false;
        as_stagnation_stop = false;
        as_replay = false;
        as_iteration_limit = false;
        exhaust_main_elastic = 0;
        forced = 0;
        fail_restoration_walk_qps = 0;
        pass_restoration_walk_qps = 0;
        exhaust_restoration_elastic = 0;
        restoration_as_row_refusal = false;
        forced_restoration = 0;
        restoration_capture_limit = 0;
        restoration_captures = 0;
        off_rows_rungs = 0;
        off_rows_inloop_rungs = 0;
        report_reads_slacks_only = false;
        off_rows_forced = 0;
        perturb_restoration_walk_step = 0.0;
        perturbed_restoration_steps = 0;
        replace_optimal_walk_steps = 0;
        replacement_step.clear();
        replaced_optimal_walk_steps = 0;
        replace_elastic_answers = 0;
        replaced_elastic_answers = 0;
        kernel_steps.clear();
    }
};

} // namespace hven::detail::testing

#endif
