// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <algorithm>
#include <memory>
#include <stdexcept>

#include <Eigen/Core>

#include <hven/detail/ipm/globalization/recovery_chain.h>
#include <hven/detail/ipm/kkt_vector.h>
#include <hven/ipm/ipm_enums.h>

namespace hven::detail {

/// Soft feasibility pre-stage constant: a soft step is accepted while its trial
/// primal-dual error is at most this fraction of the current one (Ipopt's
/// soft_resto_pderror_reduction_factor, shipped default 1 - 1e-4; the
/// factor-0 "disable" branch is not transcribed — the pre-stage ships
/// unconditionally for the nested mode with no knob).
inline constexpr double kSoftRestoPdErrorReductionFactor = 1.0 - 1e-4;

/// Maximum number of successive soft pre-stage iterations before escalating to
/// the full restoration switch (Ipopt max_soft_resto_iters, shipped default 10).
inline constexpr int kMaxSoftRestoIters = 10;

/// @brief The soft restoration step's one step length (Waechter & Biegler 2006 Sec. 3.3.2 R-2;
/// Ipopt TrySoftRestoStep: alpha = min(alpha_primal_max, alpha_dual_max) for the primal and the
/// dual variables alike), applied to every block of @p dxsl exactly once.
///
/// @p dxsl arrives scaled by BacktrackingLineSearch::max_primal_dual_step under @p rule, which
/// returned the two fraction-to-boundary limits @p alphap and @p alphad:
/// kEqualityMultipliersPrimal carries alphap on the primal, slack and equality-multiplier blocks
/// and alphad on the inequality-multiplier block, so each is rescaled to beta; kAllMinimum
/// already carries min(alphap, alphad) = beta on every block, so nothing is rescaled.
/// @return beta = min(alphap, alphad), the length the bound multipliers are committed at.
inline double apply_soft_step_length(KktVector &dxsl, IpmStepLengthRule rule, double alphap,
                                     double alphad) {
    const double beta = std::min(alphap, alphad);
    if (rule != IpmStepLengthRule::kEqualityMultipliersPrimal)
        return beta;
    if (beta < alphap && alphap > 0.0) {
        const double r = beta / alphap;
        dxsl.primals() *= r;
        if (dxsl.slacks().size() > 0)
            dxsl.slacks() *= r;
        if (dxsl.eq_lmults().size() > 0)
            dxsl.eq_lmults() *= r;
    }
    if (beta < alphad && alphad > 0.0 && dxsl.iq_lmults().size() > 0)
        dxsl.iq_lmults() *= beta / alphad;
    return beta;
}

/// @brief Outermost recovery link: converts a ladder-exhausted step rejection
/// into a feasibility-restoration mode switch — the last resort, tried only
/// when nothing else salvaged the step.
///
/// Behavior: delegate the whole rejection to the inner chain first. If the
/// inner chain RESOLVES it (kRetry / kSwitchToFeasibility / kGiveUp, or a
/// kAcceptAsIs whose resolved_depth was already stamped by a link that took
/// the relaxed step on purpose), the outcome passes through untouched. The
/// LOAD-BEARING discriminator is therefore the resolved_depth out-parameter,
/// not the Action alone: kAcceptAsIs is overloaded between "ladder exhausted,
/// nothing resolved it" (depth still the caller-seeded unresolved sentinel)
/// and "a link resolved this on purpose and its resolution happens to be
/// kAcceptAsIs" (depth already set). Only the unresolved case is intercepted;
/// if a real restoration episode is warranted — current point not already
/// near-feasible, entry not refused by advanced.max_restoration_entries
/// (RestorationStrategy::entry_permitted), restoration not already active —
/// returns kSwitchToFeasibility; otherwise the inner kAcceptAsIs passes
/// through unchanged.
///
/// This link performs NO mutation: it does not enter restoration, snapshot
/// primals, or touch the working set — the solver's kSwitchToFeasibility case
/// is the single place actual mode entry happens. The violation tested by
/// entry_permitted is the L1 norm of the current KKT constraint block, the
/// same measure the solver builds the restoration reference from.
///
/// Soft feasibility pre-stage (nested restoration only): before committing to
/// a full switch, a nested strategy first gets soft steps — the full
/// fraction-to-boundary step on the current direction, tested under a
/// primal-dual-error reduction rule (kSoftRestoPdErrorReductionFactor). A
/// successive-iteration counter lives here; past kMaxSoftRestoIters in a row
/// the link escalates to the real switch. Deviation note (vs Ipopt, which
/// tries soft restoration the moment its line search fails): here the soft
/// pre-stage runs only once the SOC/watchdog ladder is exhausted — soft steps
/// are attempted strictly later, the conservative composition with the extra
/// machinery. The proximal-switch mode has NO pre-stage: it switches directly,
/// byte-for-byte as before.
///
/// Order under the experimental `ipm.line_search_alpha_min` (nested only): Ipopt's
/// (BacktrackingLineSearch::FindAcceptableTrialPoint; W&B 2006 A-9, §3.3.2) -- an open watchdog
/// window cancels, then the soft pre-stage, and only past kMaxSoftRestoIters the entry test
/// (near-feasible guard, budget) and the switch. Off the key the entry test comes first, so the
/// pre-stage never runs at a near-feasible point. The solver checks the entry again when a soft
/// trial fails, and stops (acceptable, else kStalled) when it is refused.
///
/// Acceptance-notification timing callout: the single
/// notify_switch_to_feasibility stays at the FULL restoration entry in the
/// solver — issued exactly once per episode, never during the pre-stage. Soft
/// steps are ordinary optimality-phase steps; keeping the acceptance strategy
/// in the optimality phase across the pre-stage is what lets the pre-stage
/// exit be the ordinary acceptance recovering on its own. A soft step is tested
/// for primal-dual-error reduction only, not against the filter or the funnel
/// width; the line search that precedes each later soft step reads those.
///
/// When the filter is augmented (the funnel has no augmentation):
///  - `ipm.line_search_alpha_min` on (the default): with the pair of the point
///    where the pre-stage starts, at that start (prepare_restoration_start), as
///    Ipopt does. The full entry that follows adds nothing. After an accepted
///    soft step the filter therefore does not hold the entry point's pair. An
///    untested tiny step ends a pre-stage but does not re-arm the augmentation:
///    the next pre-stage then adds nothing.
///  - off: at the full entry only, with the entry point's pair (a deviation from
///    Ipopt). The line searches during the pre-stage read the filter without the
///    pair of its start, so they can accept a step that the augmented filter
///    would reject, never the reverse.
///
/// One pre-stage takes at most kMaxSoftRestoIters soft steps in a row. The
/// counter is cleared by a step the line search accepts (an untested tiny step
/// included) and by reset(). The number of pre-stages is not bounded here; the
/// iteration limit bounds it.
///
/// Ownership: holds only the inner chain plus this link's own soft-pre-stage
/// counter (cleared by reset()); reset()/notify_step_accepted() thread through
/// to the inner chain as well.
class FeasibilitySwitchRecovery : public RecoveryChain {
  public:
    explicit FeasibilitySwitchRecovery(std::unique_ptr<RecoveryChain> inner)
        : inner_(std::move(inner)) {
        if (!inner_)
            throw std::invalid_argument(
                "FeasibilitySwitchRecovery: inner recovery chain must not be null");
    }

