// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstddef>
#include <utility>
#include <vector>

#include <hven/detail/ipm/globalization/progress_measures.h>
#include <hven/detail/ipm/globalization/switching_acceptance.h>

namespace hven::detail {

/// (18a) constraint-violation margin gamma_theta (WB Eq. (18a); Ipopt option
/// "gamma_theta" = 1e-5).
inline constexpr double kFilterGammaTheta = 1.0e-5;
/// (18b) barrier-objective margin gamma_phi (WB Eq. (18b); Ipopt option
/// "gamma_phi" = 1e-8).
inline constexpr double kFilterGammaPhi = 1.0e-8;

/// Eq. (23) safety factor γ_α on the minimum trial step (experimental
/// `ipm.line_search_alpha_min`); Ipopt alpha_min_frac default 0.05, W&B 2006 §2.3 Eq. (23), §2.5
/// γ_α = 0.05.
inline constexpr double kFilterAlphaMinFrac = 0.05;
/// Barrier-objective ceiling: reject a trial whose barrier objective grows by
/// more than this many orders of magnitude (log10-scaled comparison, not a
/// ratio — see the H-type verdict below); Ipopt option "obj_max_inc" = 5.0.
inline constexpr double kFilterObjMaxInc = 5.0;
/// Filter-reset heuristic: clear the filter after this many successive
/// filter-caused rejections (Ipopt option "filter_reset_trigger" = 5).
inline constexpr int kFilterResetTrigger = 5;
/// Filter-reset heuristic: cap on the number of clears per phase (Ipopt option
/// "max_filter_resets" = 5).
inline constexpr int kFilterMaxResets = 5;

/// @brief The (theta, phi)-pair set value type: a plain vector of margined
/// entries with per-coordinate dominance semantics (reference-filter shape;
/// no capacity scheme until profiling demands one). Entries store the
/// ALREADY-margined pair so acceptability is a plain dominance check.
class Filter {
  public:
    /// Acceptable w.r.t. every entry: an entry (phi_j, theta_j) blocks the
    /// trial only when phi > phi_j AND theta > theta_j (the negation of the
    /// per-coordinate <=).
    bool acceptable(double phi, double theta) const {
        for (const Entry &e : entries_) {
            if (phi > e.phi && theta > e.theta)
                return false;
        }
        return true;
    }

    /// Adds the margined pair for the CURRENT (reference) iterate's (phi,
    /// theta) and prunes every entry it dominates ((phi_j, theta_j) is
    /// dominated iff phi_add <= phi_j AND theta_add <= theta_j).
    void augment(double phi_current, double theta_current) {
        const double phi_add = phi_current - kFilterGammaPhi * theta_current;
        const double theta_add = (1.0 - kFilterGammaTheta) * theta_current;
        std::erase_if(entries_,
                      [&](const Entry &e) { return phi_add <= e.phi && theta_add <= e.theta; });
        entries_.push_back({phi_add, theta_add});
    }

    void clear() { entries_.clear(); }

    std::size_t size() const { return entries_.size(); }

    /// Diagnostics (unit tests): the i-th stored margined (phi, theta) pair.
    std::pair<double, double> entry(std::size_t i) const {
        return {entries_[i].phi, entries_[i].theta};
    }

