// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>
#include <vector>

#include <hven/detail/qp/kernel/basis_layer.h>
#include <hven/detail/qp/kernel/crash.h>
#include <hven/detail/qp/kernel/dual_limits.h>
#include <hven/detail/qp/kernel/expand.h>
#include <hven/detail/qp/kernel/finished_point.h>
#include <hven/detail/qp/kernel/kernel_problem.h>
#include <hven/detail/qp/kernel/price_rule.h>

/// @file
/// @brief The feasibility phases of the classical active-set QP kernel: from a problem and a start
/// to a point at which every row and every bound has been tested, or to a proof that no point
/// inside the bounds satisfies every row within the feasibility tolerance, or to an honest failure.
///
/// A certificate and "feasible" exclude each other, because "feasible" too needs every row within
/// the tolerance, in exact arithmetic. So do crossed bounds and "feasible", with one exception:
/// without KernelOptions::crossed_rows_as_two a row whose sides cross by more than the tolerance
/// ends as "infeasible", although a point can be within the tolerance of both sides if they cross
/// by no more than twice that.
///
/// What phase 1 works to allows, beside the tolerance, a bound on the rounding error of the row,
/// which grows with the numbers in it. So phase 1 can end at a point although no point is within
/// the tolerance alone, and the start and the options decide whether it ends there or with the
/// proof. Alone it gives no answer there; the optimality phase goes on from such a point, and what
/// it returns is not optimal as long as a row is missed by more than the tolerance. A proof with
/// ProofCounters::limit_margin = 1 excludes such a point too.
///
/// The bounds of that proof include the ends of the trust region as cert::window_around_origin()
/// forms them: an end that is no double is the next one towards the centre. A point beyond it, by
/// less than the distance of two doubles, is not excluded by the proof.
///
/// Phase 0 moves the basic variables onto the working rows. Phase 1 minimizes the sum of
/// infeasibilities with the primal simplex method extended by superbasic variables, one entering
/// label per iteration, and the EXPAND procedure (expand.h). A point is moved by certified_axpy
/// only. "Infeasible" is reported only on crossed bounds or on a certificate that
/// verify_farkas_exact accepted; a phase-1 optimum with a positive sum of infeasibilities proves
/// nothing by itself (TermQpPhaseOne.P1.never_priced_not_infeasible and tightened_not_infeasible in
/// proofs/lean/QpKernelProofs).
///
/// "Feasible" is reported only after cert::rows_within_tolerance has passed the caller's rows at
/// the returned point, which is inside every bound. Before that phase 1 has worked until
/// cert::read_end_point and cert::read_rows passed; the second reads the caller's rows too, with a
/// tolerance that is absolute but for the rounding error of the row. That phase 1 finds no violated
/// side does not say as much, since a working row is not among the sides it reads and its own
/// tolerance grows with the side. Where a test fails, x is first corrected: the working rows are
/// brought to their sides, at most twice. If a test still fails, the solve makes its one release:
/// the tolerance of every row is lowered to what the test allows, the working rows that fail leave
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
/// variables do not move. If phase 1 ends with a violated side and no proof there too, its point
/// put back into the bounds is tested however far the rows change by that.
///
/// A solve needs subnormal numbers, rounding to nearest and masked floating-point exceptions. It
/// sets the first and the last for its own duration (cert::SolveFpGuard) and restores the caller's
/// mode, exception flags included; a caller that rounds otherwise gets kFpEnvironmentUnsupported.
///
/// Where the sum of the violations has not fallen for some releases (release_ledger.h), a release
/// writes the working sides and its label into a ledger with that sum, and the same line is not
/// used again unless that sum is lower, but for one time after a reset that moved x. So the phase
/// does not go round in a circle of labels as long as the ledger has room, 2^20 lines; when it is
/// full, only the iteration limit ends a circle. If every label is passed over, the certificate is
/// asked. Without one the phase goes on where something is left to try: once in a solve an empty
/// ledger, then an opening, a reset, the point with its variables clamped, a move of the row sides.
/// If nothing is left the end is kInfeasibleUncertified. A barred label ends the phase at once only
/// if no label was refused or the empty ledger is used.
///
/// Limits of this version. The drift of the working rows is left uncorrected between resets.
/// Nothing in the shipped engines calls this module yet.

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
    /// The most superbasics that move together in the optimality phase, each with a column of the
    /// reduced Hessian: 2 k^2 doubles for k of them. One that finds no place is held at its value
    /// and the solve goes on; the second time the same one needs a place, the solve ends with
    /// kSizeLimit, but not for a label with which the reduced Hessian has shown no bound of its
    /// curvature, because room is not what it lacks, and by column (dual_rule) not for one that
    /// does not count against an end. So it does if a repair leaves more superbasics than this.
    Index superbasic_limit = 1000;
    /// At an end whose second order is not verified, look for a label along which the objective
    /// falls by its curvature, and go on from there (DescentSearch).
    bool leave_points = true;
    /// The order in which the optimality phase releases sides.
    PriceRule price_rule = PriceRule::kColumnNorm;
    /// What the multipliers of the optimality phase are measured with, each with the gradient entry
    /// of its own column (dual_limits.h): the phase works to a tenth of what the tests of the end
    /// take. No public option leads here. The other rule, one scale, is there for comparisons: the
    /// phase works to 10 optimality_tolerance times the largest entry of c and H x, or 1 if that is
    /// larger, and the tests take the same.
    cert::DualRule dual_rule = cert::DualRule::kOwnGradient;
    /// The optimality phase ends only on multipliers and directions of fresh factors: where they
    /// were updated, the basis is factorized anew first and the end is asked for once more. So does
    /// phase 1 before a move of the row sides. For tests and measurements it can be off; a factor
    /// of the reduced Hessian that exchanges have updated is formed anew all the same
    /// (optimality_phase.h says where). An end on updated factors is not optimal, unless H is
    /// convex by its entries or declared so: its second order is not verified
    /// (cert::SecondOrderEvidence::joint_labels).
    bool refactor_before_end = true;
    /// Read an answer whose second order rests on a factorization in double precision once more,
    /// with an error bound for every number: where that proves the reduced Hessian positive
    /// definite and every side strict, finished->report is kCertified in place of kIndicated.
    /// Nothing else of the result changes, and nothing of the next solve. It costs a factorization
    /// of the basis of its own, and the proof can cost more than the solve.
    bool certify_second_order = false;
    /// Called for each event, in the caller's floating-point mode. The events of one step come
    /// after the step is complete. The solve ends at once if the call leaves another rounding mode
    /// behind. If the solve's own mode was lost before an event, that event is the last but for
    /// those of the end.
    std::function<void(const TraceEvent &)> trace;
    /// Null, or a flag that asks the solve to end. It is read before each iteration of both phases,
    /// in the optimality phase also between the choice of a direction and the step along it and
    /// wherever a part of the iteration is repeated, and nowhere else. The start is completed, and
    /// a step is made as a whole or not at all: a label that was released and has not moved gets
    /// its old state back. The solve then ends with kIterationLimit and kStopRequested.
    const std::atomic<bool> *stop = nullptr;
};

