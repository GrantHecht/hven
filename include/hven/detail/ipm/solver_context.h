// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <algorithm>
#include <limits>

#include <Eigen/Core>
#include <Eigen/Sparse>

// SolverContext exposes the solver's IpmOptions by reference. The
// ipm_solver.h include below is deliberately one-directional:
// ipm_solver.h does not include back into this directory, which keeps
// every header below standalone-compilable without a circular-include trick.
// (Once the options were the nested IpmSolver::Settings,
// so the include was mandatory; the options are their own header now, but this
// context still names the solver's other types.)
#include <hven/detail/barrier/barrier_math.h>
#include <hven/detail/barrier/bound_set.h>
#include <hven/detail/ipm/eval_error_log.h>
#include <hven/detail/ipm/nested_line_search_state.h>
#include <hven/detail/kkt/kkt_factorization.h>
#include <hven/detail/model/non_linear_program.h>
#include <hven/ipm/ipm_solver.h>

namespace hven::detail {

/// Ipopt's compl_inf_tol: the caller-unit complementarity an optimal exit needs when the
/// objective or the problem is scaled (IpmSolverImpl::caller_unit_tests_pass), and the term the
/// barrier parameter's floor carries for it (SolverContext::mu_floor_compl_tol_).
inline constexpr double kCallerComplInfTol = 1e-4;

// Forward declaration only: SolverContext carries a non-owning pointer to the
// active RestorationStrategy (complete type in detail/ipm/globalization/restoration.h,
// which includes THIS header — a plain include here would be circular). The
// pointer is null whenever feasibility restoration is off (the default), which
// is exactly when every restoration branch that consults it is provably dead.
class RestorationStrategy;
class SocRecovery;
class GlobalizationMechanism;

/// What one generic backtracking ladder did (generic_line_search). Reporting only: no control
/// flow inside the ladder reads it.
struct LineSearchLadderReport {
    /// Trials whose evaluation was attempted (an un-evaluable trial counts).
    int rungs_tested = 0;
    /// The ladder ended because the next trial step fell below alpha_min (only with
    /// alpha_min_ladder_ set).
    bool alpha_min_exit = false;
    /// The minimum step the ladder used (0 when alpha_min_ladder_ is off or it was never needed),
    /// in absolute units: a step along the unscaled Newton direction, compared with
    /// primal_fraction times a rung.
    double alpha_min = 0.0;
    /// The fraction-to-boundary factor a_max the ladder's rungs multiply: a trial's step along the
    /// unscaled Newton direction is primal_fraction times its rung (1 when alpha_min_ladder_ is
    /// off, whose ladder works in rungs).
    double primal_fraction = 1.0;
    /// The model slope the ladder's tests read: per unit absolute step under alpha_min_ladder_
    /// (grad phi^T d_k; a second-order correction's trial: its original direction's), else along
    /// the fraction-to-boundary-scaled direction.
    double slope = 0.0;
    /// The ladder ended at its trial bound kLineSearchMaxTrials before reaching alpha_min (a
    /// backtrack divisor close to 1; only with alpha_min_ladder_ set).
    bool trial_bound_exit = false;
    /// The step was a tiny step (W&B 2006 §3.9): the full step was taken after its point was
    /// evaluated, without the acceptance test (only with tiny_step_ set).
    bool tiny_step = false;
    /// The ladder's first trial was rejected and a second-order correction of it was accepted
    /// (experimental key, W&B 2006 A-5.5 to A-5.9 run inside the ladder): no shorter trial ran.
    bool soc_accepted = false;
};

/// @brief The sparse KKT factorization type, matching IpmSolver's
/// own member declaration. Components never choose or construct this type;
/// they only drive solves/refactors through SolverContext::kkt_solver_, which
/// IpmSolver still owns.
using KktSolverType = KktFactorization;

/// @brief References-only view into the live IpmSolver instance.
///
/// Owns nothing: every member is a reference or non-owning pointer into the
/// live IpmSolver, and a SolverContext must not outlive the solver it
/// was built from. Most call sites construct one fresh (as a temporary) for
/// the duration of a single call. One exception holds its copy as a private
/// member instead of re-threading it through every call — that copy is rebuilt
/// at every solve entry and obeys the same lifetime bound. Components hold no
/// other channel to the solver's persistent state besides this context plus
/// the explicit per-iteration parameters threaded through each interface
/// method.
struct SolverContext {
    /// Raw non-owning pointer to the NLP under solve; the solver retains the
    /// owning shared_ptr. Read by trial-point evaluation and barrier-Hessian
    /// call sites.
    NonLinearProgram *nlp_;

