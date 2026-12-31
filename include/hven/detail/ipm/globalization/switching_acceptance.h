// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <algorithm>
#include <cmath>
#include <limits>

#include <hven/detail/ipm/globalization/acceptance_mode.h>
#include <hven/detail/ipm/globalization/progress_measures.h>

namespace hven::detail {

/// Eq. (19) switching-condition exponents and threshold; Ipopt
/// IpFilterLSAcceptor.cpp defaults: s_phi_ = 2.3, s_theta_ = 1.1, delta_ = 1.0.
inline constexpr double kSwitchingDelta = 1.0;
inline constexpr double kSwitchingSPhi = 2.3;
inline constexpr double kSwitchingSTheta = 1.1;

/// Eq. (20) Armijo-on-phi constant; Ipopt IpFilterLSAcceptor.cpp default
/// eta_phi_ = 1e-8.
inline constexpr double kArmijoEtaPhi = 1.0e-8;

/// theta_min / theta_max factors (Eq. (21) and the paragraph preceding
/// Eq. (19)); Ipopt defaults theta_min_fact_ = 1e-4, theta_max_fact_ = 1e4.
inline constexpr double kThetaMinFact = 1.0e-4;
/// delta in Kiessling-Leyffer-Vanaret 2026 Eq. (10), m_f(d) >= delta h^2 (the paper: any delta in
/// (0, 1); Uno's switching_delta default, with its switching exponents 1 and 2).
inline constexpr double kKlvSwitchingDelta = 0.999;
inline constexpr double kThetaMaxFact = 1.0e4;

/// Why the template method rejected a trial, handed to the subclass's
/// notify_trial_rejected() hook.
enum class RejectionCause {
    kCeiling,      ///< θ(trial) > θ_max (Eq. 21).
    kMembership,   ///< Failed the strategy membership test.
    kArmijo,       ///< F-type: failed the Armijo condition on φ (Eq. 20).
    kHTypeProgress ///< H-type: failed the sufficient-progress verdict.
};

/// @brief Shared Wächter–Biegler switching-condition skeleton (template
/// method) used by BOTH the filter and funnel strategies; never instantiated
/// directly — each concrete subclass supplies its bound-tracking data
/// structure through the protected hooks.
///
/// Driven through the GENERIC AcceptanceStrategy path: compute_step runs the
/// loop, is_iterate_acceptable renders the verdict. Formulation follows
/// Wächter & Biegler, Math. Program. 106(1):25–57 (2006), with Ipopt-reference
/// default constants (cited per constant below).
///
/// ProgressMeasures mapping (same convention as modern_merit.h):
///   current/trial .infeasibility = θ at z_k / z_k + α·d
///   φ(pt) = pt.objective + pt.auxiliary            (barrier objective)
///   predicted_reduction.objective = m_f = −α·∇φ_kᵀd_k   (α-scaled model
///     reduction, positive for descent; raw directional derivative recovers
///     as m_f / step_length)
///   step_length = α_k ∈ (0, 1]: the ladder's rung on the fraction-to-boundary-
///     scaled direction (v0.2.0), or, under the experimental key
///     `ipm.line_search_alpha_min`, the absolute step a_max·rung along the
///     unscaled Newton direction, so m_f / step_length is ∇φᵀd_k as Eq. (19)
///     states it
///
/// Bounds: θ_min = kThetaMinFact·max(1,θ₀) and θ_max = violation_limit_factor·max(1,θ₀).
/// The violation limit factor defaults to kThetaMaxFact and is configurable only for the filter.
/// Lazy initialization takes θ₀ from the first current iterate seen after a reset that re-arms it.
/// Under the experimental key `ipm.line_search_alpha_min` (set_fixed_switching_bounds) θ₀ is
/// the first current iterate of the phase of the solve (reset_phase()), and a mu event's
/// reset() keeps the pair, as W&B 2006 (from x_0) and Ipopt (once per acceptor) do. Across a
/// restoration phase the original problem's pair is stashed at the entry, the phase derives
/// its own, and the return puts the original pair back (set_restore_switching_bounds_on_return).
///
/// ACCEPTANCE ORDER (every trial passes through it in order):
///   1. θ_max ceiling (Eq. 21): θ(trial) > θ_max ⇒ reject (kCeiling).
///   2. STRATEGY MEMBERSHIP, every trial (F-type included):
///      is_trial_acceptable_to_strategy(); failure ⇒ reject (kMembership).
///      To reproduce reference implementations' rejection ATTRIBUTION exactly
///      despite checking membership first, a membership rejection here
///      SPECULATIVELY evaluates the type-appropriate T1 test (side-effect-free)
///      and hands the result to notify_trial_rejected() — see the hook.
///   3. Switching condition (Eq. 19), tested only when θ_k ≤ θ_min AND the
///      step is a descent direction for φ:
///          α_k ·(m_f/α_k)^{s_φ} > δ ·θ_k^{s_θ}.
///      F-TYPE (holds): accept iff Armijo holds (Eq. 20,
///      φ(trial) ≤ φ(current) − η_φ·m_f, relaxed by 10 ε |φ(current)| when
///      set_roundoff_relaxation is on, W&B 2006 Sec. 3.10); else reject (kArmijo).
///      H-TYPE (fails): accept iff is_h_type_progress_acceptable(); else
///      reject (kHTypeProgress).
///   4. On any accept: register_accepted_step(current, trial, h_type). h_type names the
///      acceptance branch (the test that accepted). Whether the accepted step satisfies (19),
///      read WITHOUT the θ_min gate, and (20) at the accepted step -- W&B 2006 step A-7's
///      question, which decides the filter's augmentation -- is a separate fact, read through
///      accepted_step_satisfies_switching_and_armijo(): an F-type accept always does; an H-type
///      accept does only under set_published_filter_augmentation (the experimental
///      `ipm.line_search_alpha_min`, unless `ipm.filter_augment_above_theta_min` selects the
///      stricter rule) and only when θ_k > θ_min, (19) and (20) all hold (Ipopt
///      UpdateForNextIteration: `!IsFtype || !ArmijoHolds`, IsFtype without θ_min). A-7 reads
///      the step the acceptance test read: α_{k,l} and the search direction's model, and for an
///      accepted second-order correction the original α_{k,0} and the original direction's model
///      with the corrected point's φ (W&B 2006 §2.4 after Eq. (28); Ipopt calls
///      UpdateForNextIteration(alpha_primal_test) with the original step size). W&B 2006 A-6's
///      "α_k := α_k^soc" is not used there: it would pair the correction's step length with the
///      original direction's slope.
///   5. On any rejection: notify_trial_rejected(cause, t1_result).
///
/// The minimal-step trigger (WB Eq. (23), α_min): applied under the experimental key
/// `ipm.line_search_alpha_min`, which is on by default since 0.2.1 -- the ladder runs down to
/// the strategy's minimum_step_length() (FilterAcceptance: Eq. (23); the funnel: a constant)
/// and an exhausted ladder is never committed. With the key off (0.2.0) it is NOT applied:
/// the generic ladder stops after max_line_search_backtracks trials and the recovery dispatch
/// (FeasibilitySwitchRecovery when restoration is configured) owns the exhausted ladder; with
/// restoration off the solver then commits the untested next rung
/// (docs/known-limitations.md, item 1).
///
/// Ownership: no SolverContext, no NLP evaluation — pure function of its
/// ProgressMeasures arguments plus its own θ_min/θ_max state (and whatever
/// state a concrete subclass adds).
class SwitchingAcceptance : public AcceptanceStrategy {
  public:
    /// The switching-condition template method (see the class formulation).
    bool is_iterate_acceptable(const ProgressMeasures &current, const ProgressMeasures &trial,
                               const ProgressMeasures &predicted_reduction,
                               double objective_multiplier, double step_length) override;

