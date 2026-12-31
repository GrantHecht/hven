// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// restoration.h -- the restoration phase's l1 feasibility-problem model
// wrapper. The RESTORATION PHASE note ("the header note"), build_subproblem,
// and qp_failure_is_retryable live in sqp/sqp_solver.h; the elastic tier
// compared against is detail/sqp/globalization/elastic.h's. Every member
// function of RestorationModel declared here is defined in
// src/sqp/globalization/soc_elastic_restoration.cpp (with soc.h's and
// elastic.h's definitions). One consequence worth stating where the class is:
// `n()` is the class's KEY FUNCTION, so the vtable/typeinfo are emitted in that
// TU alone rather than weakly in every TU touching the class.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <deque>
#include <limits>
#include <optional>
#include <stdexcept>
#include <vector>

#include <Eigen/SparseCore>
#include <fmt/format.h>

#include <hven/core/solver_counters.h>
#include <hven/core/types.h>
#include <hven/detail/model/absent_bound.h>
#include <hven/detail/model/nlp_model.h>
#include <hven/detail/sqp/globalization/funnel.h>
#include <hven/detail/sqp/nlp_eval.h>

namespace hven::detail {

/// The fraction of trust_region_initial the trust region restarts at when the main loop
/// resumes from restoration: one order of magnitude is the conservative reading
/// of "start again", and the growth rule earns it back (see sqp_solver.h's
/// WHAT RESUMING DOES). A solve on the active-set kernel alone goes on with the phase's
/// radius instead (globalization/trust_region.h, resumed_radius).
inline constexpr double kRestoreRadiusFactor = 0.1;

/// The fraction of the windowed best parent h the phase must reach to stay alive: a
/// fall of at least 10% over the window.
inline constexpr double kRestorationStallFraction = 0.9;

/// The fewest passes a stall verdict may rest on: the reference sample must lie at least
/// this many passes back, so one pass costing more than the window cannot fire it alone.
inline constexpr std::size_t kRestorationStallMinPasses = 5;

/// @brief The restoration phase's stall test (in place of a fixed
///        budget): the phase is stalled when its best parent h has not fallen by at least
///        10% over the last `window` units of work and at least five passes.
///
/// The unit (restoration_work) is a factorization of the walk. On the active-set kernel it is a
/// minor iteration: a subproblem there needs few factorizations or none, but at least one
/// iteration, as one of the walk needs a factorization.
///
/// `observe(W, h)` is called once per measured pass with the phase's cumulative
/// work W (across the phase's runs) and that pass's parent h. The window's
/// best is the running minimum of every h observed, so a regularized restart whose own
/// incumbent starts higher does not undo progress; `new_run()` forgets the samples but
/// keeps that best. Stalled at W iff at least kRestorationStallMinPasses + 1 = 6 passes
/// have been observed in this run (since construction or the last `new_run()`) and
/// best(W) > kRestorationStallFraction * the reference best. The reference is the best
/// recorded at the latest sample that lies at or before W - window AND at least
/// kRestorationStallMinPasses passes before this one; with no such sample there is no
/// verdict. A NaN observation never improves the best.
class RestorationStallWindow {
  public:
    explicit RestorationStallWindow(Index window) : window_(window) {}

    bool observe(Index work, double best_h) {
        if (best_h < best_) {
            best_ = best_h;
        }
        samples_.push_back({work, best_});
        const Index horizon = work - window_;
        while (samples_.size() > kRestorationStallMinPasses + 1 && samples_[1].work <= horizon) {
            samples_.pop_front();
        }
        return samples_.size() > kRestorationStallMinPasses && samples_.front().work <= horizon &&
               !(best_ <= kRestorationStallFraction * samples_.front().best_h);
    }

    /// A regularized restart's passes must not inherit the failed run's span.
    void new_run() { samples_.clear(); }