    /// Reference to the live KKT factorization object (solver retains
    /// ownership): read (solve) by the PROBE predictor, written
    /// (factor/refactor) by inertia-ladder dispatch.
    KktSolverType &kkt_solver_;

    /// One const reference to the full options value rather than per-field
    /// plumbing: every live call site already reads it as ctx.opts_.<field>,
    /// and each component consumes a disjoint subset.
    const IpmOptions &opts_;

    /// References (not copies) into the solver's dimension members — fixed
    /// for the lifetime of a solve, but always observed live, never snapshotted.
    const int &primal_vars_;
    const int &slack_vars_;
    const int &equal_cons_;
    const int &inequal_cons_;
    const int &kkt_dim_;

    /// Complementarity scratch: read+write by the barrier governor's
    /// complementarity evaluation, backed by the SAME solver-owned buffer to
    /// avoid per-call heap allocation. The only scratch buffer reached through
    /// the context.
    Eigen::VectorXd &stli_scratch_;

    /// Trial-point evaluation scratch in declaration space (the solver iterates
    /// in the reduced space): the same solver-owned buffer its own evaluation
    /// dispatch uses — one evaluation in flight at a time, consumed before the
    /// building call returns. Stays empty when no variable is eliminated.
    Eigen::VectorXd &declaration_primals_scratch_;

    /// Non-owning pointer to the active RestorationStrategy, nullptr when
    /// restoration is off (the default). Consulted by the trial-point
    /// evaluators (proximal objective term while restoration is active) and by
    /// the feasibility-switch entry test. Defaulted nullptr keeps existing
    /// braced-init call sites compiling; those sites, and the whole default
    /// solve path, stay restoration-free and bit-identical.
    const RestorationStrategy *restoration_ = nullptr;

    /// Non-owning pointer to the solver's trial-evaluation exception log;
    /// recording sites null-guard, nullptr in isolation. Defaulted nullptr
    /// keeps bare braced-init constructions (unit tests) compiling.
    EvalErrorLog *eval_errors_ = nullptr;

    /// Native primal variable bounds (NLP-owned classification, reduced index
    /// space) and their matching multiplier state. Set only on the
    /// configuration success path and only when the set is non-empty, so a
    /// problem with no variable bounds leaves both null and every component's
    /// bound branch is provably unreachable — which is what makes assembly on
    /// such a problem byte-identical. Every reader null-guards.
    const BoundSet *bounds_ = nullptr;

    /// Multiplier state paired with bounds_; see above.
    BoundDualState *bound_duals_ = nullptr;

    /// The solver's nested-restoration line-search state (see NestedLineSearchState); read and
    /// written only while a nested restoration phase is active. nullptr in isolation.
    NestedLineSearchState *nested_ls_ = nullptr;

    /// The experimental key `ipm.line_search_alpha_min` (on by default since 0.2.1; an unset key
    /// is off under kClassicMerit): the generic ladder runs down to the acceptance strategy's
    /// minimum step and an exhausted ladder is never committed (see generic_line_search and the
    /// solver's recovery dispatch). False keeps the v0.2.0 fixed-count ladder. The member is
    /// false until the solver sets it, so bare braced-init constructions keep compiling.
    bool alpha_min_ladder_ = false;