    /// @brief Restoration-exit test, driven once a feasibility-restoration
    /// strategy is active (one call site per restoration mode). The base body
    /// throws rather than fabricate an answer; concrete subclasses override it
    /// with a real body.
    /// @throws std::logic_error Always, in this base.
    bool is_infeasibility_sufficiently_reduced(const ProgressMeasures &reference,
                                               const ProgressMeasures &trial) const override;

    /// Barrier-parameter event: reset subclass state and re-arm the lazy θ_min/θ_max
    /// initialization when the bounds are allowed to change within the phase.
    void reset() override;

    /// Phase-boundary reset: re-arms θ_min/θ_max even when they are fixed, then reset().
    void reset_phase() override;

    /// See AcceptanceStrategy::set_fixed_switching_bounds.
    void set_fixed_switching_bounds(bool on) override { fixed_switching_bounds_ = on; }

    /// See AcceptanceStrategy::set_restore_switching_bounds_on_return.
    void set_restore_switching_bounds_on_return(bool on) override {
        restore_switching_bounds_on_return_ = on;
    }

    /// Selects the GENERIC driving path in compute_step.
    bool drives_classic_path() const override { return false; }

    /// Puts back the state the last accept registered (see the interface's
    /// contract): armed by an accept, disarmed by the next acceptance test,
    /// reset() or a phase switch.
    void retract_last_acceptance() override;

    /// A step the solver committed unasked (the tiny step) disarms the retraction.
    void notify_unchecked_step() override { disarm_retraction(); }