  private:
    struct Sample {
        Index work;
        double best_h;
    };
    Index window_;
    double best_ = std::numeric_limits<double>::infinity();
    std::deque<Sample> samples_;
};

/// The work of a solve in the unit of the phase's stall window (RestorationStallWindow).
inline Index restoration_work(const SqpCounters &counters, bool on_kernel) {
    return on_kernel ? counters.qp_minor_iters : counters.factorizations;
}

/// The upper bound on a slack: none. Written as +inf, the one spelling of an
/// absent side under every CommonOptions::infinite_bound (a finite stand-in would
/// become a real bound under a larger threshold). The restoration sub-solve's
/// bridge read the former 1e20 as +inf at the default threshold already, and
/// every subproblem bound arithmetic (upper - x) keeps an infinity infinite.
inline constexpr double kRestorationSlackBound = std::numeric_limits<double>::infinity();

/// The restored point's violation (the convergence test's inf-norm) must exceed this
/// multiple of `feas_tol` before a kOptimal restoration sub-solve is read as a certificate
/// of infeasibility. 2 = the sub-solve's own row tolerance plus its slack-activity
/// tolerance, the most violation a converged sub-solve can leave unpriced; the driver's
/// infeasibility-certificate test states the argument.
inline constexpr double kCertificateViolationMargin = 2.0;

/// @brief The restoration phase's own best order, in place of the shared
///        `best_improves` on the restoration sub-driver.
///
/// A phase iterate replaces the incumbent only when it is feasible for the PHASE's own
/// problem (@p phase_violation, the sub-solve's convergence feasibility measure, at most
/// @p feasibility_tol) and its PARENT violation @p parent_h is strictly below the
/// incumbent's @p best_parent_h. The incumbent starts at the parent h of the phase's start,
/// so the start itself is never handed back: a phase in which no iterate improves on it
/// returns its last point. The shared order put the phase's own feasibility first; with
/// nonlinear rows the exactly-feasible start then beat every later point. NaN never wins.
inline bool restoration_best_improves(double phase_violation, double parent_h, double best_parent_h,
                                      double feasibility_tol) {
    return phase_violation <= feasibility_tol && parent_h < best_parent_h;
}

/// @brief THE RESTORATION ENTRY RULE (SqpOptions::max_restoration_entries), the ONE
/// copy: a first request is serviced; a later one only below the cap AND only once the main loop
/// has accepted a step since the previous resume (@p steps_accepted beyond
/// @p accepted_at_resume). Read by `SqpSolverImpl::enter_restoration` to refuse a request and by
/// the elastic funnel restoration trigger to decline one the entry would refuse -- so that
/// trigger can never produce an outcome the shrink route would not.
inline bool restoration_entry_admissible(long long entries, long long max_entries,
                                         long long steps_accepted, long long accepted_at_resume) {
    return entries < max_entries && (entries == 0 || steps_accepted > accepted_at_resume);
}

/// @brief WHICH JUDGE A RESTORATION PHASE HAS. It is said here, and chosen in one place, where
/// SqpSolverImpl::enter_restoration builds the driver of a phase's sub-solve:
///  - a phase whose subproblems are the active-set kernel's (SqpSolverImpl::kernel_alone) is
///    judged by the violation itself, by this strategy. It has no funnel, no width and no
///    feasibility step;
///  - every other phase is judged as the solve around it is, by the funnel.
///
/// THE CLOSED FORM. A phase minimizes, over (x, sp, sm, si),
///     sum_i sigmaE_i (sp_i + sm_i) + sum_j sigmaI_j si_j
///     s.t.  cE_i(x) + sigmaE_i (sp_i - sm_i) = 0,  cI_j(x) - sigmaI_j si_j <= 0,
///           sp, sm, si >= 0,
/// with the row factors sigma = max(1, ||grad c(x_entry)||inf) >= 1 (RestorationModel). For a fixed
/// x the smallest slacks that satisfy the rows are
///     sp_i = max(0, -cE_i(x)) / sigmaE_i,   sm_i = max(0, cE_i(x)) / sigmaE_i,
///     si_j = max(0, cI_j(x)) / sigmaI_j.
/// They are nonnegative, the equality rows are then 0 (cE + max(0, -cE) - max(0, cE) = 0), the
/// inequality rows are cI - max(0, cI) = min(0, cI) <= 0, and the objective is
///     h(x) = ||cE(x)||_1 + sum_j max(0, cI_j(x)),
/// the violation, in the units of the rows the phase is given. RestorationModel::reset_slacks sets
/// them, at every trial point, second-order correction and last point of a failed subproblem that
/// is judged, and the point is measured again. So every iterate of the phase carries them (a zero
/// step, taken unjudged, moves them by no more than it moves x). A rejected trial keeps the slacks
/// of the subproblem's step, whose rows are what a second-order correction corrects.
///
/// WHAT DOES NOT OCCUR IN IT. p = 0 satisfies the rows of every subproblem, so none is infeasible
/// but by rounding, and the phase's elastic ladder is then reached only after a subproblem failed.
/// No step is a feasibility step, so no radius grows by that rule (feasibility_step_widens), and
/// nothing is refused at a funnel's ceiling. Nor has the absolute floor of the funnel's width, a
/// rule of the other phases, anything to hold here.
///
/// THE JUDGE. From y_k with its slacks in closed form the subproblem's step d promises the fall
///     pred = h(x_k) - l(d) - d_x' H d_x / 2,
/// where l(d) is the value of the phase's objective after the step, which is at least the violation
/// of the linearized rows at x_k + d_x. With y+ the trial with its slacks in closed form, the step
/// is accepted only if
///     pred > 0   and   h(x_k) - h(x+) >= kFunnelSigma * pred,   h(x+) < h(x_k),
/// and is rejected otherwise, to be taken again in a smaller region. So an accepted step lowers the
/// violation. This is sufficient decrease of the constraint violation in the restoration phase:
/// Kiessling, Leyffer and Vanaret, "A unified funnel restoration SQP algorithm", Math. Program.
/// 217 (2026), Algorithm 2, whose restoration phase "simply enforces the Armijo condition on the
/// constraint violation"; their solver Uno uses an l1 merit function there.
///
/// THE END. Such a phase ends as converged at the first iterate with h(x) <= feasibility_tol
/// (restoration_phase_restored). The phase's rows are the caller's, unscaled, so the tolerance is
/// read in the caller's units.
class RestorationViolationStrategy final : public GlobalizationStrategy {
  public:
    /// kAcceptObjectiveStep (the phase's objective is the violation) or kReject. @p ctx.f_old and
    /// @p ctx.f_new are that objective at the iterate and at the trial, both with the slacks in
    /// closed form, and @p ctx.pred_df the fall the subproblem promises. No other member is read.
    StepVerdict judge(const StepContext &ctx) override;
    /// Nothing to reset: the judge holds no width.
    void reset(double) override { last_cause_ = RejectCause::kNone; }
    RejectCause last_reject_cause() const override { return last_cause_; }