  private:
    struct Entry {
        double phi;
        double theta;
    };
    std::vector<Entry> entries_;
};

/// @brief Concrete Wächter–Biegler (theta, phi)-pair FILTER strategy on the
/// shared switching skeleton. Where the funnel collapses acceptance history
/// into ONE scalar width, the filter keeps a SET of dominating pairs: a trial
/// is acceptable only if not dominated (within a margin) by any stored pair.
/// This class supplies ONLY the filter-specific H-type verdict and the
/// augmentation bookkeeping through the base's hooks; the theta_min/theta_max
/// ceiling, switching condition, and F-type Armijo test live in
/// SwitchingAcceptance. The solver builds it when
/// IpmOptions::advanced.acceptance_mode is IpmAcceptanceMode::kFilter: the
/// default since v0.2.0, and the mode ipm_preset("filter_l1") sets.
/// kClassicMerit (the pre-v0.2.0 default; the classic, soc_recovery_l1 and
/// soc_proximal presets set it) builds ClassicMeritAcceptance instead.
///
/// ProgressMeasures mapping (same convention as switching_acceptance.h):
/// current/trial .infeasibility = theta at z_k / z_k + alpha*d;
/// phi(pt) = pt.objective + pt.auxiliary = the barrier objective.
///
/// Verdicts:
///  - H-type progress (acceptable to current iterate), two parts:
///      (i) barrier-objective CEILING — reject when
///          log10(phi_trial - phi_ref) > kFilterObjMaxInc + basval, where
///          basval = log10(|phi_ref|) when |phi_ref| > 10 and 1.0 otherwise
///          (only evaluated when phi_trial > phi_ref): a LOG10-scaled growth
///          test, deliberately NOT a ratio.
///      (ii) two-condition margin (WB Eqs. (18a)/(18b)):
///          theta_trial <= (1-gamma_theta)*theta_ref  OR
///          phi_trial <= phi_ref - gamma_phi*theta_ref.
///          BOTH margins scale by theta_ref. With set_roundoff_relaxation on
///          (the default outside kClassicMerit) the two comparisons are relaxed
///          by 10 eps theta_ref and 10 eps |phi_ref| (W&B 2006 Sec. 3.10); the
///          entry added at augmentation is not, so a step that passes only
///          through one of the two slacks ends inside the entry it adds. Off:
///          plain <=.
///  - MEMBERSHIP (every trial, F-type included): acceptable w.r.t. EVERY stored
///    entry (per-coordinate <=); no margin is re-applied here — margins are
///    baked into stored pairs at augmentation time.
///
/// Augmentation (W&B 2006 step A-7, Eq. (22); Ipopt UpdateForNextIteration): after an
/// accepted step unless both the switching condition (19), read without the θ_min gate, and
/// the Armijo condition (20) hold at it. An F-type accept therefore never augments. Under the
/// experimental `ipm.line_search_alpha_min` (set_published_filter_augmentation) an H-type accept
/// at θ_k > θ_min whose (19) and (20) hold does not augment either; off the key (v0.2.0), and
/// under it with the experimental `ipm.filter_augment_above_theta_min`, every H-type accept
/// augments. The stored pair is the CURRENT iterate's, pushed IN from both
/// margins:
///     phi_add = phi_cur - gamma_phi*theta_cur ; theta_add = (1-gamma_theta)*theta_cur.
///
/// Reset heuristic (per-iteration granularity, reference-transcribed): the last
/// rejection's CAUSE is recorded via notify_trial_rejected (filter-caused only
/// when the membership test failed while the speculative T1 passed; unchanged
/// by a ceiling rejection); on each ACCEPT a filter-caused last rejection
/// advances the successive counter (clearing the filter at kFilterResetTrigger),
/// anything else zeroes it. Because the counter advances once per accept, a
/// line search backtracking through N filter-blocked trials counts ONE. The
/// clear count is capped at kFilterMaxResets per phase — this implementation
/// increments and HONORS the cap where the reference's shipped code leaves its
/// counter unincremented and the cap unenforced.
///
/// Feasibility-restoration hooks:
///  - Entry: augment the optimality filter with the ENTRY pair (not after a soft
///    pre-stage that augmented at its own start, see prepare_restoration_start),
///    STASH the whole optimality working state, reinitialize FRESH working state (empty filter,
///    zeroed counters), re-arm the lazy theta_0 init, set the flag.
///  - Exit test: theta_trial <= max(kKappaResto*theta_ref, injected tolerance
///    floor) AND acceptable to the PRESERVED optimality filter AND acceptable
///    w.r.t. the preserved entry pair (margined like the live test). Under
///    set_nested_return_test (the default restoration mode) without the first
///    condition, which the caller tests on the max-norm.
///  - Exit: restore the stash and, except under set_nested_return_test, augment
///    the restored filter with the EXIT pair;
///    clear the flag (the stash itself is left as a harmless leftover,
///    dropped by the next outside-phase reset()).
///  - mu-event invariant: while the flag is set, reset() clears WORKING state
///    only — the stashed optimality filter survives so a mid-restoration reset
///    cannot destroy what the exit test consults. Outside the phase, full clear
///    plus defensive stash drop. The injected tolerance is configuration, not
///    working state, and survives reset().
///
/// Cross-phase disclosure (why a stash at all): the proximal mode-switch
/// substitutes the PROXIMAL objective into the live objective measure during
/// feasibility, making an optimality-phase pair and a feasibility-phase pair
/// INCOMPARABLE — so the feasibility phase runs a fresh filter while the
/// optimality filter is preserved aside, consulted only by the exit test (the
/// reference implementation's own architecture, implemented inside one strategy
/// object rather than two instances).
///
/// Disclosed divergences (consequences stated):
///  - Exit-floor tolerance injection: no SolverContext is held, so the floor
///    tolerance is a member defaulting to Settings' econ_tol_ default and
///    injected from the live setting by the solver seam at every build; the
///    polymorphic interface is unchanged (concrete-class setter).
///  - Base theta_min/theta_max: the entry stashes the original problem's pair
///    and re-arms its derivation (the phase derives its own from its first
///    iterate, as Ipopt's restoration acceptor does); the exit restores the
///    filter directly, leaving the subclass init armed-as-initialized —
///    re-arming there would clear the just-restored filter — and puts the
///    original pair back under set_restore_switching_bounds_on_return (the
///    nested l1 phase; the proximal switch under the experimental
///    `ipm.line_search_alpha_min`). Without it (the proximal switch off the
///    key, v0.2.0) the phase's pair stays in force until the next reset(). The
///    nested phase starts at theta_0 = 0, so its ceiling is the factor itself
///    (1e4 by default), which could reject trials of the original problem.
///
/// Ownership: no SolverContext reference and no NLP evaluation — a pure
/// function of its ProgressMeasures arguments plus the filter/counter state.
class FilterAcceptance final : public SwitchingAcceptance {
  public:
    FilterAcceptance() = default;
    explicit FilterAcceptance(double violation_limit_factor)
        : SwitchingAcceptance(violation_limit_factor) {}

