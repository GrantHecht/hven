// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// Definitions for ClassicMeritAcceptance: the classic_line_search dispatcher,
// the ls_lang / ls_l1 / ls_auglang merit variants, and their
// eval_trial_point_occ / compute_penalties / secondary_accept helpers. Each
// reads the solver state (settings, equal_cons, inequal_cons, nlp) through the
// SolverContext reference ctx_ rather than off a member of its own. Statement
// order and operand order in these bodies are load-bearing: the iteration
// counts they produce are bit-identical to IpmSolver's own under CBWR,
// and reordering either changes them. Of the four barrier/eval
// helpers, apply_reset_slacks/barrier_objective/barrier_gradient forward to
// the shared inline kernels in barrier_math.h (as do IpmSolver's own
// identically-named methods); eval_rhs has no shared counterpart and stays a
// real body, issuing the first-order right-hand-side request through the
// aggregate contract (see merit_acceptance.h's byte-identity design note).
//
// This file also hosts BacktrackingLineSearch (the step-length mechanism):
// max_step_to_boundary / max_primal_dual_step, reading through the
// SolverContext passed to each call. See
// backtracking_line_search.h's riskiest-seam design note.
//
// This file also hosts ClassicAdaptiveGovernor (the barrier-parameter update):
// the PROBE/LOQO barmode switch + common clamp/objective/gradient tail, plus
// the loqo_mu / mpc_mu oracles it consumes. Its barrier_*
// helpers forward to the shared inline kernels in barrier_math.h; complementarity
// stays a real, TOKEN-IDENTICAL copy of IpmSolver's own (including its
// ULP-load-bearing .sum() warning), since its avgcomp/mincomp feed mu and are not
// candidates for the shared header. See classic_adaptive_governor.h's
// PROBE-impurity design note.
//
// This file also hosts the second batch of live RecoveryChain links:
// ExtendedBacktrackRecovery, WatchdogRecovery, and the ChainedRecovery
// composition — see watchdog.h's file docstring for the full design.
//
// This file also hosts the feasibility-restoration strategies:
// ProximalSwitchRestoration (the proximal mode-switch) and NestedL1Restoration
// (the condensed elastic l1 phase) — see proximal_restoration.h and
// l1_restoration.h for the formulations and citations, and restoration.h for
// the wiring overview.

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

#include <hven/core/errors.h>
#include <hven/detail/barrier/barrier_math.h>
#include <hven/detail/core/finite_screen.h>
#include <hven/detail/core/inf_norm.h>
#include <hven/detail/ipm/aggregate_views.h>
#include <hven/detail/ipm/classic_adaptive_governor.h>
#include <hven/detail/ipm/eval_error_log.h>
#include <hven/detail/ipm/globalization/backtracking_line_search.h>
#include <hven/detail/ipm/globalization/feasibility_switch_recovery.h>
#include <hven/detail/ipm/globalization/filter_acceptance.h>
#include <hven/detail/ipm/globalization/funnel_acceptance.h>
#include <hven/detail/ipm/globalization/l1_restoration.h>
#include <hven/detail/ipm/globalization/merit_acceptance.h>
#include <hven/detail/ipm/globalization/modern_merit.h>
#include <hven/detail/ipm/globalization/proximal_restoration.h>
#include <hven/detail/ipm/globalization/soc.h>
#include <hven/detail/ipm/globalization/switching_acceptance.h>
#include <hven/detail/ipm/globalization/watchdog.h>
#include <hven/detail/ipm/monitored_governor.h>

using namespace hven::detail;