  private:
    RejectCause last_cause_ = RejectCause::kNone;
};

/// @brief Whether a phase judged by the violation has restored: @p violation_l1, h(x) in the
/// caller's units (RestorationModel::original_violation_l1), is within @p feasibility_tol. No
/// row then misses by more than that. False for a NaN.
inline bool restoration_phase_restored(double violation_l1, double feasibility_tol) {
    return violation_l1 <= feasibility_tol;
}

/// @brief The l1 FEASIBILITY PROBLEM of the restoration phase, as an NlpModel
/// wrapping the caller's own model:
///
///     min   sum_i sigmaE_i (sp_i + sm_i) + sum_j sigmaI_j si_j
///     s.t.  cE(x) + sigmaE.*(sp - sm)  = 0
///           cI(x) - sigmaI.*si        <= 0
///           l <= x <= u,   sp, sm, si >= 0
///
/// in y = (x, sp, sm, si), with n + 2*me + mi variables and the SAME me and mi
/// (the slacks add COLUMNS, never rows — the same shape choice as the elastic
/// tier). Minimizing this minimizes h(x) = ||cE(x)||_1 +
/// sum_j max(0, cI_j(x)) EXACTLY (sqp_solver.h's EXACTNESS paragraph is the
/// argument this class is built to satisfy).
///
/// THE SIGMA SCALING: sigmaE_i = max(1, ||grad cE_i(x_entry)||inf), sigmaI_j
/// likewise, computed ONCE at construction (the wrapper's variables must have
/// constant units) from the Jacobians already in hand at entry — scale the
/// constructed COLUMN to the row it joins, which is why the slack columns are
/// +/-sigma rather than +/-1. Because the objective coefficient carries the
/// SAME sigma, the objective is still the actual violation and the multiplier
/// certificate is unchanged.
///
/// max(1, .) rather than the row norm itself: a column must never be scaled UP,
/// or a small Jacobian row would shrink the column entry and inflate the slack
/// variable, trading this conditioning problem for its mirror image.
///
/// LIFETIME: holds a REFERENCE to the wrapped model, which must outlive it; the
/// driver constructs one on the stack for the duration of one restoration.
class RestorationModel final : public NlpModel {
  public:
    /// @param ev Must be eval_nlp(model, x_entry) -- the entry point's
    /// evaluation, already in hand, from which both the sigmas and the start
    /// point's slacks are read without a single extra model call. The start's
    /// x-block is x_entry CLAMPED into the model's box; only
    /// when that moves a component are the rows re-evaluated, once, at the
    /// clamped point (`start_clamps()` counts the moved components).
    RestorationModel(const NlpModel &model, const Vec &x_entry, const NlpEval &ev);

