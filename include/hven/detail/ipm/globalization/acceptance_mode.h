// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <limits>
#include <stdexcept>
#include <vector>

#include <Eigen/Core>

#include <hven/detail/ipm/globalization/progress_measures.h>
#include <hven/ipm/ipm_iterate.h>
// The complete IpmSolver class is required here (classic_line_search
// takes its nested IpmLineSearchMode by value, and a nested enum cannot be
// forward-declared independently of its enclosing class). This include is
// deliberately one-directional: ipm_solver.h does not include back
// into this directory.
#include <hven/ipm/ipm_solver.h>

namespace hven::detail {

/// @brief Relative infeasibility-reduction floor for leaving feasibility
/// restoration: a trial's constraint violation must fall to
/// kKappaResto * theta_ref to be eligible to exit (consumers may apply a
/// tolerance floor on top). Ipopt option "required_infeasibility_reduction",
/// shipped default 0.9. Shared by the strategies whose exit test uses it;
/// both compile into the same translation unit, so exactly one definition
/// must exist.
inline constexpr double kKappaResto = 0.9;

/// @brief The smallest minimum trial step any strategy reports under the experimental key
/// `ipm.line_search_alpha_min`, and the whole minimum step of a strategy with no published rule
/// (the funnel; the merit test). The value is Uno's default `LS_min_step_length` (1e-12) -- the
/// funnel authors' own implementation (KLV 2026's Algorithm 4 takes alpha_min as a parameter and
/// states no value). For the filter it is a floating-point safeguard only: W&B (23) is 0 at a
/// feasible iterate with a descent step, where the theory relies on Armijo succeeding in exact
/// arithmetic. With the default divisor 2 it bounds a ladder at 40 trials (1 down to 2^-39).
inline constexpr double kLineSearchAlphaMinFloor = 1.0e-12;

/// @brief The most trials one ladder tests under the experimental key `ipm.line_search_alpha_min`,
/// whatever advanced.backtrack_divisor is. The minimum step alone bounds a ladder at
/// 1 + floor(ln(1/alpha_min) / ln(divisor)) trials (a rung divisor^-j is tested while it is at
/// least alpha_min) -- 40 at the default divisor 2 and the floor 1e-12 (1 down to 2^-39), but
/// about 27,600 at a divisor of 1.001. This bound keeps the cost of one ladder
/// independent of the divisor; it binds only for divisors below about 1.32 (where 100 trials
/// stop short of 1e-12), and a ladder it ends is a failed ladder like any other.
inline constexpr int kLineSearchMaxTrials = 100;

/// @brief The tiny-step threshold (Wächter & Biegler 2006 §3.9): a search direction whose every
/// primal component satisfies |d_i| / (1 + |x_i|) < kTinyStepTol is numerically insignificant
/// (10 eps_mach; Ipopt option tiny_step_tol). Experimental key `ipm.line_search_alpha_min` only.
inline constexpr double kTinyStepTol = 10.0 * std::numeric_limits<double>::epsilon();

/// @brief Decides whether a trial step is accepted.
///
/// An instance holds no solver-owned state (iterate vectors, barriers,
/// histories): those are passed per call or reached through SolverContext.
/// Strategy-internal state is permitted but must be cleared in reset().
class AcceptanceStrategy {
  public:
    virtual ~AcceptanceStrategy() = default;

    /// @brief Acceptance test for the generic driving path: is the trial
    /// point's (theta, f) pair acceptable relative to the current iterate?
    /// Driven whenever a non-classic strategy is selected.
    /// @param step_length Trial alpha in (0, 1], the live ladder value from
    ///   the backtracking loop that produced @p trial: its rung on the
    ///   fraction-to-boundary-scaled direction, or, under the experimental key
    ///   `ipm.line_search_alpha_min`, the absolute step a_max·rung along the
    ///   unscaled Newton direction (the units of W&B 2006 Eq. (19)).
    /// @param predicted_reduction Stays alpha-scaled; recover the raw
    ///   directional derivative as predicted_reduction.objective / step_length.
    virtual bool is_iterate_acceptable(const ProgressMeasures &current,
                                       const ProgressMeasures &trial,
                                       const ProgressMeasures &predicted_reduction,
                                       double objective_multiplier, double step_length) = 0;