enum class KernelStatus : std::uint8_t {
    /// x is inside every bound, or between two bounds of a variable that cross by no more than
    /// feasibility_tolerance, and every side of the caller's rows is met within that tolerance, in
    /// exact arithmetic. Of the feasibility phases alone.
    kFeasible,
    kInfeasible,
    kIterationLimit,
    kNumericalError,
    kSizeLimit, ///< KernelOptions::superbasic_limit; x and the labels are a warm start
    /// The tests of terminal_caps.h hold at the returned x with the returned multipliers, in exact
    /// arithmetic, and one of three things is known of the objective; finished->report says which.
    /// It is convex, because H is diagonal without a negative entry, or the caller has said so and
    /// the word is not tested: then, if that is true, no point that meets the bounds and the rows
    /// is better by more than two amounts together: one that grows with its distance from x, and
    /// the sum over the rows of |y_i| times the distance from the side that holds them,
    /// finished->caps.complementarity.size, for which no limit is read (terminal_caps.h). x need
    /// not be the only minimizer. Or a Cholesky factorization of the reduced Hessian, over all
    /// superbasic labels and all of finished->weakly_held together, on factors of the basis made
    /// anew, gave every pivot above a rounding of its diagonal entry and above the estimated error
    /// of that entry, which grows with the condition of the basis (cert::SecondOrder has both).
    ///
    /// THE FACTORIZATION IS NO PROOF. It is a computation in double precision: through rounding it
    /// can pass at a point that is no minimizer, even at a maximizer. Where it did pass, and
    /// KernelOptions::certify_second_order asks for it, the word can be kCertified: then x is a
    /// strict local minimizer of a problem that differs from this one within the tolerances
    /// (cert::SecondOrder says which), variables in no term of the problem left aside
    /// (cert::empty_column()); a better point can exist elsewhere.
    ///
    /// None of this says that the objective is within a tolerance of the best value. No limit on
    /// the sum of the row violations is read. kOptimal alone never stands for descent: the
    /// objective at x can be above that of the start, and finished->caps.objective encloses it.
    ///
    /// Under kOwnGradient, the default of KernelOptions::dual_rule, the statement is one of
    /// BACKWARD ERROR, in exact arithmetic at the returned x and multipliers. Every row is met
    /// within feasibility_tolerance, every bound exactly. There are multipliers of the rows, each 0
    /// or of the right sign for a side that x is within feasibility_tolerance of, for which the
    /// reduced gradient of each variable has the right sign for the bound it stands on, or is 0
    /// where no bound holds it, up to 10 optimality_tolerance times the larger of 1 and its own
    /// entry of c + H x. So x satisfies the first-order conditions exactly, and for a convex
    /// problem is the exact minimizer, of a problem in which only the costs and the sides of the
    /// rows are changed: the costs by at most that amount, the sides by at most
    /// feasibility_tolerance. Rounding is not on top of either: a bound of it counts against the
    /// point, so where the numbers are so long that double precision holds no such x or
    /// multipliers, the end is kInexact. H, A and the bounds are as given, and a side at or beyond
    /// infinite_bound does not exist; the ends of the trust region are the exact ones or the next
    /// double towards the centre; and two bounds of a variable that cross within the tolerance are
    /// one value, their rounded midpoint, or, once opened, the range between them (SnappedPair).
    /// This says nothing about the distance to a minimizer of the given problem.
    /// finished->caps.by_column has the largest quotients.
    kOptimal,
    /// One of these conditions is not met: the reason. Either nothing was left to release, or the
    /// optimality phase could not decide how to go on (ReducedCounters, the stops), and then a
    /// better point can be near.
    kInexact,
    kNoVerdict, ///< for a rule that is missing. This version gives it at no end
};
enum class KernelReason : std::uint8_t {
    kNone,
    /// The bounds of the variable `label` cross by more than the feasibility tolerance ftol, or the
    /// sides of the row do by more than is accepted. With KernelOptions::crossed_rows_as_two that
    /// is at least 2 ftol (cert::crossed_row_tolerance), and no point meets both sides within ftol.
    /// Without it the limit is that of a variable, although a point can miss each side by no more
    /// than ftol as long as lower - upper <= 2 ftol; then this end does not say that none does.
    kCrossedBounds,
    kFarkasCertificate,      ///< `multipliers` proves infeasibility
    kIterationCap,           ///< the iteration limit
    kPhase1Budget,           ///< half of it, at least 1
    kStopRequested,          ///< KernelOptions::stop was set
    kInfeasibleUncertified,  ///< no feasible point found and no proof: the problem can be feasible
    kFeasibilityUncertified, ///< no violated side was left, but the end point failed its tests, a
                             ///< second time after a release; or a row is missed by more than
                             ///< feasibility_tolerance (within_rounding_only)
    kFpEnvironmentUnsupported, ///< no guard for this target, or not rounding to nearest
    kBoxContractViolation,     ///< the kernel's box is not ordered (a defect)
    kBasis,                    ///< `basis_reason`
    // The optimality phase.
    kUnbounded, ///< the objective falls along a direction towards which no real side was
                ///< found. NO PROOF without OptimalityCounters::ray_exact == 1: a side that
                ///< is approached as slowly as the rounding of the direction explains was
                ///< taken for none, and the problem can have a minimizer. The other way
                ///< round, a convex quadratic problem without a minimizer often ends without
                ///< this reason and without any claim; with a trust radius it has a minimizer
    /// A side stops the step at length 0, and no column can take its place in the basis with a
    /// pivot that is large enough. It says NOTHING about the problem, and x can be a minimizer
    /// already. Without a trust radius it is the usual end where the minimizer is so far away that
    /// only an entry below about 4e-11 of its scaled row leads to it; with a finite radius it is
    /// rare. Rows that depend on each other to within the rounding can give it too.
    kRankUndecided,
    kDescentUncertified, ///< no step along a direction of descent could be certified
    kSideOutOfReach,     ///< no side was met along a direction of descent, but one that the ratio
                         ///< test passed over may be real, and the direction does not lead to it or
                         ///< that is not decided: OptimalityCounters::far_undecided. x is the last
                         ///< point. `basis_reason` is set if a solve of that test failed
    kSuperbasicLimit,    ///< of kSizeLimit: a label needed a place among those that move together,
                         ///< a second time, and KernelOptions::superbasic_limit of them have one
    // Of kInexact: the first test that does not hold; finished->caps.failed has all of them.
    kRowFeasibility, ///< a row is missed by more than feasibility_tolerance, in exact arithmetic.
                     ///< within_rounding_only = 1: the rounding of x explains what is beyond it
    // By column there is one test of each column, and the next three name what its failure is owed
    // to: rows whose multiplier had the wrong sign, something else, or rows that x is too far from
    // (terminal_caps.h).
    kMultiplierSign, ///< a multiplier has the wrong sign
    kStationarity,
    kComplementarity,
    kSecondOrderUnverified, ///< the tests hold, but of the second order nothing is known: the
                            ///< factorization of the reduced Hessian lacks a pivot or was not made
                            ///< (cert::SecondOrderEvidence). The point can even be a maximum
    kTerminalUntested,      ///< nothing is left to release. No solve ends with it: it names
                            ///< the answer in KernelOptions::trace and
                            ///< OptimalityCounters::exit_refactorized_end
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
    /// i.e. the next four together: 0 or 1, at most one more where the row sides were moved, and
    /// at most one more for each return of the optimality phase to phase 1.
    Index clamped_points = 0;
    Index clamped_points_feasible = 0;
    Index clamped_points_too_far = 0;   ///< a row would change by more than the drift allowed;
                                        ///< not asked after a move of the row sides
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
    Index releases_undone = 0;    ///< labels put back without a step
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
    // Steps as short as the rounding of the new point, on which no rounded certificate decides: the
    // objective was compared exactly at the two stored points.
    Index steps_exact_descent = 0; ///< it falls
    Index steps_booked = 0;        ///< it does not, but the step without rounding lowers it
    double step_ascent_hi = 0.0;   ///< an upper bound of what the latter have cost together
    bool ascent_unbounded = false; ///< that bound is no double: nothing is claimed
    // Of released_sides, those whose direction, conjugate to the labels that move together, leads
    // uphill off the side: the multiplier of the label has the other sign after a full Newton step
    // of these. The label is put back, and that step is made.
    Index releases_turned = 0;
    Index turned_run_max = 0; ///< the most of them in a row on one label
    // Of a label that went back without a step and is released again though x has not moved. It is
    // passed over then as long as the factors are the same and there is no reset.
    Index releases_again = 0;
    // The ledger of releases (release_ledger.h).
    Index releases_refused = 0;  ///< labels passed over, once for every choice: they were
                                 ///< released in this place before, at no higher objective
    Index releases_repeated = 0; ///< labels released once more in the same place at no lower
                                 ///< objective, because of a reset in between
    Index releases_refused_after_return = 0; ///< labels passed over in phase 1, once for every
                                             ///< pass, for a line older than the last return to it.
                                             ///< The optimality phase can have moved x far since,
                                             ///< and a line has one repeat for all returns: an end
                                             ///< without a verdict can come of it. It can be too
                                             ///< large: a release that was not read leaves no
                                             ///< trace on the line
    Index releases_unpaid = 0;     ///< released although the ledger refuses it: 0, or a defect
    Index second_ledgers = 0;      ///< 1: an empty one was begun, because the first refused every
                                   ///< label that could be released
    Index releases_unrecorded = 0; ///< labels released with a full ledger. 0: the measure that
                                   ///< bounds the releases held for the whole solve
    Index ledger_lines = 0;        ///< the most at one time, of the releases that were read
    Index ledger_stretches = 0;    ///< pieces of the solve in which the objective never rose
    Index ledger_steps = 0;        ///< steps that lowered it and are not due to the expanding
                                   ///< tolerance of a row alone
    Index ledger_comparisons = 0;  ///< of whole keys
    Index ledger_other_places = 0; ///< of these, with the key of another place
    // The ledger is read from a release on that is no milestone (release_ledger.h).
    Index ledger_milestones = 0;
    Index ledger_switched_on = 0; ///< how often it was read again
    Index ledger_on_at = 0;       ///< which release was the first one then, from 1; 0: never
    Index releases_unread = 0;    ///< labels released while it was not read
    /// 1: by column the point has failed its tests at columns alone that would pass at 10 m_j +
    /// F_j, the limit up to which this phase gives a label up (ColumnTests).
    Index ends_beyond_exact_limit = 0;
    Index multiplier_refinements = 0; ///< a second solve for the multipliers, because a basic
                                      ///< column missed by more than its limit after the first
    Index refinements_kept = 0;       ///< of these, the ones that came nearer
    Index refinements_failed = 0;     ///< the second solve overflowed, and the first ones stay
    // Released labels put back or held, because their step could not be made and the solve can go
    // on without it. By column their multiplier is within the limit of an end, or there was no
    // certified descent and x had not moved. By both rules no other label was left and the second
    // chance is still to come, or the label had been held at its minimizer before.
    Index releases_put_back = 0;
    // Before "unbounded" the sides that the ratio test has passed over are read
    // (ray_certificate.h).
    Index far_corrections = 0; ///< the most corrections of the direction one reading took; 0: none
    Index far_sides = 0;       ///< answers "unbounded" taken back, because the direction meets one
    int far_undecided = 0; ///< why kSideOutOfReach: 1 a side belongs to the true direction, but the
                           ///< stored one does not approach it; 2 not decided; 3 a solve did
                           ///< not pass its check, or a number is not finite
    /// How often such a side limited a step, or allowed only one of length 0, and no column could
    /// replace its label but with an entry below kPivotTolerance; the smallest and the largest size
    /// of that entry, read only if the number is not 0.
    Index far_small_pivots = 0;
    double far_pivot_min = 0.0;
    double far_pivot_max = 0.0;
    Index unbounded_withheld = 0; ///< 1: the end is kDescentUncertified in place of kUnbounded. x
                                  ///< misses a row (row_violation_abs), the curvature along the
                                  ///< direction is 0 and H d is not, so that the slope can come
                                  ///< from that violation alone
    // Of kUnbounded, at x and along the direction found.
    int ray_exact = -1; ///< 1: if any point meets all bounds and rows, the objective has no lower
                        ///< limit. 0: not proved. -1: another end
    double ray_length = 0.0; ///< so far the variable that moves most can go with every bound met
                             ///< and no row missed by more than the feasibility tolerance or, if
                             ///< that is more, than at x. +inf: no side is approached
    double ray_fall = 0.0;   ///< above 0: the objective is lower by at least this there. 0 says
                             ///< nothing; it can even be higher
};

