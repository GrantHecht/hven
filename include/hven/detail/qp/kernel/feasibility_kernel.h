// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstdint>
#include <functional>
#include <string_view>
#include <vector>

#include <hven/detail/qp/kernel/basis_layer.h>
#include <hven/detail/qp/kernel/crash.h>
#include <hven/detail/qp/kernel/expand.h>
#include <hven/detail/qp/kernel/kernel_problem.h>
#include <hven/detail/qp/kernel/price_rule.h>

/// @file
/// @brief The feasibility phases of the classical active-set QP kernel: from a problem and a start
/// to a point at which every row and every bound has been tested, or to a proof that no point
/// inside the bounds satisfies every row within the feasibility tolerance, or to an honest failure.
///
/// The two do not exclude each other. The test of a row allows the feasibility tolerance and a
/// bound on the rounding error of the row, which grows with the numbers in it. So a point can pass
/// although no point is within the tolerance alone, and then the start and the options decide which
/// of the two answers is given. A proof with ProofCounters::limit_margin = 1 excludes such a point
/// too.
///
/// Phase 0 moves the basic variables onto the working rows. Phase 1 minimizes the sum of
/// infeasibilities with the primal simplex method extended by superbasic variables, one entering
/// label per iteration, and the EXPAND procedure (expand.h). A point is moved by certified_axpy
/// only. "Infeasible" is reported only on crossed bounds or on a certificate that
/// verify_farkas_exact accepted; a phase-1 optimum with a positive sum of infeasibilities proves
/// nothing by itself (TermQpPhaseOne.P1.never_priced_not_infeasible and tightened_not_infeasible in
/// proofs/lean/QpKernelProofs).
///
/// "Feasible" is reported only after cert::read_end_point and cert::read_rows have passed all rows
/// and bounds at the returned point. The second decides: it reads the caller's rows, and its
/// tolerance is absolute but for the rounding error of the row. That phase 1 finds no violated side
/// does not say as much, since a working row is not among the sides it reads and its own tolerance
/// grows with the side. Where a test fails, x is first corrected: the working rows are brought to
/// their sides, at most twice. If a test still fails, the solve makes its one release: the
/// tolerance of every row is lowered to what the test allows, the working rows that fail leave
/// their sides, and phase 1 goes on.
///
/// Where phase 1 ends with a violated side and no proof, one more point is tested: its own, with
/// every variable put back into its bounds. A basic variable can be a rounding error outside, and
/// no step can bring it back. It has to pass the same two tests, and putting the variables back may
/// change no row by more than the drift a working row may have: this is no search for a feasible
/// point. If it passes, the labels stay as they are, also where a basic variable is now on its
/// bound.
///
/// If it does not pass, and KernelOptions::move_row_sides is set, all row sides are moved outwards
/// by 15/16 of the feasibility tolerance, once in a solve, and phase 1 goes on. Before that,
/// updated factors are made anew and phase 1 is asked once more whether it can go on without. At
/// the sides as they are it cannot find a point between two rows that only their tolerances
/// reconcile, because a working row stands at its side. The certificate, both tests of an end and
/// the result go on reading the caller's sides, so no verdict depends on the move. Bounds of
/// variables do not move.
///
/// A solve needs subnormal numbers, rounding to nearest and masked floating-point exceptions. It
/// sets the first and the last for its own duration (cert::SolveFpGuard) and restores the caller's
/// mode, exception flags included; a caller that rounds otherwise gets kFpEnvironmentUnsupported.
///
/// Limits of this version. The phase can cycle; only the iteration limit ends a cycle. The drift of
/// the working rows is left uncorrected between resets. Nothing in the shipped engines calls this
/// module yet, and a build with HVEN_FP_MODE=FAST does not contain it.