    /// @brief Restoration-exit test: has infeasibility been reduced enough,
    /// relative to @p reference (the point restoration was entered from), to
    /// leave restoration mode? Driven once per restoration mode by the exit
    /// test call sites; near-feasible exits are plain threshold tests and do
    /// not consult the strategy.
    virtual bool is_infeasibility_sufficiently_reduced(const ProgressMeasures &reference,
                                                       const ProgressMeasures &trial) const = 0;

    /// @brief mu-event / phase-change hook: called whenever the solver starts
    /// a new phase or resets the barrier parameter. Stateful strategies clear
    /// their persistent state here. One deliberate exception: while a strategy
    /// is in the feasibility phase, reset() may let stashed optimality-phase
    /// state survive, because the restoration-exit test reduces against it.
    virtual void reset() = 0;

    /// @brief Phase-boundary reset: called where a new phase of the solve begins (the
    /// optimality phase, then a conditional second phase), never at a mu event. Default: reset().
    /// A strategy whose state is fixed for the phase of the solve (the switching bounds under the
    /// experimental `ipm.line_search_alpha_min`, set_fixed_switching_bounds) re-derives it here.
    virtual void reset_phase() { reset(); }

    /// @brief Fixes θ_min and θ_max (W&B 2006 Eqs. (19) and (21)) for the phase of the solve:
    /// derived from the first iterate the phase tests, kept across mu events (reset()), derived
    /// anew only by reset_phase() and, for the restoration phase's own pair, at its entry. W&B
    /// 2006 derive both from x_0; Ipopt sets them once per FilterLSAcceptor (once per solve, once
    /// per restoration call). Set once at construction under the experimental key
    /// `ipm.line_search_alpha_min` (on by default since 0.2.1; an unset key is off under
    /// kClassicMerit); with the key false, every reset() re-derives them (v0.2.0). Default no-op:
    /// only the switching strategies have the pair.
    virtual void set_fixed_switching_bounds(bool on) { (void)on; }

    /// @brief Puts the original problem's θ_min and θ_max back at the restoration return
    /// (notify_switch_to_optimality), in place of those the restoration phase derived from its
    /// own first iterate. Set once at construction: for the nested l1 restoration (whose phase
    /// starts at θ_0 = 0, so its pair is 1e-4 and 1e4), and for the proximal switch under the
    /// experimental key `ipm.line_search_alpha_min`. Default no-op: only the switching
    /// strategies have the pair.
    virtual void set_restore_switching_bounds_on_return(bool on) { (void)on; }

    /// @brief Free-mode barrier hook (experimental key `ipm.acceptance_reset_on_free_mu` only):
    /// called at every iteration the barrier governor spends in its free mode (Nocedal, Wächter
    /// & Waltz 2009 §5: there the line search enforces progress in "a filter (without history)"
    /// defined for the current barrier problem; Ipopt's adaptive update resets its line search on
    /// every free-mode iteration). Discards exactly the state that stores barrier-objective values
    /// φ_μ of an earlier iterate, which belong to another barrier function once μ moves; keeps
    /// everything that depends on θ alone or counts across the phase (the θ_min/θ_max bounds,
    /// the filter's clear budget, a restoration stash). Unlike reset() it re-initializes nothing.
    /// @return Whether stored state was discarded (a counter reads it). Default: nothing stored
    ///   depends on μ (the funnel's width bounds θ only; the merit test keeps a penalty and a θ
    ///   record), so nothing is discarded.
    virtual bool reset_barrier_history() { return false; }