namespace hven {

void detail::throw_non_finite_trial(const char *quantity) {
    throw EvaluationError(std::string("non-finite ") + quantity + " at a trial point");
}

namespace {
// File-local helper shared by every wrapped trial-evaluation catch site below
// (ls_lang/ls_l1/ls_auglang/generic_line_search and the SOC sites): it
// null-guards on `log` so a SolverContext built without an EvalErrorLog (e.g. a
// bare unit-test context) stays a silent no-op.
//
// THE SITES CATCH EvaluationError AND NOTHING ELSE (M8 B5). The model's own
// "cannot evaluate here" signal, and the non-finite screen inside each trial
// evaluator below, which throws one, are rejected trials; every other exception
// is not this engine's to absorb and propagates out of the solve unchanged.
void note_eval_error(EvalErrorLog *log, const char *what) {
    if (log)
        log->record(what);
}

// THE TRIAL SCREEN (M8 B5): the objective and constraint values a trial
// evaluation produced, O(m). A NaN or an infinity is a failed trial, exactly as
// a thrown EvaluationError is, so the screen throws one and the trial takes the
// catch site's rejection path. Without it a -Inf merit passes every acceptance
// comparison and a NaN one is rejected only because the comparisons are false.
template <class EqBlock, class IqBlock>
void screen_trial_values(double objective, const EqBlock &eq, const IqBlock &iq) {
    if (detail::is_finite(objective) && detail::all_finite(eq) && detail::all_finite(iq))
        [[likely]] {
        return;
    }
    detail::throw_non_finite_trial(!detail::is_finite(objective) ? "objective value"
                                                                 : "constraint value");
}
} // namespace

// Generic interface — is_iterate_acceptable is unused on the classic merit
// path (see header). It throws rather than return a fabricated answer;
// the shipped FilterAcceptance/FunnelAcceptance/ModernMeritAcceptance
// strategies are the ones that give it a real body, since they are the ones
// that actually drive it. is_infeasibility_sufficiently_reduced below is a
// separate case: it has a real body right here, because it IS driven on the
// classic path (see alg_impl, ipm_solver.cpp).
bool ClassicMeritAcceptance::is_iterate_acceptable(const ProgressMeasures &current,
                                                   const ProgressMeasures &trial,
                                                   const ProgressMeasures &predicted_reduction,
                                                   double objective_multiplier,
                                                   double step_length) {
    (void)current;
    (void)trial;
    (void)predicted_reduction;
    (void)objective_multiplier;
    (void)step_length;
    throw std::logic_error("ClassicMeritAcceptance::is_iterate_acceptable is unused on the classic "
                           "merit path (acceptance is fused inside classic_line_search); it is "
                           "driven only by the shipped filter/funnel/modern-merit (WMNO) "
                           "acceptance strategies, which give it a real body");
}

bool ClassicMeritAcceptance::is_infeasibility_sufficiently_reduced(
    const ProgressMeasures &reference, const ProgressMeasures &trial) const {
    // Ipopt IpRestoConvCheck::CheckConvergence (coin-or/Ipopt 72a29c9):
    //   orig_inf_pr_max = Max(kappa_resto_ * orig_curr_inf_pr,
    //                         Min(orig_ip_data->tol(), orig_constr_viol_tol_));
    //   ... exit when orig_trial_inf_pr <= orig_inf_pr_max.
    // orig_curr_inf_pr is the infeasibility at the frozen entry point =
    // reference.infeasibility; orig_trial_inf_pr = trial.infeasibility.
    //
    // Ipopt floors the relative target with Min(tol, constr_viol_tol) — its
    // separate optimality and constraint-violation tolerances. This engine
    // carries a single constraint-violation tolerance (opts_.econ_tol, the same field
    // RestorationStrategy::entry_permitted reads via near_feasible()), so the floor here is
    // that one tolerance — a disclosed single-tolerance adaptation of Ipopt's
    // two-tolerance minimum. Classic merit has no Uno counterpart; the Ipopt
    // relative-reduction shape is the reference.
    const double floor =
        std::max(kKappaResto * reference.infeasibility, ctx_.opts_.common.feasibility_tol);
    return trial.infeasibility <= floor;
}

// Barrier/eval helpers. apply_reset_slacks/barrier_objective/barrier_gradient
// are one-line forwarders into the shared kernels in barrier_math.h; eval_rhs
// has no shared counterpart and stays a real body, issuing the first-order
// right-hand-side request through the aggregate contract (see
// merit_acceptance.h's byte-identity design note).

void ClassicMeritAcceptance::eval_rhs(double obj_scale,
                                      const Eigen::Ref<const Eigen::VectorXd> &XSL, double &val,
                                      Eigen::Ref<Eigen::VectorXd> GX,
                                      Eigen::Ref<Eigen::VectorXd> AGXS_FX) {
    // The full first-order right-hand side. No KKT-bearing output, so no
    // consumer coefficient scatter belongs beside it: the whole of what the
    // legacy entry did is inside this call.
    const CandidatePoint point{detail::declaration_primals(*ctx_.nlp_,
                                                           ctx_.declaration_primals_scratch_,
                                                           XSL.head(ctx_.primal_vars_)),
                               XSL.segment(ctx_.primal_vars_ + ctx_.slack_vars_, ctx_.equal_cons_),
                               XSL.tail(ctx_.inequal_cons_), obj_scale};
    ctx_.nlp_->assemble(point, kRequestFirstOrderRhs, KktScatterView{},
                        detail::compound_rhs_scatter_view(*ctx_.nlp_, val, GX, AGXS_FX,
                                                          ctx_.primal_vars_, ctx_.slack_vars_,
                                                          ctx_.equal_cons_, ctx_.inequal_cons_));
    // The screen (M8 B5): this request carries the first-order blocks too, so
    // the whole right-hand side is read -- the objective gradient and J'lambda
    // beside the constraint values. Both outputs name the same vector at the one
    // caller (ls_lang); both are read so the screen does not depend on that.
    if (!detail::is_finite(val) || !detail::all_finite(GX) || !detail::all_finite(AGXS_FX))
        [[unlikely]] {
        detail::throw_non_finite_trial(!detail::is_finite(val)
                                           ? "objective value"
                                           : "objective gradient, constraint value or Jacobian "
                                             "entry");
    }
}

void ClassicMeritAcceptance::apply_reset_slacks(Eigen::Ref<Eigen::VectorXd> S,
                                                Eigen::Ref<Eigen::VectorXd> FXI,
                                                const double *offset) const {
    detail::complete_slack_residuals(S, FXI, ctx_.slack_vars_,
                                     ctx_.opts_.advanced.negative_slack_reset,
                                     ctx_.slack_reset_rule_, offset, ctx_.slack_relaxation_);
}

const double *ClassicMeritAcceptance::grow_only_offset(double elastic_alpha) {
    if (ctx_.slack_reset_rule_ != SlackResetRule::kGrowOnly || !ctx_.restoration_ ||
        !ctx_.restoration_->is_active() || !ctx_.restoration_->is_nested())
        return nullptr;
    resto_eq_shift_scratch_.resize(ctx_.equal_cons_);
    resto_iq_shift_scratch_.resize(ctx_.inequal_cons_);
    ctx_.restoration_->trial_residual_shift(elastic_alpha, resto_eq_shift_scratch_,
                                            resto_iq_shift_scratch_);
    return resto_iq_shift_scratch_.data();
}

double ClassicMeritAcceptance::barrier_objective(Eigen::Ref<Eigen::VectorXd> S, double mu) const {
    return detail::barrier_objective(S, mu, ctx_.inequal_cons_);
}

void ClassicMeritAcceptance::barrier_gradient(Eigen::Ref<Eigen::VectorXd> S,
                                              Eigen::Ref<Eigen::VectorXd> LI, double mu,
                                              Eigen::Ref<Eigen::VectorXd> AGS) const {
    detail::barrier_gradient(S, LI, mu, AGS);
}

// Line search — shared helpers

void ClassicMeritAcceptance::eval_trial_point_occ(double obj_scale, double mu, double alpha,
                                                  KktVector &xsl, KktVector &dxsl, KktVector &xsl2,
                                                  KktVector &rhs2, double &ptest, double &btest) {
    xsl2.data() = xsl.data() + alpha * dxsl.data();
    rhs2.data().setZero();
    ctx_.nlp_->assemble(
        CandidatePoint{detail::declaration_primals(*ctx_.nlp_, ctx_.declaration_primals_scratch_,
                                                   xsl2.primals()),
                       detail::no_multipliers(), detail::no_multipliers(), obj_scale},
        kRequestObjectiveAndConstraints, KktScatterView{},
        detail::residual_rhs_scatter_view(*ctx_.nlp_, ptest, rhs2.eq_cons().data(),
                                          rhs2.iq_cons().data(), ctx_.equal_cons_,
                                          ctx_.inequal_cons_));
    screen_trial_values(ptest, rhs2.eq_cons(), rhs2.iq_cons());
    // Feasibility-restoration trial seam (dead on the default path:
    // ctx_.restoration_ is null). Shared by the L1 and AUGLANG variants. While
    // active, obj_scale is 0 (user objective contributes exactly 0.0) and the
    // restoration objective at the trial primals is added — matching the uniform
    // objective substitution the eval seam applies to prim_obj. The nested mode
    // additionally uses the live-μ, step-fraction-α elastic trial objective and
    // shifts the constraint residuals by the elastic slacks so the merit measures
    // the restoration subproblem's infeasibility θ_elastic = ‖c + n − p‖.
    // The elastic pairs move at the primal block's fraction-to-boundary factor
    // (NestedLineSearchState), as the commit moves them.
    const double elastic_alpha =
        ctx_.nested_ls_ != nullptr ? alpha * ctx_.nested_ls_->primal_fraction : alpha;
    if (ctx_.restoration_ && ctx_.restoration_->is_active()) {
        if (ctx_.restoration_->is_nested())
            ptest += ctx_.restoration_->trial_objective(mu, elastic_alpha, xsl2.primals());
        else
            ptest += ctx_.restoration_->proximal_objective(xsl2.primals());
    }
    // Trial paths keep the reset-completed inequality residual even while a
    // nested restoration is active (the main evaluation seam uses the direct,
    // unreset g+s there). The asymmetry is intentional: the trial merit only
    // ranks step candidates, while the exit/convergence decisions read the
    // main-seam measure, and the reset completion is conservative for
    // strictly-feasible rows.
    this->apply_reset_slacks(xsl2.slacks(), rhs2.iq_cons(), this->grow_only_offset(elastic_alpha));
    btest = this->barrier_objective(xsl2.slacks(), mu);
    // Variable-bound barrier at the TRIAL primals. The current-point barr_obj
    // this is compared against carries the matching term (added once in
    // alg_impl), so both sides of the merit test are in the same units. Null off
    // the bound path, where btest is unchanged.
    if (ctx_.bounds_)
        btest += detail::bound_barrier_objective(xsl2.primals(), *ctx_.bounds_, mu);
    if (ctx_.restoration_ && ctx_.restoration_->is_active() && ctx_.restoration_->is_nested()) {
        // The restoration subproblem's barrier carries the elastic pairs' log terms.
        btest += ctx_.restoration_->elastic_barrier(mu, elastic_alpha);
        resto_eq_shift_scratch_.resize(ctx_.equal_cons_);
        resto_iq_shift_scratch_.resize(ctx_.inequal_cons_);
        ctx_.restoration_->trial_residual_shift(elastic_alpha, resto_eq_shift_scratch_,
                                                resto_iq_shift_scratch_);
        rhs2.eq_cons() += resto_eq_shift_scratch_;
        rhs2.iq_cons() += resto_iq_shift_scratch_;
    }
}

auto ClassicMeritAcceptance::compute_penalties(KktVector &xsl, KktVector &rhs) const
    -> PenaltyTerms {
    return {xsl.lmults().cwiseAbs().dot(rhs.all_cons().cwiseAbs()), rhs.all_cons().squaredNorm(),
            rhs.all_cons().template lpNorm<Eigen::Infinity>()};
}

bool ClassicMeritAcceptance::secondary_accept(double ptest, double prim_obj,
                                              const PenaltyTerms &test,
                                              const PenaltyTerms &init) const {
    return ptest < prim_obj && (test.l2_ < init.l2_ || test.linf_ < init.linf_);
}

// Line search — variant implementations

double ClassicMeritAcceptance::ls_lang(double obj_scale, double mu, double prim_obj,
                                       double barr_obj, KktVector &xsl, KktVector &dxsl,
                                       KktVector &xsl2, KktVector &rhs, KktVector &rhs2,
                                       IpmIterate &citer) {
    double alpha = 1.0;
    double LangInit = prim_obj + barr_obj + xsl.lmults().dot(rhs.all_cons());

    for (int j = 0; j < ctx_.opts_.advanced.max_line_search_backtracks; j++) {
        double ptest = 0;
        double btest = 0;
        xsl2.data() = xsl.data() + alpha * dxsl.data();
        rhs2.data().setZero();
        bool evaluable = true;
        try {
            this->eval_rhs(obj_scale, xsl2.data(), ptest, rhs2.data(), rhs2.data());
        } catch (const EvaluationError &e) {
            note_eval_error(ctx_.eval_errors_, e.what());
            evaluable = false;
        }
        if (!evaluable) {
            // Un-evaluable trial: treat exactly like a merit rejection (the merit
            // value is unknowable), and continue down the alpha ladder. The
            // infeasibility signal is deliberately left at its sentinel — there
            // is no evaluated trial to measure it on, and the sentinel suppresses
            // the second-order correction trigger for this rejection. merit_val_
            // is likewise not written on a throwing rung, so it retains the
            // previous evaluable rung's value (or the IpmIterate default when
            // the first rung throws).
            citer.ls_iters = j + 1;
            alpha = alpha / ctx_.opts_.advanced.backtrack_divisor;
            citer.first_rejection_iter =
                citer.first_rejection_iter < 0 ? j : citer.first_rejection_iter;
            continue;
        }
        // Feasibility-restoration trial seam (dead on the default path:
        // ctx_.restoration_ is null). While active, obj_scale is 0 (the user
        // objective contributes exactly 0.0 to ptest via lsobjscale) and the
        // restoration objective at the trial primals is added instead — matching
        // the uniform objective substitution the eval seam applies to prim_obj.
        // The nested mode uses the live-μ, α-fraction elastic trial objective and
        // shifts the residuals by the elastic slacks (see eval_trial_point_occ).
        const double elastic_alpha =
            ctx_.nested_ls_ != nullptr ? alpha * ctx_.nested_ls_->primal_fraction : alpha;
        if (ctx_.restoration_ && ctx_.restoration_->is_active()) {
            if (ctx_.restoration_->is_nested())
                ptest += ctx_.restoration_->trial_objective(mu, elastic_alpha, xsl2.primals());
            else
                ptest += ctx_.restoration_->proximal_objective(xsl2.primals());
        }
        this->apply_reset_slacks(xsl2.slacks(), rhs2.iq_cons(),
                                 this->grow_only_offset(elastic_alpha));
        btest = this->barrier_objective(xsl2.slacks(), mu);
        // Variable-bound barrier at the TRIAL primals — see eval_trial_point_occ.
        if (ctx_.bounds_)
            btest += detail::bound_barrier_objective(xsl2.primals(), *ctx_.bounds_, mu);
        this->barrier_gradient(xsl2.slacks(), xsl2.iq_lmults(), mu, rhs2.dual_grad());
        if (ctx_.restoration_ && ctx_.restoration_->is_active() && ctx_.restoration_->is_nested()) {
            btest += ctx_.restoration_->elastic_barrier(mu, elastic_alpha);
            resto_eq_shift_scratch_.resize(ctx_.equal_cons_);
            resto_iq_shift_scratch_.resize(ctx_.inequal_cons_);
            ctx_.restoration_->trial_residual_shift(elastic_alpha, resto_eq_shift_scratch_,
                                                    resto_iq_shift_scratch_);
            rhs2.eq_cons() += resto_eq_shift_scratch_;
            rhs2.iq_cons() += resto_iq_shift_scratch_;
        }
        double LangTest = ptest + btest + xsl2.lmults().dot(rhs2.all_cons());
        if (LangTest < LangInit) {
            citer.ls_iters = j;
            citer.accepted = true;
            break;
        } else {
            citer.ls_iters = j + 1;
            alpha = alpha / ctx_.opts_.advanced.backtrack_divisor;
            // Signal-only: record the first rejection's backtracking index.
            // The self-referential select keeps the first value (the LANG
            // variant computes no infeasibility scalar, so theta is left at its
            // default). Writes touch only the diagnostic signal fields; no
            // classic line-search state is read or modified here.
            citer.first_rejection_iter =
                citer.first_rejection_iter < 0 ? j : citer.first_rejection_iter;
        }
    }
    return alpha;
}

double ClassicMeritAcceptance::ls_l1(double obj_scale, double mu, double prim_obj, double barr_obj,
                                     KktVector &xsl, KktVector &dxsl, KktVector &xsl2,
                                     KktVector &rhs, KktVector &rhs2, IpmIterate &citer) {
    double alpha = 1.0;
    double vv = rhs.prim_dual_grad().dot(dxsl.primals_slacks());
    double cv = dxsl.lmults().dot(rhs.all_cons());

    PenaltyTerms init = compute_penalties(xsl, rhs);

    // Branch-first: avoid computing a transient inf/nan when init.l2_ == 0.0
    // (the division result is immediately discarded by the guard below anyway;
    // final sc is bit-identical to the previous compute-then-overwrite order).
    double sc = (init.l2_ == 0.0) ? 1.0 : .1 + std::abs(vv - cv) / init.l2_;

    double LangInit = prim_obj + barr_obj + init.l1_ + init.l2_ * sc;

    for (int j = 0; j < ctx_.opts_.advanced.max_line_search_backtracks; j++) {
        double ptest = 0;
        double btest = 0;
        bool evaluable = true;
        try {
            eval_trial_point_occ(obj_scale, mu, alpha, xsl, dxsl, xsl2, rhs2, ptest, btest);
        } catch (const EvaluationError &e) {
            note_eval_error(ctx_.eval_errors_, e.what());
            evaluable = false;
        }
        if (!evaluable) {
            // Un-evaluable trial — see ls_lang's rationale.
            citer.ls_iters = j + 1;
            alpha = alpha / ctx_.opts_.advanced.backtrack_divisor;
            citer.first_rejection_iter =
                citer.first_rejection_iter < 0 ? j : citer.first_rejection_iter;
            continue;
        }

        double LangTest = ptest + btest;
        PenaltyTerms test = compute_penalties(xsl, rhs2);
        LangTest += test.l1_ + test.l2_ * sc;

        citer.merit_val = LangTest;
        if (LangTest < LangInit || secondary_accept(ptest, prim_obj, test, init)) {
            citer.ls_iters = j;
            citer.accepted = true;
            break;
        } else {
            citer.ls_iters = j + 1;
            alpha = alpha / ctx_.opts_.advanced.backtrack_divisor;
            // Signal-only: record the first rejection's index and the trial's
            // already-computed L2 infeasibility (test.l2_). The self-referential
            // selects keep the first values. Writes touch only the diagnostic
            // signal fields; no classic line-search state is read or modified.
            citer.theta_at_first_rejection =
                citer.first_rejection_iter < 0 ? test.l2_ : citer.theta_at_first_rejection;
            citer.first_rejection_iter =
                citer.first_rejection_iter < 0 ? j : citer.first_rejection_iter;
        }
    }
    return alpha;
}

// ls_auglang's tolerance-filtered L1 penalty only accumulates a row's
// contribution once its residual exceeds this multiple of the row's own
// convergence tolerance (econ_tol_/icon_tol_) -- a coarser filter than the
// tolerance itself, so residuals within one order of magnitude of converged
// are excluded from the L1 penalty term.
constexpr double kLsAuglangTolFilterMultiplier = 10.0;

double ClassicMeritAcceptance::ls_auglang(double obj_scale, double mu, double prim_obj,
                                          double barr_obj, KktVector &xsl, KktVector &dxsl,
                                          KktVector &xsl2, KktVector &rhs, KktVector &rhs2,
                                          IpmIterate &citer) {
    double alpha = 1.0;
    double vv = rhs.prim_dual_grad().dot(dxsl.primals_slacks());
    double cv = dxsl.lmults().dot(rhs.all_cons());

    PenaltyTerms init = compute_penalties(xsl, rhs);

    // Branch-first: avoid computing a transient inf/nan when init.l2_ == 0.0
    // (the division result is immediately discarded by the guard below anyway;
    // final sc is bit-identical to the previous compute-then-overwrite order).
    double sc = (init.l2_ == 0.0) ? 1.0 : .01 + std::abs(vv - cv) / init.l2_;

    double LangInit = prim_obj + barr_obj + init.l1_ + init.l2_ * sc;

    for (int j = 0; j < ctx_.opts_.advanced.max_line_search_backtracks; j++) {
        double ptest = 0;
        double btest = 0;
        bool evaluable = true;
        try {
            eval_trial_point_occ(obj_scale, mu, alpha, xsl, dxsl, xsl2, rhs2, ptest, btest);
        } catch (const EvaluationError &e) {
            note_eval_error(ctx_.eval_errors_, e.what());
            evaluable = false;
        }
        if (!evaluable) {
            // Un-evaluable trial — see ls_lang's rationale.
            citer.ls_iters = j + 1;
            alpha = alpha / ctx_.opts_.advanced.backtrack_divisor;
            citer.first_rejection_iter =
                citer.first_rejection_iter < 0 ? j : citer.first_rejection_iter;
            continue;
        }

        double LangTest = ptest + btest;

        // Tolerance-filtered L1 penalty
        double TestL1Pen = 0;
        for (int i = 0; i < ctx_.equal_cons_; i++) {
            double eqerr = std::abs(rhs2.eq_cons()[i]);
            double eqmul = std::abs(xsl.eq_lmults()[i]);
            if (eqerr > ctx_.opts_.common.feasibility_tol * kLsAuglangTolFilterMultiplier) {
                TestL1Pen += eqerr * eqmul;
            }
        }
        for (int i = 0; i < ctx_.inequal_cons_; i++) {
            double iqerr = std::abs(rhs2.iq_cons()[i]);
            double iqmul = std::abs(xsl.iq_lmults()[i]);
            if (iqerr > ctx_.opts_.common.feasibility_tol * kLsAuglangTolFilterMultiplier) {
                TestL1Pen += iqerr * iqmul;
            }
        }

        double TestL2Pen = rhs2.all_cons().squaredNorm();
        double TestLinfPenalty = rhs2.all_cons().template lpNorm<Eigen::Infinity>();

        // Zero L2 when within tolerance threshold
        const double zero_l2_threshold = ctx_.opts_.common.feasibility_tol *
                                             ctx_.opts_.common.feasibility_tol * ctx_.equal_cons_ +
                                         ctx_.opts_.common.feasibility_tol *
                                             ctx_.opts_.common.feasibility_tol * ctx_.inequal_cons_;
        if (TestL2Pen < zero_l2_threshold) {
            TestL2Pen = 0;
        }

        LangTest += TestL1Pen + TestL2Pen * sc;

        PenaltyTerms test{TestL1Pen, TestL2Pen, TestLinfPenalty};
        citer.merit_val = LangTest;
        if (LangTest < LangInit || secondary_accept(ptest, prim_obj, test, init)) {
            citer.ls_iters = j;
            citer.accepted = true;
            break;
        } else {
            citer.ls_iters = j + 1;
            alpha = alpha / ctx_.opts_.advanced.backtrack_divisor;
            // Signal-only: record the first rejection's index and the trial's
            // already-computed L2 penalty (TestL2Pen). The self-referential
            // selects keep the first values. Writes touch only the diagnostic
            // signal fields; no classic line-search state is read or modified.
            citer.theta_at_first_rejection =
                citer.first_rejection_iter < 0 ? TestL2Pen : citer.theta_at_first_rejection;
            citer.first_rejection_iter =
                citer.first_rejection_iter < 0 ? j : citer.first_rejection_iter;
        }
    }
    return alpha;
}

// Line search — dispatcher (verbatim today's IpmSolver::ls_impl)

double ClassicMeritAcceptance::classic_line_search(IpmLineSearchMode lsmode, double obj_scale,
                                                   double mu, double prim_obj, double barr_obj,
                                                   Eigen::VectorXd &XSL, Eigen::VectorXd &DXSL,
                                                   Eigen::VectorXd &XSL2, Eigen::VectorXd &RHS,
                                                   Eigen::VectorXd &RHS2, IpmIterate &Citer,
                                                   const std::vector<IpmIterate> &iters) {
    // Line search exhaustion (all max_ls_iters_ attempts fail the merit test) is
    // signaled by Citer.ls_iters_ == max_ls_iters_ in the iteration table.
    // On success, ls_iters_ records the 0-based index of the accepted step (j).
    // On failure, ls_iters_ is set to j+1 (attempts exhausted so far), reaching
    // max_ls_iters_ when all attempts are exhausted. This convention is shared by
    // ls_lang, ls_l1, and ls_auglang.
    // The best alpha found is still returned; alg_impl's convergence check determines
    // whether the overall iteration should continue or terminate.

    KktVector v_xsl = kkt_view(XSL);
    KktVector v_dxsl = kkt_view(DXSL);
    KktVector v_xsl2 = kkt_view(XSL2);
    // Inside an active nested restoration phase RHS's constraint block is the condensed r~; the
    // merits' current constraint residual is the trial measure c + n - p at alpha = 0
    // (NestedLineSearchState), on a copy, RHS itself untouched.
    const bool nested_phase = ctx_.nested_ls_ != nullptr && ctx_.restoration_ &&
                              ctx_.restoration_->is_active() && ctx_.restoration_->is_nested();
    if (nested_phase) {
        nested_rhs_scratch_ = RHS;
        nested_rhs_scratch_.tail(ctx_.equal_cons_ + ctx_.inequal_cons_) =
            ctx_.nested_ls_->current_cons;
    }
    KktVector v_rhs = kkt_view(nested_phase ? nested_rhs_scratch_ : RHS);
    KktVector v_rhs2 = kkt_view(RHS2);

    switch (lsmode) {
    case IpmLineSearchMode::kLagrangian:
        return ls_lang(obj_scale, mu, prim_obj, barr_obj, v_xsl, v_dxsl, v_xsl2, v_rhs, v_rhs2,
                       Citer);
    case IpmLineSearchMode::kL1:
        return ls_l1(obj_scale, mu, prim_obj, barr_obj, v_xsl, v_dxsl, v_xsl2, v_rhs, v_rhs2,
                     Citer);
    case IpmLineSearchMode::kAugmentedLagrangian:
        return ls_auglang(obj_scale, mu, prim_obj, barr_obj, v_xsl, v_dxsl, v_xsl2, v_rhs, v_rhs2,
                          Citer);
    case IpmLineSearchMode::kNone:
        // Unreachable through the mechanism: run_acceptance_backtrack takes the
        // NOLS early-out before dispatching here. Kept as an explicit case so a
        // direct call still gets the NOLS convention rather than the default throw.
        Citer.ls_iters = 0;
        Citer.accepted = true;
        return 1.0;
    default:
        throw std::invalid_argument("Unknown LineSearchMode");
    }
}

// ModernMeritAcceptance — the modernized merit family (WMNO / flexible penalty
// rules), driven through the GENERIC AcceptanceStrategy path. See
// detail/ipm/globalization/modern_merit.h for the full paper-derived formulation and the
// ProgressMeasures mapping; the code below is a direct transcription of the
// (accept-π), (threshold), and penalty-update equations documented there.

void ModernMeritAcceptance::reset() {
    // Working penalty state + working smallest-known tracker back to their
    // fresh-construction values (Uno MeritFunction: smallest_known_infeasibility
    // is +∞-initialized).
    nu_ = kWmnoInitPenalty;
    pi_l_ = kFlexInitPiL;
    pi_u_ = kFlexInitPiU;
    smallest_known_infeasibility_ = std::numeric_limits<double>::infinity();
    retraction_armed_ = false;
    // Phase-aware, mirroring the filter/funnel: inside the feasibility phase
    // this is a μ-event reset — the stashed optimality-phase state (which the
    // exit test reduces against) and the in-feasibility flag SURVIVE, so a
    // μ-event mid-restoration cannot destroy the frozen tracker. Outside the
    // phase this is the full per-phase clear, which also drops any leftover
    // stash defensively. See the state-isolation section in modern_merit.h.
    if (!in_feasibility_phase_) {
        stashed_nu_ = kWmnoInitPenalty;
        stashed_pi_l_ = kFlexInitPiL;
        stashed_pi_u_ = kFlexInitPiU;
        stashed_smallest_known_infeasibility_ = std::numeric_limits<double>::infinity();
    }
}

bool ModernMeritAcceptance::is_infeasibility_sufficiently_reduced(
    const ProgressMeasures &reference, const ProgressMeasures &trial) const {
    // Uno MeritFunction::is_infeasibility_sufficiently_reduced (cvanaret/Uno
    // 7481abe, MeritFunction.cpp):
    //   return trial_progress.infeasibility <=
    //          sufficient_infeasibility_decrease_ratio * smallest_known_infeasibility;
    // Uno's signature also takes the reference progress but its body never reads
    // it — the smallest-known tracker is the reference this rule reduces
    // against, not the entry point. Mirror that: `reference` is ignored.
    //
    // While in the feasibility phase, reduce against the STASHED (frozen
    // optimality-phase) tracker — Uno freezes it structurally by running a
    // separate optimality instance; here the stash is that frozen copy. Reading
    // the live tracker would be self-defeating: the accept branch of
    // is_iterate_acceptable has just lowered it to include the tested point's
    // own θ, making θ ≤ ratio·live unsatisfiable for θ > 0. Outside the phase
    // the live tracker is read (well-defined; the seam only tests for exit
    // during the phase). The +∞ edge — restoration entered before any
    // optimality-phase accept leaves the stash at +∞, so ratio·(+∞) passes at
    // the first check — is the reference solver's own behavior, retained.
    (void)reference;
    const double tracker = in_feasibility_phase_ ? stashed_smallest_known_infeasibility_
                                                 : smallest_known_infeasibility_;
    return trial.infeasibility <= kSufficientInfeasibilityDecreaseRatio * tracker;
}

void ModernMeritAcceptance::notify_switch_to_feasibility(const ProgressMeasures &current_progress) {
    // A second entry without an intervening exit would stash the FEASIBILITY
    // working penalties/tracker over the preserved optimality stash, silently
    // clobbering the frozen state the exit test consults — a phase-transition
    // mis-wiring, not a recoverable runtime condition.
    if (in_feasibility_phase_)
        throw std::logic_error(
            "ModernMeritAcceptance::notify_switch_to_feasibility: already in the feasibility "
            "phase (in_feasibility_phase_ is true) — a solver wiring bug called entry without "
            "an intervening notify_switch_to_optimality exit");

    // The merit rule augments nothing at the switch point (unlike the filter);
    // the merit's whole persistent state is the penalties + tracker, so the
    // switch measures are not consumed here.
    (void)current_progress;

    // Stash the optimality-phase persistent state, then enter feasibility mode
    // and reinitialize fresh working state via the reset() machinery (the flag
    // is set FIRST so the phase-aware reset() preserves the stash just written).
    stashed_nu_ = nu_;
    stashed_pi_l_ = pi_l_;
    stashed_pi_u_ = pi_u_;
    stashed_smallest_known_infeasibility_ = smallest_known_infeasibility_;
    in_feasibility_phase_ = true;
    this->reset();
}

void ModernMeritAcceptance::notify_switch_to_optimality(const ProgressMeasures &current_progress) {
    // An exit without a preceding entry has no stash to restore — running
    // this body would overwrite the live optimality penalties/tracker with the
    // fresh-construction stash (or a stale one from a prior phase), a
    // phase-transition mis-wiring symmetric to the entry-side hazard above.
    if (!in_feasibility_phase_)
        throw std::logic_error(
            "ModernMeritAcceptance::notify_switch_to_optimality: not in the feasibility phase "
            "(in_feasibility_phase_ is false) — a solver wiring bug called exit without a "
            "preceding notify_switch_to_feasibility entry");

    // The merit rule augments nothing at the exit point either.
    (void)current_progress;

    // Restore the preserved optimality-phase persistent state and leave the
    // phase. The stash is intentionally NOT cleared here: it is now a harmless
    // leftover (the exit test only reads it while the flag is set, and the next
    // entry overwrites it), dropped by the next reset() OUTSIDE the phase.
    nu_ = stashed_nu_;
    pi_l_ = stashed_pi_l_;
    pi_u_ = stashed_pi_u_;
    smallest_known_infeasibility_ = stashed_smallest_known_infeasibility_;
    in_feasibility_phase_ = false;
    // The saved state belonged to the feasibility phase just left.
    retraction_armed_ = false;
}

bool ModernMeritAcceptance::is_iterate_acceptable(const ProgressMeasures &current,
                                                  const ProgressMeasures &trial,
                                                  const ProgressMeasures &predicted_reduction,
                                                  double objective_multiplier, double step_length) {
    // objective/auxiliary arrive already σ-scaled (parity with the classic
    // path), so the merit uses them directly; objective_multiplier is available
    // for future rules but not needed by the arithmetic here. step_length is
    // likewise accepted and ignored — see modern_merit.h's declaration comment.
    (void)objective_multiplier;
    (void)step_length;
    // THE RETRACTION'S SAVE (M8 B5 riders): what an ACCEPT moves -- the
    // flexible rule's pi_l and the smallest-known tracker. The penalty updates
    // that run on every trial (nu, pi_u) are the direction's, not the accept's,
    // and stay.
    retract_pi_l_ = pi_l_;
    retract_smallest_known_infeasibility_ = smallest_known_infeasibility_;
    retraction_armed_ = false;
    bool accept;
    switch (rule_) {
    case IpmMeritPenaltyRule::kSinglePenalty:
        accept = accept_wmno(current, trial, predicted_reduction);
        break;
    case IpmMeritPenaltyRule::kFlexible:
        accept = accept_flexible(current, trial, predicted_reduction);
        break;
    default:
        throw std::logic_error(
            "ModernMeritAcceptance::is_iterate_acceptable: unknown MeritPenaltyRule");
    }
    // Uno MeritFunction.cpp: the smallest-known-infeasibility tracker is updated
    // by std::min() ONLY inside the accept branch of is_iterate_acceptable (the
    // restoration-exit test reduces against it). FP-inert with restoration off
    // (advanced.restoration_mode kOff, its default; merit_l1 sets kL1Nested):
    // it writes a member that nothing but its own retraction save/restore reads
    // unless the exit test runs.
    if (accept) {
        smallest_known_infeasibility_ =
            std::min(smallest_known_infeasibility_, trial.infeasibility);
        retraction_armed_ = true;
    }
    return accept;
}

void ModernMeritAcceptance::retract_last_acceptance() {
    if (retraction_armed_) {
        pi_l_ = retract_pi_l_;
        smallest_known_infeasibility_ = retract_smallest_known_infeasibility_;
        retraction_armed_ = false;
    }
}

// WMNO Math. Program. 107 (2006), §3.1. Merit Eq. (3.1), ν_TRIAL Eq. (3.5, σ=0),
// update Eq. (3.6), Armijo Eq. (3.9).
bool ModernMeritAcceptance::accept_wmno(const ProgressMeasures &current,
                                        const ProgressMeasures &trial,
                                        const ProgressMeasures &pred) {
    // Penalty update (Eq. 3.6): steplength-independent — the α factor cancels in
    // τ (both pred terms scale by α), so calling this every backtrack is
    // idempotent within an iteration and monotone across iterations. The m_θ==0
    // (feasible current) special case leaves ν unchanged (WMNO "c(z)=0 ⇒ ν⁺=ν").
    if (pred.infeasibility > 0.0) {
        const double tau = -pred.objective / ((1.0 - kWmnoRho) * pred.infeasibility);
        if (nu_ < tau)
            nu_ = tau + kWmnoPenaltyBump;
    }
    return armijo(current, trial, pred, nu_, kWmnoArmijoEta);
}

// Curtis–Nocedal IMA JNA 28(4) (2008). Interval merit Eq. (2.1), χ Eq. (3.8,
// ω=0), π_u update Eq. (3.9), endpoint acceptance (remark after Alg. 3.1), π_l
// update Eqs. (3.10)-(3.11).
bool ModernMeritAcceptance::accept_flexible(const ProgressMeasures &current,
                                            const ProgressMeasures &trial,
                                            const ProgressMeasures &pred) {
    // π_u update (Eq. 3.9): raise π_u to χ+ε only when χ exceeds it. Same
    // α-cancellation / feasible-current guard as WMNO.
    if (pred.infeasibility > 0.0) {
        const double chi = -pred.objective / ((1.0 - kFlexSigma) * pred.infeasibility);
        if (pi_u_ < chi)
            pi_u_ = chi + kFlexEpsPiU;
    }

    // Acceptance over the interval: satisfied for some π ∈ [π_l, π_u] iff
    // satisfied at either endpoint (Curtis–Nocedal, practical remark after
    // Algorithm 3.1). Test π_l first so the π_l branch of the (3.10) update is
    // known.
    const bool accept_at_l = armijo(current, trial, pred, pi_l_, kFlexArmijoEta);
    const bool accept_at_u = accept_at_l || armijo(current, trial, pred, pi_u_, kFlexArmijoEta);
    if (!accept_at_u)
        return false;

    // π_l update (Eq. 3.10) on an accepted step: if π_l already accepted
    // (regions III/IV) keep it; else (region II — accepted only at π_u) raise
    // π_l gradually toward ν(step) (Eq. 3.11), clamped to π_u.
    if (!accept_at_l) {
        const double denom = current.infeasibility - trial.infeasibility; // ‖c_k‖−‖c_{k+1}‖
        if (denom > 0.0) {
            const double num = (trial.objective + trial.auxiliary) -
                               (current.objective + current.auxiliary); // ϕ_μ(trial)−ϕ_μ(current)
            const double r = num / denom;                               // ν(step), Eq. (3.11)
            const double bump = std::max(kFlexPiLDamping * (r - pi_l_), kFlexEpsPiL);
            pi_l_ = std::min(pi_u_, pi_l_ + bump);
        }
    }
    return true;
}

namespace {
// modern_eval_trial_point — shared trial-point evaluation for the GENERIC
// acceptance loop (BacktrackingLineSearch::generic_line_search). A PARALLEL
// copy of ClassicMeritAcceptance::eval_trial_point_occ's math (same slack-reset
// + barrier convention as apply_reset_slacks / barrier_objective) — the classic
// path's own copies are deliberately NOT reused or touched, so the classic
// diff stays empty. Reaches IpmSolver state through the SolverContext only.
// Returns ptest (σ-scaled primal objective at the trial), btest (barrier term
// −μ·Σ log s), and theta (L1 constraint-norm merit infeasibility ‖c‖₁).
void modern_eval_trial_point(SolverContext &ctx, double obj_scale, double mu, double alpha,
                             const Eigen::VectorXd &XSL, const Eigen::VectorXd &DXSL,
                             Eigen::VectorXd &XSL2, Eigen::VectorXd &RHS2, double &ptest,
                             double &btest, double &theta, Eigen::VectorXd &resto_eq_shift_scratch,
                             Eigen::VectorXd &resto_iq_shift_scratch) {
    const int pv = ctx.primal_vars_;
    const int sv = ctx.slack_vars_;
    const int ec = ctx.equal_cons_;
    const int ic = ctx.inequal_cons_;

    XSL2 = XSL + alpha * DXSL;
    RHS2.setZero();
    ptest = 0.0;
    ctx.nlp_->assemble(
        CandidatePoint{
            detail::declaration_primals(*ctx.nlp_, ctx.declaration_primals_scratch_, XSL2.head(pv)),
            detail::no_multipliers(), detail::no_multipliers(), obj_scale},
        kRequestObjectiveAndConstraints, KktScatterView{},
        detail::residual_rhs_scatter_view(*ctx.nlp_, ptest, RHS2.data() + pv + sv,
                                          RHS2.data() + (RHS2.size() - ic), ec, ic));
    screen_trial_values(ptest, RHS2.segment(pv + sv, ec), RHS2.tail(ic));
    // Feasibility-restoration trial seam (dead on the default path:
    // ctx.restoration_ is null). While active, obj_scale is 0 (user objective
    // contributes exactly 0.0) and the restoration objective at the trial primals
    // is added, so the generic acceptance loop's trial.objective mirrors the
    // uniform substitution applied to current.objective (= prim_obj). The nested
    // mode uses the live-μ, α-fraction elastic trial objective and shifts the
    // residuals by the elastic slacks so θ measures ‖c + n − p‖ (added below,
    // before θ is taken).
    // The elastic pairs move at the primal block's fraction-to-boundary factor
    // (NestedLineSearchState), as the commit moves them.
    const double elastic_alpha =
        ctx.nested_ls_ != nullptr ? alpha * ctx.nested_ls_->primal_fraction : alpha;
    if (ctx.restoration_ && ctx.restoration_->is_active()) {
        if (ctx.restoration_->is_nested())
            ptest += ctx.restoration_->trial_objective(mu, elastic_alpha, XSL2.head(pv));
        else
            ptest += ctx.restoration_->proximal_objective(XSL2.head(pv));
    }

    auto S = XSL2.segment(pv, sv);
    auto FXI = RHS2.tail(ic);
    // The slack completion (experimental `ipm.slack_reset_rule`; kReset is the v0.2.0 reset).
    // Under grow-only inside a nested phase the reset reads the whole phase row g + (n - p).
    const double *offset = nullptr;
    if (ctx.slack_reset_rule_ == SlackResetRule::kGrowOnly && ctx.restoration_ &&
        ctx.restoration_->is_active() && ctx.restoration_->is_nested()) {
        resto_eq_shift_scratch.resize(ec);
        resto_iq_shift_scratch.resize(ic);
        ctx.restoration_->trial_residual_shift(elastic_alpha, resto_eq_shift_scratch,
                                               resto_iq_shift_scratch);
        offset = resto_iq_shift_scratch.data();
    }
    detail::complete_slack_residuals(S, FXI, sv, ctx.opts_.advanced.negative_slack_reset,
                                     ctx.slack_reset_rule_, offset, ctx.slack_relaxation_);

    btest = 0.0;
    for (int i = 0; i < ic; i++)
        btest += -mu * std::log(S[i]);
    // Variable-bound barrier at the TRIAL primals, matching the term alg_impl
    // adds to the current point's barr_obj so the generic acceptance loop's
    // trial.auxiliary and current.auxiliary are in the same units. Null off the
    // bound path, where btest is unchanged.
    if (ctx.bounds_)
        btest += detail::bound_barrier_objective(XSL2.head(pv), *ctx.bounds_, mu);

    if (ctx.restoration_ && ctx.restoration_->is_active() && ctx.restoration_->is_nested()) {
        // The restoration subproblem's barrier carries the elastic pairs' log terms.
        btest += ctx.restoration_->elastic_barrier(mu, elastic_alpha);
        resto_eq_shift_scratch.resize(ec);
        resto_iq_shift_scratch.resize(ic);
        ctx.restoration_->trial_residual_shift(elastic_alpha, resto_eq_shift_scratch,
                                               resto_iq_shift_scratch);
        RHS2.segment(pv + sv, ec) += resto_eq_shift_scratch;
        RHS2.tail(ic) += resto_iq_shift_scratch;
    }

    theta = RHS2.tail(ec + ic).template lpNorm<1>();
}

// barrier_model_slope -- the experimental `ipm.barrier_model_slope` model slope: the directional
// derivative, at alpha = 0, of the barrier objective modern_eval_trial_point evaluates along the
// fraction-to-boundary scaled DXSL (W&B 2006 Eqs. (19), (20), (23) and W&B 2005 Eq. (10) state
// the switching condition, the Armijo test and alpha_min on grad phi_mu(x_k)' d_k):
//
//   phi(alpha) = [objective term at x + alpha dx] - mu sum ln(s + alpha ds)
//                + [variable-bound barrier at x + alpha dx, kappa_d damping included]
//
// so phi'(0) = g' dx - mu sum ds_i / s_i + b' dx, with g the objective term's gradient and b the
// bound barrier's mu-form gradient (accumulate_bound_barrier_gradient, the exact gradient of
// bound_barrier_objective). The objective term is the solver's objective-scaled f (gradient
// ctx.ls_objective_gradient_, null when the term is zero), or inside an active restoration phase
// the restoration objective: the proximal term (add_proximal_gradient), or the nested phase's
// trial_objective, whose derivative also carries its elastic term rho sum(dn + dp), and the elastic
// pairs' log-barrier -mu sum(dn/n + dp/p); the elastic steps enter the trial at alpha times the
// primal fraction-to-boundary factor (NestedLineSearchState), as DXSL's primal block does.
//
// Not modelled: the trial evaluation's slack reset (a row with g_i(x + alpha dx) < 0 takes
// s_i = -g_i). It moves the tested phi only where it fires; on a row whose current residual is
// zero its derivative -mu grad g_i' dx / s_i equals the -mu ds_i / s_i used here up to the
// linear solve (grad g_i' dx + ds_i = -(g_i + s_i) = 0 on the linearization). Ipopt's slope
// likewise ignores its slack adjustment.
double barrier_model_slope(const SolverContext &ctx, double mu, const Eigen::VectorXd &XSL,
                           const Eigen::VectorXd &DXSL, Eigen::VectorXd &grad_scratch) {
    const int pv = ctx.primal_vars_;
    const int sv = ctx.slack_vars_;
    const int ic = ctx.inequal_cons_;
    const auto x = XSL.head(pv);
    const auto dx = DXSL.head(pv);

    double slope = 0.0;
    if (ctx.restoration_ && ctx.restoration_->is_active()) {
        grad_scratch.setZero(pv);
        if (ctx.restoration_->is_nested()) {
            ctx.restoration_->add_nested_gradient(mu, x, grad_scratch);
            const double f = ctx.nested_ls_ != nullptr ? ctx.nested_ls_->primal_fraction : 1.0;
            slope += f * (ctx.restoration_->trial_objective_elastic_slope() +
                          ctx.restoration_->elastic_barrier_slope(mu));
        } else {
            ctx.restoration_->add_proximal_gradient(x, grad_scratch);
        }
        slope += grad_scratch.dot(dx);
    } else if (ctx.ls_objective_gradient_ != nullptr) {
        slope += ctx.ls_objective_gradient_->head(pv).dot(dx);
    }

    const auto s = XSL.segment(pv, sv);
    const auto ds = DXSL.segment(pv, sv);
    for (int i = 0; i < ic; i++)
        slope += -mu * ds[i] / s[i];

    if (ctx.bounds_) {
        grad_scratch.setZero(pv);
        detail::accumulate_bound_barrier_gradient(x, *ctx.bounds_, mu, grad_scratch);
        slope += grad_scratch.dot(dx);
    }
    return slope;
}
} // namespace

// BacktrackingLineSearch — step-length mechanism. max_step_to_boundary and
// max_primal_dual_step read the solver state (opts_.pd_step_strategy,
// inequal_cons_, equal_cons_) through the SolverContext reference `ctx`, and
// max_primal_dual_step reconstructs the KktVector view over the raw XSL/DXSL
// blocks itself rather than taking it from the caller. Statement and operand
// order are load-bearing here for the reason the file block above states. See
// backtracking_line_search.h's riskiest-seam design note.

double BacktrackingLineSearch::max_step_to_boundary(Eigen::Ref<Eigen::VectorXd> SLI,
                                                    Eigen::Ref<Eigen::VectorXd> dSLI, double bfrac,
                                                    int count) const {
    return detail::max_step_to_boundary(SLI, dSLI, bfrac, count);
}

void BacktrackingLineSearch::max_primal_dual_step(Eigen::VectorXd &XSL, Eigen::VectorXd &DXSL,
                                                  double bfrac, double &alphap, double &alphad,
                                                  const SolverContext &ctx) {
    KktVector xsl = kkt_view(XSL, ctx);
    KktVector dxsl = kkt_view(DXSL, ctx);
    double Smax = this->max_step_to_boundary(xsl.slacks(), dxsl.slacks(), bfrac, ctx.inequal_cons_);
    double Lmax =
        this->max_step_to_boundary(xsl.iq_lmults(), dxsl.iq_lmults(), bfrac, ctx.inequal_cons_);

    // Native variable-bound fraction-to-boundary. Dead unless the problem
    // declares variable bounds (ctx.bounds_ null -> short-circuit, exactly like
    // the nested-restoration legs below). Same tau (bfrac) and the same kernel
    // the slack and multiplier blocks use, folded into the same two step
    // lengths -- so a bounded variable is held to precisely the rule an
    // inequality slack is, and its multiplier to the rule the inequality
    // multiplier is.
    //
    // The primal side needs a gather: the distances (x-l) and (u-x) and their
    // directional derivatives (+dx and -dx, the upper distance shrinking as x
    // grows) are not contiguous blocks of the KKT vector the way the slacks
    // are. The dual side needs none -- z and dz are already the dense parallel
    // vectors BoundDualState keeps, and dz was filled from the UNSCALED Newton
    // step before this function scales anything.
    if (ctx.bounds_) {
        const BoundSet &b = *ctx.bounds_;
        BoundDualState &zd = *ctx.bound_duals_;
        auto x = xsl.primals();
        auto dx = dxsl.primals();
        const int nl = static_cast<int>(b.lower_idx_.size());
        const int nu = static_cast<int>(b.upper_idx_.size());
        if (nl > 0) {
            this->bound_dist_scratch_.resize(nl);
            this->bound_dir_scratch_.resize(nl);
            for (int k = 0; k < nl; k++) {
                const int i = b.lower_idx_[k];
                this->bound_dist_scratch_[k] = x[i] - b.lower_val_[k];
                this->bound_dir_scratch_[k] = dx[i];
            }
            Smax = std::min(Smax, this->max_step_to_boundary(this->bound_dist_scratch_,
                                                             this->bound_dir_scratch_, bfrac, nl));
            Lmax = std::min(Lmax, this->max_step_to_boundary(zd.z_lower_, zd.dz_lower_, bfrac, nl));
        }
        if (nu > 0) {
            this->bound_dist_scratch_.resize(nu);
            this->bound_dir_scratch_.resize(nu);
            for (int k = 0; k < nu; k++) {
                const int i = b.upper_idx_[k];
                this->bound_dist_scratch_[k] = b.upper_val_[k] - x[i];
                this->bound_dir_scratch_[k] = -dx[i];
            }
            Smax = std::min(Smax, this->max_step_to_boundary(this->bound_dist_scratch_,
                                                             this->bound_dir_scratch_, bfrac, nu));
            Lmax = std::min(Lmax, this->max_step_to_boundary(zd.z_upper_, zd.dz_upper_, bfrac, nu));
        }
    }

    // Nested-restoration elastic fraction-to-boundary. Dead unless a nested
    // restoration strategy is active. The condensed elastic slacks (n,p) and
    // their bound multipliers (z_n,z_p) live outside the KKT vector, so their
    // positivity is enforced here: combine their τ-caps (τ = bfrac, the same
    // fraction the slack/bound steps use) into the primal (Smax) and dual (Lmax)
    // step lengths, so the pre-scaled DXSL below and the returned alphap/alphad
    // keep every eliminated variable strictly positive. On the default and
    // proximal-switch paths ctx.restoration_ is null / not nested → unchanged.
    if (ctx.restoration_ && ctx.restoration_->is_active() && ctx.restoration_->is_nested()) {
        Smax = std::min(Smax, ctx.restoration_->primal_boundary_alpha(bfrac));
        Lmax = std::min(Lmax, ctx.restoration_->dual_boundary_alpha(bfrac));
    }

    double primstep = Smax;
    double slackstep = Smax;
    double eqmultstep = Smax;
    double iqmultstep = Lmax;

    if (ctx.opts_.advanced.step_length_rule == IpmStepLengthRule::kEqualityMultipliersPrimal) {
    } else if (ctx.opts_.advanced.step_length_rule == IpmStepLengthRule::kAllMinimum) {
        double step = std::min(Smax, Lmax);
        primstep = step;
        slackstep = step;
        eqmultstep = step;
        iqmultstep = step;
    }
    dxsl.primals() *= primstep;
    if (ctx.inequal_cons_ > 0)
        dxsl.slacks() *= slackstep;
    if (ctx.equal_cons_ > 0)
        dxsl.eq_lmults() *= eqmultstep;
    if (ctx.inequal_cons_ > 0)
        dxsl.iq_lmults() *= iqmultstep;

    // The eliminated elastic pairs move with the block they were eliminated beside: (n, p) at the
    // primal factor, (z_n, z_p) at the inequality multipliers' (NestedLineSearchState). Recorded
    // here, where the direction is scaled, for every trial and the commit.
    if (ctx.nested_ls_ != nullptr && ctx.restoration_ && ctx.restoration_->is_active() &&
        ctx.restoration_->is_nested()) {
        ctx.nested_ls_->primal_fraction = primstep;
        ctx.nested_ls_->dual_fraction = iqmultstep;
    }

    alphap = Smax;
    alphad = Lmax;
}

// compute_step fuses the fraction-to-boundary scaling and the acceptance
// backtrack (riskiest seam): max_primal_dual_step MUTATES DXSL in
// place — applied when inequality slacks exist OR an active nested
// restoration's condensed elastic variables carry positivity caps — and the
// acceptance strategy then backtracks a scalar alpha on the already-scaled
// DXSL. SocRecovery::do_correction applies the same rule to corrected
// directions.
double BacktrackingLineSearch::compute_step(
    IpmLineSearchMode lsmode, double obj_scale, double mu, double prim_obj, double barr_obj,
    Eigen::VectorXd &XSL, Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2, Eigen::VectorXd &RHS,
    Eigen::VectorXd &RHS2, AcceptanceStrategy &acceptance, double &alphap, double &alphad,
    IpmIterate &Citer, const std::vector<IpmIterate> &iters, SolverContext &ctx) {
    // The fraction-to-boundary scaling runs when there are inequality slacks OR
    // when the problem declares variable bounds (whose distances and multipliers
    // need the same positivity caps, on an equality-only problem just as much as
    // on any other) OR when a nested restoration strategy is active (whose
    // eliminated elastic variables carry their own caps). Both added disjuncts
    // are provably false on the default path — ctx.bounds_ is null unless a
    // bound set was configured, ctx.restoration_ unless a restoration mode was
    // selected — so the guard is byte-identical off.
    if (ctx.inequal_cons_ > 0 || ctx.bounds_ ||
        (ctx.restoration_ && ctx.restoration_->is_active() && ctx.restoration_->is_nested())) {
        this->max_primal_dual_step(XSL, DXSL, ctx.fraction_to_boundary_, alphap, alphad, ctx);
        ctx.ladder_primal_fraction_ = primal_step_fraction(ctx, alphap, alphad);
    } else {
        ctx.ladder_primal_fraction_ = 1.0;
    }

    // Second half: the acceptance backtrack on the scaled DXSL, dispatched
    // classic-vs-generic. Factored into run_acceptance_backtrack so the same
    // dispatch is reachable by the recovery links (SOC / extended backtracking)
    // on a prepared direction. The classic path still forwards verbatim to
    // classic_line_search with the identical arguments — byte-identical to
    // pre-modern-merit behavior.
    // Under the key with corrections on, the ladder may run them after its first trial; they
    // replace (accepted) or restore (rejected) these lengths.
    ctx.early_soc_alphap_ = &alphap;
    ctx.early_soc_alphad_ = &alphad;
    const double alpha =
        this->run_acceptance_backtrack(lsmode, obj_scale, mu, prim_obj, barr_obj, XSL, DXSL, XSL2,
                                       RHS, RHS2, acceptance, Citer, iters, ctx);
    ctx.early_soc_alphap_ = nullptr;
    ctx.early_soc_alphad_ = nullptr;
    return alpha;
}

// Acceptance backtrack only — the classic-vs-generic dispatch, without the
// fraction-to-boundary scaling (compute_step's first half). See
// backtracking_line_search.h. The classic path forwards straight to the fused
// classic_line_search; the generic path (drives_classic_path() == false) runs
// the loop-in-mechanism generic_line_search.
double BacktrackingLineSearch::run_acceptance_backtrack(
    IpmLineSearchMode lsmode, double obj_scale, double mu, double prim_obj, double barr_obj,
    Eigen::VectorXd &XSL, Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2, Eigen::VectorXd &RHS,
    Eigen::VectorXd &RHS2, AcceptanceStrategy &acceptance, IpmIterate &Citer,
    const std::vector<IpmIterate> &iters, SolverContext &ctx) {
    // NOLS short-circuits both driving paths identically, so the early-out lives
    // here rather than being repeated at the head of each. Both dispatch arms are
    // reached only through this function.
    if (lsmode == IpmLineSearchMode::kNone) {
        Citer.ls_iters = 0;
        // No line search runs: the full step is taken, i.e. accepted.
        Citer.accepted = true;
        return 1.0;
    }
    if (acceptance.drives_classic_path())
        return acceptance.classic_line_search(lsmode, obj_scale, mu, prim_obj, barr_obj, XSL, DXSL,
                                              XSL2, RHS, RHS2, Citer, iters);
    return this->generic_line_search(lsmode, obj_scale, mu, prim_obj, barr_obj, XSL, DXSL, XSL2,
                                     RHS, RHS2, acceptance, Citer, ctx);
}

// Generic driving path — see backtracking_line_search.h. Loop-in-mechanism,
// judgment-in-strategy: this reproduces the classic backtracking ladder (up to
// max_ls_iters_, alpha /= alpha_red_ on reject) and the classic signal stores,
// but the accept/reject verdict comes from
// AcceptanceStrategy::is_iterate_acceptable on a ProgressMeasures triple.
double BacktrackingLineSearch::generic_line_search(
    IpmLineSearchMode lsmode, double obj_scale, double mu, double prim_obj, double barr_obj,
    Eigen::VectorXd &XSL, Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2, Eigen::VectorXd &RHS,
    Eigen::VectorXd &RHS2, AcceptanceStrategy &acceptance, IpmIterate &Citer, SolverContext &ctx) {
    KktVector v_dxsl = kkt_view(DXSL, ctx);
    KktVector v_rhs = kkt_view(RHS, ctx);

    // Current-point measures (j-independent). infeasibility = ‖c(z_k)‖₁ (the
    // merit ‖c‖); objective/auxiliary = the smooth barrier objective split
    // f + (−μ·Σ log s). See modern_merit.h's ProgressMeasures mapping.
    ProgressMeasures current;
    // Inside an active nested restoration phase RHS's constraint block is the condensed r~; the
    // phase's current infeasibility is the trial measure ||c + n - p||_1 at alpha = 0
    // (NestedLineSearchState), and barr_obj carries the elastic log-barrier at the trials' mu.
    const bool nested_phase = ctx.nested_ls_ != nullptr && ctx.restoration_ &&
                              ctx.restoration_->is_active() && ctx.restoration_->is_nested();
    current.infeasibility = nested_phase ? ctx.nested_ls_->current_cons.template lpNorm<1>()
                                         : v_rhs.all_cons().template lpNorm<1>();
    current.objective = prim_obj;
    current.auxiliary = barr_obj;

    // The model slope along the (already fraction-to-boundary-scaled) step. The v0.2.0 slope is
    // RHS.prim_dual_grad · DXSL.primals_slacks -- the quantity ls_l1/ls_auglang call `vv` -- and
    // that is the LAGRANGIAN's directional derivative, not ϕ_μ's: RHS.prim_dual_grad holds
    // (grad f + J'lambda + bound terms, lambda_I - mu/s), so it differs from grad phi_mu' d by
    // lambda'(J dx + [0; ds]), which on a step satisfying the linearized constraints is
    // lambda'(-c) -- of either sign, and dominant far from feasibility with large multipliers
    // (HS99EXP: -1957 against the tested function's +5.2e7). Under the experimental
    // `ipm.barrier_model_slope` it is the directional derivative of the barrier objective the
    // ladder tests (barrier_model_slope above).
    const double dirderiv = ctx.barrier_model_slope_
                                ? barrier_model_slope(ctx, mu, XSL, DXSL, slope_grad_scratch_)
                                : v_rhs.prim_dual_grad().dot(v_dxsl.primals_slacks());

    // THE MINIMUM-STEP LADDER (experimental `ipm.line_search_alpha_min`; on by default since 0.2.1,
    // an unset key is off under kClassicMerit; off, the loop below is the v0.2.0 fixed-count
    // ladder, token for token in its arithmetic). On:
    // the first trial (α = 1) is always tested (Ipopt's `n_steps == 0`); every later trial is
    // tested only while α ≥ α_min, the strategy's minimum step (W&B 2006 A-5.10; KLV 2026
    // Algorithm 4), computed once, after the first trial, so a lazily-initialized strategy state
    // is in place. advanced.max_line_search_backtracks is not read: a fixed trial count is not
    // part of the published ladder. kLineSearchMaxTrials bounds the trials whatever the divisor.
    const bool alpha_min_ladder = ctx.alpha_min_ladder_;
    const Index max_trials = ctx.opts_.advanced.max_line_search_backtracks;
    LineSearchLadderReport report;

    // THE ABSOLUTE STEP (experimental `ipm.line_search_alpha_min`). The rung alpha multiplies a
    // direction max_primal_dual_step already scaled by a_max (ctx.ladder_primal_fraction_), so
    // the trial's step along the unscaled Newton direction d_k is alpha_{k,l} = a_max * alpha, and
    // the first trial is alpha_{k,0} = a_max. The switching condition (19), the minimum step (23)
    // and the funnel's alpha_min are stated for that step and the slope grad phi^T d_k (W&B 2006;
    // Ipopt FilterLSAcceptor::IsFtype and CalculateAlphaMin read alpha_primal and
    // curr_gradBarrTDelta; KLV 2026 Sec. 2.3.2 and Algorithm 4: x + alpha d, alpha < alpha_min).
    // The Armijo test's predicted reduction -alpha_{k,l} grad phi^T d_k = -alpha * dirderiv keeps
    // its value. A second-order correction's trial reads its original direction's alpha_{k,0} and
    // slope instead, in (19) and on the right-hand side of (20) (W&B 2006 Sec. 2.4 after Eq. (28);
    // Ipopt TrySecondOrderCorrection). Off: a_max = 1 and the v0.2.0 arguments.
    const bool soc_reference =
        alpha_min_ladder && ctx.single_trial_ && ctx.soc_reference_step_ > 0.0;
    double a_max = 1.0;
    double slope = dirderiv;
    if (soc_reference) {
        a_max = ctx.soc_reference_step_;
        slope = ctx.soc_reference_slope_;
    } else if (alpha_min_ladder) {
        a_max = ctx.ladder_primal_fraction_;
        slope = a_max > 0.0 ? dirderiv / a_max : dirderiv;
    }
    report.slope = slope;
    report.primal_fraction = a_max;

    double alpha = 1.0;
    for (int j = 0;; j++) {
        if (!alpha_min_ladder) {
            if (j >= max_trials)
                break;
        } else if (j > 0) {
            // A second-order correction's trial (W&B 2006 A-5.6 to A-5.8): tested once.
            if (ctx.single_trial_)
                break;
            if (report.alpha_min == 0.0)
                report.alpha_min = acceptance.minimum_step_length(current, slope);
            if (a_max * alpha < report.alpha_min) {
                report.alpha_min_exit = true;
                break;
            }
            if (j >= kLineSearchMaxTrials) {
                report.trial_bound_exit = true;
                break;
            }
        }
        ++report.rungs_tested;
        double ptest = 0.0;
        double btest = 0.0;
        double theta_t = 0.0;
        bool evaluable = true;
        try {
            modern_eval_trial_point(ctx, obj_scale, mu, alpha, XSL, DXSL, XSL2, RHS2, ptest, btest,
                                    theta_t, resto_eq_shift_scratch_, resto_iq_shift_scratch_);
        } catch (const EvaluationError &e) {
            note_eval_error(ctx.eval_errors_, e.what());
            evaluable = false;
        }
        if (!evaluable) {
            // Un-evaluable trial — see ls_lang's rationale.
            Citer.ls_iters = j + 1;
            alpha = alpha / ctx.opts_.advanced.backtrack_divisor;
            Citer.first_rejection_iter =
                Citer.first_rejection_iter < 0 ? j : Citer.first_rejection_iter;
            continue;
        }
        // THE TINY STEP (W&B 2006 §3.9; experimental `ipm.line_search_alpha_min`, main ladder only,
        // flagged by the solver): the direction is numerically insignificant, so the full step is
        // taken without the acceptance test -- its point was evaluated just above (an un-evaluable
        // one falls through to the ordinary ladder, as in Ipopt). The strategy is not consulted
        // and registers nothing, as in Ipopt.
        if (ctx.tiny_step_ && j == 0) {
            Citer.merit_val = ptest + btest;
            Citer.ls_iters = 0;
            Citer.accepted = true;
            report.tiny_step = true;
            acceptance.notify_unchecked_step();
            break;
        }
        ProgressMeasures trial{theta_t, ptest, btest};

        // Predicted reductions (α-scaled; see modern_merit.h): m_f = −α·∇ϕ_μᵀd
        // (≥0 for descent), m_θ = α·θ_c (linearized-constraint model). Under the key both are of
        // the absolute step a_max * alpha along the unscaled d_k: the linearized violation of
        // x + a_max alpha d_k is (1 - a_max alpha) theta_c, as m_f is -a_max alpha grad phi^T d_k
        // (dirderiv = a_max grad phi^T d_k). In rung units m_theta was 1/a_max too large next to
        // m_f, and the merit penalty's ratio m_f / m_theta read a_max times the slope.
        ProgressMeasures pred;
        pred.objective = soc_reference ? -(a_max * alpha) * slope : -alpha * dirderiv;
        pred.infeasibility = (alpha_min_ladder ? a_max * alpha : alpha) * current.infeasibility;

        // Diagnostic merit (barrier objective sans penalty; the penalty is
        // strategy-internal state). Not printed — see IpmIterate's field note.
        Citer.merit_val = trial.objective + trial.auxiliary;

        if (acceptance.is_iterate_acceptable(current, trial, pred, obj_scale,
                                             alpha_min_ladder ? a_max * alpha : alpha)) {
            Citer.ls_iters = j;
            Citer.accepted = true;
            break;
        } else {
            Citer.ls_iters = j + 1;
            alpha = alpha / ctx.opts_.advanced.backtrack_divisor;
            // Signal stores mirror the classic path (self-referential selects
            // keep the FIRST rejection's values) so SOC/watchdog compose. The
            // modern path records its own merit infeasibility θ_t (L1 ‖c‖).
            Citer.theta_at_first_rejection =
                Citer.first_rejection_iter < 0 ? theta_t : Citer.theta_at_first_rejection;
            Citer.first_rejection_iter =
                Citer.first_rejection_iter < 0 ? j : Citer.first_rejection_iter;
            // THE SECOND-ORDER CORRECTION AT ITS PUBLISHED MOMENT (experimental
            // `ipm.line_search_alpha_min` with corrections on): right after the FIRST trial
            // alpha_{k,0} is rejected, before any shorter trial (W&B 2006 A-5.4 to A-5.10; Ipopt
            // DoBacktrackingLineSearch tries TrySecondOrderCorrection when alpha_primal ==
            // alpha_primal_max and theta(x_k) <= theta(trial)). The procedure's own trigger and
            // gates apply (no correction inside a nested phase; an un-evaluable first trial never
            // reaches here). Accepted: the corrected step is the ladder's verdict. Rejected:
            // DXSL, the fraction-to-boundary lengths and the bound multipliers' direction are as
            // they were, and the ladder goes on at the second rung. Never for a corrected
            // point's own test (single_trial_), a ladder outside compute_step, or inside an open
            // watchdog window (Ipopt: `if (in_watchdog_) break;` before the correction).
            if (j == 0 && alpha_min_ladder && !ctx.single_trial_ && ctx.early_soc_ != nullptr &&
                ctx.early_soc_alphap_ != nullptr && !ctx.in_watchdog_) {
                static const std::vector<IpmIterate> kNoHistory;
                double alpha_soc = alpha;
                Index scratch_steps = 0;
                const RecoveryChain::Action soc = ctx.early_soc_->correct_first_trial(
                    Citer, kNoHistory, ctx, acceptance,
                    ctx.early_soc_mechanism_ != nullptr ? *ctx.early_soc_mechanism_ : *this, lsmode,
                    obj_scale, mu, prim_obj, barr_obj, XSL, DXSL, XSL2, RHS, RHS2, alpha_soc,
                    *ctx.early_soc_alphap_, *ctx.early_soc_alphad_,
                    ctx.early_soc_steps_ != nullptr ? *ctx.early_soc_steps_ : scratch_steps);
                if (soc == RecoveryChain::Action::kRetry) {
                    alpha = alpha_soc;
                    Citer.soc = true;
                    report.soc_accepted = true;
                    break;
                }
            }
        }
    }
    if (ctx.ladder_report_ != nullptr)
        *ctx.ladder_report_ = report;
    return alpha;
}

// ClassicAdaptiveGovernor — barrier-parameter update: the PROBE/LOQO barmode
// switch with its common clamp/objective/gradient tail, and the loqo_mu /
// mpc_mu oracles it consumes. The solver state reaches them through the
// SolverContext (kkt_sol_ as ctx.kkt_solver_, settings and dimensions as
// ctx.*) and the mechanism through a reference parameter rather than a base
// pointer. Statement and operand order are load-bearing here for the reason the
// file block above states. Of the barrier_* / complementarity helpers below,
// barrier_objective/barrier_gradient are one-line forwarders into the shared
// kernels in barrier_math.h;
// complementarity remains a real, TOKEN-IDENTICAL copy of IpmSolver's own
// (including its ULP-load-bearing .sum() warning), since its avgcomp/mincomp
// feed mu and are not a candidate for the shared header. See
// classic_adaptive_governor.h's PROBE-impurity and byte-identity design notes.

void ClassicAdaptiveGovernor::complementarity(Eigen::Ref<Eigen::VectorXd> X,
                                              Eigen::Ref<Eigen::VectorXd> S,
                                              Eigen::Ref<Eigen::VectorXd> LI, double &avgcomp,
                                              double &mincomp, double &maxcomp,
                                              const SolverContext &ctx) const {
    // Keep the exact Eigen .sum()/minCoeff()/maxCoeff() reduction expressions
    // over the slack pairs unchanged. avgcomp feeds mu (see mpc_mu/loqo_mu call
    // sites), so a hand-fused loop that reorders the sum could perturb the
    // reduction by a ULP and change iterates -- forbidden. The
    // buffer hoist removed the per-call heap allocation of StLI without touching
    // that ordering, and the variable-bound extension below likewise leaves it
    // alone: the bound pairs are reduced SEPARATELY and combined by count, never
    // folded into this reduction.
    //
    // The emptiness guard is new and is not a behaviour change on any path that
    // existed before: this function was only ever called with inequality
    // constraints present. It exists because a problem whose only barrier terms
    // are variable-bound terms reaches here with no slack block at all, and the
    // reductions below are undefined on an empty vector.
    int base_count = 0;
    if (S.size() > 0) {
        ctx.stli_scratch_.resize(S.size());
        ctx.stli_scratch_ = S.cwiseProduct(LI);
        const double sum = ctx.stli_scratch_.sum();
        detail::extreme_pairs(ctx.stli_scratch_, sum, mincomp, maxcomp);
        avgcomp = sum / double(ctx.stli_scratch_.size());
        base_count = static_cast<int>(ctx.stli_scratch_.size());
    }

    // Variable-bound pairs join the account the barrier oracles and the barrier
    // residual read: a bounded variable's (x-l)*z_L and (u-x)*z_U are
    // complementarity products in exactly the sense s*lambda is, and mu has to
    // be driven by all of them or the bounded coordinates never centre. Dead on
    // a problem with no bound set.
    if (ctx.bounds_)
        detail::augment_bound_complementarity(X, *ctx.bounds_, *ctx.bound_duals_, base_count,
                                              avgcomp, mincomp, maxcomp);
}

double ClassicAdaptiveGovernor::barrier_objective(Eigen::Ref<Eigen::VectorXd> S, double mu,
                                                  const SolverContext &ctx) const {
    return detail::barrier_objective(S, mu, ctx.inequal_cons_);
}

void ClassicAdaptiveGovernor::barrier_gradient(Eigen::Ref<Eigen::VectorXd> S,
                                               Eigen::Ref<Eigen::VectorXd> LI, double mu,
                                               Eigen::Ref<Eigen::VectorXd> AGS) const {
    detail::barrier_gradient(S, LI, mu, AGS);
}

void ClassicAdaptiveGovernor::barrier_gradient(Eigen::Ref<Eigen::VectorXd> LI,
                                               Eigen::Ref<Eigen::VectorXd> AGS) const {
    AGS = LI;
}

double ClassicAdaptiveGovernor::loqo_mu(double avgcomp, double mincomp, double sigma_min) const {
    double eta = mincomp / avgcomp;
    double sigmat = .1 * std::pow(0.05 * (1.0 - eta) / eta, 3);
    double sigma = std::min(0.8, std::abs(sigmat));
    // The experimental `ipm.free_mu_sigma_min` (0 = off, then this is the v0.2.0 oracle token for
    // token): the constant term gamma of Nocedal, Waechter & Waltz 2009's safeguard
    // sigma_min = max(gamma, mu_min n / x'z) (Ipopt's quality-function oracle: sigma_min 1e-6).
    // Its other term is the caller's clamp mu >= barrier_min. At xi = 1 -- every product equal,
    // which the mu0/d multiplier start produces -- the LOQO sigma is exactly 0.
    if (sigma_min > 0.0) [[unlikely]]
        sigma = std::max(sigma, sigma_min);
    return sigma * avgcomp;
}

double ClassicAdaptiveGovernor::mpc_mu(Eigen::Ref<Eigen::VectorXd> X, Eigen::Ref<Eigen::VectorXd> S,
                                       Eigen::Ref<Eigen::VectorXd> LI, double avgcomp,
                                       double mincomp, const SolverContext &ctx) const {
    // The PROBE predictor recomputes complementarity on the predictor point from
    // the ORIGINAL slack/multiplier pairs only (no elastic augmentation), so the
    // ratio (navgcomp/avgcomp)³ would drive mu toward its floor during a nested
    // restoration phase. Under a free (classic_adaptive) governor that collapse is
    // avoided by construction: the alg_impl seam routes the in-phase barrier
    // update to BarrierGovernor::update_barrier_monotone (Ipopt's default
    // restoration mu_strategy) whenever the governor lacks its own safeguard, so
    // this free-mode predictor is UNREACHABLE while nested-active under such a
    // governor. Under the monitored governor it is reachable only inside that
    // governor's own guarded free mode, where the monitor forces a monotone
    // fallback on stall (and avgcomp/mincomp carry the elastic complementarity).
    //
    // The VARIABLE-BOUND pairs, by contrast, are augmented on both sides of the
    // ratio: `avgcomp` carries them (the caller's complementarity() call) and so
    // does `navgcomp` below, since X is the predictor point's primal block. The
    // two are therefore taken over the same pair set. What the predictor's bound
    // pairs do NOT carry is a probed multiplier -- the affine bound-dual step is
    // not formed here, so they pair the predictor's x against the CURRENT z (the
    // slack pairs, whose multipliers live in the KKT vector, are fully probed).
    // The bound distances still move, so the ratio still sees the bounded
    // coordinates; it just sees them at half the sensitivity. Disclosed rather
    // than fixed here because forming the affine bound-dual step inside a
    // governor documented as stateless needs a home for its scratch, and the
    // shipped default barrier mode is LOQO, which never reaches this oracle.
    double navgcomp = 0;
    double nmincomp = 0;
    double nmaxcomp = 0;
    this->complementarity(X, S, LI, navgcomp, nmincomp, nmaxcomp, ctx);
    return std::pow(navgcomp / avgcomp, 3) * avgcomp;
}

// Verbatim today's ipm_solver.cpp barmode switch (the former `if (inequal_cons_ > 0)`
// body). The guard stays at the alg_impl call site, but it is no longer an
// inequality-count guard: it fires when there is ANY barrier term to drive, so
// this function must NOT assume inequal_cons_ > 0. It does not need to -- the
// slack-block work below is empty-safe by construction (the barrier objective
// sums nothing, the dual gradient writes an empty segment, and the oracles read
// the aggregates the bound pairs populate) -- but slack-block code added here in
// future has to be written for a possibly-empty block. The predictor's
// alphap/alphad are locals here (discarded — see the divergence-path note in the
// header). `current` is ignored and `mu_event` is never written (free mode only;
// see the header).
double ClassicAdaptiveGovernor::update_barrier(
    IpmBarrierMode barmode, double mu_in, double avgcomp, double mincomp, Eigen::VectorXd &XSL,
    Eigen::VectorXd &RHS, Eigen::VectorXd &DXSL, Eigen::VectorXd &Temp,
    GlobalizationMechanism &mechanism, SolverContext &ctx, double &barr_obj,
    const IpmIterate & /*current*/, bool & /*mu_event*/) {
    KktVector v_xsl = kkt_view(XSL, ctx);
    KktVector v_rhs = kkt_view(RHS, ctx);
    KktVector v_temp = kkt_view(Temp, ctx);

    double mu = mu_in;
    double alphap = 1.0; // predictor fraction-to-boundary steps — discarded (see header).
    double alphad = 1.0;

    switch (barmode) {
    case IpmBarrierMode::kProbe:
        this->barrier_gradient(v_xsl.iq_lmults(), v_rhs.dual_grad());
        // Solve straight into DXSL, then negate in place (elementwise,
        // alias-safe) -- the same order the main step solve keeps, so the
        // arithmetic is unchanged and no kkt_dim_-sized temporary appears.
        // Unguarded by the dense residual check: it only selects mu, and the step
        // guard then checks this same factorization.
        ctx.kkt_solver_.solve(RHS, DXSL);
        DXSL = -DXSL;
        // The affine probe's far slack pairs: the same recovery as the real step
        // (barrier_math.h, kFarSlackWidth), against the affine slack rows (R = LI).
        if (ctx.inequal_cons_ > 0) {
            KktVector v_dxsl = kkt_view(DXSL, ctx);
            detail::recover_far_slack_multiplier_steps(v_xsl.slacks(), v_xsl.iq_lmults(),
                                                       v_rhs.dual_grad(), v_dxsl.slacks(),
                                                       v_dxsl.iq_lmults());
        }
        mechanism.max_primal_dual_step(XSL, DXSL, ctx.opts_.fraction_to_boundary, alphap, alphad,
                                       ctx);
        Temp = XSL + DXSL;
        mu = this->mpc_mu(v_temp.primals(), v_temp.slacks(), v_temp.iq_lmults(), avgcomp, mincomp,
                          ctx);

        break;
    case IpmBarrierMode::kLoqo:
        mu = this->loqo_mu(avgcomp, mincomp, ctx.free_mu_sigma_min_);
        break;
    default:
        throw std::invalid_argument("Unknown BarrierMode");
    }

    mu = std::max(mu, ctx.barrier_min());
    mu = std::min(mu, ctx.opts_.barrier_max);
    barr_obj = this->barrier_objective(v_xsl.slacks(), mu, ctx);
    this->barrier_gradient(v_xsl.slacks(), v_xsl.iq_lmults(), mu, v_rhs.dual_grad());
    return mu;
}

// BarrierGovernor::update_barrier_monotone — the monotone (Fiacco-McCormick)
// barrier schedule forced while a nested l1 feasibility-restoration phase is
// active, transcribing Ipopt's default restoration mu_strategy. Non-virtual and
// shared by every governor: the configured free-mode oracle is bypassed for the
// duration of the phase (see the rationale on the declaration in
// barrier_governor.h). Reuses MonitoredBarrierGovernor's pure static
// Fiacco-McCormick helpers — the same safeguarded rule the monitored governor
// runs in its own monotone mode — so the two paths share one arithmetic.
double BarrierGovernor::update_barrier_monotone(double mu_in, Eigen::VectorXd &XSL,
                                                Eigen::VectorXd &RHS, SolverContext &ctx,
                                                double &barr_obj, const IpmIterate &current,
                                                bool &mu_event) {
    double mu = mu_in;
    mu_event = false;

    // Advance mu only when the restoration barrier subproblem is sufficiently
    // solved — the Fiacco-McCormick gate (monitored_governor.h (6)): advance iff
    // barrier_subproblem_error <= kBarrierTolFactor · mu. barrier_subproblem_error
    // reads barr_inf_, into which the elastic complementarity is folded while
    // nested-active, so the gate cannot fire while the elastics are still at
    // restoration scale — mu stays anchored at the entry resto_mu until they
    // shrink. Never decrease mu unconditionally.
    const double sub_err = MonitoredBarrierGovernor::barrier_subproblem_error(current);
    if (sub_err <= kBarrierTolFactor * mu_in) {
        const double new_mu = MonitoredBarrierGovernor::fiacco_mccormick_mu(
            mu_in, effective_complementarity_tol(ctx.opts_), ctx.opts_.common.optimality_tol,
            ctx.opts_.barrier_min, ctx.opts_.barrier_max);
        if (new_mu < mu_in) {
            mu = new_mu;     // advance (a new barrier subproblem)
            mu_event = true; // -> acceptance per-subproblem reset
        }
    }

    // Log-barrier objective/dual-gradient tail at the resulting mu — the same
    // segments (slacks/iq_lmults on XSL, dual_grad on RHS) and the same
    // arithmetic the free-mode common tail writes.
    auto slacks = XSL.segment(ctx.primal_vars_, ctx.slack_vars_);
    auto iq_lmults = XSL.tail(ctx.inequal_cons_);
    auto dual_grad = RHS.segment(ctx.primal_vars_, ctx.slack_vars_);
    double psi = 0.0;
    for (int k = 0; k < ctx.inequal_cons_; ++k) {
        psi += -mu * std::log(slacks[k]);
    }
    barr_obj = psi;
    dual_grad = iq_lmults - mu * slacks.cwiseInverse();
    return mu;
}

namespace {
// A recovery link that got a trial direction accepted commits it exactly this
// way: the trial direction and its step length replace DXSL/alpha (alg_impl's
// `XSL += alpha*DXSL` then applies them), and Citer is stamped so the recorded
// iterate reflects the taken step rather than the rejected one. SocRecovery and
// ExtendedBacktrackRecovery ran identical copies of this block.
void commit_recovered_step(Eigen::VectorXd &DXSL, double &alpha, IpmIterate &Citer,
                           const Eigen::VectorXd &dxsl_trial, double alpha_trial,
                           const IpmIterate &trial_iter) {
    DXSL = dxsl_trial;
    alpha = alpha_trial;
    Citer.accepted = true;
    Citer.ls_iters = trial_iter.ls_iters;
    Citer.merit_val = trial_iter.merit_val;
}
} // namespace

// SocRecovery — second-order correction (Wächter & Biegler 2006, §2.4). Only
// reached when SOC is enabled (max_soc_ > 0, so rebuild_globalization_
// components() built a SocRecovery)
// AND the line search rejected a usable step (the recovery-dispatch gate). See
// detail/ipm/globalization/soc.h for the algorithm overview and the trigger/termination
// predicates driven below.

void SocRecovery::eval_trial_constraints(SolverContext &ctx, double obj_scale,
                                         const Eigen::VectorXd &XSL, const Eigen::VectorXd &dir,
                                         double alpha, Eigen::VectorXd &xsl2_scratch,
                                         Eigen::VectorXd &cons_out) {
    const int pv = ctx.primal_vars_;
    const int sv = ctx.slack_vars_;
    const int ec = ctx.equal_cons_;
    const int ic = ctx.inequal_cons_;

    xsl2_scratch = XSL + alpha * dir;

    double val = 0.0;
    cons_out.setZero();
    ctx.nlp_->assemble(
        CandidatePoint{detail::declaration_primals(*ctx.nlp_, ctx.declaration_primals_scratch_,
                                                   xsl2_scratch.head(pv)),
                       detail::no_multipliers(), detail::no_multipliers(), obj_scale},
        kRequestObjectiveAndConstraints, KktScatterView{},
        detail::residual_rhs_scatter_view(*ctx.nlp_, val, cons_out.data(),
                                          cons_out.data() + (cons_out.size() - ic), ec, ic));
    screen_trial_values(val, cons_out.head(cons_out.size() - ic), cons_out.tail(ic));

    // Slack reset on the inequality block against the trial slacks — the same
    // convention ClassicMeritAcceptance::apply_reset_slacks / alg_impl's RHS
    // assembly use, so cons_out is directly comparable to RHS.all_cons().
    // Under the experimental `ipm.slack_reset_rule` the rule the iteration top applies (no
    // correction runs inside a nested phase, so no elastic shift).
    auto S = xsl2_scratch.segment(pv, sv);
    auto FXI = cons_out.tail(ic);
    detail::complete_slack_residuals(S, FXI, sv, ctx.opts_.advanced.negative_slack_reset,
                                     ctx.slack_reset_rule_, nullptr, ctx.slack_relaxation_);
}

RecoveryChain::Action SocRecovery::on_step_rejected(
    IpmIterate &Citer, const std::vector<IpmIterate> &iters, SolverContext &ctx,
    AcceptanceStrategy &acceptance, GlobalizationMechanism &mechanism, IpmLineSearchMode lsmode,
    double obj_scale, double mu, double prim_obj, double barr_obj, Eigen::VectorXd &XSL,
    Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2, Eigen::VectorXd &RHS, Eigen::VectorXd &RHS2,
    double &alpha, double &alphap, double &alphad, Index &soc_steps, int & /*resolved_depth*/,
    Index & /*watchdog_activations*/) {
    // Under the experimental `ipm.line_search_alpha_min` the main ladder ran the corrections
    // right after its first trial (ctx.early_soc_): never a second time after the ladder.
    if (ctx.early_soc_ != nullptr)
        return Action::kAcceptAsIs;
    return correct_first_trial(Citer, iters, ctx, acceptance, mechanism, lsmode, obj_scale, mu,
                               prim_obj, barr_obj, XSL, DXSL, XSL2, RHS, RHS2, alpha, alphap,
                               alphad, soc_steps);
}

RecoveryChain::Action SocRecovery::correct_first_trial(
    IpmIterate &Citer, const std::vector<IpmIterate> &iters, SolverContext &ctx,
    AcceptanceStrategy &acceptance, GlobalizationMechanism &mechanism, IpmLineSearchMode lsmode,
    double obj_scale, double mu, double prim_obj, double barr_obj, Eigen::VectorXd &XSL,
    Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2, Eigen::VectorXd &RHS, Eigen::VectorXd &RHS2,
    double &alpha, double &alphap, double &alphad, Index &soc_steps) {
    const int max_soc = ctx.opts_.advanced.max_second_order_corrections;
    if (max_soc <= 0)
        return Action::kAcceptAsIs; // defensive: SocRecovery is only built when max_soc_ > 0.

    // No second-order correction inside a nested l1 restoration phase: Waechter & Biegler 2006
    // Sec. 3.3.1 does not use one there, and a corrected direction would need the elastic steps
    // recovered from its corrected multiplier step (recover_elastic_steps), which a correction on
    // the live factorization does not compute -- it would test and commit corrected x, y with the
    // rejected direction's n, p, z step. The rejected step stands for the rest of the chain.
    if (ctx.restoration_ && ctx.restoration_->is_active() && ctx.restoration_->is_nested())
        return Action::kAcceptAsIs;

    const int ncons = ctx.equal_cons_ + ctx.inequal_cons_;

    // Current-iterate constraint violation, in the SAME norm the driving line
    // search records into theta_at_first_rejection_ so the trigger compares like
    // with like. The classic merit path records the squared-L2 all_cons penalty
    // (test.l2_ / TestL2Pen); the generic path (filter / funnel / modern merit)
    // records the L1 merit norm ‖c‖₁ (generic_line_search's theta_t). Selecting
    // the norm by drives_classic_path() keeps the classic path byte-identical
    // (squaredNorm, unchanged) while making the generic trigger dimensionally
    // consistent. RHS's inequality block already carries the merit slack reset
    // (see the RHS assembly in ipm_solver.cpp).
    const auto current_cons = RHS.tail(ncons);
    const double current_infeasibility = acceptance.drives_classic_path()
                                             ? current_cons.squaredNorm()
                                             : current_cons.template lpNorm<1>();
    if (!soc_should_trigger(Citer, current_infeasibility))
        return Action::kAcceptAsIs;

    // Snapshot the fraction-to-boundary lengths so a rejected correction leaves
    // no diagnostic residue: only an accepted (kRetry) correction keeps the
    // corrected step's alphap/alphad.
    const double alphap_orig = alphap;
    const double alphad_orig = alphad;
    // The native-bound multipliers' direction belongs to the direction under test: each corrected
    // direction recomputes it from its own unscaled dx (at the step's mu, as the main step does)
    // before the fraction-to-boundary rule reads it, and the commit takes it. Restored when no
    // correction is accepted, so the rejected step keeps its own.
    const bool bounded = ctx.bounds_ != nullptr && ctx.bound_duals_ != nullptr;
    const Eigen::VectorXd dz_lower_orig = bounded ? ctx.bound_duals_->dz_lower_ : Eigen::VectorXd();
    const Eigen::VectorXd dz_upper_orig = bounded ? ctx.bound_duals_->dz_upper_ : Eigen::VectorXd();

    // Correction-loop scratch (local — SocRecovery holds no state).
    Eigen::VectorXd rhs_soc(RHS.size());
    Eigen::VectorXd dxsl_soc(DXSL.size());
    Eigen::VectorXd trial_cons(ncons);

    // Accumulated corrected constraint block c_soc. Seed from the first rejected
    // trial (paper: c_soc = alpha_0*c_k + c(x_k + alpha_0*d_k); the classic first
    // trial used alpha_0 = 1 on the already fraction-to-boundary-scaled DXSL).
    Eigen::VectorXd c_soc(ncons);
    try {
        eval_trial_constraints(ctx, obj_scale, XSL, DXSL, 1.0, XSL2, trial_cons);
    } catch (const EvaluationError &e) {
        note_eval_error(ctx.eval_errors_, e.what());
        // The correction seed cannot be evaluated; there is no point starting
        // the SOC procedure. Fall back to the ladder-exhaustion path. alphap /
        // alphad are still at their snapshot values here (only do_correction
        // mutates them), so this early return needs no restore.
        return Action::kAcceptAsIs;
    }
    // Under the experimental `ipm.line_search_alpha_min` the correction follows W&B 2006 A-5.5 to
    // A-5.9 (Ipopt TrySecondOrderCorrection): the seed is (27) with the first trial's primal
    // fraction-to-boundary step alpha_{k,0} (alphap; DXSL already carries it), each corrected
    // point x_soc = x_k + alpha_soc d_cor is tested ONCE at its own step (28) -- never a ladder on
    // the corrected direction -- and the next correction accumulates
    // c_soc <- alpha_soc c_soc + c(x_soc) at that tested point. Off: the v0.2.0 correction.
    const bool paper_soc = ctx.alpha_min_ladder_;
    if (paper_soc)
        c_soc = primal_step_fraction(ctx, alphap_orig, alphad_orig) * RHS.tail(ncons) + trial_cons;
    else
        c_soc = RHS.tail(ncons) + trial_cons;
    // Under the key every corrected point is tested against the ORIGINAL direction's first trial
    // step alpha_{k,0} and its slope per unit step (W&B 2006 Sec. 2.4 after Eq. (28): (19) and
    // (20) keep alpha_{k,0} and grad phi^T d_k; Ipopt TrySecondOrderCorrection passes
    // alpha_primal_test and keeps reference_gradBarrTDelta_): the main ladder's own slope, on the
    // same RHS and the original DXSL, divided by alpha_{k,0}.
    double reference_step = 0.0;
    double reference_slope = 0.0;
    if (paper_soc) {
        reference_step = primal_step_fraction(ctx, alphap_orig, alphad_orig);
        Eigen::VectorXd grad_scratch;
        const KktVector v_rhs(RHS, ctx.primal_vars_, ctx.slack_vars_, ctx.equal_cons_,
                              ctx.inequal_cons_);
        const KktVector v_dxsl(DXSL, ctx.primal_vars_, ctx.slack_vars_, ctx.equal_cons_,
                               ctx.inequal_cons_);
        const double scaled = ctx.barrier_model_slope_
                                  ? barrier_model_slope(ctx, mu, XSL, DXSL, grad_scratch)
                                  : v_rhs.prim_dual_grad().dot(v_dxsl.primals_slacks());
        reference_slope = reference_step > 0.0 ? scaled / reference_step : scaled;
    }

    auto do_correction = [&](int /*correction_index*/, double /*prev_violation*/) {
        // Corrected RHS: reuse the factored RHS (objective block unchanged) and
        // overwrite only the constraint block with the accumulated c_soc.
        rhs_soc = RHS;
        rhs_soc.tail(ncons) = c_soc;

        // Correction on the LIVE factorization — one back-substitution, no
        // refactor. Same sign convention as the main step (DXSL = -solve(RHS)).
        ctx.kkt_solver_.solve(rhs_soc, dxsl_soc);
        dxsl_soc = -dxsl_soc;
        if (!std::isfinite(dxsl_soc.squaredNorm()))
            return SocCorrectionOutcome{false, std::numeric_limits<double>::infinity()};
        // Far slack pairs: the same multiplier recovery as the main step
        // (barrier_math.h, kFarSlackWidth); the corrected RHS keeps its slack rows.
        if (ctx.inequal_cons_ > 0) {
            const int pv = ctx.primal_vars_;
            const int sv = ctx.slack_vars_;
            const int ic = ctx.inequal_cons_;
            detail::recover_far_slack_multiplier_steps(XSL.segment(pv, sv), XSL.tail(ic),
                                                       rhs_soc.segment(pv, sv),
                                                       dxsl_soc.segment(pv, sv), dxsl_soc.tail(ic));
        }

        if (bounded)
            detail::bound_dual_direction(XSL.head(ctx.primal_vars_),
                                         dxsl_soc.head(ctx.primal_vars_), *ctx.bounds_,
                                         *ctx.bound_duals_, mu);

        // Fraction-to-boundary scale the corrected direction, exactly as the
        // main step path scales DXSL before its backtrack (mechanism's shared
        // entry point, under the guard compute_step applies outside a nested
        // restoration phase, the only place a correction runs): there are
        // inequality slacks to keep positive, OR the problem declares variable
        // bounds. A corrected direction is committed in place of
        // the rejected one, so it has to be held to the same bounds the
        // rejected one was -- which is the whole reason the scaling lives behind
        // one shared entry point rather than being re-derived here.
        double alpha_soc_ftb = 1.0;
        if (ctx.inequal_cons_ > 0 || ctx.bounds_) {
            mechanism.max_primal_dual_step(XSL, dxsl_soc, ctx.fraction_to_boundary_, alphap, alphad,
                                           ctx);
            alpha_soc_ftb = primal_step_fraction(ctx, alphap, alphad);
        }

        // Re-run the full acceptance backtrack on the corrected direction,
        // through the mechanism so the SAME acceptance criteria the ordinary
        // step faced are applied to the corrected trial — the classic merit
        // test on the classic path, or the generic
        // AcceptanceStrategy::is_iterate_acceptable surface (filter / funnel /
        // modern merit) on the generic path. A fresh IpmIterate captures the
        // verdict and, on rejection, the first corrected trial's infeasibility
        // (theta_at_first_rejection_, in the driving path's own norm) without
        // clobbering Citer's recorded signals.
        // Under the key the test sees the one corrected point (single_trial_).
        IpmIterate trial_iter;
        ctx.single_trial_ = paper_soc;
        ctx.soc_reference_step_ = reference_step;
        ctx.soc_reference_slope_ = reference_slope;
        const double alpha_soc = mechanism.run_acceptance_backtrack(
            lsmode, obj_scale, mu, prim_obj, barr_obj, XSL, dxsl_soc, XSL2, RHS, RHS2, acceptance,
            trial_iter, iters, ctx);
        ctx.single_trial_ = false;
        ctx.soc_reference_step_ = 0.0;
        ctx.soc_reference_slope_ = 0.0;

        if (trial_iter.accepted) {
            commit_recovered_step(DXSL, alpha, Citer, dxsl_soc, alpha_soc, trial_iter);
            return SocCorrectionOutcome{true, 0.0};
        }

        // Rejected. Without an infeasibility reading (theta < 0) SOC cannot
        // measure progress; stop.
        const double trial_violation = trial_iter.theta_at_first_rejection;
        if (trial_violation < 0.0)
            return SocCorrectionOutcome{false, std::numeric_limits<double>::infinity()};

        // Accumulate for a possible next round:
        // c_soc <- alpha_soc*c_soc + c(x_k + alpha_soc*d_soc).
        // An un-evaluable accumulation point leaves no corrected constraint block
        // to carry forward: end the correction loop with the same signal the
        // non-finite direction guard above uses.
        // Under the key: at the tested point x_soc (the whole fraction-to-boundary scaled
        // dxsl_soc), weighted by its step alpha_soc (A-5.9); off, at the v0.2.0 ladder's return.
        try {
            eval_trial_constraints(ctx, obj_scale, XSL, dxsl_soc, paper_soc ? 1.0 : alpha_soc, XSL2,
                                   trial_cons);
        } catch (const EvaluationError &e) {
            note_eval_error(ctx.eval_errors_, e.what());
            return SocCorrectionOutcome{false, std::numeric_limits<double>::infinity()};
        }
        c_soc = (paper_soc ? alpha_soc_ftb : alpha_soc) * c_soc + trial_cons;
        return SocCorrectionOutcome{false, trial_violation};
    };

    // The first kappa_soc test reads the rejected first trial's violation, Ipopt's reference;
    // W&B 2006 A-5.5 reads theta(x_k) (soc_run_loop's doc).
    const Action action =
        soc_run_loop(Citer.theta_at_first_rejection, max_soc, soc_steps, do_correction);

    if (action != Action::kRetry) {
        // Reverting to the originally-rejected step: restore the diagnostic
        // fraction-to-boundary lengths (DXSL/alpha were never touched on a
        // rejected correction).
        alphap = alphap_orig;
        alphad = alphad_orig;
        if (bounded) {
            ctx.bound_duals_->dz_lower_ = dz_lower_orig;
            ctx.bound_duals_->dz_upper_ = dz_upper_orig;
        }
    }
    return action;
}

// ExtendedBacktrackRecovery — see watchdog.h's file docstring, "Extended
// backtracking" section, for the exact mechanics (why scaling DXSL by the
// live alpha and re-driving run_acceptance_backtrack reproduces the SAME
// ladder with no redundant re-test and no new math).
RecoveryChain::Action ExtendedBacktrackRecovery::on_step_rejected(
    IpmIterate &Citer, const std::vector<IpmIterate> &iters, SolverContext &ctx,
    AcceptanceStrategy &acceptance, GlobalizationMechanism &mechanism, IpmLineSearchMode lsmode,
    double obj_scale, double mu, double prim_obj, double barr_obj, Eigen::VectorXd &XSL,
    Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2, Eigen::VectorXd &RHS, Eigen::VectorXd &RHS2,
    double &alpha, double & /*alphap*/, double & /*alphad*/, Index & /*soc_steps*/,
    int & /*resolved_depth*/, Index & /*watchdog_activations*/) {
    const int max_extended = ctx.opts_.advanced.max_extended_backtracks;
    if (max_extended <= 0)
        return Action::kAcceptAsIs; // defensive: only built when ls_extended_iters_ > 0.
    // Under the experimental `ipm.line_search_alpha_min` the ordinary ladder already ran down to
    // the strategy's minimum step: continuing it would test steps below α_min. Inert.
    if (ctx.alpha_min_ladder_)
        return Action::kAcceptAsIs;

    // Extended backtracking is a pure α-schedule extension — acceptance-
    // strategy-neutral. It re-drives the acceptance backtrack (through the
    // mechanism, so the SAME acceptance criteria apply on the classic and the
    // generic paths) on the SAME rejected direction, further scaled. `scale`
    // continues the SAME ladder from the live alpha (compute_step's return
    // value, passed in as `alpha`) — NOT a restart at 1.0. DXSL itself is never
    // touched here (only read): the direction that was rejected is the SAME
    // direction extended backtracking keeps testing at smaller alpha, exactly
    // like the classic loop's own internal divisions do.
    Eigen::VectorXd dxsl_ext(DXSL.size());
    double scale = alpha;
    // An active nested phase's elastic pairs are part of the direction: their fractions take the
    // same extra scale for every trial and the commit, and are restored if nothing is accepted.
    const bool nested = ctx.nested_ls_ != nullptr && ctx.restoration_ &&
                        ctx.restoration_->is_active() && ctx.restoration_->is_nested();
    const double primal_fraction_orig = nested ? ctx.nested_ls_->primal_fraction : 1.0;
    const double dual_fraction_orig = nested ? ctx.nested_ls_->dual_fraction : 1.0;
    for (int i = 0; i < max_extended; ++i) {
        dxsl_ext = scale * DXSL;
        if (nested) {
            ctx.nested_ls_->primal_fraction = scale * primal_fraction_orig;
            ctx.nested_ls_->dual_fraction = scale * dual_fraction_orig;
        }
        IpmIterate trial_iter;
        const double alpha_result = mechanism.run_acceptance_backtrack(
            lsmode, obj_scale, mu, prim_obj, barr_obj, XSL, dxsl_ext, XSL2, RHS, RHS2, acceptance,
            trial_iter, iters, ctx);
        if (trial_iter.accepted) {
            // The accepted step is still the original direction, further scaled.
            commit_recovered_step(DXSL, alpha, Citer, dxsl_ext, alpha_result, trial_iter);
            return Action::kRetry;
        }
        // Not accepted: run_acceptance_backtrack's own internal loop
        // (classic_line_search or generic_line_search, whichever the
        // acceptance strategy drives) already divided down to the next
        // untested rung (relative to dxsl_ext); carry that forward as the
        // next external trial's absolute scale.
        scale = alpha_result * scale;
    }
    if (nested) {
        ctx.nested_ls_->primal_fraction = primal_fraction_orig;
        ctx.nested_ls_->dual_fraction = dual_fraction_orig;
    }
    return Action::kAcceptAsIs; // extended budget exhausted: take the original rejected step.
}

// WatchdogRecovery — drives WatchdogState against the real working set. See
// watchdog.h's file docstring, "Watchdog" section, for the full semantics.
RecoveryChain::Action WatchdogRecovery::on_step_rejected(
    IpmIterate &Citer, const std::vector<IpmIterate> &iters, SolverContext &ctx,
    AcceptanceStrategy &acceptance, GlobalizationMechanism &mechanism, IpmLineSearchMode lsmode,
    double obj_scale, double mu, double prim_obj, double barr_obj, Eigen::VectorXd &XSL,
    Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2, Eigen::VectorXd &RHS, Eigen::VectorXd &RHS2,
    double &alpha, double &alphap, double &alphad, Index &soc_steps, int &resolved_depth,
    Index &watchdog_activations) {
    progress_unresolved_ = false;
    // Never inside a nested l1 restoration phase: its iterate carries the elastic pairs (n, p and
    // their multipliers), which neither the snapshot nor the revert holds, and the phase is its
    // own problem (Ipopt's restoration runs its own line search, never the outer watchdog). The
    // chain is reset at the phase's entry and exit, so no window spans either.
    if (ctx.restoration_ != nullptr && ctx.restoration_->is_active() &&
        ctx.restoration_->is_nested())
        return inner_->on_step_rejected(Citer, iters, ctx, acceptance, mechanism, lsmode, obj_scale,
                                        mu, prim_obj, barr_obj, XSL, DXSL, XSL2, RHS, RHS2, alpha,
                                        alphap, alphad, soc_steps, resolved_depth,
                                        watchdog_activations);
    // Always-available proxy for "did the point improve" — see the file
    // docstring for why prim_obj + barr_obj (rather than a per-variant merit
    // value) is used here.
    const double merit = prim_obj + barr_obj;
    const WatchdogState::Outcome outcome = state_.record_rejected_iteration(mu, merit);

    switch (outcome) {
    case WatchdogState::Outcome::kAccumulate:
        // inner_ is enforced non-null at construction (see the class doc) --
        // no kAcceptAsIs/kRecoveryDepthUnresolved fallback branch is reachable
        // here.
        return inner_->on_step_rejected(Citer, iters, ctx, acceptance, mechanism, lsmode, obj_scale,
                                        mu, prim_obj, barr_obj, XSL, DXSL, XSL2, RHS, RHS2, alpha,
                                        alphap, alphad, soc_steps, resolved_depth,
                                        watchdog_activations);

    case WatchdogState::Outcome::kArmed:
        // Just armed: snapshot the pre-watchdog iterate (XSL as it stands
        // right now, before this iteration's relaxed-accepted step is
        // committed) so a later revert can restore it. The bound multipliers
        // are part of that iterate and are snapshotted with it. The dual state
        // pointer is wired unconditionally, so gate on the bound set itself:
        // off the bound path there are no multipliers worth copying.
        snapshot_xsl_ = XSL;
        if (ctx.bounds_)
            snapshot_bound_duals_ = *ctx.bound_duals_;
        // The slack-bound relaxations are kept lazily, by the first commit in the window that
        // relaxes a bound (note_slack_relaxation).
        slack_relaxation_saved_ = false;
        ++watchdog_activations;
        [[fallthrough]];
    case WatchdogState::Outcome::kTrialRelax:
        Citer.accepted = true;
        resolved_depth = kRecoveryDepthWatchdog;
        return Action::kAcceptAsIs;

    case WatchdogState::Outcome::kTrialProgress:
        // Progress observed: the emergency is over, hand this rejection back
        // to the wrapped chain for its normal treatment. inner_ is enforced
        // non-null at construction (see the class doc) -- no
        // kAcceptAsIs/kRecoveryDepthUnresolved fallback branch is reachable
        // here. The iterate is still the window's last relaxed trial point: a
        // restoration entry this iteration cancels to the snapshot.
        progress_unresolved_ = true;
        return inner_->on_step_rejected(Citer, iters, ctx, acceptance, mechanism, lsmode, obj_scale,
                                        mu, prim_obj, barr_obj, XSL, DXSL, XSL2, RHS, RHS2, alpha,
                                        alphap, alphad, soc_steps, resolved_depth,
                                        watchdog_activations);

    case WatchdogState::Outcome::kTrialRevert:
        // Window exhausted with no progress: revert XSL to the snapshot and
        // leave DXSL/alpha at zero so alg_impl's XSL += alpha*DXSL commit is
        // a no-op on the already-reverted iterate. DXSL is zeroed BEFORE the
        // XSL assignment (not after): XSL/DXSL are threaded through this
        // interface as independent Eigen::VectorXd& parameters, but nothing
        // in the contract (recovery_chain.h) forbids a caller from binding
        // them to the same underlying storage, and the snapshot write is the
        // one that must be the LAST write standing on that storage -- a
        // caller-supplied test double exercising exactly this aliasing is
        // what caught the ordering bug this comment now documents.
        DXSL.setZero();
        XSL = snapshot_xsl_;
        // The bound multipliers revert with the primals they belong to. Without
        // this the discarded trajectory's z survives into Sigma and the dual
        // infeasibility, and the kappa_sigma clamp is far too loose to pull it
        // back. The dz vectors are left alone: the caller's commit applies
        // alpha * alphad = 0 of them, so they never reach the reverted state.
        if (ctx.bounds_)
            *ctx.bound_duals_ = snapshot_bound_duals_;
        // And the slack-bound relaxations the window's commits made.
        restore_slack_relaxation(ctx);
        alpha = 0.0;
        Citer.accepted = true;
        resolved_depth = kRecoveryDepthWatchdog;
        return Action::kRetry;
    }
    throw std::logic_error(
        "WatchdogRecovery::on_step_rejected: unreachable WatchdogState::Outcome");
}

bool WatchdogRecovery::cancel_watchdog(Eigen::VectorXd &XSL, SolverContext &ctx) {
    if (!state_.armed() && !progress_unresolved_)
        return false;
    // Ipopt StopWatchDog: the reference iterate becomes the current one (primals and every
    // multiplier) and the method goes on from there -- a restoration phase, if one is still
    // needed, starts at the reference point. The bound multipliers revert with the primals, as
    // on kTrialRevert; the snapshot never spans a nested phase (no window opens inside one and
    // the chain is reset at its entry), so there are no elastic pairs to restore.
    XSL = snapshot_xsl_;
    if (ctx.bounds_)
        *ctx.bound_duals_ = snapshot_bound_duals_;
    restore_slack_relaxation(ctx);
    state_.reset();
    progress_unresolved_ = false;
    return true;
}

void WatchdogRecovery::restore_slack_relaxation(SolverContext &ctx) {
    if (!slack_relaxation_saved_)
        return;
    slack_relaxation_saved_ = false;
    if (ctx.slack_relaxation_store_ == nullptr)
        throw std::logic_error("WatchdogRecovery: a slack relaxation was noted but the context "
                               "carries no relaxation vector to restore it into");
    Eigen::VectorXd &relax = *ctx.slack_relaxation_store_;
    relax.swap(snapshot_slack_relaxation_);
    ctx.slack_relaxation_ = relax.size() > 0 ? relax.data() : nullptr;
}

// ChainedRecovery — tries SOC then extended backtracking (see watchdog.h's
// class doc for the ordering rationale), stamping resolved_depth with
// whichever link's index actually resolved the rejection.
RecoveryChain::Action ChainedRecovery::on_step_rejected(
    IpmIterate &Citer, const std::vector<IpmIterate> &iters, SolverContext &ctx,
    AcceptanceStrategy &acceptance, GlobalizationMechanism &mechanism, IpmLineSearchMode lsmode,
    double obj_scale, double mu, double prim_obj, double barr_obj, Eigen::VectorXd &XSL,
    Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2, Eigen::VectorXd &RHS, Eigen::VectorXd &RHS2,
    double &alpha, double &alphap, double &alphad, Index &soc_steps, int &resolved_depth,
    Index &watchdog_activations) {
    // Links in trial order, each paired with the depth it stamps when it resolves.
    // A null link is simply absent from the chain.
    const std::array<std::pair<RecoveryChain *, int>, 2> links = {
        std::pair<RecoveryChain *, int>{soc_.get(), kRecoveryDepthSoc},
        std::pair<RecoveryChain *, int>{extended_.get(), kRecoveryDepthExtended}};
    for (const auto &[link, depth] : links) {
        if (!link)
            continue;
        const Action action =
            link->on_step_rejected(Citer, iters, ctx, acceptance, mechanism, lsmode, obj_scale, mu,
                                   prim_obj, barr_obj, XSL, DXSL, XSL2, RHS, RHS2, alpha, alphap,
                                   alphad, soc_steps, resolved_depth, watchdog_activations);
        if (action != Action::kAcceptAsIs) {
            resolved_depth = depth;
            return action;
        }
    }
    resolved_depth = kRecoveryDepthUnresolved;
    return Action::kAcceptAsIs;
}

// FeasibilitySwitchRecovery — outermost link; converts a ladder-exhausted
// rejection into a feasibility-restoration mode-switch. See
// feasibility_switch_recovery.h for the design.

RecoveryChain::Action FeasibilitySwitchRecovery::on_step_rejected(
    IpmIterate &Citer, const std::vector<IpmIterate> &iters, SolverContext &ctx,
    AcceptanceStrategy &acceptance, GlobalizationMechanism &mechanism, IpmLineSearchMode lsmode,
    double obj_scale, double mu, double prim_obj, double barr_obj, Eigen::VectorXd &XSL,
    Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2, Eigen::VectorXd &RHS, Eigen::VectorXd &RHS2,
    double &alpha, double &alphap, double &alphad, Index &soc_steps, int &resolved_depth,
    Index &watchdog_activations) {
    // Delegate the whole rejection to the inner chain first.
    const Action inner =
        inner_->on_step_rejected(Citer, iters, ctx, acceptance, mechanism, lsmode, obj_scale, mu,
                                 prim_obj, barr_obj, XSL, DXSL, XSL2, RHS, RHS2, alpha, alphap,
                                 alphad, soc_steps, resolved_depth, watchdog_activations);

    // Only a ladder-exhausted rejection is a candidate for a feasibility
    // switch. kAcceptAsIs alone is NOT a sufficient discriminator: it is
    // overloaded. The watchdog's trial-acceptance path also returns kAcceptAsIs
    // — but it has RESOLVED the rejection (it stamped Citer.accepted_ = true and
    // wrote resolved_depth = kRecoveryDepthWatchdog), taking the relaxed step on
    // purpose. Only the ladder-exhaustion fallback returns kAcceptAsIs while
    // leaving resolved_depth at the caller-seeded kRecoveryDepthUnresolved (any
    // link that resolved sets its own depth). So the designed discriminator is
    // the depth out-parameter, not the Action: intercept only an UNRESOLVED
    // kAcceptAsIs. Anything else — a resolved kAcceptAsIs (watchdog), or a
    // kRetry/kSwitchToFeasibility/kGiveUp — passes through untouched, with the
    // resolved_depth it already set.
    if (inner != Action::kAcceptAsIs || resolved_depth != kRecoveryDepthUnresolved)
        return inner;

    // No restoration strategy configured, or already in restoration mode:
    // there is nothing to switch into. (Both are impossible while active,
    // since alg_impl re-enters iterations in feasibility mode — but guarding
    // keeps the link correct in isolation and under the unit tests.)
    if (ctx.restoration_ == nullptr || ctx.restoration_->is_active())
        return inner;

    // Current-iterate constraint violation: L1 norm of the KKT constraint block
    // (the [eq | iq] tail of RHS), the same measure alg_impl builds the
    // restoration reference from.
    const int ncons = ctx.equal_cons_ + ctx.inequal_cons_;
    const double constraint_violation = RHS.tail(ncons).template lpNorm<1>();

    // Under the experimental `ipm.line_search_alpha_min`, a nested strategy takes Ipopt's order
    // after a failed line search (BacktrackingLineSearch::FindAcceptableTrialPoint; W&B 2006
    // A-9 and §3.3.2): the watchdog stops first, then the soft restoration step is tried, and
    // only then the restoration entry with its almost-feasible guard. Off the key (below) the
    // guard and the budget come first, so the soft step never runs at a near-feasible point --
    // where a failed ladder (an objective whose evaluated decrease is below its noise, theta 0)
    // needs it most.
    if (ctx.alpha_min_ladder_ && ctx.restoration_->is_nested()) [[unlikely]] {
        if (inner_->cancel_watchdog(XSL, ctx)) {
            alpha = 0.0;
            Citer.accepted = true;
            resolved_depth = kRecoveryDepthWatchdog;
            return Action::kRetry;
        }
        if (++soft_counter_ <= kMaxSoftRestoIters) {
            resolved_depth = kRecoveryDepthRestoration;
            return Action::kSoftFeasibilityStep;
        }
        if (!ctx.restoration_->entry_permitted(constraint_violation, ctx))
            return inner;
        resolved_depth = kRecoveryDepthRestoration;
        return Action::kSwitchToFeasibility;
    }

    // Near-feasible guard + per-phase entry budget (RestorationStrategy::
    // entry_permitted). Either refusing keeps the inner take-as-is behavior.
    if (!ctx.restoration_->entry_permitted(constraint_violation, ctx))
        return inner;

    // A watchdog window still open on this iterate (closed this rejection on its progress
    // reading, the only way one reaches here) cancels instead: the iterate reverts to the
    // watchdog's reference point, nothing is committed (alpha = 0), and restoration, if still
    // warranted, is entered from the reference point at a later iteration (Ipopt: StopWatchDog
    // before any restoration call).
    if (inner_->cancel_watchdog(XSL, ctx)) {
        alpha = 0.0; // XSL is the reference point; the commit XSL += 0 * DXSL is a no-op
        Citer.accepted = true;
        resolved_depth = kRecoveryDepthWatchdog;
        return Action::kRetry;
    }

    // The ladder is exhausted and a real restoration episode is warranted. Both
    // the soft pre-stage and the full switch belong to the restoration recovery
    // bucket. This link mutates nothing; alg_impl performs the trial step (soft)
    // or the actual mode entry (switch).
    resolved_depth = kRecoveryDepthRestoration;

    // Soft feasibility pre-stage (nested restoration only). Before committing to
    // the full restoration switch, try the full fraction-to-boundary step on the
    // current search direction under alg_impl's primal-dual-error reduction test.
    // Escalate to the real switch after more than kMaxSoftRestoIters successive
    // soft iterations. The proximal switch has no pre-stage — it switches
    // directly. See the file docstring.
    if (ctx.restoration_->is_nested()) {
        ++soft_counter_;
        if (soft_counter_ <= kMaxSoftRestoIters)
            return Action::kSoftFeasibilityStep;
    }

    // Signal the switch. alg_impl's kSwitchToFeasibility case performs the actual
    // mode entry.
    return Action::kSwitchToFeasibility;
}

// SwitchingAcceptance — the shared Wächter–Biegler switching-condition
// skeleton (filter/funnel shared base). See detail/ipm/globalization/switching_acceptance.h
// for the full formulation; the code below is a direct transcription of the
// θ_min/θ_max derivation, the switching condition (Eq. 19), and the F-type
// Armijo test (Eq. 20) documented there.

void SwitchingAcceptance::reset() {
    bounds_initialized_ = false;
    if (!fixed_switching_bounds_)
        theta_bounds_initialized_ = false;
    retraction_armed_ = false;
    reset_bounds();
}

void SwitchingAcceptance::reset_phase() {
    theta_bounds_initialized_ = false;
    reset();
}

void SwitchingAcceptance::retract_last_acceptance() {
    if (retraction_armed_) {
        restore_acceptance_state();
        retraction_armed_ = false;
    }
}

bool SwitchingAcceptance::is_infeasibility_sufficiently_reduced(
    const ProgressMeasures &reference, const ProgressMeasures &trial) const {
    (void)reference;
    (void)trial;
    throw std::logic_error(
        "SwitchingAcceptance::is_infeasibility_sufficiently_reduced has no shared "
        "implementation here; FilterAcceptance and FunnelAcceptance override it with a real "
        "body, so reaching this base throw means a subclass failed to override it");
}

bool SwitchingAcceptance::compute_switching_holds(const ProgressMeasures &current,
                                                  const ProgressMeasures &predicted_reduction,
                                                  double step_length, bool theta_min_gate) const {
    if (klv_switching_) [[unlikely]] {
        // KLV 2026 Eq. (10): m_f(d) >= delta h^2 with d the full direction -- Theorem 1's
        // line-search case reads the switching condition on d and the Armijo condition as
        // f_k - f_k+1 >= alpha sigma m_f(d) > alpha_min sigma m_f(d), so the condition holds or
        // fails for the whole ladder, and alpha_min (a constant) ends a failing f-type ladder.
        // The bound by alpha_min is not ensured for the ladder's first trial, which is tested
        // without a comparison with alpha_min.
        // No theta_min gate (Eq. (10) has none). The model is the line search's linear model of
        // phi, predicted_reduction.objective = alpha (-grad phi' d); the Armijo test reads the
        // same model, which is all Theorem 1 uses.
        if (!(predicted_reduction.objective > 0.0))
            return false;
        const double model_reduction = predicted_reduction.objective / step_length;
        return model_reduction >=
               kKlvSwitchingDelta * current.infeasibility * current.infeasibility;
    }
    // Eq. (19): in the acceptance test (theta_min_gate) tested only when θ_k ≤ θ_min (A-5.4
    // Case I); A-7's (19) has no gate (Ipopt IsFtype). Either way only for a descent direction
    // for φ (m_f = predicted_reduction.objective > 0).
    if ((!theta_min_gate || current.infeasibility <= theta_min_) &&
        predicted_reduction.objective > 0.0) {
        const double lhs =
            step_length * std::pow(predicted_reduction.objective / step_length, kSwitchingSPhi);
        const double rhs = kSwitchingDelta * std::pow(current.infeasibility, kSwitchingSTheta);
        return lhs > rhs;
    }
    return false;
}

bool SwitchingAcceptance::armijo_holds(const ProgressMeasures &current,
                                       const ProgressMeasures &trial,
                                       const ProgressMeasures &predicted_reduction) const {
    // Eq. (20). φ(pt) = pt.objective + pt.auxiliary.
    const double phi_current = current.objective + current.auxiliary;
    const double phi_trial = trial.objective + trial.auxiliary;
    if (roundoff_relaxation()) {
        // W&B 2006 §3.10: phi(trial) - phi(x_k) - 10 eps_mach |phi(x_k)| <= eta_phi alpha slope
        // (the experimental `ipm.line_search_alpha_min`).
        return roundoff_le(phi_trial - phi_current, -kArmijoEtaPhi * predicted_reduction.objective,
                           phi_current);
    }
    return phi_trial <= phi_current - kArmijoEtaPhi * predicted_reduction.objective;
}

bool SwitchingAcceptance::is_iterate_acceptable(const ProgressMeasures &current,
                                                const ProgressMeasures &trial,
                                                const ProgressMeasures &predicted_reduction,
                                                double objective_multiplier, double step_length) {
    // objective_multiplier is available for future rules but not needed by
    // the arithmetic here — see modern_merit.h's identical posture.
    (void)objective_multiplier;

    // A new acceptance test supersedes whatever the last accept left to retract.
    retraction_armed_ = false;

    // Lazy per-phase initialization (see the file-top formulation): θ₀ is the
    // FIRST current.infeasibility seen since the last reset().
    // θ_min/θ_max have their own flag: under set_fixed_switching_bounds a mu event's reset()
    // re-arms the subclass's state but not the pair, and a restoration return may put back a
    // pair while the subclass's state stays initialized. Off the key and outside restoration
    // the two flags move together, as the one flag did in v0.2.0.
    if (!theta_bounds_initialized_) {
        const double theta_0 = current.infeasibility;
        theta_min_ = kThetaMinFact * std::max(1.0, theta_0);
        theta_max_ = violation_limit_factor_ * std::max(1.0, theta_0);
        theta_bounds_initialized_ = true;
    }
    if (!bounds_initialized_) {
        initialize_bounds(current.infeasibility);
        bounds_initialized_ = true;
    }

    // Hard ceiling: reject before any other test, using Ipopt's strict > comparison.
    // W&B 2006 Eq. (21) excludes equality too. Ipopt leaves its
    // filter-attribution flag untouched on a "Tmax" rejection, so the second
    // argument here is a don't-care false (see notify_trial_rejected()'s doc).
    if (trial.infeasibility > theta_max_) {
        notify_trial_rejected(RejectionCause::kCeiling, false);
        return false;
    }

    // Strategy membership (step 2): checked for EVERY trial, F-type included —
    // the filter's non-dominance test / the funnel's within-the-width test.
    if (!is_trial_acceptable_to_strategy(current, trial)) {
        // Ipopt attributes a filter rejection only when its own first test
        // (T1) PASSED. Reproduce that by SPECULATIVELY evaluating the
        // type-appropriate T1 here — the Armijo condition if the switching
        // condition would have selected an f-type trial, the H-type
        // sufficient-progress delegate otherwise (side-effect-free per its
        // contract) — and handing the verdict to notify_trial_rejected().
        const bool switching_holds_spec =
            compute_switching_holds(current, predicted_reduction, step_length);
        const bool trial_passed_progress_test =
            switching_holds_spec ? armijo_holds(current, trial, predicted_reduction)
                                 : is_h_type_progress_acceptable(current, trial);
        notify_trial_rejected(RejectionCause::kMembership, trial_passed_progress_test);
        return false;
    }

    // Switching condition (Eq. 19) selects F-type vs H-type.
    const bool switching_holds = compute_switching_holds(current, predicted_reduction, step_length);

    if (switching_holds) {
        // F-type: accept iff the Armijo condition on φ holds (Eq. 20).
        if (armijo_holds(current, trial, predicted_reduction)) {
            // A-7: (19) (gated, so also ungated) and (20) hold -- the filter stays unchanged.
            accepted_step_satisfies_switching_and_armijo_ = true;
            save_acceptance_state();
            register_accepted_step(current, trial, /*h_type=*/false);
            retraction_armed_ = true;
            return true;
        }
        // T1 (Armijo) failed by definition to reach this branch.
        notify_trial_rejected(RejectionCause::kArmijo, false);
        return false;
    }

    // H-type: the subclass sufficient-progress verdict (filter acceptable-to-
    // current-iterate / funnel β·width). Bookkeeping runs only on an accept.
    if (!is_h_type_progress_acceptable(current, trial)) {
        // T1 (the current-iterate test) failed by definition to reach here.
        notify_trial_rejected(RejectionCause::kHTypeProgress, false);
        return false;
    }
    // W&B 2006 step A-7 (set_published_filter_augmentation; experimental
    // `ipm.line_search_alpha_min`): the augmentation question is asked of (19) WITHOUT the θ_min
    // gate and (20) at the accepted step, not of the acceptance branch. They can both hold here
    // only when θ_k > θ_min (at θ_k ≤ θ_min a failed gated (19) is a failed (19)); such a step
    // was accepted by (18) (Case II) and leaves the filter unchanged. Ipopt:
    // UpdateForNextIteration augments on `!IsFtype(alpha) || !ArmijoHolds(alpha)`, and IsFtype
    // has no θ_min test. Off the key every H-type accept augments (v0.2.0).
    accepted_step_satisfies_switching_and_armijo_ =
        published_filter_augmentation_ &&
        compute_switching_holds(current, predicted_reduction, step_length,
                                /*theta_min_gate=*/false) &&
        armijo_holds(current, trial, predicted_reduction);
    save_acceptance_state();
    register_accepted_step(current, trial, /*h_type=*/true);
    retraction_armed_ = true;
    return true;
}

// FunnelAcceptance — scalar-funnel H-type strategy on the switching skeleton.
// See detail/ipm/globalization/funnel_acceptance.h for the full formulation; the code
// below transcribes the width initialization (init), the H-type verdict (2),
// and the width update (3) documented there, following Uno's shipped default
// funnel_update_strategy = 1.

void FunnelAcceptance::initialize_bounds(double theta_0) {
    // A barrier-parameter event under the published update kept the width (reset_bounds).
    if (keep_width_) {
        keep_width_ = false;
        return;
    }
    // (init): τ = max(τ̄, κ̄·θ₀); KLV 2026 Table 1's τ̄ and κ̄ under the published update.
    if (published_width_update_) [[unlikely]] {
        width_ = std::max(kFunnelPublishedInitialUpperBound,
                          kFunnelPublishedInfeasibilityFactor * theta_0);
        return;
    }
    width_ = std::max(kFunnelInitialUpperBound, kFunnelInfeasibilityFactor * theta_0);
}

void FunnelAcceptance::reset_bounds() {
    // KLV 2026: the width is monotonically non-increasing over the whole run (Theorem 1 reads
    // tau^(k+1) <= tau^(k) for all k; Uno's FunnelMethod::reset is a no-op). h does not depend on
    // mu, so a barrier-parameter event changes the f measure phi_mu and nothing the width
    // bounds: under the published update it keeps the width, and each barrier subproblem starts
    // as a funnel method whose initial width admits its first iterate (an accepted iterate is
    // inside the width). A phase boundary (reset_phase, the restoration entry) re-derives it.
    if (published_width_update_ && !phase_reset_ && std::isfinite(width_)) [[unlikely]] {
        keep_width_ = true;
        return;
    }
    keep_width_ = false;
    // Always restore the uninitialized sentinel on the WORKING width so the next
    // θ₀ re-derives it.
    width_ = std::numeric_limits<double>::infinity();
    // Phase-aware (mirroring the filter): inside the feasibility phase this is a
    // μ-event reset — clear the working width only, preserving the stashed
    // optimality width and the in-feasibility flag so the exit test and the exit
    // re-base still have the frozen width to consult/restore. Outside the phase
    // this is the full per-phase clear, which also drops any leftover stash
    // defensively. See (5)/(6) in funnel_acceptance.h.
    if (!in_feasibility_phase_)
        stashed_width_ = std::numeric_limits<double>::infinity();
}

bool FunnelAcceptance::is_trial_acceptable_to_strategy(const ProgressMeasures &current,
                                                       const ProgressMeasures &trial) {
    // (2a) membership: within the funnel (θ_trial ≤ τ) — Uno Funnel::acceptable.
    // current participates only in the update, not the verdict.
    (void)current;
    return trial.infeasibility <= width_;
}

bool FunnelAcceptance::is_h_type_progress_acceptable(const ProgressMeasures &current,
                                                     const ProgressMeasures &trial) {
    // (2b) H-type sufficient reduction (θ_trial ≤ β·τ) — Uno
    // Funnel::sufficient_decrease_condition.
    (void)current;
    return trial.infeasibility <= kIpmFunnelBeta * width_;
}

void FunnelAcceptance::register_accepted_step(const ProgressMeasures &current,
                                              const ProgressMeasures &trial, bool h_type) {
    // (3): the width tightens ONLY on an accepted H-type step (Uno calls
    // funnel.update() from the H-type branch alone); an F-type accept leaves τ
    // untouched. Uno update strategy 1.
    if (!h_type)
        return;
    const double theta_current = current.infeasibility;
    const double theta_trial = trial.infeasibility;
    if (published_width_update_) [[unlikely]] {
        // KLV 2026 Eq. (13) (experimental `ipm.line_search_alpha_min`).
        width_ = convex_combination(theta_trial, width_, 1.0 - kIpmFunnelKappa);
        return;
    }
    if (theta_trial <= theta_current) {
        width_ = std::max(kIpmFunnelBeta * width_,
                          convex_combination(theta_current, theta_trial, kIpmFunnelKappa));
    } else {
        width_ = kIpmFunnelBeta * width_;
    }
}

// THE RETRACTION PAIR (M8 B5 riders): register_accepted_step moves the width and
// nothing else, so the width is the whole of what an accept can be asked to give
// back.
void FunnelAcceptance::save_acceptance_state() { retract_width_ = width_; }

void FunnelAcceptance::restore_acceptance_state() { width_ = retract_width_; }

void FunnelAcceptance::append_diagnostics(IpmPhaseReport &report) const {
    report.funnel_width =
        std::isfinite(width_) ? std::optional<double>(width_) : std::optional<double>();
}

bool FunnelAcceptance::is_infeasibility_sufficiently_reduced(const ProgressMeasures &reference,
                                                             const ProgressMeasures &trial) const {
    // Uno FunnelMethod::is_infeasibility_sufficiently_reduced (cvanaret/Uno
    // 7481abe):
    //   return funnel.acceptable(trial.infeasibility) &&
    //          trial.infeasibility <= parameters.beta * reference.infeasibility;
    // funnel.acceptable(θ) is the membership test θ ≤ width; parameters.beta is
    // the funnel's own sufficient-decrease β, reused here (kIpmFunnelBeta) exactly
    // as Uno reuses it. While in the feasibility phase the membership half tests
    // against the STASHED (frozen optimality) width — the reference solver's
    // exit test reads its frozen optimality funnel; outside the phase it reads
    // the live width (well-defined; the seam only tests for exit during the
    // phase). See (5a) in funnel_acceptance.h.
    const double effective_width = in_feasibility_phase_ ? stashed_width_ : width_;
    // KLV 2026 Algorithm 2: h(x^) <= beta min(tau, h(x_resto)) -- the margin beta on the width
    // too (experimental `ipm.line_search_alpha_min`).
    if (published_width_update_) [[unlikely]]
        return trial.infeasibility <=
               kIpmFunnelBeta * std::min(effective_width, reference.infeasibility);
    return trial.infeasibility <= effective_width &&
           trial.infeasibility <= kIpmFunnelBeta * reference.infeasibility;
}

void FunnelAcceptance::reset_phase() {
    phase_reset_ = true;
    SwitchingAcceptance::reset_phase();
    phase_reset_ = false;
}

void FunnelAcceptance::notify_switch_to_feasibility(const ProgressMeasures &current_progress) {
    // A second entry without an intervening exit would stash the FEASIBILITY
    // working width over the preserved optimality width, silently clobbering the
    // frozen width the exit test and exit re-base consult — a phase-transition
    // mis-wiring, not a recoverable runtime condition.
    if (in_feasibility_phase_)
        throw std::logic_error(
            "FunnelAcceptance::notify_switch_to_feasibility: already in the feasibility "
            "phase (in_feasibility_phase_ is true) — a solver wiring bug called entry "
            "without an intervening notify_switch_to_optimality exit");

    // The funnel augments nothing at the switch point; its whole persistent
    // state is the scalar width.
    (void)current_progress;

    // Stash the optimality width, then enter feasibility mode and reinitialize a
    // fresh working width via the reset() machinery (re-arms the base's lazy θ₀
    // init so the feasibility phase derives its own θ_min/θ_max and width). The
    // flag is set FIRST so the phase-aware reset_bounds() preserves the stash
    // just written. See (5b) in funnel_acceptance.h.
    stashed_width_ = width_;
    stash_switching_bounds();
    in_feasibility_phase_ = true;
    phase_reset_ = true;
    this->reset();
    phase_reset_ = false;
}

void FunnelAcceptance::notify_switch_to_optimality(const ProgressMeasures &current_progress) {
    // An exit without a preceding entry has no stashed width to restore —
    // running this body would re-base whatever stashed_width_ last held (the
    // uninitialized sentinel, or a stale stash), a phase-transition mis-wiring
    // symmetric to the entry-side hazard above.
    if (!in_feasibility_phase_)
        throw std::logic_error(
            "FunnelAcceptance::notify_switch_to_optimality: not in the feasibility phase "
            "(in_feasibility_phase_ is false) — a solver wiring bug called exit without a "
            "preceding notify_switch_to_feasibility entry");

    // Restore the preserved optimality width DIRECTLY (not via reset(), which
    // would re-arm the base's lazy θ₀ init and make the next optimality call
    // re-derive and wipe the just-restored width), THEN apply Uno's
    // update_restoration re-base to the restored width:
    //   width = convex_combination(width, current_infeasibility, kappa)
    //         = kappa*width + (1-kappa)*current_infeasibility.
    // See (5c) in funnel_acceptance.h. The stash is left as a harmless leftover,
    // dropped by the next reset() OUTSIDE the phase.
    width_ = stashed_width_;
    width_ = convex_combination(width_, current_progress.infeasibility, kIpmFunnelKappa);
    // θ_min/θ_max: the original problem's pair, when set_restore_switching_bounds_on_return.
    restore_switching_bounds();
    in_feasibility_phase_ = false;
    // The saved width belonged to the feasibility phase just left.
    disarm_retraction();
}

// FilterAcceptance — (θ, φ)-pair filter H-type strategy on the switching
// skeleton. See detail/ipm/globalization/filter_acceptance.h for the full formulation and
// the rule-by-rule Ipopt citations; the code below transcribes the
// acceptable-to-current test (1a), the acceptable-to-filter test (1b), the
// augmentation (2), and the filter-reset heuristic (4) documented there.

double FilterAcceptance::minimum_step_length(const ProgressMeasures &current, double slope) const {
    // W&B 2006 Eq. (23), in Ipopt's FilterLSAcceptor::CalculateAlphaMin form, on the slope and
    // θ_min the switching test reads (compute_switching_holds: switching holds iff
    // α > δ θ^{s_θ} / (−slope)^{s_φ}, tested only when θ ≤ θ_min and slope < 0).
    const double theta = current.infeasibility;
    double alpha_min = kFilterGammaTheta;
    if (slope < 0.0) {
        alpha_min = std::min(kFilterGammaTheta, kFilterGammaPhi * theta / (-slope));
        if (theta <= switching_theta_min(current)) {
            alpha_min = std::min(alpha_min, kSwitchingDelta * std::pow(theta, kSwitchingSTheta) /
                                                std::pow(-slope, kSwitchingSPhi));
        }
    }
    return std::max(kFilterAlphaMinFrac * alpha_min, kLineSearchAlphaMinFloor);
}

void FilterAcceptance::initialize_bounds(double theta_0) {
    // Start the phase with an empty filter (Ipopt Reset; the θ_max ceiling is
    // the base's scalar bound, not a seeded filter entry — see the divergence
    // notes). θ_0 is not needed here: the filter derives no bound from it.
    (void)theta_0;
    filter_.clear();
    successive_filter_rejections_ = 0;
    // The clear budget is the phase's under set_fixed_switching_bounds (see reset_bounds()).
    if (!reset_keeps_phase_state())
        n_filter_resets_ = 0;
    last_rejection_was_filter_ = false;
}

void FilterAcceptance::reset_bounds() {
    // Always empty the live working state (filter + reset-heuristic counters) so
    // the next θ₀ capture re-arms a clean per-phase filter.
    filter_.clear();
    successive_filter_rejections_ = 0;
    // Under the experimental `ipm.line_search_alpha_min` the clear budget n_filter_resets_ is
    // spent over the phase, not per barrier subproblem: a mu event keeps the count, and only a
    // phase begin or a restoration entry (a fresh acceptor: Ipopt initializes the restoration
    // algorithm's line search at every PerformRestoration) zeroes it. kFilterMaxResets then
    // bounds the clears of the whole phase, so the filter is cleared finitely often. (Ipopt's
    // own count is never incremented -- FilterLSAcceptor reads n_filter_resets_ against
    // max_filter_resets but nothing advances it -- so its cap is inert.) Off the key, per
    // barrier subproblem (v0.2.0).
    if (!reset_keeps_phase_state())
        n_filter_resets_ = 0;
    last_rejection_was_filter_ = false;
    restoration_start_prepared_ = false;
    // Reset invariant (see (6) in filter_acceptance.h): inside the feasibility
    // phase this is a μ-event reset — clear WORKING state only, preserving the
    // stashed optimality filter and the in-feasibility flag so the exit test
    // still has the preserved filter to consult. Outside the phase this is the
    // full per-phase clear, which also drops any leftover stash/flag
    // defensively. The injected constraint tolerance is configuration, not
    // working state, and is intentionally left untouched.
    if (!in_feasibility_phase_) {
        stashed_filter_.clear();
        stashed_successive_filter_rejections_ = 0;
        stashed_n_filter_resets_ = 0;
        stashed_last_rejection_was_filter_ = false;
    }
}

bool FilterAcceptance::reset_barrier_history() {
    // Ipopt FilterLSAcceptor::Reset, the free-mode half of the adaptive update's line-search
    // reset (Nocedal-Wachter-Waltz 2009 Sec. 5: a filter without history in the free mode).
    // The clear budget, the theta bounds and the restoration stash are deliberately kept: see
    // the declaration.
    const bool discarded = filter_.size() > 0;
    filter_.clear();
    successive_filter_rejections_ = 0;
    last_rejection_was_filter_ = false;
    restoration_start_prepared_ = false;
    disarm_retraction();
    return discarded;
}

bool FilterAcceptance::is_acceptable_to_current(double phi_trial, double theta_trial,
                                                double phi_current, double theta_current,
                                                bool called_from_restoration) const {
    // (1a) barrier-objective ceiling (Ipopt IsAcceptableToCurrentIterate's
    // obj_max_inc test) — only when the barrier objective increases, and never for a
    // restoration point (Ipopt's called_from_restoration).
    if (!called_from_restoration && phi_trial > phi_current) {
        double basval = 1.0;
        if (std::abs(phi_current) > 10.0)
            basval = std::log10(std::abs(phi_current));
        if (std::log10(phi_trial - phi_current) > kFilterObjMaxInc + basval)
            return false;
    }

    // (1a) two-condition margin test (WB Eqs. (18a)/(18b)); both margins scale
    // by θ_current, matching Ipopt. Plain ≤ unless roundoff_relaxation() is on.
    if (roundoff_relaxation()) {
        // W&B 2006 §3.10 on (18a)/(18b), Ipopt IsAcceptableToCurrentIterate's Compare_le pair
        // (the experimental `ipm.line_search_alpha_min`): theta relaxed against theta_current,
        // phi against phi_current. The filter's own envelope test stays plain, as in Ipopt.
        return roundoff_le(theta_trial, (1.0 - kFilterGammaTheta) * theta_current, theta_current) ||
               roundoff_le(phi_trial - phi_current, -kFilterGammaPhi * theta_current, phi_current);
    }
    return theta_trial <= (1.0 - kFilterGammaTheta) * theta_current ||
           phi_trial - phi_current <= -kFilterGammaPhi * theta_current;
}

bool FilterAcceptance::is_trial_acceptable_to_strategy(const ProgressMeasures &current,
                                                       const ProgressMeasures &trial) {
    // (1b) membership: acceptable to the current filter (Ipopt
    // IsAcceptableToCurrentFilter). Run for every trial; the reset heuristic is
    // driven from notify_trial_rejected()/register_accepted_step(), not here.
    (void)current;
    const double theta_trial = trial.infeasibility;
    const double phi_trial = trial.objective + trial.auxiliary;
    return filter_.acceptable(phi_trial, theta_trial);
}

bool FilterAcceptance::is_h_type_progress_acceptable(const ProgressMeasures &current,
                                                     const ProgressMeasures &trial) {
    // (1a) acceptable to the current iterate (Ipopt IsAcceptableToCurrentIterate).
    const double theta_trial = trial.infeasibility;
    const double phi_trial = trial.objective + trial.auxiliary;
    const double theta_current = current.infeasibility;
    const double phi_current = current.objective + current.auxiliary;
    return is_acceptable_to_current(phi_trial, theta_trial, phi_current, theta_current);
}

void FilterAcceptance::notify_trial_rejected(RejectionCause cause,
                                             bool trial_passed_progress_test) {
    // Ipopt last_rejection_due_to_filter_: TRUE only when T1 (the Armijo/
    // current-iterate test) PASSED and the filter membership test failed —
    // i.e. a kMembership rejection whose speculatively-evaluated
    // trial_passed_progress_test is true. A current-iterate/Armijo rejection
    // (T1 itself failed) sets it FALSE; a θ_max ceiling rejection leaves it
    // UNCHANGED (Ipopt returns on "Tmax" before touching the flag; the second
    // argument is a don't-care here). See (4).
    switch (cause) {
    case RejectionCause::kMembership:
        last_rejection_was_filter_ = trial_passed_progress_test;
        break;
    case RejectionCause::kArmijo:
    case RejectionCause::kHTypeProgress:
        last_rejection_was_filter_ = false;
        break;
    case RejectionCause::kCeiling:
        break;
    }
}

void FilterAcceptance::register_accepted_step(const ProgressMeasures &current,
                                              const ProgressMeasures &trial, bool h_type) {
    (void)trial;
    // (4) Filter-reset heuristic (Ipopt CheckAcceptabilityOfTrialPoint tail):
    // runs once per ACCEPT, reading the last rejection's cause. A filter-caused
    // last rejection advances the successive-iteration counter (and clears the
    // filter at the trigger, honouring the per-phase cap); any other last
    // rejection zeroes it. Below the cap only, matching Ipopt's outer guard.
    if (n_filter_resets_ < kFilterMaxResets) {
        if (last_rejection_was_filter_) {
            ++successive_filter_rejections_;
            if (successive_filter_rejections_ >= kFilterResetTrigger) {
                filter_.clear();
                ++n_filter_resets_;
                successive_filter_rejections_ = 0;
            }
        } else {
            successive_filter_rejections_ = 0;
        }
    }
    last_rejection_was_filter_ = false;
    // An ordinary accept ends a soft pre-stage (its exit, R-4); a later pre-stage augments anew.
    restoration_start_prepared_ = false;

    // (2) Augment unless the accepted step satisfies both (19), without the θ_min gate, and
    // (20) (W&B 2006 step A-7; Ipopt UpdateForNextIteration, which calls AugmentFilter on
    // `!IsFtype || !ArmijoHolds` after every accept): store the CURRENT (reference) iterate's
    // margined pair. An F-type accept never augments. Off the experimental
    // `ipm.line_search_alpha_min` the verdict is false for every H-type accept, so every H-type
    // accept augments (v0.2.0); under it an H-type accept at θ_k > θ_min whose (19) and (20)
    // hold leaves the filter unchanged.
    if (h_type && !accepted_step_satisfies_switching_and_armijo()) {
        const double theta_current = current.infeasibility;
        const double phi_current = current.objective + current.auxiliary;
        filter_.augment(phi_current, theta_current);
    }
}

// THE RETRACTION PAIR (M8 B5 riders): register_accepted_step may augment the
// filter (an H-type accept), clear it (the reset heuristic) and moves the three
// reset-heuristic fields, so all four are saved. Copy-assignment into a member
// reuses its capacity: no allocation once the filter has stopped growing.
void FilterAcceptance::save_acceptance_state() {
    retract_filter_ = filter_;
    retract_successive_filter_rejections_ = successive_filter_rejections_;
    retract_n_filter_resets_ = n_filter_resets_;
    retract_last_rejection_was_filter_ = last_rejection_was_filter_;
}

void FilterAcceptance::restore_acceptance_state() {
    filter_ = retract_filter_;
    successive_filter_rejections_ = retract_successive_filter_rejections_;
    n_filter_resets_ = retract_n_filter_resets_;
    last_rejection_was_filter_ = retract_last_rejection_was_filter_;
}

void FilterAcceptance::append_diagnostics(IpmPhaseReport &report) const {
    report.filter_size = static_cast<Index>(filter_.size());
    report.filter_resets = n_filter_resets_;
}

bool FilterAcceptance::is_infeasibility_sufficiently_reduced(const ProgressMeasures &reference,
                                                             const ProgressMeasures &trial) const {
    // Ipopt IpRestoConvCheck::CheckConvergence + IpRestoFilterConvCheck::
    // TestOrigProgress (coin-or/Ipopt 72a29c9). The original problem's current
    // iterate is FROZEN at the restoration entry point, so its (θ, φ) is
    // `reference`; the trial's is `trial`. See (5b) in filter_acceptance.h.
    const double theta_ref = reference.infeasibility;
    const double theta_trial = trial.infeasibility;
    const double phi_ref = reference.objective + reference.auxiliary;
    const double phi_trial = trial.objective + trial.auxiliary;

    // (Tmax) relative θ-reduction with the constraint-tolerance floor:
    //   orig_inf_pr_max = Max(kappa_resto_ * orig_curr_inf_pr,
    //                         Min(orig tol, orig constr_viol_tol_));
    // This engine's single constraint tolerance stands in for Ipopt's two-tolerance
    // minimum (injected via set_restoration_constraint_tol; see the divergence
    // note in the header).
    // Not under the nested return test: its caller applies Ipopt's kappa_resto test itself, on
    // the max-norm of the original constraints (resto_ratchet_passes); W&B 2006 Sec. 3.3.1 states
    // condition (ii) once, and a second copy on the l1 norm would refuse points Ipopt returns.
    if (!nested_return_test_) {
        const double floor = std::max(kKappaResto * theta_ref, restoration_constraint_tol_);
        if (theta_trial > floor)
            return false;
    }

    // Acceptable to the PRESERVED optimality filter (Ipopt
    // IsAcceptableToCurrentFilter). During feasibility the preserved filter is
    // the stash (the optimality filter + the entry pair added at (5a)).
    if (!stashed_filter_.acceptable(phi_trial, theta_trial))
        return false;

    // Acceptable w.r.t. the preserved (frozen entry) iterate — Ipopt
    // IsAcceptableToCurrentIterate against `reference`, margined identically to
    // the live (1a) acceptable-to-current test; under the nested return test with
    // called_from_restoration = true (no barrier-objective ceiling), as Ipopt
    // TestOrigProgress calls it.
    return is_acceptable_to_current(phi_trial, theta_trial, phi_ref, theta_ref,
                                    nested_return_test_);
}

void FilterAcceptance::notify_switch_to_feasibility(const ProgressMeasures &current_progress) {
    // A second entry without an intervening exit would run
    // `stashed_filter_ = filter_` while filter_ already holds the
    // FEASIBILITY working filter, silently clobbering the preserved
    // optimality stash — a phase-transition mis-wiring, not a recoverable
    // runtime condition.
    if (in_feasibility_phase_)
        throw std::logic_error(
            "FilterAcceptance::notify_switch_to_feasibility: already in the feasibility "
            "phase (in_feasibility_phase_ is true) — a solver wiring bug called entry "
            "without an intervening notify_switch_to_optimality exit");

    // (5a). Uno FilterMethod::notify_switch_to_feasibility (Ipopt
    // PrepareRestoPhaseStart analog): augment the optimality filter with the
    // entry pair BEFORE it is preserved. φ = objective + auxiliary (the
    // unconstrained merit measure), θ = infeasibility.
    // After a soft pre-stage (experimental `ipm.line_search_alpha_min`) the augmentation was
    // done at the pre-stage's start, at that iterate; not again here (Ipopt).
    if (!restoration_start_prepared_) {
        const double theta_entry = current_progress.infeasibility;
        const double phi_entry = current_progress.objective + current_progress.auxiliary;
        filter_.augment(phi_entry, theta_entry);
    }
    restoration_start_prepared_ = false;

    // Preserve the optimality-phase working state (the augmented filter + the
    // reset-heuristic counters) — the exit test consults stashed_filter_.
    stashed_filter_ = filter_;
    stashed_successive_filter_rejections_ = successive_filter_rejections_;
    stashed_n_filter_resets_ = n_filter_resets_;
    stashed_last_rejection_was_filter_ = last_rejection_was_filter_;
    stash_switching_bounds();

    // Enter feasibility mode, then reinitialize fresh working state via the
    // reset() machinery (re-arms the lazy θ₀ init so the feasibility phase
    // derives its own θ_min/θ_max). The flag is set first so the phase-aware
    // reset_bounds() preserves the stash just written above.
    in_feasibility_phase_ = true;
    this->reset();
}

void FilterAcceptance::prepare_restoration_start(const ProgressMeasures &current) {
    // Once per pre-stage: Ipopt calls PrepareRestoPhaseStart only when the soft phase starts.
    if (restoration_start_prepared_)
        return;
    filter_.augment(current.objective + current.auxiliary, current.infeasibility);
    restoration_start_prepared_ = true;
}

void FilterAcceptance::notify_switch_to_optimality(const ProgressMeasures &current_progress) {
    // An exit without a preceding entry has no stash to restore — running
    // this body would overwrite the live optimality filter with whatever
    // stashed_filter_ last held (empty, or a stale stash from a prior phase),
    // a phase-transition mis-wiring symmetric to the entry-side hazard above.
    if (!in_feasibility_phase_)
        throw std::logic_error(
            "FilterAcceptance::notify_switch_to_optimality: not in the feasibility phase "
            "(in_feasibility_phase_ is false) — a solver wiring bug called exit without a "
            "preceding notify_switch_to_feasibility entry");

    // (5c). Restore the preserved optimality-phase working state and augment the
    // restored filter with the EXIT pair (Uno FilterMethod::
    // notify_switch_to_optimality — Uno adds the switch-point pair at BOTH
    // transitions).
    const double theta_exit = current_progress.infeasibility;
    const double phi_exit = current_progress.objective + current_progress.auxiliary;

    // Restore directly (NOT via reset()): the base's lazy θ₀ init is left ARMED
    // (bounds_initialized_ stays true from the feasibility phase), because
    // re-arming it would make the next optimality is_iterate_acceptable call
    // initialize_bounds(), which clears the filter — wiping the very state just
    // restored. θ_min/θ_max are put back separately (restore_switching_bounds()
    // below) for the nested l1 phase, and for the proximal switch under the
    // experimental `ipm.line_search_alpha_min`; otherwise they keep the
    // feasibility phase's values until the next reset() (v0.2.0; see the
    // base-bounds note in filter_acceptance.h). They are not heuristic scalars:
    // θ_max is the ceiling that rejects every trial above it, and the nested
    // phase starts at θ₀ = 0, which makes it the factor itself.
    filter_ = stashed_filter_;
    successive_filter_rejections_ = stashed_successive_filter_rejections_;
    n_filter_resets_ = stashed_n_filter_resets_;
    last_rejection_was_filter_ = stashed_last_rejection_was_filter_;
    // The nested l1 phase returns as WB06 Algorithm A step A-9 does: the filter was augmented
    // with the ENTRY pair, and the returned point -- acceptable to that filter -- becomes the
    // next iterate without being added (Ipopt adds nothing on the return either). The exit pair
    // would keep every later iterate dominated-free of the returned point, a restriction the
    // method does not have.
    if (!nested_return_test_)
        filter_.augment(phi_exit, theta_exit);
    restore_switching_bounds();
    // The saved filter belonged to the feasibility phase just left.
    disarm_retraction();

    // Leave feasibility mode. The stash is intentionally NOT cleared here: it is
    // now a harmless leftover (the exit test only reads it while the flag is set,
    // and the next entry overwrites it). The next reset() OUTSIDE the phase drops
    // it defensively — the reset invariant, (6) in filter_acceptance.h.
    in_feasibility_phase_ = false;
}

// MonitoredBarrierGovernor — free<->monotone monitored barrier governor. See
// monitored_governor.h for the full formulation, the Ipopt source citations,
// and the μ-event / re-entry / error-norm resolutions. Every bare
// IpAdaptiveMuUpdate.cpp/IpMonotoneMuUpdate.cpp line-number citation below
// (including the AMU:/MMU: shorthand) is pinned to Ipopt releases/3.14.19
// (2695946fa79d2e84f3034e065e788933a81466eb), matching monitored_governor.h.

MonitoredBarrierGovernor::MonitoredBarrierGovernor()
    : free_delegate_(std::make_unique<ClassicAdaptiveGovernor>()) {}

MonitoredBarrierGovernor::MonitoredBarrierGovernor(std::unique_ptr<BarrierGovernor> free_delegate)
    : free_delegate_(std::move(free_delegate)) {}

MonitoredBarrierGovernor::~MonitoredBarrierGovernor() = default;

double MonitoredBarrierGovernor::monitor_error(const IpmIterate &it) {
    // (1): sum of squared ∞-norm residual parts — this engine's mapping of Ipopt's
    // 2-norm-squared quality function (IpAdaptiveMuUpdate.cpp:657-675).
    return it.kkt_inf * it.kkt_inf + it.econ_inf * it.econ_inf + it.icon_inf * it.icon_inf +
           it.barr_inf * it.barr_inf;
}

double MonitoredBarrierGovernor::barrier_subproblem_error(const IpmIterate &it) {
    // (6): ∞-norm barrier optimality error (Ipopt curr_barrier_error analog).
    return std::max({it.kkt_inf, it.econ_inf, it.icon_inf, it.barr_inf});
}

double MonitoredBarrierGovernor::fiacco_mccormick_mu(double mu, double bar_tol, double kkt_tol,
                                                     double min_mu, double max_mu) {
    // (6): IpAdaptiveMuUpdate.cpp:327-329 / IpMonotoneMuUpdate.cpp:214-215.
    double new_mu = std::min(kBarrierKappaMu * mu, std::pow(mu, kBarrierThetaMu));
    const double floor = std::min(bar_tol, kkt_tol) / (kBarrierTolFactor + 1.0);
    new_mu = std::max(new_mu, floor);
    // Consistency clamp against the configured mu bounds (ClassicAdaptiveGovernor
    // common-tail clamp; Ipopt clamps to [mu_min, mu_max], AMU:623-624).
    new_mu = std::max(new_mu, min_mu);
    new_mu = std::min(new_mu, max_mu);
    return new_mu;
}

double MonitoredBarrierGovernor::handoff_mu(double avgcomp, double min_mu, double max_mu) {
    // (4): IpAdaptiveMuUpdate.cpp:618 (NewFixedMu default oracle) + 623-624 clamp.
    double new_mu = kAdaptiveMuMonotoneInitFactor * avgcomp;
    new_mu = std::max(new_mu, min_mu);
    new_mu = std::min(new_mu, max_mu);
    return new_mu;
}

bool MonitoredBarrierGovernor::check_sufficient_progress(double curr_error) const {
    // (2): IpAdaptiveMuUpdate.cpp:452-469 (CheckSufficientProgress, KKT_ERROR).
    // Fewer than the full window of references -> trivially sufficient.
    if (static_cast<int>(refs_vals_.size()) < kAdaptiveMuKktErrorRedIters) {
        return true;
    }
    for (double ref : refs_vals_) {
        if (curr_error <= kAdaptiveMuKktErrorRedFact * ref) {
            return true;
        }
    }
    return false;
}

void MonitoredBarrierGovernor::remember_accepted(double curr_error) {
    // (3): IpAdaptiveMuUpdate.cpp:496-505 (RememberCurrentPointAsAccepted).
    if (static_cast<int>(refs_vals_.size()) >= kAdaptiveMuKktErrorRedIters) {
        refs_vals_.pop_front();
    }
    refs_vals_.push_back(curr_error);
}

MonitoredBarrierGovernor::BarrierDecision
MonitoredBarrierGovernor::decide(const IpmIterate &current, double mu_in, double avgcomp,
                                 double bar_tol, double kkt_tol, double min_mu, double max_mu) {
    const double curr_error = monitor_error(current);
    BarrierDecision d;
    d.mu = mu_in;
    // Formulation item (7): never raised off the experimental `ipm.line_search_alpha_min`, and
    // then every test below is its v0.2.0 form.
    const bool tiny_step = take_tiny_step_flag();

    if (monotone_mode_) {
        // Fixed-mu branch (IpAdaptiveMuUpdate.cpp:299-341).
        if (check_sufficient_progress(curr_error) && !tiny_step) {
            // Re-entry to free mode (AMU:303-311); no mu_event.
            monotone_mode_ = false;
            remember_accepted(curr_error);
            // Falls through to free delegation (d.monotone == false).
        } else {
            // Remain monotone (AMU:313-340).
            ++last_monotone_iters_;
            const double sub_err = barrier_subproblem_error(current);
            if (sub_err <= kBarrierTolFactor * monotone_mu_ || tiny_step) {
                const double new_mu =
                    fiacco_mccormick_mu(monotone_mu_, bar_tol, kkt_tol, min_mu, max_mu);
                if (new_mu < monotone_mu_) {
                    monotone_mu_ = new_mu; // advance (AMU:335)
                    d.mu_event = true;     // new subproblem -> filter reset (AMU:339)
                } else if (tiny_step) {
                    tiny_step_floor_ = true; // AMU: TINY_STEP_DETECTED
                }
            }
            d.mu = monotone_mu_;
            d.monotone = true;
            return d;
        }
    } else {
        // Free-mu branch (IpAdaptiveMuUpdate.cpp:343-389).
        if (check_sufficient_progress(curr_error) && !tiny_step) {
            remember_accepted(curr_error); // stay free (AMU:352-357)
        } else {
            // Handoff to monotone (AMU:358-388).
            monotone_mode_ = true;
            ++last_monotone_switches_;
            monotone_mu_ = handoff_mu(avgcomp, min_mu, max_mu); // NewFixedMu (AMU:374)
            if (tiny_step && monotone_mu_ == mu_in)
                tiny_step_floor_ = true; // AMU:377 TINY_STEP_DETECTED
            d.mu = monotone_mu_;
            d.mu_event = true; // new subproblem -> filter reset (AMU:386)
            d.monotone = true;
            return d;
        }
    }

    // Free mode (stayed free, or just re-entered): the free oracle produces mu.
    d.monotone = false;
    return d;
}

double MonitoredBarrierGovernor::barrier_objective(Eigen::Ref<Eigen::VectorXd> S, double mu,
                                                   const SolverContext &ctx) const {
    return detail::barrier_objective(S, mu, ctx.inequal_cons_);
}

void MonitoredBarrierGovernor::barrier_gradient(Eigen::Ref<Eigen::VectorXd> S,
                                                Eigen::Ref<Eigen::VectorXd> LI, double mu,
                                                Eigen::Ref<Eigen::VectorXd> AGS) const {
    detail::barrier_gradient(S, LI, mu, AGS);
}

double MonitoredBarrierGovernor::update_barrier(IpmBarrierMode barmode, double mu_in,
                                                double avgcomp, double mincomp,
                                                Eigen::VectorXd &XSL, Eigen::VectorXd &RHS,
                                                Eigen::VectorXd &DXSL, Eigen::VectorXd &Temp,
                                                GlobalizationMechanism &mechanism,
                                                SolverContext &ctx, double &barr_obj,
                                                const IpmIterate &current, bool &mu_event) {
    const BarrierDecision d =
        decide(current, mu_in, avgcomp,
               std::min(effective_complementarity_tol(ctx.opts_), ctx.mu_floor_compl_tol_),
               ctx.opts_.common.optimality_tol, ctx.barrier_min(), ctx.opts_.barrier_max);
    mu_event = d.mu_event;

    if (d.monotone) {
        // Monotone mode: hold μ fixed and write the barrier tail directly (the
        // same objective/dual-gradient the free-mode common tail produces). The
        // slack / inequality-multiplier / dual-gradient blocks are the same
        // contiguous segments IpmSolver::KktVector names (slacks/iq_lmults on XSL,
        // dual_grad on RHS): segment(primal_vars_, slack_vars_) and tail(...).
        const double mu = d.mu;
        auto slacks = XSL.segment(ctx.primal_vars_, ctx.slack_vars_);
        auto iq_lmults = XSL.tail(ctx.inequal_cons_);
        auto dual_grad = RHS.segment(ctx.primal_vars_, ctx.slack_vars_);
        barr_obj = barrier_objective(slacks, mu, ctx);
        barrier_gradient(slacks, iq_lmults, mu, dual_grad);
        return mu;
    }

    // Free mode: delegate the whole barrier update (oracle + clamp + barrier
    // tail) to the composed governor. Its own mu_event (never set by the classic
    // delegate) is captured locally so it cannot leak past the free-mode path.
    bool inner_event = false;
    return free_delegate_->update_barrier(barmode, mu_in, avgcomp, mincomp, XSL, RHS, DXSL, Temp,
                                          mechanism, ctx, barr_obj, current, inner_event);
}

void MonitoredBarrierGovernor::reset() {
    refs_vals_.clear();
    monotone_mode_ = false;
    monotone_mu_ = 0.0;
    last_monotone_switches_ = 0;
    last_monotone_iters_ = 0;
    if (free_delegate_) {
        free_delegate_->reset();
    }
}

void MonitoredBarrierGovernor::append_diagnostics(IpmPhaseReport &report) const {
    report.monotone_switches = last_monotone_switches_;
    report.monotone_iterations = last_monotone_iters_;
}

// MonotoneBarrierGovernor -- WB06's monotone schedule from the first iteration (experimental
// `ipm.monotone_barrier`); see monitored_governor.h. Ipopt citations: MonotoneMuUpdate
// (IpMonotoneMuUpdate.cpp, releases/3.14.19), UpdateBarrierParameter and CalcNewMuAndTau.

double MonotoneBarrierGovernor::barrier_error(const IpmIterate &current, double mincomp, double mu,
                                              double s_d, double s_c, bool has_pairs) {
    // WB06 (5): the centred complementarity max_i |p_i - mu| over the products in
    // [mincomp, maxcomp] is max(maxcomp - mu, mu - mincomp); without a pair there is no such part.
    const double compl_err = has_pairs ? std::max(current.barr_inf - mu, mu - mincomp) : 0.0;
    return std::max({current.kkt_inf / s_d, current.econ_inf, current.icon_inf, compl_err / s_c});
}

void MonotoneBarrierGovernor::error_scaling(double y_l1, double y_count, double z_l1,
                                            double z_count, double &s_d, double &s_c) {
    // WB06 Sec. 2.1 / Ipopt ComputeOptimalityErrorScaling, s_max = 100.
    constexpr double kSMax = 100.0;
    s_c = z_count > 0 ? std::max(kSMax, z_l1 / z_count) / kSMax : 1.0;
    const double n = y_count + z_count;
    s_d = n > 0 ? std::max(kSMax, (y_l1 + z_l1) / n) / kSMax : 1.0;
}

double MonotoneBarrierGovernor::schedule(const IpmIterate &current, double mincomp, double s_d,
                                         double s_c, double mu_in, double bar_tol, double kkt_tol,
                                         double min_mu, double max_mu, bool no_decrease,
                                         bool tiny_step, bool &mu_event, bool &floor,
                                         bool has_pairs) {
    double mu = mu_in;
    mu_event = false;
    floor = false;
    if (no_decrease)
        return mu;
    // A-3 with A-3.3 repeated (MonotoneMuUpdate::UpdateBarrierParameter's loop): decrease while
    // the barrier test holds at the current mu, or once on the tiny-step flag.
    while (tiny_step ||
           barrier_error(current, mincomp, mu, s_d, s_c, has_pairs) <= kBarrierTolFactor * mu) {
        const double new_mu =
            MonitoredBarrierGovernor::fiacco_mccormick_mu(mu, bar_tol, kkt_tol, min_mu, max_mu);
        if (!(new_mu < mu)) {
            floor = tiny_step; // TINY_STEP_DETECTED: mu cannot be lowered
            break;
        }
        mu = new_mu;
        mu_event = true;
        tiny_step = false;
    }
    return mu;
}

double MonotoneBarrierGovernor::update_barrier(
    IpmBarrierMode /*barmode*/, double mu_in, double /*avgcomp*/, double mincomp,
    Eigen::VectorXd &XSL, Eigen::VectorXd &RHS, Eigen::VectorXd & /*DXSL*/,
    Eigen::VectorXd & /*Temp*/, GlobalizationMechanism & /*mechanism*/, SolverContext &ctx,
    double &barr_obj, const IpmIterate &current, bool &mu_event) {
    // Ipopt's first_iter_resto_: the nested phase's first iteration keeps the entry mu-bar. An open
    // watchdog window keeps its barrier problem (the solver sets ctx.in_watchdog_ under the key).
    const bool nested =
        ctx.restoration_ && ctx.restoration_->is_active() && ctx.restoration_->is_nested();
    const bool no_decrease = (first_update_ && nested) || ctx.in_watchdog_;
    first_update_ = false;
    // WB06's s_d, s_c over the multipliers of the problem the phase solves (the class doc): y = the
    // equality and inequality multipliers, z = the inequality (slack bound) and variable-bound
    // multipliers and, inside a nested l1 phase, the elastic pairs' bound multipliers (WB06 Sec.
    // 3.3.1: the phase is Algorithm A on (31), whose bounded variables include n and p).
    double y_l1 = 0.0, z_l1 = 0.0;
    double z_count = ctx.inequal_cons_;
    if (ctx.equal_cons_ > 0)
        y_l1 += XSL.segment(ctx.primal_vars_ + ctx.slack_vars_, ctx.equal_cons_).lpNorm<1>();
    if (ctx.inequal_cons_ > 0) {
        const double iq = XSL.tail(ctx.inequal_cons_).lpNorm<1>();
        y_l1 += iq;
        z_l1 += iq;
    }
    if (ctx.bounds_ && ctx.bound_duals_) {
        z_l1 += ctx.bound_duals_->z_lower_.lpNorm<1>() + ctx.bound_duals_->z_upper_.lpNorm<1>();
        z_count += static_cast<double>(ctx.bound_duals_->z_lower_.size() +
                                       ctx.bound_duals_->z_upper_.size());
    }
    if (nested) {
        double elastic_l1 = 0.0;
        int elastic_count = 0;
        ctx.restoration_->nested_multiplier_l1(elastic_l1, elastic_count);
        z_l1 += elastic_l1;
        z_count += static_cast<double>(elastic_count);
    }
    double s_d = 1.0, s_c = 1.0;
    error_scaling(y_l1, static_cast<double>(ctx.equal_cons_ + ctx.inequal_cons_), z_l1, z_count,
                  s_d, s_c);
    // The floor's tol: the smallest of the complementarity, optimality and feasibility tolerances.
    const double tol_c = std::min({effective_complementarity_tol(ctx.opts_),
                                   ctx.opts_.common.feasibility_tol, ctx.mu_floor_compl_tol_});
    bool floor = false;
    // A problem with no inequality, no variable bound and no active nested phase has no
    // complementarity pair; the schedule still runs on the rest of (5) (WB06 A-3).
    const bool has_pairs = ctx.inequal_cons_ > 0 || ctx.bounds_ != nullptr || nested;
    const double mu =
        schedule(current, mincomp, s_d, s_c, mu_in, tol_c, ctx.opts_.common.optimality_tol,
                 ctx.barrier_min(), ctx.opts_.barrier_max, no_decrease, take_tiny_step_flag(),
                 mu_event, floor, has_pairs);
    tiny_step_floor_ = floor;
    // The barrier tail at the resulting mu (the arithmetic the monitored monotone mode writes).
    auto slacks = XSL.segment(ctx.primal_vars_, ctx.slack_vars_);
    auto iq_lmults = XSL.tail(ctx.inequal_cons_);
    auto dual_grad = RHS.segment(ctx.primal_vars_, ctx.slack_vars_);
    barr_obj = detail::barrier_objective(slacks, mu, ctx.inequal_cons_);
    detail::barrier_gradient(slacks, iq_lmults, mu, dual_grad);
    return mu;
}

// ProximalSwitchRestoration — proximal feasibility mode-switch. See
// proximal_restoration.h for the full formulation and the Uno/Ipopt source
// citations; the code below transcribes the frozen-ζ snapshot (1), the
// per-coordinate scaling and proximal term/gradient (2), and the near-
// feasible + budget entry guard (3)/(4) documented there.

void ProximalSwitchRestoration::enter_restoration(const ProgressMeasures &reference,
                                                  const Eigen::Ref<const Eigen::VectorXd> &primals,
                                                  double mu) {
    reference_ = reference;
    x_r_ = primals;
    // (1): ζ = resto_proximity_weight * sqrt(mu), set ONCE here from the mu
    // live at this call — never re-derived from a later, live mu.
    zeta_ = kRestoProximityWeight * std::sqrt(mu);
    // (2): d_i = min(1, 1/|x_R_i|); diagonal_ = zeta * d_i^2.
    d_.resize(x_r_.size());
    for (Eigen::Index i = 0; i < x_r_.size(); ++i) {
        d_[i] = std::min(1.0, 1.0 / std::abs(x_r_[i]));
    }
    diagonal_ = zeta_ * d_.array().square();
    active_ = true;
    ++entries_;
}

void ProximalSwitchRestoration::reset() {
    active_ = false;
    x_r_.resize(0);
    d_.resize(0);
    diagonal_.resize(0);
    zeta_ = 0.0;
    reference_ = ProgressMeasures{};
    entries_ = 0;
    returned_ = 0;
    iterations_in_mode_ = 0;
}

double ProximalSwitchRestoration::proximal_objective(
    const Eigen::Ref<const Eigen::VectorXd> &primals) const {
    // (2): P(x) = (ζ/2) * sum_i d_i^2 * (x_i - x_R_i)^2 = 0.5 * sum_i
    // diagonal_[i] * (x_i - x_R_i)^2, using the cached diagonal_ = ζ*d_i^2.
    const Eigen::VectorXd delta = primals - x_r_;
    return 0.5 * diagonal_.dot(delta.cwiseProduct(delta));
}

void ProximalSwitchRestoration::add_proximal_gradient(
    const Eigen::Ref<const Eigen::VectorXd> &primals, Eigen::Ref<Eigen::VectorXd> grad_out) const {
    // (2): dP/dx_i = ζ * d_i^2 * (x_i - x_R_i) = diagonal_[i] * (x_i - x_R_i).
    grad_out += diagonal_.cwiseProduct(primals - x_r_);
}

// entry_permitted() (virtual, shared default body) and append_diagnostics()
// (non-virtual) are both inherited unoverridden from RestorationStrategy
// (restoration.h) — both concrete strategies share the identical
// entries_/iterations_in_mode_ pair.

// NestedL1Restoration — condensed l1 elastic feasibility restoration. See
// l1_restoration.h for the full formulation, the pinned Ipopt citations per
// formula, and the disclosed design decisions. The code below transcribes the
// closed-form slack init (4), the per-iteration condensation (pivot + r̃) and
// step recovery (5), the live-μ proximal objective/gradient/diagonal (2)/(3),
// and the fraction-to-boundary caps documented there.

void NestedL1Restoration::enter_restoration(const ProgressMeasures &reference,
                                            const Eigen::Ref<const Eigen::VectorXd> &primals,
                                            double mu) {
    // Guard-only entry: the nested solver path enters through enter_nested();
    // this records just the reference/center and the entry counters so the
    // budget guard and reference() accessor work if this base entry is used.
    (void)mu;
    reference_ = reference;
    x_r_ = primals;
    active_ = true;
    ++entries_;
}

void NestedL1Restoration::reset() {
    active_ = false;
    reference_ = ProgressMeasures{};
    x_r_.resize(0);
    dr2_.resize(0);
    resto_mu_ = 0.0;
    n_e_.resize(0);
    p_e_.resize(0);
    z_ne_.resize(0);
    z_pe_.resize(0);
    n_i_.resize(0);
    p_i_.resize(0);
    z_ni_.resize(0);
    z_pi_.resize(0);
    dn_e_.resize(0);
    dp_e_.resize(0);
    dzn_e_.resize(0);
    dzp_e_.resize(0);
    dn_i_.resize(0);
    dp_i_.resize(0);
    dzn_i_.resize(0);
    dzp_i_.resize(0);
    e_pivots_.resize(0);
    i_pivots_.resize(0);
    entries_ = 0;
    returned_ = 0;
    iterations_in_mode_ = 0;
    recenter_calls_ = 0;
}

double
NestedL1Restoration::proximal_objective(const Eigen::Ref<const Eigen::VectorXd> &primals) const {
    (void)primals;
    throw std::logic_error("NestedL1Restoration does not use the frozen-proximal-coefficient "
                           "objective surface; the live-mu nested_objective is used instead");
}

void NestedL1Restoration::add_proximal_gradient(const Eigen::Ref<const Eigen::VectorXd> &primals,
                                                Eigen::Ref<Eigen::VectorXd> grad_out) const {
    (void)primals;
    (void)grad_out;
    throw std::logic_error("NestedL1Restoration does not use the frozen-proximal-coefficient "
                           "gradient surface; the live-mu add_nested_gradient is used instead");
}

const Eigen::VectorXd &NestedL1Restoration::proximal_diagonal() const {
    throw std::logic_error("NestedL1Restoration does not use the frozen-proximal-coefficient "
                           "Hessian surface; the live-mu nested_primal_diagonal is used instead");
}

// entry_permitted() (virtual, shared default body) and append_diagnostics()
// (non-virtual) are both inherited unoverridden from RestorationStrategy
// (restoration.h) — same near-feasible guard + per-phase entry budget as the
// proximal switch (single-measure adaptation disclosure (d)); both concrete
// strategies share the identical entries_/iterations_in_mode_ pair.

void NestedL1Restoration::init_channel(const Eigen::Ref<const Eigen::VectorXd> &residuals,
                                       double mu, Eigen::VectorXd &n, Eigen::VectorXd &p,
                                       Eigen::VectorXd &zn, Eigen::VectorXd &zp) const {
    const Eigen::Index m = residuals.size();
    n.resize(m);
    p.resize(m);
    zn.resize(m);
    zp.resize(m);
    for (Eigen::Index i = 0; i < m; ++i) {
        // (4): closed-form positive-root init at the given barrier parameter
        // (resto_mu_ at entry; the live μ at a second-level re-center).
        const ElasticSlackInit s = l1_elastic_slack_init(residuals[i], mu, kRestoPenaltyParameter);
        n[i] = s.n;
        p[i] = s.p;
        zn[i] = s.zn;
        zp[i] = s.zp;
    }
}

void NestedL1Restoration::update_pivots(const Eigen::VectorXd &n, const Eigen::VectorXd &p,
                                        const Eigen::VectorXd &zn, const Eigen::VectorXd &zp,
                                        Eigen::VectorXd &pivots) {
    // (5): pivot = n/z_n + p/z_p (POSITIVE; the seam negates it into (y,y)).
    pivots = n.cwiseQuotient(zn) + p.cwiseQuotient(zp);
}

void NestedL1Restoration::enter_nested(const ProgressMeasures &reference,
                                       const Eigen::Ref<const Eigen::VectorXd> &primals,
                                       const Eigen::Ref<const Eigen::VectorXd> &eq_residuals,
                                       const Eigen::Ref<const Eigen::VectorXd> &iq_residuals,
                                       double outer_mu) {
    reference_ = reference;
    x_r_ = primals;

    // (3): D_R^2 = diag(1/max(1,|x_R_i|))^2, cached.
    dr2_.resize(x_r_.size());
    for (Eigen::Index i = 0; i < x_r_.size(); ++i) {
        const double di = 1.0 / std::max(1.0, std::abs(x_r_[i]));
        dr2_[i] = di * di;
    }

    // (4): resto_mu = max(outer_mu, ||h||_inf, ||g+s||_inf).
    double m = outer_mu;
    if (eq_residuals.size() > 0) {
        m = std::max(m, eq_residuals.cwiseAbs().maxCoeff());
    }
    if (iq_residuals.size() > 0) {
        m = std::max(m, iq_residuals.cwiseAbs().maxCoeff());
    }
    resto_mu_ = m;

    // (4): closed-form elastic init per channel at the entry barrier parameter.
    init_channel(eq_residuals, resto_mu_, n_e_, p_e_, z_ne_, z_pe_);
    init_channel(iq_residuals, resto_mu_, n_i_, p_i_, z_ni_, z_pi_);

    // (5): pivots from the fresh elastic state.
    update_pivots(n_e_, p_e_, z_ne_, z_pe_, e_pivots_);
    update_pivots(n_i_, p_i_, z_ni_, z_pi_, i_pivots_);

    // Recovered steps start at zero (no step recovered until the first solve).
    dn_e_ = Eigen::VectorXd::Zero(n_e_.size());
    dp_e_ = Eigen::VectorXd::Zero(p_e_.size());
    dzn_e_ = Eigen::VectorXd::Zero(z_ne_.size());
    dzp_e_ = Eigen::VectorXd::Zero(z_pe_.size());
    dn_i_ = Eigen::VectorXd::Zero(n_i_.size());
    dp_i_ = Eigen::VectorXd::Zero(p_i_.size());
    dzn_i_ = Eigen::VectorXd::Zero(z_ni_.size());
    dzp_i_ = Eigen::VectorXd::Zero(z_pi_.size());

    active_ = true;
    ++entries_;
}

void NestedL1Restoration::nested_complementarity(double &sum, double &min_comp, double &max_comp,
                                                 int &count) const {
    sum = 0.0;
    count = 0;
    min_comp = std::numeric_limits<double>::infinity();
    max_comp = -std::numeric_limits<double>::infinity();
    // Fold one channel's elastic complementarity products (v = n or p, z the
    // paired bound multiplier) into the aggregates. The cwiseProduct reduction
    // expressions evaluate lazily — no heap temporary is materialized.
    auto accumulate = [&](const Eigen::VectorXd &v, const Eigen::VectorXd &z) {
        if (v.size() == 0)
            return;
        const auto prod = v.cwiseProduct(z);
        const double channel = prod.sum();
        double least = 0.0, largest = 0.0;
        detail::extreme_pairs(prod, channel, least, largest);
        sum += channel;
        min_comp = detail::nan_sticky_min(min_comp, least);
        max_comp = detail::nan_sticky_max(max_comp, largest);
        count += static_cast<int>(v.size());
    };
    accumulate(n_e_, z_ne_);
    accumulate(p_e_, z_pe_);
    accumulate(n_i_, z_ni_);
    accumulate(p_i_, z_pi_);
}

void NestedL1Restoration::nested_multiplier_l1(double &l1, int &count) const {
    l1 = z_ne_.lpNorm<1>() + z_pe_.lpNorm<1>() + z_ni_.lpNorm<1>() + z_pi_.lpNorm<1>();
    count = static_cast<int>(z_ne_.size() + z_pe_.size() + z_ni_.size() + z_pi_.size());
}

void NestedL1Restoration::condensed_residuals(double mu,
                                              const Eigen::Ref<const Eigen::VectorXd> &eq_residuals,
                                              const Eigen::Ref<const Eigen::VectorXd> &iq_residuals,
                                              const Eigen::Ref<const Eigen::VectorXd> &eq_lmults,
                                              const Eigen::Ref<const Eigen::VectorXd> &iq_lmults,
                                              Eigen::Ref<Eigen::VectorXd> eq_rtilde_out,
                                              Eigen::Ref<Eigen::VectorXd> iq_rtilde_out) const {
    const double rho = kRestoPenaltyParameter;
    // (5): r̃ = (c+n−p) + μ/z_n − (n/z_n)(ρ+y) − μ/z_p + (p/z_p)(ρ−y).
    auto condense = [&](const Eigen::Ref<const Eigen::VectorXd> &c, const Eigen::VectorXd &n,
                        const Eigen::VectorXd &p, const Eigen::VectorXd &zn,
                        const Eigen::VectorXd &zp, const Eigen::Ref<const Eigen::VectorXd> &y,
                        Eigen::Ref<Eigen::VectorXd> out) {
        for (Eigen::Index i = 0; i < c.size(); ++i) {
            out[i] = (c[i] + n[i] - p[i]) + mu / zn[i] - (n[i] / zn[i]) * (rho + y[i]) -
                     mu / zp[i] + (p[i] / zp[i]) * (rho - y[i]);
        }
    };
    condense(eq_residuals, n_e_, p_e_, z_ne_, z_pe_, eq_lmults, eq_rtilde_out);
    condense(iq_residuals, n_i_, p_i_, z_ni_, z_pi_, iq_lmults, iq_rtilde_out);
}

void NestedL1Restoration::elastic_kkt_residuals(
    const Eigen::Ref<const Eigen::VectorXd> &eq_residuals,
    const Eigen::Ref<const Eigen::VectorXd> &iq_residuals,
    const Eigen::Ref<const Eigen::VectorXd> &eq_lmults,
    const Eigen::Ref<const Eigen::VectorXd> &iq_lmults, double &eq_primal_inf,
    double &iq_primal_inf, double &dual_inf) const {
    const double rho = kRestoPenaltyParameter;
    // Row residual c + n - p; elastic stationarity rho + y - z_n (n) and rho - y - z_p (p), the
    // residuals recover_elastic_steps's dz_n, dz_p close. NaN-sticky, as the original rows' norms.
    dual_inf = 0.0;
    auto channel = [&](const Eigen::Ref<const Eigen::VectorXd> &c, const Eigen::VectorXd &n,
                       const Eigen::VectorXd &p, const Eigen::VectorXd &zn,
                       const Eigen::VectorXd &zp, const Eigen::Ref<const Eigen::VectorXd> &y) {
        if (c.size() == 0)
            return 0.0;
        const double dn = nan_sticky_inf_norm((rho + y.array() - zn.array()).matrix());
        const double dp = nan_sticky_inf_norm((rho - y.array() - zp.array()).matrix());
        dual_inf = std::isnan(dual_inf) || std::isnan(dn) || std::isnan(dp)
                       ? std::numeric_limits<double>::quiet_NaN()
                       : std::max({dual_inf, dn, dp});
        return nan_sticky_inf_norm(c + n - p);
    };
    eq_primal_inf = channel(eq_residuals, n_e_, p_e_, z_ne_, z_pe_, eq_lmults);
    iq_primal_inf = channel(iq_residuals, n_i_, p_i_, z_ni_, z_pi_, iq_lmults);
}

void NestedL1Restoration::elastic_primal_inf_divided(
    const Eigen::Ref<const Eigen::VectorXd> &eq_residuals,
    const Eigen::Ref<const Eigen::VectorXd> &iq_residuals, const Eigen::VectorXd &eq_div,
    const Eigen::VectorXd &iq_div, double &eq_primal_inf, double &iq_primal_inf) const {
    auto channel = [](const Eigen::Ref<const Eigen::VectorXd> &c, const Eigen::VectorXd &n,
                      const Eigen::VectorXd &p, const Eigen::VectorXd &d) {
        if (c.size() == 0)
            return 0.0;
        return nan_sticky_inf_norm(((c + n - p).array() / d.array()).matrix());
    };
    eq_primal_inf = channel(eq_residuals, n_e_, p_e_, eq_div);
    iq_primal_inf = channel(iq_residuals, n_i_, p_i_, iq_div);
}

double
NestedL1Restoration::nested_objective(double mu,
                                      const Eigen::Ref<const Eigen::VectorXd> &primals) const {
    // (2)/(3): ρ·Σ(n+p) + (η(μ)/2)‖D_R(x−x_R)‖², η(μ) recomputed from μ.
    const double eta = kRestoProximityWeight * std::sqrt(mu);
    const double slack_sum = n_e_.sum() + p_e_.sum() + n_i_.sum() + p_i_.sum();
    const Eigen::VectorXd dx = primals - x_r_;
    const double prox = 0.5 * eta * dr2_.dot(dx.cwiseProduct(dx));
    return kRestoPenaltyParameter * slack_sum + prox;
}

void NestedL1Restoration::add_nested_gradient(double mu,
                                              const Eigen::Ref<const Eigen::VectorXd> &primals,
                                              Eigen::Ref<Eigen::VectorXd> grad_out) const {
    // (2)/(3): ∇_x = η(μ)·D_R²·(x−x_R); accumulated (+=) into grad_out.
    const double eta = kRestoProximityWeight * std::sqrt(mu);
    grad_out += eta * dr2_.cwiseProduct(primals - x_r_);
}

void NestedL1Restoration::nested_primal_diagonal(double mu,
                                                 Eigen::Ref<Eigen::VectorXd> diag_out) const {
    // (2)/(3): proximal Hessian diagonal on the x rows, η(μ)·D_R² (written).
    const double eta = kRestoProximityWeight * std::sqrt(mu);
    diag_out = eta * dr2_;
}

void NestedL1Restoration::recover_elastic_steps(double mu,
                                                const Eigen::Ref<const Eigen::VectorXd> &eq_lmults,
                                                const Eigen::Ref<const Eigen::VectorXd> &iq_lmults,
                                                const Eigen::Ref<const Eigen::VectorXd> &eq_dy,
                                                const Eigen::Ref<const Eigen::VectorXd> &iq_dy) {
    const double rho = kRestoPenaltyParameter;
    // (5): Δn = μ/z_n − (n/z_n)(ρ+y) − (n/z_n)Δy;
    //      Δp = μ/z_p − (p/z_p)(ρ−y) + (p/z_p)Δy;
    //      Δz_n = Δy + ρ + y − z_n;  Δz_p = −Δy + ρ − y − z_p.
    auto recover = [&](const Eigen::VectorXd &n, const Eigen::VectorXd &p,
                       const Eigen::VectorXd &zn, const Eigen::VectorXd &zp,
                       const Eigen::Ref<const Eigen::VectorXd> &y,
                       const Eigen::Ref<const Eigen::VectorXd> &dy, Eigen::VectorXd &dn,
                       Eigen::VectorXd &dp, Eigen::VectorXd &dzn, Eigen::VectorXd &dzp) {
        const Eigen::Index m = n.size();
        dn.resize(m);
        dp.resize(m);
        dzn.resize(m);
        dzp.resize(m);
        for (Eigen::Index i = 0; i < m; ++i) {
            dn[i] = mu / zn[i] - (n[i] / zn[i]) * (rho + y[i]) - (n[i] / zn[i]) * dy[i];
            dp[i] = mu / zp[i] - (p[i] / zp[i]) * (rho - y[i]) + (p[i] / zp[i]) * dy[i];
            dzn[i] = dy[i] + rho + y[i] - zn[i];
            dzp[i] = -dy[i] + rho - y[i] - zp[i];
        }
    };
    recover(n_e_, p_e_, z_ne_, z_pe_, eq_lmults, eq_dy, dn_e_, dp_e_, dzn_e_, dzp_e_);
    recover(n_i_, p_i_, z_ni_, z_pi_, iq_lmults, iq_dy, dn_i_, dp_i_, dzn_i_, dzp_i_);
}

void NestedL1Restoration::recenter_elastics(double mu,
                                            const Eigen::Ref<const Eigen::VectorXd> &eq_residuals,
                                            const Eigen::Ref<const Eigen::VectorXd> &iq_residuals) {
    // (f): second-level closed-form re-solve of the separable elastic subproblem
    // holding x and s fixed. Re-center BOTH channels' pairs at the LIVE μ from the
    // current raw residuals, reusing the entry-init quadratic (init_channel) — the
    // pairs land on the exact n·z=μ pairing the pivots/recovery are built from
    // (disclosure (f): z is re-centered alongside n,p, unlike Ipopt's keep-z).
    init_channel(eq_residuals, mu, n_e_, p_e_, z_ne_, z_pe_);
    init_channel(iq_residuals, mu, n_i_, p_i_, z_ni_, z_pi_);

    // Pivots track the re-centered state; the stale recovered steps are dropped
    // (the next iteration recovers fresh steps from the re-centered pairs).
    update_pivots(n_e_, p_e_, z_ne_, z_pe_, e_pivots_);
    update_pivots(n_i_, p_i_, z_ni_, z_pi_, i_pivots_);
    dn_e_ = Eigen::VectorXd::Zero(n_e_.size());
    dp_e_ = Eigen::VectorXd::Zero(p_e_.size());
    dzn_e_ = Eigen::VectorXd::Zero(z_ne_.size());
    dzp_e_ = Eigen::VectorXd::Zero(z_pe_.size());
    dn_i_ = Eigen::VectorXd::Zero(n_i_.size());
    dp_i_ = Eigen::VectorXd::Zero(p_i_.size());
    dzn_i_ = Eigen::VectorXd::Zero(z_ni_.size());
    dzp_i_ = Eigen::VectorXd::Zero(z_pi_.size());

    ++recenter_calls_;
}

namespace {
// Fraction-to-boundary tau cap over one positive-variable / step pair: the
// largest alpha in (0,1] keeping v + alpha*dv >= (1-tau)*v for every entry.
double l1resto_tau_cap(double alpha, const Eigen::VectorXd &v, const Eigen::VectorXd &dv,
                       double tau) {
    for (Eigen::Index i = 0; i < v.size(); ++i) {
        if (dv[i] < 0.0) {
            alpha = std::min(alpha, -tau * v[i] / dv[i]);
        }
    }
    return alpha;
}
} // namespace

double NestedL1Restoration::primal_boundary_alpha(double tau) const {
    double alpha = 1.0;
    alpha = l1resto_tau_cap(alpha, n_e_, dn_e_, tau);
    alpha = l1resto_tau_cap(alpha, p_e_, dp_e_, tau);
    alpha = l1resto_tau_cap(alpha, n_i_, dn_i_, tau);
    alpha = l1resto_tau_cap(alpha, p_i_, dp_i_, tau);
    return alpha;
}

double NestedL1Restoration::dual_boundary_alpha(double tau) const {
    double alpha = 1.0;
    alpha = l1resto_tau_cap(alpha, z_ne_, dzn_e_, tau);
    alpha = l1resto_tau_cap(alpha, z_pe_, dzp_e_, tau);
    alpha = l1resto_tau_cap(alpha, z_ni_, dzn_i_, tau);
    alpha = l1resto_tau_cap(alpha, z_pi_, dzp_i_, tau);
    return alpha;
}

void NestedL1Restoration::apply_elastic_step(double alpha_primal, double alpha_dual) {
    n_e_ += alpha_primal * dn_e_;
    p_e_ += alpha_primal * dp_e_;
    z_ne_ += alpha_dual * dzn_e_;
    z_pe_ += alpha_dual * dzp_e_;
    n_i_ += alpha_primal * dn_i_;
    p_i_ += alpha_primal * dp_i_;
    z_ni_ += alpha_dual * dzn_i_;
    z_pi_ += alpha_dual * dzp_i_;
    // Pivots track the moved elastic state.
    update_pivots(n_e_, p_e_, z_ne_, z_pe_, e_pivots_);
    update_pivots(n_i_, p_i_, z_ni_, z_pi_, i_pivots_);
}

void NestedL1Restoration::clamp_elastic_multipliers(double mu_clip, double kappa_sigma) {
    // Ipopt's restoration problem is an ordinary barrier problem in which n and p are bounded
    // variables, so its correct_bound_multiplier clamps their multipliers with the rest; the
    // nested phase condenses them out of the KKT system but keeps the same pairs.
    auto clamp = [mu_clip, kappa_sigma](const Eigen::VectorXd &v, Eigen::VectorXd &z) {
        for (Eigen::Index i = 0; i < v.size(); i++)
            z[i] = std::max(std::min(z[i], kappa_sigma * mu_clip / v[i]),
                            mu_clip / (kappa_sigma * v[i]));
    };
    clamp(n_e_, z_ne_);
    clamp(p_e_, z_pe_);
    clamp(n_i_, z_ni_);
    clamp(p_i_, z_pi_);
    update_pivots(n_e_, p_e_, z_ne_, z_pe_, e_pivots_);
    update_pivots(n_i_, p_i_, z_ni_, z_pi_, i_pivots_);
}

double
NestedL1Restoration::trial_objective(double mu, double alpha,
                                     const Eigen::Ref<const Eigen::VectorXd> &trial_primals) const {
    const double eta = kRestoProximityWeight * std::sqrt(mu);
    // Slacks along the step at fraction alpha: n+αΔn, p+αΔp (both channels).
    const double slack_sum = (n_e_ + alpha * dn_e_).sum() + (p_e_ + alpha * dp_e_).sum() +
                             (n_i_ + alpha * dn_i_).sum() + (p_i_ + alpha * dp_i_).sum();
    const Eigen::VectorXd dx = trial_primals - x_r_;
    const double prox = 0.5 * eta * dr2_.dot(dx.cwiseProduct(dx));
    return kRestoPenaltyParameter * slack_sum + prox;
}

double NestedL1Restoration::trial_objective_elastic_slope() const {
    // d/dalpha of rho * sum(n + alpha*dn + p + alpha*dp) (trial_objective's elastic term).
    return kRestoPenaltyParameter * (dn_e_.sum() + dp_e_.sum() + dn_i_.sum() + dp_i_.sum());
}

double NestedL1Restoration::elastic_barrier(double mu, double alpha) const {
    // -mu * sum ln(v + alpha dv) over the four elastic blocks. Every trial fraction the line
    // search passes is at most the elastic fraction-to-boundary cap (primal_boundary_alpha), so
    // every argument is positive.
    double sum = 0.0;
    auto add = [&sum, alpha](const Eigen::VectorXd &v, const Eigen::VectorXd &dv) {
        for (Eigen::Index i = 0; i < v.size(); ++i)
            sum += std::log(v[i] + alpha * dv[i]);
    };
    add(n_e_, dn_e_);
    add(p_e_, dp_e_);
    add(n_i_, dn_i_);
    add(p_i_, dp_i_);
    return -mu * sum;
}

double NestedL1Restoration::elastic_barrier_slope(double mu) const {
    double sum = 0.0;
    auto add = [&sum](const Eigen::VectorXd &v, const Eigen::VectorXd &dv) {
        for (Eigen::Index i = 0; i < v.size(); ++i)
            sum += dv[i] / v[i];
    };
    add(n_e_, dn_e_);
    add(p_e_, dp_e_);
    add(n_i_, dn_i_);
    add(p_i_, dp_i_);
    return -mu * sum;
}

void NestedL1Restoration::trial_residual_shift(double alpha,
                                               Eigen::Ref<Eigen::VectorXd> eq_shift_out,
                                               Eigen::Ref<Eigen::VectorXd> iq_shift_out) const {
    // shift = (n + αΔn) − (p + αΔp), added to the raw constraint residuals.
    eq_shift_out = (n_e_ + alpha * dn_e_) - (p_e_ + alpha * dp_e_);
    iq_shift_out = (n_i_ + alpha * dn_i_) - (p_i_ + alpha * dp_i_);
}

} // namespace hven