    Action on_step_rejected(IpmIterate &Citer, const std::vector<IpmIterate> &iters,
                            SolverContext &ctx, AcceptanceStrategy &acceptance,
                            GlobalizationMechanism &mechanism, IpmLineSearchMode lsmode,
                            double obj_scale, double mu, double prim_obj, double barr_obj,
                            Eigen::VectorXd &XSL, Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2,
                            Eigen::VectorXd &RHS, Eigen::VectorXd &RHS2, double &alpha,
                            double &alphap, double &alphad, Index &soc_steps, int &resolved_depth,
                            Index &watchdog_activations) override;

    /// A genuinely accepted regular step means the ordinary optimality-phase
    /// acceptance test recovered, so any soft pre-stage in progress has ended:
    /// clear the counter, then thread through to the inner chain.
    void notify_step_accepted() override {
        soft_counter_ = 0;
        inner_->notify_step_accepted();
    }

    /// mu-event / phase-change reset also clears the soft pre-stage counter (a
    /// restoration entry or exit resets the pre-stage), then threads through.
    void reset() override {
        soft_counter_ = 0;
        inner_->reset();
    }

    bool cancel_watchdog(Eigen::VectorXd &XSL, SolverContext &ctx) override {
        return inner_->cancel_watchdog(XSL, ctx);
    }

    bool in_watchdog() const override { return inner_->in_watchdog(); }

    void note_slack_relaxation(const Eigen::VectorXd &relax) override {
        inner_->note_slack_relaxation(relax);
    }

  private:
    std::unique_ptr<RecoveryChain> inner_;

    /// Successive soft pre-stage iterations taken (nested restoration only).
    /// Incremented per soft step; past kMaxSoftRestoIters the link escalates.
    /// Cleared by notify_step_accepted()/reset(). A mid-pre-stage accept-as-is
    /// (entry refused by guard/budget) does NOT clear it — at worst the
    /// pre-stage escalates one episode early into the full restoration
    /// backstop, which is the safe direction.
    int soft_counter_ = 0;
};

} // namespace hven::detail