    /// @brief Selects which driving path GlobalizationMechanism::compute_step
    /// uses.
    /// @retval true Fused classic path: compute_step forwards straight to
    ///   classic_line_search, whose own backtracking loop hosts the merit test.
    /// @retval false Generic path: compute_step runs the loop itself (trial
    ///   evaluation -> ProgressMeasures -> is_iterate_acceptable -> backtrack)
    ///   and never calls classic_line_search.
    /// Pure virtual on purpose: a defaulted answer would let a new strategy
    /// silently inherit the classic path and hit classic_line_search's
    /// throwing default at solve time instead of failing to compile.
    virtual bool drives_classic_path() const = 0;

    /// @brief Mode-switch notification, called when the solver enters
    /// feasibility restoration; the argument is the ProgressMeasures at the
    /// switch point (the entry point on the way in).
    /// Default no-op: strategies whose acceptance state survives the objective
    /// swap need no action.
    virtual void notify_switch_to_feasibility(const ProgressMeasures &) {}

    /// @brief Mode-switch notification, called when the solver leaves
    /// feasibility restoration; the argument is the ProgressMeasures at the
    /// switch point (the exit point on the way out).
    /// Default no-op.
    virtual void notify_switch_to_optimality(const ProgressMeasures &) {}

    /// @brief Writes this strategy's diagnostic state (if any) into
    /// @p report, the phase's own. Called once per phase, right after that
    /// phase's solve returns.
    ///
    /// Invariant: WRITE-ONLY by design. This hook never reads @p report or any
    /// other solver state, so it cannot influence control flow; a strategy
    /// that changed behavior based on prior diagnostics would need a real
    /// feedback path. The default body is a no-op.
    virtual void append_diagnostics(IpmPhaseReport &report) const { (void)report; }

    /// @brief Undoes the state the most recent ACCEPTED trial registered, when
    /// the step to it is rejected after the fact (the interior-point engine's
    /// non-finite step rollback). Valid only while that acceptance is the last
    /// thing the strategy saw: any later is_iterate_acceptable() call, reset()
    /// or phase switch disarms it, and a disarmed retraction is a no-op. So a
    /// committed step the strategy did not accept (a recovery fallback taking a
    /// rejected trial) retracts nothing. Default no-op: a strategy that records
    /// nothing per acceptance has nothing to undo.
    virtual void retract_last_acceptance() {}

    /// @brief The solver committed a step without asking this strategy (the tiny step of
    /// W&B 2006 §3.9, experimental key `ipm.line_search_alpha_min` only): disarms the
    /// retraction, as an is_iterate_acceptable() call would, so a later rollback of that step
    /// gives back nothing this strategy did not register. Default no-op.
    virtual void notify_unchecked_step() {}

    /// @brief The soft feasibility pre-stage starts at @p current (W&B 2006 §3.3.2, entered from
    /// A-9; experimental key `ipm.line_search_alpha_min` only): Ipopt's PrepareRestoPhaseStart,
    /// which augments the filter with the current iterate (Eq. (22)) so the pre-stage's exit,
    /// the original acceptance test (R-4), is against the augmented filter F_{k+1}. A full
    /// restoration entry that follows the pre-stage does not augment again. Default no-op: a
    /// strategy whose restoration entry augments nothing (the funnel, the merit test) prepares
    /// nothing.
    virtual void prepare_restoration_start(const ProgressMeasures &current) { (void)current; }

    /// @brief Turns on the round-off relaxation of the acceptance comparisons (W&B 2006 §3.10,
    /// last paragraph: "(20) is replaced in the code by phi(x_{k,l}) - phi(x_k) -
    /// 10 eps_mach |phi(x_k)| <= eta_phi alpha_{k,l} grad phi(x_k)^T d_k", and (18) likewise --
    /// Ipopt's Compare_le). Set once at construction under the experimental key
    /// `ipm.line_search_alpha_min`; off, every comparison is the plain one. Default no-op: the
    /// relaxation is published for the filter's (18) and (20) only, and a strategy without them
    /// relaxes nothing.
    virtual void set_roundoff_relaxation(bool on) { (void)on; }