    /// Number of stored filter entries (diagnostics + unit tests). Zero before
    /// the first accepted H-type step and after any reset.
    std::size_t filter_size() const { return filter_.size(); }

    /// Diagnostics (unit tests): the i-th stored margined (phi, theta) pair.
    std::pair<double, double> filter_entry(std::size_t i) const { return filter_.entry(i); }

    /// Diagnostics (unit tests): reset-heuristic counters.
    int successive_filter_rejections() const { return successive_filter_rejections_; }
    int filter_resets() const { return n_filter_resets_; }

    /// Reports filter_size() into IpmPhaseReport::filter_size and the
    /// per-phase reset total into IpmPhaseReport::filter_resets.
    void append_diagnostics(IpmPhaseReport &report) const override;

    /// The minimum trial step (experimental `ipm.line_search_alpha_min`): Wächter & Biegler 2006
    /// Eq. (23) -- Ipopt FilterLSAcceptor::CalculateAlphaMin -- on the switching test's own slope
    /// and θ_min, γ_α = kFilterAlphaMinFrac, floored at kLineSearchAlphaMinFloor:
    ///   slope < 0, θ ≤ θ_min: γ_α·min{γ_θ, γ_φ θ/(−slope), δ θ^{s_θ}/(−slope)^{s_φ}}
    ///   slope < 0, θ > θ_min: γ_α·min{γ_θ, γ_φ θ/(−slope)}
    ///   otherwise:            γ_α·γ_θ.
    /// The slope is the model the switching and Armijo tests use (W&B 2005 §2.3: the rule must
    /// not end the ladder while the switching condition holds for a step ≥ the trial's, which
    /// holds only for the SAME model), per unit step along the unscaled Newton direction
    /// (∇φᵀd_k), and the value returned is an absolute step: the ladder compares it with its
    /// trial's a_max·rung, a_max the fraction-to-boundary step (Ipopt compares it with
    /// alpha_primal, on curr_gradBarrTDelta).
    double minimum_step_length(const ProgressMeasures &current, double slope) const override;

    /// Restoration-exit test: relative theta-reduction floor AND acceptable to
    /// the preserved (stashed) optimality filter AND acceptable w.r.t. the
    /// preserved entry pair.
    bool is_infeasibility_sufficiently_reduced(const ProgressMeasures &reference,
                                               const ProgressMeasures &trial) const override;

    /// Entry hook (see the restoration description above).
    /// @throws std::logic_error On a mis-wired transition (already in the
    ///   feasibility phase).
    void notify_switch_to_feasibility(const ProgressMeasures &current_progress) override;

    /// Soft feasibility pre-stage entry (experimental `ipm.line_search_alpha_min`): Ipopt's
    /// PrepareRestoPhaseStart -- augment the filter with @p current (W&B 2006 A-9, Eq. (22)) --
    /// once per pre-stage. The full entry that may follow then does not augment again (Ipopt:
    /// "if we are already in the soft restoration phase, this has been done earlier"). An
    /// ordinary accept or a reset() ends the pre-stage's claim on the augmentation.
    void prepare_restoration_start(const ProgressMeasures &current) override;

    /// Free-mode barrier hook (experimental `ipm.acceptance_reset_on_free_mu`): Ipopt's
    /// FilterLSAcceptor::Reset -- empties the working filter, whose margined (φ, θ) pairs carry
    /// φ_μ of an earlier μ, and the successive-rejection heuristic state that refers to it; ends
    /// a soft pre-stage's claim on its augmentation (the augmented entry is gone). Keeps the
    /// clear budget n_filter_resets_ (neither consumed nor replenished: Ipopt's Reset does not
    /// touch its counter either), θ_min/θ_max, and the restoration stash. Returns whether the
    /// filter held an entry.
    bool reset_barrier_history() override;

    /// Exit hook (see above).
    /// @throws std::logic_error On a mis-wired transition (not in the
    ///   feasibility phase).
    void notify_switch_to_optimality(const ProgressMeasures &current_progress) override;