    /// @param regularized_curvature THE REGULARIZED CURVATURE
    /// (the restart of SqpOptions::restoration_curvature == kModelThenRegularized). False is
    /// the wrapper above,
    /// to the byte. True replaces the constraint curvature `eval_hess` returns with
    /// the Levenberg-Marquardt model of the class note's REGULARIZED CURVATURE.
    /// @param infinite_bound The absent-bound threshold the model's box is read
    /// under for the start clamp (the parent bridge's,
    /// NlpModelAssembly::infinite_bound(); > 0): a bound at or beyond it is the
    /// infinity of its sign there, as to the engine, and clamps nothing. The
    /// wrapper's own box repeats the model's as declared.
    RestorationModel(const NlpModel &model, const Vec &x_entry, const NlpEval &ev,
                     bool regularized_curvature,
                     double infinite_bound = detail::kDefaultInfiniteBound);

    Index n() const override;
    Index me() const override;
    Index mi() const override;

    /// The original variables of an augmented point -- what the driver takes
    /// back out of a restoration solve.
    Vec original_x(const Vec &y) const;
    /// The WRAPPED model's l1 row violation h at an augmented point y, read off the
    /// wrapper's own row values @p ce and @p ci at y (no model call): the slacks' terms
    /// are taken back out, cE = ce - sigmaE (sp - sm) and cI = ci + sigmaI si, and
    /// h = ||cE||_1 + sum max(0, cI). The restoration phase's best order reads it.
    /// NaN in, NaN out.
    /// @throws std::invalid_argument if a size is not the wrapper's.
    double original_violation_l1(const Vec &y, const Vec &ce, const Vec &ci) const;
    /// THE CLOSED FORM OF THE SLACKS: for a phase judged by the violation
    /// (RestorationViolationStrategy). Rewrites the slack block of the augmented point @p y in
    /// place to the closed-form values for its original variables: each row's whole violation in
    /// the one slack that absorbs it, in that slack's units -- exactly the construction of the
    /// start point. @p ce and @p ci are the WRAPPER's own row values at @p y (no model call is
    /// made: the parent rows are read back out as in `original_violation_l1`). At the result the
    /// wrapper's equality rows are zero and its inequality rows non-positive up to rounding, and
    /// `eval_f` is h(x); for fixed x these are the smallest slacks that satisfy the
    /// rows. The x-block is not touched. Prior art: IPOPT's restoration-within-restoration sets p
    /// and n to their closed form for the current x (IpRestoRestoPhase.cpp); filterSQP, SNOPT's
    /// elastic mode and penalty SQP keep the elastic variables in the subproblem, so the merit is
    /// the true violation.
    /// @throws std::invalid_argument if a size is not the wrapper's or a row value is not
    /// finite (the slacks would be meaningless).
    void reset_slacks(Vec &y, const Vec &ce, const Vec &ci) const;
    const Vec &slack_scale_e() const;
    const Vec &slack_scale_i() const;