/// The ledger of releases that phase 1 keeps (release_ledger.h), over all its visits. None of them
/// is read by a rule. The second chance is one for the solve: OptimalityCounters::second_ledgers.
struct Phase1LedgerCounters {
    Index refused = 0;    ///< labels passed over, once for every pricing pass
    Index repeated = 0;   ///< labels that moved once more in the same place although the sum of
                          ///< the violations was not lower, because of a reset in between
    Index unpaid = 0;     ///< labels moved although the ledger refuses it: 0, or a defect
    Index unrecorded = 0; ///< steps with a full ledger
    Index lines = 0;      ///< the most at one time, of the steps that were read
    Index comparisons = 0;
    Index other_places = 0; ///< of these, those with the key of another place
    // As OptimalityCounters::ledger_milestones and the three after it.
    Index milestones = 0;
    Index switched_on = 0;
    Index on_at = 0;
    Index unread = 0;
};

/// Of the optimality phase, about the superbasic labels that move together (reduced_factor.h). None
/// of them is read by a rule.
struct ReducedCounters {
    // The first choice of labels, at the start of the phase and after a repair.
    Index starts = 0;
    Index start_columns = 0; ///< needed: one for a candidate, one more for one that is named
    Index start_taken = 0;
    Index start_no_room = 0; ///< labels held because the limit was reached
    // Later ones.
    Index joined = 0;             ///< at the minimizer along the label's line
    Index thawed = 0;             ///< without a move: its multiplier is 0 within the tolerance
    Index thaw_refused_pivot = 0; ///< not so, because no bound could be expected with it
    // The reduced Hessian (ReducedRun).
    Index runs = 0;            ///< times that it was formed
    Index run_columns = 0;     ///< together
    Index runs_for_factor = 0; ///< of the runs, those that a known bound did not need
    Index newton_directions = 0;
    Index stationary_kept = 0;   ///< of these, those along which nothing is to be gained
    Index newton_not_halved = 0; ///< none was formed: full steps no longer reduce the multipliers
    // Exchanges whose entering label was one of those that move together, or the released one while
    // there are such labels.
    Index exchanges_reduced = 0;
    Index exchanges_carried = 0;
    Index carried_to_temporary = 0; ///< released labels whose direction could not go past a side
    Index directions_cancelled = 0; ///< that went past one and lost more than 20 bits on the way
    Index limit_passed = 0;         ///< labels that found no place, each counted once
    Index limit_held = 0;           ///< of these, those that are temporaries at the end
    // Ends at which the point was judged as it stood, by cause. The end can be kOptimal: its tests
    // and its proof are its own.
    Index stops_no_bound = 0;     ///< the reduced Hessian was not shown to be positive definite
    Index stops_no_factor = 0;    ///< and has no factor either
    Index stops_newton = 0;       ///< nor so after several full Newton steps on the same labels
    Index stops_no_curvature = 0; ///< the curvature along a direction has no certified sign
    Index stops_no_sign = 0;      ///< a multiplier beyond the tolerance is within its error bound
    /// A Newton step has no certified descent. By column such a step, or one that cannot be made
    /// for another reason, is given up, and this counts the ends that are kInexact while one of its
    /// labels counts against the end, if nothing else stopped the loop.
    Index stops_no_descent = 0;
    // Of the first three together: how the last label came in.
    Index stops_after_test = 0;     ///< in the first choice: its pivot was tested, no more
    Index stops_after_together = 0; ///< with others that each bring no bound
    // The factorizations of the finished points (finished_point.h).
    Index judged_runs = 0;
    Index judged_columns = 0; ///< each label once for its diagonal entry and once for its pivot
    // One more of the ends above.
    Index stops_passed_over = 0; ///< the ledger refuses every label that could be released
    // The trial before a label joins without a move: the reduced Hessian with it.
    Index trials = 0;
    Index trial_columns = 0;      ///< together; neither is in run_columns
    Index trials_failed = 0;      ///< not finished, because a solve failed on standing factors
    Index thaw_refused_bound = 0; ///< labels whose trial had no bound or no factor
    Index thaw_refused_own = 0;   ///< of these, those refused by the error of their own column
    // The units of the reduced Hessian, over the columns of every run, trial and judgement.
    Index unit_columns = 0;      ///< columns whose unit is not 1
    Index unit_slacks = 0;       ///< of these, those of slacks
    Index unit_refused = 0;      ///< columns that kept the unit 1 because of the range of numbers
    Index unit_exponent_max = 0; ///< the largest magnitude of the exponent of a unit
    // The columns of every first choice, run, trial and judgement are needed; not each is formed
    // anew while the factors of the basis stay (reduced_reuse.h).
    Index columns_formed = 0; ///< with a solve or a product with H made for it
    Index columns_kept = 0;   ///< with nothing formed at all, not even its residuals
    // A refusal is remembered while labels join and steps are made.
    Index thaw_from_memory = 0;   ///< labels held by one that is older than the present factor or
                                  ///< basis, once for each change of these
    Index thaw_last_asked = 0;    ///< such labels that were tried again before the end
    Index thaw_last_joined = 0;   ///< labels that joined in such an iteration
    Index thaw_without_bound = 0; ///< choices in which no label could join because the reduced
                                  ///< Hessian had no bound or no factor already
    // At the minimizer along its line a label is tried too.
    Index joins_held = 0;      ///< labels that brought no bound there and were held
    Index joined_together = 0; ///< of these, labels that joined with each other, if need be
                               ///< without a bound, after each had its step in vain
    // A temporary that may not join and is beyond the tolerance.
    Index held_by_refusal = 0; ///< by column: left as it is because the end takes it, once in each
                               ///< choice
    Index released_last = 0;   ///< released, but only when no other label was left
    // And one more end.
    Index stops_set_aside = 0; ///< labels were put back, and one of them is beyond the limit of an
                               ///< end, together with what else is left in a column of it
    // Solves that ended in a Newton step, at a side out of reach or at a ray whose report does not
    // stand. They are no judged ends, and the reason names the place.
    Index ends_in_newton_step = 0;
};