    /// Out-parameter of the generic ladder, rewritten by every generic_line_search call (the
    /// main step's, and the inner ladders of the recovery links); nullptr writes nothing. The
    /// solver reads it right after the main step's ladder, before any recovery link runs.
    LineSearchLadderReport *ladder_report_ = nullptr;

    /// Under the experimental key only, set by the solver for the main step's ladder alone (never
    /// for a recovery link's inner ladder): the search direction is numerically insignificant
    /// (W&B 2006 §3.9), so the ladder takes the full step once its point evaluates, without the
    /// acceptance test.
    bool tiny_step_ = false;
    /// A watchdog window is open for this iteration's step (RecoveryChain::in_watchdog): the main
    /// ladder then tries no second-order correction (early_soc_).
    bool in_watchdog_ = false;
    /// The solver's globalization mechanism for this iteration: an early correction's trials and
    /// fraction-to-boundary lengths go through it, as the recovery link's do.
    GlobalizationMechanism *early_soc_mechanism_ = nullptr;

    /// Under the experimental key only, set by the second-order correction around its acceptance
    /// test (never for the main step's ladder): the ladder tests its first trial and stops, as
    /// W&B 2006 A-5.6 to A-5.8 test each corrected point once, at its own fraction-to-boundary
    /// step.
    bool single_trial_ = false;

    /// Under the experimental key only: a_max, the factor the fraction-to-boundary rule scaled
    /// DXSL's primal block by before the ladder runs (primal_step_fraction; 1 when the rule did
    /// not run). The ladder's trial step along the unscaled Newton direction is a_max times its
    /// rung, and the switching condition, the minimum step and the funnel read that absolute step
    /// with the unscaled slope (W&B 2006 Eqs. (19), (23); Ipopt FilterLSAcceptor::IsFtype and
    /// CalculateAlphaMin on alpha_primal and curr_gradBarrTDelta). Written by compute_step and by
    /// the solver's capped rollback step for their own ladder.
    double ladder_primal_fraction_ = 1.0;

    /// Under the experimental key only, set by the second-order correction around its acceptance
    /// test together with single_trial_, and cleared after it: the ORIGINAL direction's first
    /// trial step alpha_{k,0} (its a_max) and its slope per unit step, which the corrected trial's
    /// switching condition and Armijo right-hand side read (W&B 2006 Sec. 2.4 after Eq. (28);
    /// Ipopt TrySecondOrderCorrection tests with alpha_primal_test and reference_gradBarrTDelta_).
    /// 0 = not set.
    double soc_reference_step_ = 0.0;
    double soc_reference_slope_ = 0.0;

    /// Under the experimental key with second-order corrections on: the correction procedure the
    /// main step's ladder runs right after its FIRST trial is rejected, before any shorter trial
    /// (W&B 2006 A-5.4 to A-5.10; Ipopt DoBacktrackingLineSearch), and the attempt counter it
    /// advances. Null otherwise; then a correction runs only as a recovery link after the whole
    /// ladder is rejected (the v0.2.0 order). early_soc_alphap_/alphad_ point at compute_step's
    /// fraction-to-boundary lengths while its ladder runs (null outside it), which an accepted
    /// correction replaces and a rejected one restores.
    SocRecovery *early_soc_ = nullptr;
    Index *early_soc_steps_ = nullptr;
    double *early_soc_alphap_ = nullptr;
    double *early_soc_alphad_ = nullptr;

    /// The experimental key `ipm.barrier_model_slope` (on by default since 0.2.1; an unset key is
    /// off under kClassicMerit; the member is false until the solver sets it): the generic ladder's
    /// model slope (the switching condition's and the Armijo test's m_f, the filter's minimum step)
    /// is the directional derivative of the barrier objective the ladder tests (W&B 2006 Eqs. (19),
    /// (20), (23)), not the Lagrangian's -- see barrier_model_slope() in
    /// ipm_solver_globalization.cpp. False keeps the v0.2.0 slope token for token.
    bool barrier_model_slope_ = false;