namespace hven::detail::kernel {

enum class StartKind : std::uint8_t {
    kCold, ///< cold_crash
    /// seeded_crash from `labels`. A label held at a side that is infinite or outside the kernel's
    /// box is not held.
    kSeeded,
    kWarm, ///< `labels` is a complete set from an earlier solve of the same shape
};
struct KernelStart {
    StartKind kind = StartKind::kCold;
    std::vector<double> x; ///< empty: 0
    StartingLabels labels; ///< not read by kCold
};

enum class TraceKind : std::uint8_t {
    kStartValue,     ///< the start gave variable label the value, not the caller's
    kRelabel,        ///< label changed its state outside an exchange; value: the new LabelState
    kPhase0,         ///< phase 0 moved x
    kIteration,      ///< an iteration began; value: the number of violated sides
    kEnter,          ///< label is tried; value: its reduced cost
    kIneligible,     ///< label was passed over; value: its slope
    kStep,           ///< a step of length value moved x to a side of label
    kExchange,       ///< label is to leave the basis; value: the pivot's magnitude
    kNonbasic,       ///< the entering label itself became nonbasic; value: its side
    kShiftReread,    ///< a clamp changed the shift of the slack label to value
    kRepair,         ///< a repair removed label (-1: it filled a short basis); value: the row
    kPricingRestart, ///< the factors changed during a pricing pass
    kReset,          ///< a reset began; value: 0 at the end of a sequence, 1 at a phase-1 optimum
    kResetMove,      ///< a reset moved x; value: the fraction of the correction made
    kVerifier,       ///< a certificate was read; value: 1 if it proves infeasibility
    kOpened,       ///< label, a snapped pair, got its whole range; value: its state, as LabelState
    kSubtolerance, ///< the solve ends without a verdict though label has the reduced cost value
    kEndPoint,     ///< cert::read_end_point was asked; the worst row's slack label and its residual
    kRowTest,      ///< cert::read_rows was asked; the worst row's slack label and its violation
    kCorrection,   ///< x was to be corrected for the row of the slack label; value: 0 not kept, 1
                   ///< kept, 2 kept and both tests pass
    kRelease,      ///< the tolerances were lowered; value: the working rows that left their sides
    kClampedPoint, ///< the point put back into its bounds is to be tested; label: the variable that
                   ///< moves furthest, or -1; value: how far
    kReturn,     ///< a return to the saved point was due; value: 1 made, 0 refused, because of the
                 ///< barred label or (-1) by the test of the saved point
    kFinalClamp, ///< variable label was outside its bounds at the end and is returned at value
    kOptimalityPhase, ///< the optimality phase began; value: the superbasics it holds
    kFreshFactors,    ///< the basis is to be factorized anew before an end; value: its KernelReason
    kSidesMoved,      ///< the row sides were moved; value: the working rows that left their sides
    kDerivedLower,    ///< the rows give variable label the lower side value, for certificates only
    kDerivedUpper,    ///< likewise an upper side
};
struct TraceEvent {
    TraceKind kind;
    Index iteration;
    Index step; ///< k of the expanding sequence
    Index label;
    double value;
};

struct KernelOptions {
    /// 0: max(500, 5 (variables + inequality rows + variables with a finite bound)).
    Index max_iterations = 0;
    basis::BasisOptions basis;
    /// A solve that ends without a verdict after a release returns to the point the release was
    /// made at, if cert::read_end_point passed it: x, labels and shifts are those of that point.
    /// Status and reason do not change. For a phase that can go on from there; without one the end
    /// point of phase 1 is the plainer answer.
    bool return_to_saved = false;
    /// Read a row whose own sides cross, lower > upper, like the two rows with one side each that
    /// it stands for: every test of an end, the certificate and the release read both of the
    /// caller's sides, and the sides may cross by as much as leaves a point that passes the test at
    /// both (cert::crossed_row_tolerance), about twice the feasibility tolerance. Without it they
    /// may cross by the tolerance, like bounds of a variable, and the tests read the value or the
    /// range between them; sides that cross by more are then "infeasible" although a point can be
    /// within the tolerance of both.
    bool crossed_rows_as_two = true;
    /// Accept a certificate of infeasibility also where its gap exceeds only the second margin of
    /// cert::farkas_margin, the sum of the weighted limits of the row test. The first one is ten
    /// times the weighted tolerances and grows with the sides.
    bool row_limit_margin = true;
    /// Where a certificate is refused because a side of a variable is missing, derive finite sides
    /// from the rows (cert::derive_sides) and read it a second time. They are used for nothing
    /// else.
    bool derive_sides = true;
    /// Move the row sides once before phase 1 ends without a verdict (see the head of this file).
    bool move_row_sides = true;
    /// The most superbasics a repair may leave in the optimality phase; one that leaves more ends
    /// the solve with kSizeLimit.
    Index superbasic_limit = 1000;
    /// The order in which the optimality phase releases sides.
    PriceRule price_rule = PriceRule::kColumnNorm;
    /// The optimality phase ends only on multipliers and directions of fresh factors: where they
    /// were updated, the basis is factorized anew first and the end is asked for once more. So does
    /// phase 1 before a move of the row sides. For tests and measurements it can be off.
    bool refactor_before_end = true;
    /// Called for each event, in the caller's floating-point mode. The events of one step come
    /// after the step is complete. The solve ends at once if the call leaves another rounding mode
    /// behind. If the solve's own mode was lost before an event, that event is the last but for
    /// those of the end.
    std::function<void(const TraceEvent &)> trace;
};

enum class KernelStatus : std::uint8_t {
    kFeasible, ///< x is inside every bound and passes cert::read_rows
    kInfeasible,
    kIterationLimit,
    kNumericalError,
    kSizeLimit, ///< KernelOptions::superbasic_limit; x and the labels are a warm start
    kNoVerdict, ///< the optimality phase needs a rule that this version does not have
};
enum class KernelReason : std::uint8_t {
    kNone,
    kCrossedBounds,          ///< the bounds of `label` cross by more than the tolerance
    kFarkasCertificate,      ///< `multipliers` proves infeasibility
    kIterationCap,           ///< the iteration limit
    kPhase1Budget,           ///< half of it, at least 1
    kInfeasibleUncertified,  ///< no feasible point found and no proof: the problem can be feasible
    kFeasibilityUncertified, ///< no violated side was left, but the end point failed its tests, a
                             ///< second time after a release
    kFpEnvironmentUnsupported, ///< no guard for this target, or not rounding to nearest
    kBoxContractViolation,     ///< the kernel's box is not ordered (a defect)
    kBasis,                    ///< `basis_reason`
    // The optimality phase.
    kUnbounded,          ///< the ratio test met no side along a direction of descent. NO PROOF: it
                         ///< passes over every side whose rate is below its threshold (see
                         ///< optimality_ratio.h), so the problem can have a minimizer
    kRankUndecided,      ///< a side with too small a pivot stops the step at length 0
    kDescentUncertified, ///< no step along a direction of descent could be certified
    kCurvatureUndecided, ///< the curvature along a direction has no certified sign
    // Of kNoVerdict.
    kMultiplierUndecided,        ///< a multiplier beyond the tolerance is within its error bound
    kTerminalUntested,           ///< nothing is left to release: x can be optimal
    kReducedHessianNotAvailable, ///< x is a minimizer along a line
};
/// The reason's name, e.g. "phase1_budget"; "basis" for kBasis.
[[nodiscard]] std::string_view to_string(KernelReason reason);

struct KernelCounters {
    Index bounds_snapped = 0;
    Index bounds_opened = 0;             ///< snapped pairs that got their whole range back
    Index rows_scale_clamped = 0;        ///< rows whose scale was limited, or whose norm exceeds 1
    Index seed_nonfinite = 0;            ///< start coordinates replaced by 0
    Index seed_crash_failed = 0;         ///< seeded starts that fell back to the slack basis
    Index phase0_outside_box = 0;        ///< variables phase 0 left outside their bounds
    Index resets_a = 0;                  ///< resets begun at the end of an expanding sequence
    Index resets_b = 0;                  ///< resets begun at a phase-1 optimum
    Index expand_reset_partial_zero = 0; ///< corrections of a reset a variable blocked entirely
    Index expand_reset_partial_cut = 0;  ///< corrections made in part
    Index zero_steps = 0;
    Index zero_step_run_max = 0;
    // Left out of the ratio test of a label that entered: sides whose nonzero rate is too small, by
    // kind, and violated sides whose distance over rate overflows.
    Index phase1_rt_ignored_bound = 0;
    Index phase1_rt_ignored_row = 0;
    Index phase1_rt_ignored_member = 0;
    Index phase1_rt_ignored_overflow = 0;
    // Coordinates a step clamped: their rate was ignored, or the step was rounded past the bound.
    Index phase1_rt_clamped_ignored = 0;
    Index phase1_rt_clamped_overshoot = 0;
    /// Steps decided or limited by a basic variable whose rate is small enough, relative to the
    /// direction, to be rounding noise. Only counted.
    Index phase1_weak_stop = 0;
    // Entering labels passed over, by cause.
    Index phase1_ineligible_slope = 0;
    Index phase1_ineligible_nonfinite = 0;
    Index phase1_ineligible_refused = 0;
    Index phase1_optimum_ineligible = 0; ///< phase-1 optima with a label passed over
    Index phase1_optimum_subtol = 0;     ///< optima with none, but a descent within the tolerance
    Index phase1_pricing_solves = 0;     ///< direction solves
    Index phase1_pricing_solves_max = 0; ///< the most between two restarts of a pass
    Index phase1_pricing_restarts = 0;
    Index phase1_superbasic_moves = 0; ///< steps whose entering label was superbasic
    Index phase1_superbasic_to_nonbasic = 0;
    Index phase1_clamp_rereads = 0;    ///< steps after which a clamp changed shifts
    Index phase1_clamp_shift_over = 0; ///< shifts it left above 0.99 of the row's tolerance
    Index phase1_band_pivots = 0;      ///< exchanges on a pivot small relative to the direction
    Index phase1_band_pivots_repaired = 0;
    // The rounding-error bound of the slope. This version does not call it, so both stay 0.
    Index phase1_slope_members_missing = 0; ///< calls with an incomplete list of violated sides
    Index phase1_slope_uncertified = 0;     ///< labels that entered on a slope within its bound
    Index repair_in_phase1 = 0;             ///< columns replaced after the start
    Index exit_tests_reevaluated = 0;
    Index exit_answer_discarded = 0;
    /// Attempts to correct x where an end point failed its tests, kept or not; at most two each
    /// time.
    Index final_corrections = 0;
    Index final_corrections_repaired = 0; ///< times that this made the tests pass
    Index rows_released = 0;              ///< releases: 0 or 1
    Index released_rows_unseen = 0;       ///< failing rows that phase 1 did not see as violated
    /// Slacks of rows with equal sides that a release had freed, or a move of the row sides that
    /// rounding undid, and that were still superbasic at a feasible end, where they become nonbasic
    /// again.
    Index released_slacks_fixed = 0;
    /// Ends of phase 1 without a verdict at which the point put back into its bounds was tested,
    /// i.e. the next four together: 0 or 1, and at most one more where the row sides were moved.
    Index clamped_points = 0;
    Index clamped_points_feasible = 0;
    Index clamped_points_too_far = 0;   ///< a row would change by more than the drift allowed
    Index clamped_points_end_point = 0; ///< within that, but cert::read_end_point did not pass it
    Index clamped_points_rows = 0;      ///< that passed it, but not cert::read_rows
    Index clamped_variables = 0;        ///< variables moved to a feasible clamped point; can be 0
    Index rows_unmet_kept = 0;          ///< returns that were due, i.e. the next three together
    Index rows_unmet_kept_returned = 0; ///< made
    Index rows_unmet_kept_barred = 0;   ///< not made: a basic label of the saved point is barred
    Index rows_unmet_kept_refused = 0;  ///< not made: the saved point failed its test
};

/// Not in KernelCounters, whose layout the comparisons of whole runs rely on.
struct RowSideCounters {
    Index moved = 0;           ///< moves of the row sides: 0 or 1, i.e. the next three together
    Index moved_feasible = 0;  ///< phase 1 then ended feasible, or the optimality phase went on
                               ///< from its point, however that ended
    Index moved_certified = 0; ///< with a proof of infeasibility
    Index moved_undecided = 0; ///< without a verdict
    Index undone = 0;          ///< returns to a point saved before the move
    /// Factorizations made because phase 1 seemed to be at an optimum that the move would answer,
    /// and the factors were updated ones. There can be some without a move.
    Index refactorized = 0;
    Index withdrawn = 0; ///< after which phase 1 found a step at the same point
};

struct ProofCounters {
    /// Certificates whose gap exceeds the second margin and that is the smaller one: then no point
    /// of the box passes the row test. Otherwise no point satisfies the rows within the tolerance.
    Index limit_margin = 0;
};

/// Of KernelOptions::derive_sides. Where the option is off, all of them have the values given here.
struct DerivedSideCounters {
    Index side_missing = 0;    ///< certificates refused because a needed side is missing
    Index limit_missing = 0;   ///< refused by the first margin where the second one does not exist,
                               ///< because a weighted row reaches a variable without a side
    Index second_calls = 0;    ///< certificates read again with the derived sides
    Index derived = 0;         ///< 1: the sides were derived, once in a solve, though perhaps none
    Index sides = 0;           ///< derived
    Index entries = 0;         ///< read for them in single rows, at most 4 times the stored ones
    Index blocks_used = 0;     ///< square blocks of rows that gave sides
    Index blocks_singular = 0; ///< that gave none, being too near to a singular one
    Index blocks_skipped = 0;  ///< of more than 16 variables
    Index search_entries = 0;  ///< read in the search for the blocks
    Index search_stopped = 0;  ///< 1: at its limit, and no block was formed
    Index certified = 0;       ///< 1: the second reading proved the problem infeasible
    Index limit_absent = 0;    ///< 1: refused_end, and the last certificate failed for want of the
                               ///< second margin though its gap exceeds the weighted tolerances
    /// If phase 1 ends without a verdict and a certificate was refused because a needed side is
    /// missing: a variable, by the caller's index, for which finite bounds may help. The first one
    /// whose needed side is still missing, or else the one with the largest term of a derived side
    /// in the last certificate. Others can need bounds too, and only bounds of a sensible size
    /// help. -1: none. That the problem is infeasible is not said.
    Index open_variable = -1;
    Index refused_end = 0; ///< 1: phase 1 ended without a verdict at its optimum
};

/// Of the optimality phase; repairs there are counted here, everything else that both phases do in
/// KernelCounters.
struct OptimalityCounters {
    Index starts = 0;             ///< feasible ends it went on from
    Index iterations = 0;         ///< of KernelResult::iterations
    Index held = 0;               ///< superbasics it made temporary
    Index released = 0;           ///< labels it let go, the next two together
    Index released_held = 0;      ///< temporaries
    Index released_sides = 0;     ///< working rows and variables on a bound
    Index releases_undone = 0;    ///< labels put back because the solve ended without a step
    Index price_weight_reset = 0; ///< columns whose norm is no weight
    Index steps = 0;              ///< of positive length
    Index capped_steps = 0; ///< of these, those a side ended whose pivot is too small to add it
    Index exact_line_models = 0;        ///< directions read by exact sums
    Index curvature_exact_zero = 0;     ///< directions along which every term of d'Hd is 0
    Index barred_candidate_skipped = 0; ///< exchanges in which a barred column had a larger entry
    Index unsound_exchanges = 0;        ///< with an entry below kPivotTolerance
    Index repaired_columns = 0;
    // Before an end (KernelOptions::refactor_before_end).
    Index exit_refactorized = 0;           ///< factorizations made for it
    Index exit_refactorized_withdrawn = 0; ///< after which "optimal" or "unbounded" did not hold
    Index exit_refactorized_status = 0;    ///< 1: the solve ended because it failed
    KernelReason exit_refactorized_end = KernelReason::kNone; ///< the end it was made for, then
    Index directions_renewed = 0; ///< directions formed anew with the fresh factors
    // Labels whose sign only the bound with a column solve can show (multiplier_bound.h).
    Index undecided_column_solves = 0;
    Index undecided_resolved_by_solve = 0;
    Index reentries = 0; ///< resets after which the feasibility phases had to go on
};

struct KernelResult {
    KernelStatus status = KernelStatus::kNumericalError;
    KernelReason reason = KernelReason::kNone;
    basis::BasisReason basis_reason = basis::BasisReason::kNone;
    Index label = -1; ///< for kCrossedBounds