    /// The round-off relaxation of (20) here and of the filter's (18) (W&B 2006 §3.10).
    void set_roundoff_relaxation(bool on) override { roundoff_relaxation_ = on; }

    /// See AcceptanceStrategy::set_published_filter_augmentation (W&B 2006 A-7).
    void set_published_filter_augmentation(bool on) override {
        published_filter_augmentation_ = on;
    }

    /// Which augmentation rule set_published_filter_augmentation selected (unit tests).
    bool published_filter_augmentation() const { return published_filter_augmentation_; }

    /// Bound accessors (diagnostics + unit tests).
    double theta_min() const { return theta_min_; }
    double theta_max() const { return theta_max_; }

  protected:
    /// θ_min as the switching test reads it at @p current: the phase's value once the lazy
    /// initialization has run, else the value that initialization would set from @p current
    /// (the first current iterate of a phase IS θ₀). For a reader outside the template method
    /// (minimum_step_length), which may run before any trial reached it.
    double switching_theta_min(const ProgressMeasures &current) const {
        return theta_bounds_initialized_ ? theta_min_
                                         : kThetaMinFact * std::max(1.0, current.infeasibility);
    }

    /// The restoration entry's half of the θ_min/θ_max hand-over: keeps the original problem's
    /// pair aside and re-arms the derivation, so the phase derives its own from its first
    /// iterate. Called by a subclass's notify_switch_to_feasibility.
    void stash_switching_bounds() {
        stashed_theta_min_ = theta_min_;
        stashed_theta_max_ = theta_max_;
        stashed_theta_bounds_initialized_ = theta_bounds_initialized_;
        theta_bounds_initialized_ = false;
    }

    /// The return's half: puts the original problem's pair back when
    /// set_restore_switching_bounds_on_return(true) was called; otherwise the phase's pair stays
    /// in force (v0.2.0) until the next reset() re-derives it. Called by a subclass's
    /// notify_switch_to_optimality.
    void restore_switching_bounds() {
        if (!restore_switching_bounds_on_return_)
            return;
        theta_min_ = stashed_theta_min_;
        theta_max_ = stashed_theta_max_;
        theta_bounds_initialized_ = stashed_theta_bounds_initialized_;
    }

    /// Abstract base: only a concrete filter/funnel subclass may construct.
    explicit SwitchingAcceptance(double violation_limit_factor = kThetaMaxFact)
        : violation_limit_factor_(violation_limit_factor) {}

    /// True when a reset() is a barrier-parameter event inside a phase whose θ_min/θ_max stay
    /// fixed (set_fixed_switching_bounds; experimental `ipm.line_search_alpha_min`), and false
    /// at a phase begin (reset_phase()), at a restoration entry (stash_switching_bounds()) and
    /// off the key. Read by a subclass's reset_bounds()/initialize_bounds() for state whose
    /// lifetime is the phase's, like the switching bounds'.
    bool reset_keeps_phase_state() const {
        return fixed_switching_bounds_ && theta_bounds_initialized_;
    }

    /// Called once, lazily, at the first post-reset() acceptance test (i.e.
    /// phase start); lets the filter clear its list / the funnel set its
    /// initial width from theta_0.
    virtual void initialize_bounds(double theta_0) = 0;

    /// The reset() companion: undoes initialize_bounds() so the next
    /// acceptance test re-arms the lazy init.
    virtual void reset_bounds() = 0;

    /// MEMBERSHIP verdict, run for EVERY trial (order step 2).
    virtual bool is_trial_acceptable_to_strategy(const ProgressMeasures &current,
                                                 const ProgressMeasures &trial) = 0;

    /// H-TYPE sufficient-progress verdict, run only on the H-type path.
    virtual bool is_h_type_progress_acceptable(const ProgressMeasures &current,
                                               const ProgressMeasures &trial) = 0;

    /// Bookkeeping on any accept; h_type is false for an F-type accept (the acceptance branch).
    /// The A-7 verdict for the same accept is accepted_step_satisfies_switching_and_armijo().
    virtual void register_accepted_step(const ProgressMeasures &current,
                                        const ProgressMeasures &trial, bool h_type) = 0;

    /// W&B 2006 step A-7's verdict on the accept being registered (valid inside
    /// register_accepted_step): true when (19), without the θ_min gate, and (20) both hold at the
    /// accepted step, so the published rule leaves the filter unchanged. Always true for an
    /// F-type accept; for an H-type accept false unless set_published_filter_augmentation is on
    /// (then it is the published test), so off the key every H-type accept augments, as in
    /// v0.2.0.
    bool accepted_step_satisfies_switching_and_armijo() const {
        return accepted_step_satisfies_switching_and_armijo_;
    }