/// The search for a way down where only the second order is not verified (DescentSearch).
struct DescentSearchCounters {
    Index searches = 0;
    Index labels = 0; ///< asked, in all of them
    Index solves = 0; ///< with the basis
    // Labels that have been released for their curvature, each with a step.
    Index released_held = 0;
    Index released_sides = 0;
    // Ways down that were not taken.
    Index blocked_at_zero = 0; ///< a side stands in the way at length 0
    Index too_small = 0;       ///< the fall is within the tolerance over the length
    Index no_column = 0;       ///< the side in the way cannot be added
    Index no_descent = 0;      ///< not certified, or the end point fails its test
    Index ledger_refused = 0;
    Index not_unbounded = 0; ///< no side in the way, and no proof that there is none
    // Searches that have found a way down of length 0, and of these the ones that have read another
    // way down in the same search, whatever became of it.
    Index searches_blocked = 0;
    Index searches_blocked_others = 0;
    // The end that was kept while the solve went on.
    Index kept = 0;
    Index kept_replaced = 0;      ///< by a later end of the same kind that is lower
    Index optimal_above_kept = 0; ///< 1: kOptimal is returned, and the kept end was lower
};

/// The end of a solve in whose place an earlier one is returned.
struct ReplacedEnd {
    KernelStatus status = KernelStatus::kNumericalError;
    KernelReason reason = KernelReason::kNone;
    basis::BasisReason basis_reason = basis::BasisReason::kNone;
};

