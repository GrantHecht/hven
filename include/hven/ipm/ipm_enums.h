// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The interior-point engine's option enums, including the phase
///        vocabulary `IpmPhase`. Reached through ipm/ipm_options.h; a header of
///        its own so that the trace interface can name them without the options
///        struct.

namespace hven {

/// @brief One phase of an interior-point solve, as `IpmOptions::phases` names it.
///
/// Declaration order is contractual: it is what `static_cast<int>` and any packed
/// diagnostic column print.
enum class IpmPhase {
    /// The optimality phase.
    kOptimize = 0,
    /// The feasibility ("solve the equations") phase, run in
    /// `IpmAdvancedOptions::solve_phase_mode`. It promises a feasible point to the tolerance
    /// and no distance from the variable bounds.
    kSolve = 1,
};

/// @brief How a primal variable whose declared lower and upper bounds are equal
///        is handed to the solver.
///
/// All three reach the same solution on a well-posed problem; they differ in the
/// size of the factorized system and in how exactly the variable sits at its
/// value.
enum class IpmFixedVariableTreatment {
    /// Removed from the optimization and pinned at its value: the system is one
    /// row and column narrower per fixed variable, and the value is exact. The
    /// default.
    kMakeParameter,
    /// Kept free and held by one internal equality row per fixed variable,
    /// appended after every declared row: the system is wider, every declared
    /// row keeps its index, and the value is met to the feasibility tolerance.
    kMakeConstraint,
    /// Kept two-sided with its bounds pushed apart by `bound_relax_factor`
    /// (which must then be > 0) and held near its value by the barrier.
    kRelaxBounds,
};

/// @brief Fill-reducing ordering of the KKT matrix.
enum class IpmOrdering {
    kMinimumDegree,
    /// Serial nested dissection (METIS). The default.
    kNestedDissection,
    /// Parallel nested dissection; downgraded to the serial variant on a host
    /// that lacks it. On MKL it runs on the count of the factorization, at most 6
    /// threads (`common.threads`).
    kParallelNestedDissection,
};

/// @brief Pivoting for the symmetric indefinite KKT factorization.
enum class IpmPivotStrategy {
    /// 1x1 pivots only.
    kOneByOne,
    /// 1x1 and 2x2 Bunch-Kaufman pivots. The default.
    kTwoByTwo,
};

/// @brief Parallelism of the forward and backward solves.
enum class IpmSolveParallelism {
    /// Partition the matrix for a single right-hand side, otherwise parallelize
    /// over right-hand sides. With weighted matching, this parallel solve with a
    /// single right-hand side was observed to return wrong solutions from 4 threads
    /// up on a few matrices, although the factorization was right, with every MKL
    /// version we tried, 2025.3 to 2026.3.
    kAdaptivePartitioning,
    /// Sequential. The default. On large systems it costs time.
    kSequential,
};

/// @brief What an `IpmPhase::kSolve` phase iterates on.
///
/// The integers are fixed: 1 was `kOptimizeWithoutObjective`, removed in 0.2.0, and is a hole
/// that `validate()` refuses by that name; it is never reused.
enum class IpmSolvePhaseMode {
    /// The optimality iteration, objective included.
    kOptimize = 0,
    /// The feasibility system ("solve the equations"). The default.
    kSolveEquations = 2,
};

/// @brief Barrier-parameter update rule.
enum class IpmBarrierMode { kProbe, kLoqo };

/// @brief Merit function of the classic line search. `kNone` runs no line search under
///        every acceptance mode: it takes alpha = 1 on the fraction-to-boundary-scaled
///        direction (also capped after a rollback) and runs no recovery link, though a step
///        solved on a factorization that exhausted inertia correction is still rejected.
///        Which of the other three is set is read only under
///        `IpmAcceptanceMode::kClassicMerit`.
enum class IpmLineSearchMode { kAugmentedLagrangian, kLagrangian, kL1, kNone };

/// @brief Primal-dual step-length rule.
///
/// The integers are fixed: 2 was `kEqualityMultipliersDual` and 3 was
/// `kEqualityMultipliersMaximum`, both removed in 0.2.0; they are holes that `validate()` refuses
/// by those names, and are never reused.
enum class IpmStepLengthRule {
    kEqualityMultipliersPrimal = 0,
    kAllMinimum = 1,
};

/// @brief Step-acceptance test.
enum class IpmAcceptanceMode {
    /// The fused classic backtracking merit line search.
    kClassicMerit,
    /// The modernized merit family; its penalty rule is `merit_penalty_rule`.
    kMerit,
    /// The scalar-funnel test on the Waechter-Biegler switching skeleton.
    kFunnel,
    /// The (theta, phi) filter test on the same skeleton. The default.
    kFilter,
};

/// @brief Penalty-parameter rule of the modernized merit family.
enum class IpmMeritPenaltyRule {
    /// Waltz, Morales, Nocedal and Orban (2006), section 3.1.
    kSinglePenalty,
    /// Curtis and Nocedal (2008): a penalty interval.
    kFlexible,
};

/// @brief Barrier-parameter governor.
enum class IpmBarrierGovernorMode {
    /// The free-mode PROBE/LOQO update on its own.
    kClassicAdaptive,
    /// Free mode with a monotone (Fiacco-McCormick) fallback when progress
    /// stalls. The default.
    kMonitored,
};

/// @brief Feasibility restoration.
enum class IpmRestorationMode {
    /// None.
    kOff,
    /// Swap the objective for a proximal term until infeasibility is reduced.
    kProximalSwitch,
    /// A condensed nested l1 elastic restoration phase. The default.
    kL1Nested,
};

/// @brief KKT inertia correction.
enum class IpmInertiaMode {
    /// The on-demand inertia ladder. The default.
    kClassic,
    /// A persistent decaying primal shift and a barrier-scaled dual shift, with
    /// the ladder on top.
    kProximalRegularization,
};

} // namespace hven