    /// @brief Bookkeeping on any rejection; default no-op. The second
    /// argument carries the SPECULATIVE T1 result evaluated in the membership-
    /// reject branch and is meaningful only when cause == kMembership; for
    /// kArmijo/kHTypeProgress it is trivially false (T1 failed by definition
    /// to reach those branches), and for kCeiling it is false and MUST be
    /// ignored (the reference implementation leaves its attribution flag
    /// untouched on a ceiling rejection).
    virtual void notify_trial_rejected(RejectionCause cause, bool trial_passed_progress_test) {
        (void)cause;
        (void)trial_passed_progress_test;
    }

    /// @brief The retraction pair. save_acceptance_state() runs immediately
    /// before every register_accepted_step() and copies whatever that call (and
    /// the base's own bookkeeping) may change; restore_acceptance_state() puts
    /// the copy back. Default no-ops: a subclass that registers nothing per
    /// accept retracts nothing.
    virtual void save_acceptance_state() {}
    virtual void restore_acceptance_state() {}

    /// Disarms a pending retraction; subclasses call it from their phase-switch
    /// hooks, after which the saved state no longer describes the live phase.
    void disarm_retraction() { retraction_armed_ = false; }

    /// Whether set_roundoff_relaxation(true) was called. Every relaxed comparison branches on it
    /// and keeps its plain form, token for token, when it is off.
    bool roundoff_relaxation() const { return roundoff_relaxation_; }
    /// Kiessling-Leyffer-Vanaret 2026 Eq. (10) in place of W&B 2006 Eq. (19) (the funnel under
    /// the experimental `ipm.line_search_alpha_min`): see compute_switching_holds.
    bool klv_switching_ = false;

    /// The relaxed comparison lhs <= rhs of W&B 2006 §3.10 (Ipopt's Compare_le(lhs, rhs, base)):
    /// lhs - rhs <= 10 eps_mach |base|.
    static bool roundoff_le(double lhs, double rhs, double base) {
        return lhs - rhs <= 10.0 * std::numeric_limits<double>::epsilon() * std::abs(base);
    }

  private:
    /// Eq. (19), factored out so the membership-reject branch can evaluate it
    /// speculatively without duplicating the arithmetic the template method
    /// also runs at step 3.
    /// @p theta_min_gate: the acceptance test's form (tested only when θ_k ≤ θ_min, W&B 2006
    /// A-5.4); false for A-7's (19), which has no gate. KLV's Eq. (10) has no gate either way.
    bool compute_switching_holds(const ProgressMeasures &current,
                                 const ProgressMeasures &predicted_reduction, double step_length,
                                 bool theta_min_gate = true) const;

    /// Eq. (20), factored out for the same reason (used at step 3 AND,
    /// speculatively, in the membership-reject branch's T1 evaluation).
    bool armijo_holds(const ProgressMeasures &current, const ProgressMeasures &trial,
                      const ProgressMeasures &predicted_reduction) const;

    /// set_roundoff_relaxation's flag (experimental key `ipm.line_search_alpha_min`).
    bool roundoff_relaxation_ = false;
    /// set_published_filter_augmentation's flag (experimental key `ipm.line_search_alpha_min`,
    /// unless `ipm.filter_augment_above_theta_min` is set).
    bool published_filter_augmentation_ = false;
    /// The A-7 verdict of the accept being registered (accepted_step_satisfies_switching_and_
    /// armijo); written immediately before every register_accepted_step call.
    bool accepted_step_satisfies_switching_and_armijo_ = false;
    /// Lazy-init flag of the subclass's own state (initialize_bounds); re-armed by reset().
    bool bounds_initialized_ = false;
    /// Lazy-init flag of θ_min/θ_max; re-armed by reset() unless fixed_switching_bounds_, by
    /// reset_phase(), and by a restoration entry (stash_switching_bounds()).
    bool theta_bounds_initialized_ = false;
    /// set_fixed_switching_bounds's flag (experimental key `ipm.line_search_alpha_min`).
    bool fixed_switching_bounds_ = false;
    /// set_restore_switching_bounds_on_return's flag.
    bool restore_switching_bounds_on_return_ = false;
    /// The original problem's θ_min/θ_max (and whether they had been derived) across a
    /// restoration phase.
    double stashed_theta_min_ = 0.0;
    double stashed_theta_max_ = 0.0;
    bool stashed_theta_bounds_initialized_ = false;
    /// True from an accept until the next acceptance test, reset() or switch.
    bool retraction_armed_ = false;
    double violation_limit_factor_;
    double theta_min_ = 0.0;
    double theta_max_ = 0.0;
};

} // namespace hven::detail