    /// THE BOUND-ACTIVITY TOLERANCE OF EACH WRAPPER VARIABLE, for a violation
    /// tolerance @p tol: @p tol on the x-block, `tol / sigma` on every slack column. A slack
    /// carries its row's violation in units of `1/sigma` (`sigma * s` is the violation it
    /// absorbs), so it is at its zero bound exactly when that violation is inside @p tol.
    /// A bare @p tol on a slack reads a row missing by up to `sigma * tol` as bound-active,
    /// and the wrapper's KKT test then lets `z` absorb the slack's whole objective
    /// coefficient: a sub-solve converged at its major 0 with zero multipliers, at a point
    /// whose violation exceeds @p tol (ACOPR57 under a QN arm, certified kInfeasible). The
    /// driver hands this to its restoration sub-driver's convergence measurement.
    Vec bound_activity_tolerance(double tol) const;

    /// True iff `eval_hess` returns the REGULARIZED CURVATURE (class note).
    bool regularized_curvature() const;

    /// Model queries `eval_hess` made ITSELF to read h(x) for the regularized
    /// curvature's mu, ONE per point however many row blocks it read -- 0 whenever the point's rows
    /// were already in hand from this wrapper's own `eval_ce`/`eval_ci` (the memo). Charged by the
    /// driver to `SqpCounters::diagnostics.evals_values`, so the solve's eval economics stay whole.
    Index curvature_residual_evals() const;

    /// Components of `x_entry` strictly outside the box, clamped into it for
    /// the start point. 0 on an in-box entry, and 0 when the model throws
    /// EvaluationError or returns a non-finite row at the clamped point, where the
    /// start stays the entry.
    Index start_clamps() const;

    double eval_f(const Vec &y) const override;

    /// CONSTANT: the objective is LINEAR with no x-block at all, and that zero x-block is
    /// what makes a stationary point of this problem a stationary point of h
    /// rather than of some trade-off against f.
    Vec eval_grad(const Vec &y) const override;

    Vec eval_ce(const Vec &y) const override;

    Vec eval_ci(const Vec &y) const override;