    /// Inside the kernel's box, exactly, and the labels fit it, also at an end inside a step (a row
    /// that overflows at the new point, a mode that is lost). For kCrossedBounds, and for
    /// kFpEnvironmentUnsupported found before the solve began: the caller's start, or 0.
    std::vector<double> x;
    StartingLabels labels; ///< empty if the solve never began
    /// By row: a working row's residual at its side, scaled; else 0. The side is the caller's also
    /// where the row sides were moved.
    std::vector<double> shift;
    Index superbasics = 0;
    /// The feasibility tolerances of the row sides, scaled, that the phase ended with, for a phase
    /// that goes on from here; 0 for a side that does not exist. After a move of the row sides they
    /// count from the moved ones.
    std::vector<double> tolerance_lower;
    std::vector<double> tolerance_upper;
    /// By row, of the caller's rows; 0 unless the reason is kFarkasCertificate. Then y is bitwise
    /// what verify_farkas_exact read, and unless derived_sides.certified is 1 it proves by itself
    /// that the rows cannot hold in the box:
    ///   min over the box of sum y_i a_i'x > sum_{y_i > 0} y_i row_upper_i
    ///                                       + sum_{y_i < 0} y_i row_lower_i,
    /// while every x that satisfies the rows has <=. The box is the kernel's, with the range
    /// [upper, lower] of every snapped pair. No entry weights a side that does not exist.
    /// With derived_sides.certified = 1 this holds for the box with the derived sides, which are
    /// not returned: TraceKind::kDerivedLower and kDerivedUpper report them. In the kernel's own
    /// box the minimum can then be -infinity, and y alone proves nothing.
    std::vector<double> multipliers;
    /// By row and by variable, in the caller's units, with c + H x - A'y = z: the multipliers of
    /// the optimality phase, y_i > 0 at a lower side. Not 0 only for kIterationLimit in that phase:
    /// then they are those of the last evaluation of all multipliers since it last began. Nothing
    /// has tested them, a sign can be wrong, and they can belong to the point before the last step.
    /// All are 0 if one of them is not finite, or if there was no evaluation.
    std::vector<double> row_multipliers;
    std::vector<double> bound_multipliers;