struct KernelResult {
    KernelStatus status = KernelStatus::kNumericalError;
    KernelReason reason = KernelReason::kNone;
    /// Of kBasis. Otherwise a status of the basis that did not end the solve: kSideOutOfReach,
    /// FinishedPoint::report.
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
    /// the optimality phase, y_i > 0 at a lower side. `multiplier_state` says how they are to be
    /// read. Not 0 only for kOptimal and kInexact, where they are the tested pair, and for
    /// kIterationLimit in that phase, where they are those of the last evaluation of all
    /// multipliers since it last began. At that limit all are 0 if one of them is not finite, or if
    /// there was no evaluation. In the tested pair every y_i of a wrong sign is set to 0, whatever
    /// its size, and so is that of a row that is more than feasibility_tolerance from the side it
    /// belongs to (rows_off_side()), for a row whose sides cross the one the kernel works with;
    /// with kOneScale only one of a wrong sign within the tolerance is.
    std::vector<double> row_multipliers;
    std::vector<double> bound_multipliers;
    MultiplierState multiplier_state = MultiplierState::kZeroed;
    std::vector<HeldBy> held_by; ///< by variable

    /// Of kOptimal and kInexact. Also of an error that was found when the point was tested: a
    /// multiplier that is not finite, kBoxContractViolation (caps.defect), kFeasibilityUncertified,
    /// or kFpEnvironmentUnsupported if the tests themselves had no support (caps.outcome). Then the
    /// returned multipliers are 0 and not those that were read. Empty at every other end, also if
    /// the floating-point mode was lost later.
    std::optional<FinishedPoint> finished;
    /// Set if the solve left a point that had passed the four tests, because the objective fell
    /// from there, and ended without an answer: the point, its labels, sides and multipliers are
    /// returned, with kInexact, kSecondOrderUnverified and DescentSearch::kGivenBack. The basis
    /// layer is then at another point, and after an error it is not to be used again.
    std::optional<ReplacedEnd> replaced;
    /// Set if the solve left such a point and the end returned is another one: how far the
    /// objective falls from the last point left to x, exact and rounded down; 0 where it does not
    /// fall or that is not known.
    std::optional<double> fall_since_left;
    /// With fall_since_left: that last point left, whole. Its multipliers had passed the tests of
    /// the first order there.
    struct LeftEnd {
        std::vector<double> x;
        StartingLabels labels;
        std::vector<double> row_multipliers;
        std::vector<double> bound_multipliers;
    };
    std::optional<LeftEnd> left_end;