    /// obj_scale IS DELIBERATELY IGNORED, and that is exact rather
    /// than a shortcut: hess = obj_scale*hess(f) + sum lambda*hess(c), and
    /// hess(f) is IDENTICALLY ZERO for a linear objective. What remains is the
    /// wrapped model's own constraint Hessian -- model_.eval_hess(x, 0.0, .),
    /// the SAME call with the objective switched off. The slack block
    /// contributes nothing (slacks enter linearly), so the augmented Hessian is
    /// the original's entries in an n_-square frame with no new nonzeros -- the
    /// elastic tier's H-extension, satisfying QpProblem::validate's upper-
    /// triangle rule for the same reason (no entry moves).
    ///
    /// THE REGULARIZED CURVATURE, PRESENT ONLY WHEN THE WRAPPER IS BUILT
    /// WITH IT. Then `lambda_e`, `lambda_i` and the wrapped model's Hessian are not
    /// read: the x-block is the diagonal `mu(x) * d_i^2` and
    /// every slack entry is zero, with `mu(x) = min(1, h(x))`, `h` the wrapped
    /// model's l1 violation at the original variables and `d_i = min(1, 1/|x_i|)` at
    /// the start point. It is a MODEL of the
    /// feasibility problem's curvature, as a quasi-Newton B is: positive semidefinite
    /// by construction, so every restoration QP is convex, and it supplies what the
    /// l1 selectors' curvature cannot -- a Hessian that vanishes as the violation
    /// does, so near a feasible point the QP step is the minimum-norm Newton step
    /// for c(x) = 0 (the Levenberg-Marquardt parameter mu ~ ||c||; Yamashita &
    /// Fukushima 2001, Fan & Yuan 2005). The pattern is the x-block diagonal at
    /// every call, whatever the arguments.
    SpMatRM eval_hess(const Vec &y, double obj_scale, const Vec &lambda_e,
                      const Vec &lambda_i) const override;

    /// The regularized curvature reads nothing of the wrapped model; the
    /// unregularized one reads its constraint Hessian, so it answers for it.
    bool has_hessian() const override { return regularized_ || model_.has_hessian(); }

    /// The wrapped model's declared patterns, augmented exactly as eval_jac_e, eval_jac_i and
    /// eval_hess augment its values: nothing is evaluated, at the start point or elsewhere.
    bool declared_patterns(SpMatRM &jac_e, SpMatRM &jac_i, SpMatRM &hess) const override;

    /// [ Je(x) | diag(sigmaE) | -diag(sigmaE) | 0 ]
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &y) const override;

    /// [ Ji(x) | 0 | 0 | -diag(sigmaI) ]
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &y) const override;

    /// The patterns eval_hess, eval_jac_e and eval_jac_i return, from the wrapped model's own
    /// (@p inner_hess, @p inner_jac_e, @p inner_jac_i: compressed, values ignored) and without a
    /// model call. The stored values of the results mean nothing.
    void augment_patterns(const SpMatRM &inner_hess, const SpMatRM &inner_jac_e,
                          const SpMatRM &inner_jac_i, SpMatRM &hess, SpMatRM &jac_e,
                          SpMatRM &jac_i) const;

    const Vec &lower() const override;
    const Vec &upper() const override;
    Vec start_point() const override;

  private:
    /// The augmented matrices, built from the wrapped model's own: the one body of each
    /// evaluation and of augment_patterns.
    SpMatRM augment_hess(const SpMatRM &inner) const;
    SpMatRM regularized_hess(double weight) const;
    SpMatRM augment_jac_e(const SpMatRM &inner) const;
    SpMatRM augment_jac_i(const SpMatRM &inner) const;

    const NlpModel &model_;
    Index nx_ = 0, me_ = 0, mi_ = 0, n_ = 0;
    Vec sigma_e_, sigma_i_;
    Vec lower_, upper_, start_;
    Index start_clamps_ = 0;
    /// THE REGULARIZED CURVATURE'S STATE, untouched when it is off. `d_` is its scaling.
    /// `memo_e_`/`memo_i_` keep the l1 violation of the LAST TWO points this
    /// wrapper's `eval_ce`/`eval_ci` evaluated -- the iterate and a trial -- so
    /// `eval_hess` reads h at a point already evaluated without a model query.
    /// MUTABLE, so this wrapper is not safe to evaluate from two threads at once;
    /// the driver builds one per restoration phase and evaluates it sequentially.
    struct ViolationMemo {
        Vec x;
        double value = 0.0;
        bool valid = false;
    };
    bool regularized_ = false;
    Vec d_;
    mutable ViolationMemo memo_e_[2], memo_i_[2];
    mutable int memo_e_next_ = 0, memo_i_next_ = 0;
    mutable Index curvature_evals_ = 0;
    double curvature_violation(const Vec &x) const;
};

} // namespace hven::detail