    /// The rows at x. The largest violation of a side of the caller's rows, in their units, summed
    /// exactly and rounded up, with its row; 0 and -1 if none is violated. For a crossed pair these
    /// are the caller's two sides, so it can be positive at every point.
    double row_violation_abs = 0.0;
    Index row_violation_row = -1;
    /// Rows that fail cert::read_rows. A row whose own sides cross is read at both of the caller's
    /// sides; without KernelOptions::crossed_rows_as_two at the value or, once opened, the range it
    /// was given. 0 for kFeasible, and it can be 0 for kInfeasible (see the head of this file). -1:
    /// not read, because the solve did not begin or its floating-point mode was lost.
    Index rows_beyond_tol = -1;

    /// The last test of cert::read_end_point: the row whose residual was the largest part of its
    /// tolerance, both in the caller's units. -1 if there was no test, or no row with a finite
    /// side.
    Index end_row = -1;
    double end_residual = 0.0;
    double end_tolerance = 0.0;

    Index iterations = 0;
    Index iteration_cap = 0;
    Index expand_step = 0;   ///< k
    Index expand_length = 0; ///< K

    std::vector<SnappedPair> snapped; ///< an opened one with its value at x
    std::vector<Index> trust_region_pins;
    KernelCounters counters;
    RowSideCounters row_sides;
    ProofCounters proofs;
    DerivedSideCounters derived_sides;
    OptimalityCounters optimality;
    basis::LayerCounters layer;
    basis::BasisCounters factor;
};

/// Runs the feasibility phases once.
/// @throws std::invalid_argument for the data read_problem rejects, a negative max_iterations, a
/// start whose sizes do not fit the problem, or a warm start with more basic labels than rows.
[[nodiscard]] KernelResult find_feasible_point(const KernelInput &in, const KernelStart &start,
                                               const KernelOptions &options = {});
/// The same with a basis layer that is kept from solve to solve, for its condition record. Its
/// options stand in place of options.basis, except for a seeded start's factorization; the
/// result's layer and factor counters are the layer's, over all its solves. The layer must not be
/// used for anything but the next call here afterwards: the matrix it refers to is gone.
[[nodiscard]] KernelResult find_feasible_point(const KernelInput &in, const KernelStart &start,
                                               const KernelOptions &options,
                                               basis::BasisLayer &layer);

} // namespace hven::detail::kernel