    /// The rows at x. The largest violation of a side of the caller's rows, in their units, summed
    /// exactly and rounded up, with its row; 0 and -1 if none is violated. For a crossed pair these
    /// are the caller's two sides, so it can be positive at every point. If rows_beyond_tol is -1
    /// it was not read and says nothing.
    double row_violation_abs = 0.0;
    Index row_violation_row = -1;
    /// Rows that fail cert::read_rows. A row whose own sides cross is read at both of the caller's
    /// sides, also where `finished` is given; without KernelOptions::crossed_rows_as_two, and
    /// without `finished`, at the value or, once opened, the range it was given. 0 for kFeasible
    /// and kOptimal, which need more: within_rounding_only = 0. It can be 0 for kInfeasible (see
    /// the head of this file). -1: not read, because the solve did not begin or its floating-point
    /// mode was lost. The test allows for the rounding of double precision at these numbers, and
    /// that grows with x: 0 alone does not say that the rows are met. At an end without an answer x
    /// can be very long, and then only row_violation_abs shows it.
    Index rows_beyond_tol = -1;
    /// The rows at the returned x, on the caller's sides. 0: every side is met within
    /// feasibility_tolerance, in exact arithmetic; always so for kFeasible and kOptimal. 1:
    /// something is missed by more, but by no more than the rounding of x explains: each row alone
    /// would do at some real point that differs from x by at most 2^-53 |x_j| in each x_j, as far
    /// as x can be from the number it was rounded from. Either a row is missed so (kRowFeasibility,
    /// or without the optimality phase kFeasibilityUncertified), or x is so far off the side that a
    /// multiplier needs, and nothing else makes the end fail (kComplementarity). That is no
    /// evidence for or against infeasibility: a point that meets all rows within the tolerance may
    /// exist or not. -1: the end makes no such statement, or a row is missed by more than that.
    int within_rounding_only = -1;
    /// Whether the returned x passes cert::read_end_point, asked anew at the end. -1: not read, as
    /// for rows_beyond_tol. It can be 1 with rows_beyond_tol > 0.
    int endpoint_passed = -1;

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
    Phase1LedgerCounters phase1_ledger;
    OptimalityCounters optimality;
    ReducedCounters reduced;
    DescentSearchCounters search;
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
///
/// It may be kept between solves of the same shape: the same numbers of rows and columns, and
/// labels that mean the same. This is not tested. The condition record of the earlier solves can
/// make a warm start choose another basis (BasisLayer::start), and the solve can then have another
/// end than with a new layer, one that holds just as well.
[[nodiscard]] KernelResult find_feasible_point(const KernelInput &in, const KernelStart &start,
                                               const KernelOptions &options,
                                               basis::BasisLayer &layer);

} // namespace hven::detail::kernel