    /// @brief Turns on the funnel's published width update (KLV 2026 Eq. (13)) in place of Uno's
    /// update strategy 1. Set once at construction under the experimental key
    /// `ipm.line_search_alpha_min`. Default no-op: only the funnel has a width.
    virtual void set_published_width_update(bool on) { (void)on; }

    /// @brief Turns on the filter's published augmentation rule (W&B 2006 Algorithm A step A-7;
    /// W&B 2005 Remark 4; Ipopt FilterLSAcceptor::UpdateForNextIteration): after an accepted step
    /// the filter is augmented unless BOTH the switching condition (19), read without the theta_min
    /// gate, and the Armijo condition (20) hold at the accepted step. Off (v0.2.0), every step the
    /// sufficient-reduction test (18) accepted augments it, also when theta(x_k) > theta_min while
    /// (19) and (20) both hold. Acceptance itself is the same either way. Set once at construction
    /// under the experimental key `ipm.line_search_alpha_min`, on unless the experimental
    /// `ipm.filter_augment_above_theta_min` selects the off rule. Default no-op: only the filter
    /// augments.
    virtual void set_published_filter_augmentation(bool on) { (void)on; }

    /// @brief The minimum trial step of the generic ladder under the experimental key
    /// `ipm.line_search_alpha_min`: a trial step below it is not tested, and the ladder ends
    /// (W&B 2006 A-5.10; KLV 2026 Algorithm 4). Read only under that key, after the ladder's
    /// first trial, so a lazily-initialized strategy state is in place.
    /// @param current The current iterate's measures (the ladder's own).
    /// @param slope The model slope per unit step along the unscaled Newton direction
    ///   (grad phi^T d_k, `-m_f / step_length` in the switching test's absolute units). The
    ///   value returned is an absolute step, compared with the trial's a_max·rung.
    /// Default: the floor kLineSearchAlphaMinFloor, the shipped answer for a strategy with no
    /// published minimum-step rule (the merit test's Armijo backtrack).
    virtual double minimum_step_length(const ProgressMeasures &current, double slope) const {
        (void)current;
        (void)slope;
        return kLineSearchAlphaMinFloor;
    }

    /// @brief Classic fused entry point: loop and merit test in one call.
    /// Operates on raw Eigen::VectorXd blocks (no named-segment views); a
    /// future implementation reconstructs any view types internally if
    /// needed. Only the classic-path implementation overrides this; generic
    /// strategies never call it.
    ///
    /// Deliberately NOT split into separate "step" and "accept" calls: the
    /// per-variant loops host the merit test as their own exit condition, and
    /// splitting them would re-derive trial-point evaluation at a new seam,
    /// risking reordering of floating-point operations downstream gates pin.
    /// Returns the accepted step-length alpha.
    /// @throws std::logic_error Always, in the default body: reaching it means
    ///   a non-classic strategy was driven through the classic path.
    virtual double classic_line_search(IpmLineSearchMode lsmode, double obj_scale, double mu,
                                       double prim_obj, double barr_obj, Eigen::VectorXd &XSL,
                                       Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2,
                                       Eigen::VectorXd &RHS, Eigen::VectorXd &RHS2,
                                       IpmIterate &Citer, const std::vector<IpmIterate> &iters) {
        (void)lsmode;
        (void)obj_scale;
        (void)mu;
        (void)prim_obj;
        (void)barr_obj;
        (void)XSL;
        (void)DXSL;
        (void)XSL2;
        (void)RHS;
        (void)RHS2;
        (void)Citer;
        (void)iters;
        throw std::logic_error("classic_line_search is only implemented by ClassicMeritAcceptance");
    }
};

} // namespace hven::detail