    /// Read only under barrier_model_slope_ and outside restoration: the gradient of the objective
    /// term the ladder's trial objective carries at the current primals (the solver's objective-
    /// scaled grad f), or nullptr when that term is identically zero (the SOE stage). Inside an
    /// active restoration phase the restoration strategy supplies its own objective's slope.
    const Eigen::VectorXd *ls_objective_gradient_ = nullptr;

    /// The experimental `ipm.free_mu_sigma_min` (default 0 = off): the lower bound on the free-mode
    /// LOQO oracle's centring parameter (ClassicAdaptiveGovernor::loqo_mu).
    double free_mu_sigma_min_ = 0.0;
    /// The caller-unit complementarity tolerance in the solved problem's units, for the barrier
    /// parameter's floor: under the experimental `ipm.gradient_scaling`, and in a phase that
    /// carries the objective when objective_scale is not 1, Ipopt's compl_inf_tol (1e-4) times
    /// the objective factor (IpMonotoneMuUpdate's floor min(tol, compl_inf_tol scaled) /
    /// (barrier_tol_factor + 1); AdaptiveMuUpdate's mu_min), so that the unscaled termination
    /// test can be met; +infinity otherwise (the floor reads the tolerances alone).
    double mu_floor_compl_tol_ = std::numeric_limits<double>::infinity();

    /// The smallest barrier parameter the original problem's schedules use: barrier_min, and
    /// with an objective factor below 1 (mu_floor_compl_tol_ < kCallerComplInfTol) at most 0.5
    /// min(optimality_tol, mu_floor_compl_tol_), as Ipopt lowers its default mu_min
    /// (IpAdaptiveMuUpdate; its monotone update has no mu_min), so that the floor above is
    /// reachable. A factor of 1 or more makes the caller-unit test no harder to reach than at the
    /// factor 1, and the caller's barrier_min stands.
    double barrier_min() const noexcept {
        if (!(mu_floor_compl_tol_ < kCallerComplInfTol)) [[likely]]
            return opts_.barrier_min;
        return std::min(opts_.barrier_min,
                        0.5 * std::min(opts_.common.optimality_tol, mu_floor_compl_tol_));
    }

    /// The experimental `ipm.slack_reset_rule` (2 = kNone by default since 0.2.1; an unset key is
    /// kReset, the v0.2.0 rule, under kClassicMerit; the member is kReset until the solver sets
    /// it): how every trial evaluator completes the inequality residual g + s, as the solver's
    /// iteration top does.
    SlackResetRule slack_reset_rule_ = SlackResetRule::kReset;

    /// The fraction to the boundary tau of the current step: opts_.fraction_to_boundary, or under
    /// the experimental `ipm.monotone_barrier` WB06 (8)'s max(fraction_to_boundary, 1 - mu) at
    /// the step's barrier parameter (IpmSolverImpl::fraction_to_boundary). alg_impl sets it; a
    /// context built elsewhere (tests) keeps the constant.
    double fraction_to_boundary_ = opts_.fraction_to_boundary;

    /// Under the experimental `ipm.slack_reset_rule` 2: the solver's accumulated slack-bound
    /// relaxations (IpmSolverImpl::slack_relaxation_), read by every kNone completion; null until
    /// a slack is first relaxed.
    const double *slack_relaxation_ = nullptr;

    /// The relaxation vector itself (IpmSolverImpl::slack_relaxation_), for the watchdog's revert
    /// and cancel, which put back the copy RecoveryChain::note_slack_relaxation kept and re-point
    /// slack_relaxation_ at it. Null in isolation (no relaxation is ever noted there).
    Eigen::VectorXd *slack_relaxation_store_ = nullptr;
};

} // namespace hven::detail
