// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include <hven/detail/qp/kernel/basis_layer.h>
#include <hven/detail/qp/kernel/crash.h>
#include <hven/detail/qp/kernel/expand.h>
#include <hven/detail/qp/kernel/kernel_problem.h>

/// @file
/// @brief The feasibility phases of the classical active-set QP kernel: from a problem and a start
/// to a point whose rows are within the expanded tolerance and whose variables are within their
/// bounds, or to a certified proof that there is none, or to an honest failure.
///
/// Phase 0 moves the basic variables onto the working rows. Phase 1 minimizes the sum of
/// infeasibilities with the primal simplex method extended by superbasic variables, one entering
/// label per iteration, and the EXPAND procedure (expand.h). A point is moved by certified_axpy
/// only. "Infeasible" is reported only on crossed bounds or on a certificate that
/// verify_farkas_exact accepted; a phase-1 optimum with a positive sum of infeasibilities proves
/// nothing by itself (TermQpPhaseOne.P1.never_priced_not_infeasible and tightened_not_infeasible in
/// proofs/lean/QpKernelProofs).
///
/// Limits of this version. The phase can cycle; only the iteration limit ends a cycle. The drift of
/// the working rows is left uncorrected between resets. kFeasible is read from the expanded
/// tolerances and is not a certificate. Nothing in the shipped engines calls this module yet.

namespace hven::detail::kernel {

enum class StartKind : std::uint8_t {
    kCold,   ///< cold_crash
    kSeeded, ///< seeded_crash from `labels`; a held bound outside the kernel's box is dropped
    kWarm,   ///< `labels` is a complete set from an earlier solve of the same shape
};
struct KernelStart {
    StartKind kind = StartKind::kCold;
    std::vector<double> x; ///< empty: 0
    StartingLabels labels; ///< not read by kCold
};

enum class TraceKind : std::uint8_t {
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
    std::vector<TraceEvent> *trace = nullptr; ///< events are appended
};

enum class KernelStatus : std::uint8_t {
    kFeasible, ///< no violated side is left: see the limits above
    kInfeasible,
    kIterationLimit,
    kNumericalError,
};
enum class KernelReason : std::uint8_t {
    kNone,
    kCrossedBounds,         ///< the bounds of `label` cross by more than the tolerance
    kFarkasCertificate,     ///< `multipliers` proves infeasibility
    kIterationCap,          ///< the iteration limit
    kPhase1Budget,          ///< half of it, at least 1
    kInfeasibleUncertified, ///< no feasible point found and no proof: the problem can be feasible
    kBoxContractViolation,  ///< the kernel's box is not ordered (a defect)
    kBasis,                 ///< `basis_reason`
};
/// The reason's name, e.g. "phase1_budget"; "basis" for kBasis.
[[nodiscard]] std::string_view to_string(KernelReason reason);

struct KernelCounters {
    Index bounds_snapped = 0;
    Index rows_scale_clamped = 0;   ///< rows whose scale was limited, or whose norm exceeds 1
    Index seed_nonfinite = 0;       ///< start coordinates replaced by 0
    Index phase0_outside_box = 0;   ///< variables phase 0 left outside their bounds
    Index resets_a = 0;             ///< resets begun at the end of an expanding sequence
    Index resets_b = 0;             ///< resets begun at a phase-1 optimum
    Index expand_reset_partial = 0; ///< corrections of a reset made in part or not at all
    Index zero_steps = 0;
    Index zero_step_run_max = 0;
    // Left out of a ratio test: sides whose nonzero rate is too small, by kind, and violated sides
    // whose distance over rate overflows.
    Index phase1_rt_ignored_bound = 0;
    Index phase1_rt_ignored_row = 0;
    Index phase1_rt_ignored_member = 0;
    Index phase1_rt_ignored_overflow = 0;
    Index phase1_rt_clamped = 0; ///< coordinates a step clamped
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
};

struct KernelResult {
    KernelStatus status = KernelStatus::kNumericalError;
    KernelReason reason = KernelReason::kNone;
    basis::BasisReason basis_reason = basis::BasisReason::kNone;
    Index label = -1; ///< for kCrossedBounds

    std::vector<double> x;     ///< inside the kernel's box, exactly; empty if the solve never began
    StartingLabels labels;     ///< likewise
    std::vector<double> shift; ///< by row: a working row's residual at its side, scaled; else 0
    Index superbasics = 0;
    std::vector<double> multipliers; ///< of the unscaled rows, for kFarkasCertificate only

    Index iterations = 0;
    Index iteration_cap = 0;
    Index expand_step = 0;   ///< k
    Index expand_length = 0; ///< K

    std::vector<SnappedPair> snapped;
    std::vector<Index> trust_region_pins;
    KernelCounters counters;
    basis::LayerCounters layer;
    basis::BasisCounters factor;
};

/// Runs the feasibility phases once.
/// @throws std::invalid_argument for the data read_problem rejects, a negative max_iterations, or a
/// start whose sizes or number of basic labels do not fit the problem.
[[nodiscard]] KernelResult find_feasible_point(const KernelInput &in, const KernelStart &start,
                                               const KernelOptions &options = {});

} // namespace hven::detail::kernel