    /// Injects the constraint-violation tolerance used as the exit floor.
    /// Concrete-class method (NOT on the polymorphic interface); the solver
    /// seam calls it with the live econ_tol_. Defaults to that field's own
    /// default until set.
    void set_restoration_constraint_tol(double tol) { restoration_constraint_tol_ = tol; }

    /// The nested l1 restoration's return test (`advanced.restoration_mode = l1_nested`): Ipopt
    /// RestoFilterConvergenceCheck::TestOrigProgress, which calls IsAcceptableToCurrentIterate with
    /// called_from_restoration = true -- the barrier-objective ceiling (obj_max_inc) is not
    /// applied to a restoration point (W&B 2006 Sec. 3.3.1 return conditions (i)/(ii) have no
    /// objective ceiling); and without this class's own kappa_resto floor, which the nested
    /// caller applies on the max-norm (Ipopt RestoConvergenceCheck's orig_inf_pr_max). Concrete-
    /// class method, set by the solver seam.
    void set_nested_return_test(bool on) { nested_return_test_ = on; }
    bool nested_return_test() const { return nested_return_test_; }

    /// Restoration diagnostics (unit tests).
    double restoration_constraint_tol() const { return restoration_constraint_tol_; }
    bool in_feasibility_phase() const { return in_feasibility_phase_; }
    std::size_t stashed_filter_size() const { return stashed_filter_.size(); }
    std::pair<double, double> stashed_filter_entry(std::size_t i) const {
        return stashed_filter_.entry(i);
    }

  protected:
    /// Starts the phase with an empty filter (no theta_max seed).
    void initialize_bounds(double theta_0) override;

    /// Empties the filter and zeroes the reset-heuristic state.
    void reset_bounds() override;

    /// Membership: acceptable to the current filter (every trial).
    bool is_trial_acceptable_to_strategy(const ProgressMeasures &current,
                                         const ProgressMeasures &trial) override;

    /// H-type sufficient progress: acceptable to the current iterate.
    bool is_h_type_progress_acceptable(const ProgressMeasures &current,
                                       const ProgressMeasures &trial) override;

    /// Augments per A-7 (see the class doc); runs the reset heuristic on any accept.
    void register_accepted_step(const ProgressMeasures &current, const ProgressMeasures &trial,
                                bool h_type) override;

    /// Records the last rejection's cause for the reset heuristic.
    /// trial_passed_progress_test is the base's speculative T1 result,
    /// meaningful only when cause == kMembership.
    void notify_trial_rejected(RejectionCause cause, bool trial_passed_progress_test) override;

    /// The retraction pair: the filter and the reset-heuristic fields
    /// register_accepted_step may move.
    void save_acceptance_state() override;
    void restore_acceptance_state() override;

  private:
    /// Acceptable-to-current-iterate: the barrier-objective ceiling (not when
    /// @p called_from_restoration, as in Ipopt) AND the two-condition margin test.
    bool is_acceptable_to_current(double phi_trial, double theta_trial, double phi_current,
                                  double theta_current, bool called_from_restoration = false) const;

    Filter filter_;

    /// Reset-heuristic state; all zeroed by reset_bounds() (n_filter_resets_ not at a mu event
    /// under set_fixed_switching_bounds: the clear budget is then the phase's).
    int successive_filter_rejections_ = 0;
    int n_filter_resets_ = 0;
    bool last_rejection_was_filter_ = false;

    /// The state before the last accept, for retract_last_acceptance().
    Filter retract_filter_;
    int retract_successive_filter_rejections_ = 0;
    int retract_n_filter_resets_ = 0;
    bool retract_last_rejection_was_filter_ = false;

    // Feasibility-restoration state: the PRESERVED optimality-phase working
    // state, stashed at entry and restored at exit; the exit test consults
    // stashed_filter_.
    Filter stashed_filter_;
    int stashed_successive_filter_rejections_ = 0;
    int stashed_n_filter_resets_ = 0;
    bool stashed_last_rejection_was_filter_ = false;

    /// Set by prepare_restoration_start (the pre-stage's augmentation is in filter_), cleared by
    /// the full entry that consumes it, an ordinary accept, or reset_bounds().
    bool restoration_start_prepared_ = false;

    /// Set at entry, cleared at exit; makes reset() phase-aware (a mid-phase
    /// mu-event must preserve the stash and this flag).
    bool in_feasibility_phase_ = false;

    /// Injected exit-floor tolerance; derived from Settings' own default (not a
    /// duplicated literal) so this member and econ_tol_ can never silently
    /// drift apart. The seam seeds it from the live setting every solve;
    /// standalone/unit-test construction bypassing that seam observes the
    /// default.
    double restoration_constraint_tol_ = IpmOptions{}.common.feasibility_tol;

    /// See set_nested_return_test().
    bool nested_return_test_ = false;
};

} // namespace hven::detail
