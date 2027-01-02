// Derived from ASSET (AlabamaASRL/asset_asrl), https://github.com/AlabamaASRL/asset_asrl
// Copyright 2020-present The University of Alabama-Astrodynamics and Space Research Lab.
// Original developer: James B. Pezent. Licensed under the Apache License, Version 2.0
// (notices/asset-apache2.txt).
//
// Modified in hven. Copyright 2026-present Grant R. Hecht. Apache License, Version 2.0
// (see LICENSE).

// clang-format off
//
// Include sorting is disabled for this block on purpose. src/hven_pch.h
// precompiles this exact list, in this exact order, and the precompiled
// header is only permitted near engine code because it produces
// byte-identical objects -- a property that holds precisely because the two
// lists agree. clang-format's default is to alphabetize, which would reorder
// this block, change template instantiation order, and cost that property
// silently: nothing would fail to build. Keep the two lists in step, and see
// scripts/check_pch_neutrality.sh for the check that proves they still are.

#include <hven/core/errors.h>
#include <hven/detail/core/finite_screen.h>
#include <hven/detail/ipm/dense_selection.h>
#include <hven/detail/solver/callback_rows.h>
#include <hven/detail/ipm/ipm_solver_impl.h>
#include <hven/detail/ipm/ipm_dense_testing.h>
#include <hven/detail/kkt/curvature_condition.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cmath>
#include <exception>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>

#include <hven/detail/ipm/aggregate_views.h>
#include <hven/core/ledger.h>
#include <hven/trace/console_trace_sink.h>
#include <hven/trace/trace.h>
#include <hven/detail/barrier/barrier_math.h>
#include <hven/detail/ipm/solver_init.h>
#include <hven/detail/model/feasible_point.h>
#include <hven/detail/util/get_core_count.h>
#include <hven/detail/util/timer.h>

#ifdef USE_ACCELERATE_SPARSE
// The engine's own Accelerate thread control, which the sparse linear surface
// deliberately does not provide -- see that header for the ownership split.
#include <hven/detail/ipm/accelerate_threads.h>
#endif

// Globalization component interfaces. Included here (rather than from
// ipm_solver.h) so this, the actual TU that builds IpmSolver, exercises them
// on every build without ipm_solver.h having to include a directory of headers that
// themselves need the complete IpmSolver class (a circular-include arrangement that is
// fragile for the "middle" headers below — see the include-discipline note in solver_context.h).
// Dependency-ordered.
#include <hven/detail/ipm/globalization/progress_measures.h>
#include <hven/detail/ipm/solver_context.h>
#include <hven/detail/ipm/globalization/acceptance_mode.h>
#include <hven/detail/ipm/globalization/globalization_mechanism.h>
#include <hven/detail/solver/return_best.h>
#include <hven/detail/ipm/globalization/backtracking_line_search.h>
#include <hven/detail/ipm/barrier_governor.h>
#include <hven/detail/ipm/classic_adaptive_governor.h>
#include <hven/detail/ipm/monitored_governor.h>
#include <hven/detail/ipm/globalization/merit_acceptance.h>
#include <hven/detail/ipm/globalization/modern_merit.h>
#include <hven/detail/ipm/globalization/funnel_acceptance.h>
#include <hven/detail/ipm/globalization/filter_acceptance.h>
#include <hven/detail/kkt/inertia_regularization.h>
#include <hven/detail/ipm/globalization/recovery_chain.h>
#include <hven/detail/ipm/globalization/noop_recovery.h>
#include <hven/detail/ipm/globalization/soc.h>
#include <hven/detail/ipm/globalization/watchdog.h>
#include <hven/detail/ipm/globalization/restoration.h>
#include <hven/detail/ipm/globalization/proximal_restoration.h>
#include <hven/detail/ipm/globalization/l1_restoration.h>
#include <hven/detail/ipm/globalization/feasibility_stall.h>
#include <hven/detail/ipm/globalization/feasibility_switch_recovery.h>

// The polish extension's value type, byte form, and tag lookup. The driver's
// public header only forward-declares IpmPolishData -- see its note there.
#include <hven/detail/warmstart/warm_start_access.h>
#include <hven/warmstart/ipm_polish_extension.h>
#include <hven/detail/core/inf_norm.h>

using namespace hven::detail;

// clang-format on

namespace {

constexpr char kRelaxedRowsNotice[] = "; the relaxed rows were used: bound_relax_factor moved them";

// Per-iterate acceptable tier: all four monitored residuals strictly inside
// their acceptable tolerances. This is the single definition of "this iterate
// is acceptable" -- converge_check() applies it over a trailing window of
// max_acc_iters_ iterates to declare SolveStatus::kAcceptable, and
// alg_impl's un-evaluable-step bypass applies it to the current iterate to
// decide whether a failed line search can exit at the acceptable level instead
// of aborting. Both call sites must agree, so neither open-codes the four
// comparisons. @p bounds are the effective acceptable tolerances
// (IpmSolverImpl::caller_acceptable_bounds()).
bool interior_point_iterate_acceptable(const hven::IpmIterate &it, double stationarity,
                                       double equality, double inequality, double complementarity) {
    return (it.kkt_inf < stationarity) && (it.econ_inf < equality) && (it.icon_inf < inequality) &&
           (it.barr_inf < complementarity);
}

} // namespace

// QP parameter setup

namespace {

using LinearOptions = hven::linear::SymmetricFactor::Options;

// Fill-in reordering. Exhaustive, so a value outside IpmOrdering' three
// cases is rejected here rather than reaching a backend parameter slot as an
// unvalidated int. Requested explicitly on both backends: Accelerate's own
// default is AMD, so leaving the ordering unstated there would silently change
// which method runs, not merely its cost.
LinearOptions::Ordering linear_ordering_of(hven::IpmOrdering mode) {
    using IpmOrdering = hven::IpmOrdering;
    switch (mode) {
    case IpmOrdering::kMinimumDegree:
        return LinearOptions::Ordering::kMinimumDegree;
    case IpmOrdering::kNestedDissection:
        // Serial METIS: faster than the parallel variant at all tested scales
        // (up to ~5400 primal variables) due to per-call thread coordination
        // overhead.
        return LinearOptions::Ordering::kNestedDissection;
    case IpmOrdering::kParallelNestedDissection:
        // The parallel nested-dissection variant. Currently slower than serial
        // at tested scales; retained for tracking backend improvements. The
        // linear layer downgrades it at runtime on a host that lacks it.
        return LinearOptions::Ordering::kParallelNestedDissection;
    }
    throw std::invalid_argument(fmt::format(
        "hven interior-point solver: unknown linear.ordering ({})", static_cast<int>(mode)));
}

// Pivoting strategy for symmetric indefinite matrices.
LinearOptions::PivotStrategy linear_pivot_strategy_of(hven::IpmPivotStrategy mode) {
    using IpmPivotStrategy = hven::IpmPivotStrategy;
    switch (mode) {
    case IpmPivotStrategy::kOneByOne:
        return LinearOptions::PivotStrategy::kOneByOne;
    case IpmPivotStrategy::kTwoByTwo:
        return LinearOptions::PivotStrategy::kTwoByTwo;
    }
    throw std::invalid_argument(fmt::format(
        "hven interior-point solver: unknown linear.pivot_strategy ({})", static_cast<int>(mode)));
}

LinearOptions::SolveParallelism linear_solve_parallelism_of(hven::IpmSolveParallelism mode) {
    using IpmSolveParallelism = hven::IpmSolveParallelism;
    switch (mode) {
    case IpmSolveParallelism::kAdaptivePartitioning:
        return LinearOptions::SolveParallelism::kAdaptivePartitioning;
    case IpmSolveParallelism::kSequential:
        return LinearOptions::SolveParallelism::kSequential;
    }
    throw std::invalid_argument(
        fmt::format("hven interior-point solver: unknown linear.solve_parallelism ({})",
                    static_cast<int>(mode)));
}

} // namespace

hven::detail::IpmPhaseStop hven::detail::IpmSolverImpl::limit_reached() const {
    const CommonOptions &c = this->opts_.common;
    if (c.max_factorizations &&
        this->lifetime_factorize_count() - this->limit_factorize_base_ >= *c.max_factorizations) {
        return IpmPhaseStop::kWorkLimit;
    }
    if (c.time_limit_seconds &&
        std::chrono::duration<double>(std::chrono::steady_clock::now() - this->limit_clock_start_)
                .count() >= *c.time_limit_seconds) {
        return IpmPhaseStop::kTimeLimit;
    }
    return IpmPhaseStop::kNone;
}

// The label for a phase that stopped on its iteration cap: a work or time limit
// reached at the same boundary takes it instead, and ends the solve's phase
// sequence.
hven::detail::IpmPhaseStop hven::detail::IpmSolverImpl::cap_or_limit_reason() {
    const IpmPhaseStop limit = this->limit_reached();
    if (limit == IpmPhaseStop::kNone)
        return IpmPhaseStop::kIterationLimit;
    this->limit_stop_ = true;
    return limit;
}

void hven::detail::IpmSolverImpl::set_qp_params(hven::linear::DensePolicy dense_policy) {
    const int threads = this->resolved_threads();
    LinearOptions opts;
    opts.decomposition = hven::linear::Decomposition::kLdlt;
    opts.threads = threads;
    opts.pivot_perturbation_exponent = opts_.linear.pivot_perturbation_exponent;
    opts.max_refinement_steps = opts_.linear.max_refinement_steps;
    opts.ordering = linear_ordering_of(opts_.linear.ordering);
    opts.dense_policy = dense_policy;
    // A singular or flagged dense factorization is reported, never retaken on the platform
    // session: the inertia-correction ladder answers it (a failed factorization reads singular,
    // which engages delta_c and climbs delta_w) and refactors on the dense arm. The dense
    // session's own equilibrated shift is a consumer response the IPM never calls.
    if (opts.dense_policy != hven::linear::DensePolicy::kNever)
        opts.dense_singular_policy = hven::linear::DenseSingularPolicy::kReport;
#ifdef HVEN_TESTING
    if (hven::detail::testing::IpmDenseSparseFallbackOverride::active)
        opts.dense_singular_policy = hven::linear::DenseSingularPolicy::kSparseFallback;
#endif

#ifdef USE_ACCELERATE_SPARSE
    // Accelerate carries no weighted-matching, scaling, pivoting-strategy,
    // two-level-algorithm, solve-parallelism, CNR or factorization-cost
    // concept, so every one of those options must stay at its
    // nothing-requested value here; requesting any of them throws.
    //
    // The zero-pivot threshold is the one Accelerate-specific knob the engine
    // names; the linear layer fixes the LDLT pivot tolerance itself.

    // Iterative refinement, same rule. The linear surface stores the cap on
    // this backend but performs no refinement -- there is no native refinement
    // on Accelerate, and the hand-rolled loop the engine's previous interface
    // ran was deliberately not carried across. A request for refinement would
    // therefore do nothing at all, which is exactly the silent drop the
    // rejection above exists to prevent.
    if (opts_.linear.max_refinement_steps != 0) {
        throw std::invalid_argument(fmt::format(
            "hven interior-point solver: linear.max_refinement_steps = {} cannot be applied -- the "
            "sparse linear surface performs no "
            "iterative refinement on this backend, so a nonzero cap would be inert",
            opts_.linear.max_refinement_steps));
    }

    opts.accelerate_zero_tol = opts_.linear.accelerate_zero_tol;
#else
    opts.weighted_matching = opts_.linear.weighted_matching != 0;
    opts.matrix_scaling = opts_.linear.matrix_scaling != 0;
    opts.pivot_strategy = linear_pivot_strategy_of(opts_.linear.pivot_strategy);
    opts.factorization_algorithm = LinearOptions::FactorizationAlgorithm::kClassic;
    opts.solve_parallelism = linear_solve_parallelism_of(opts_.linear.solve_parallelism);
    opts.conditional_reproducibility_threads =
        opts_.linear.conditional_reproducibility ? threads : 0;
    // The factorization-cost estimate is read unconditionally after every
    // numeric factorization and reported in the exit statistics, so the report
    // is requested unconditionally too.
    opts.collect_factor_mflops = true;
#endif

    // A fresh factor counts from zero. The outgoing one's counts move to this solver's totals,
    // on which every per-solve count is a difference; a refused configuration keeps the old factor
    // and its counts.
    const auto outgoing = this->kkt_sol_.counters();
    this->kkt_sol_.reconfigure(opts);
    this->retired_factorizations_ += outgoing.factorize_count;
    this->retired_dense_factorizations_ +=
        outgoing.dense_factorize_count + outgoing.dense_singular_count;
    this->configured_dense_policy_ = dense_policy;
}

// KKT matrix analysis

bool hven::detail::IpmSolverImpl::kkt_analysis_due() const {
    return !this->qp_analyzed_ || opts_.linear.force_analysis;
}

// Release

// THE CALLER'S HALF ONLY. What a solve writes to is composed at
// `run_phase_sequence` entry from this pointer and, when printing is on, this
// solver's own console -- so attaching a console never displaces a caller's
// sink. `trace_` is set here too, and not only at solve entry, so that a
// caller reading the effect of `attach_trace` between solves sees what it
// attached rather than the previous solve's composition.
//
// BETWEEN SOLVES ONLY, on
// `set_options`' rule and the SQP's: the effective sink is composed at solve
// entry and FIXED for the solve, which is what the declaration promises. Two
// things a mid-solve call did before this refusal, both of them silent: it
// replaced the composed fan-out for the rest of the solve, so the console
// stopped mid-table and the caller's new sink received the remainder; and a
// sink that detached itself from inside `on_ipm_iter` left the restoration
// door's second emit -- the marker, on the very next line -- dereferencing a
// null `trace_`. The refusal closes the route; reading the member into a local
// once per emit (below, at all SIX emit sites -- the four row sites, the begin
// block and the end block) closes what a re-entrant call could still have done
// between the null check and the call, or between two emits of one pair.
void hven::detail::IpmSolverImpl::attach_trace(TraceSink *sink) {
    if (this->solve_in_flight_ || this->public_solve_in_flight_) {
        throw std::logic_error(
            "IpmSolver::attach_trace: a solve is in flight on this solver; the trace "
            "sink may only be replaced between calls");
    }
    user_trace_ = sink;
    trace_ = sink;
}

// A second solve on this object would overwrite the running one's iterate, KKT
// factorization and result, and unbind its program (`nlp_`) when it returns.
hven::detail::PublicSolveScope hven::detail::IpmSolverImpl::enter_public_solve() {
    if (this->public_solve_in_flight_) {
        throw std::logic_error(
            "IpmSolver::solve: a solve is in flight on this solver; another may only be started "
            "between calls");
    }
    return PublicSolveScope(this->public_solve_in_flight_);
}

// THE SQP DRIVER'S OWN attach_ledger, in shape and in every rule -- see the
// contract on the declaration. The counter is reset here and advanced only
// where a record is actually written (the two public solve() overloads).
void hven::detail::IpmSolverImpl::attach_ledger(Ledger *ledger, std::string label_prefix) {
    ledger_ = ledger;
    label_prefix_ = std::move(label_prefix);
    solve_counter_ = 0;
}

// The whole-solve restoration counters: the sum of the per-phase values over the
// phases that reported them (0 when no restoration strategy is constructed).
namespace {
void sum_phase_restoration(hven::IpmResult &result) {
    result.counters.restoration_entries = 0;
    result.counters.restoration_iters = 0;
    for (const hven::IpmPhaseReport &phase : result.phases) {
        result.counters.restoration_entries += phase.restoration_entries.value_or(0);
        result.counters.restoration_iters += phase.restoration_iters.value_or(0);
    }
}
} // namespace

// The solver coefficients an evaluation installs on the program it is handed (the primal diagonal,
// the slack diagonal, the constraint-row pivots: NonLinearProgram's solver-coefficient block) are
// installed for that one evaluation; the program's at-rest value is 0.0 (its constructor's), and
// every other evaluation -- of this solve, of a later solve on this or another solver -- reads them
// as such. The guard puts back the ones it was armed for when its scope ends, a throw included: a
// provider callback that throws inside the evaluation must not leave them installed.
namespace {
struct ProgramCoefficientReset {
    hven::detail::NonLinearProgram &nlp;
    bool primal_diags = false;
    bool slack_diags = false;
    bool pivots = false;
    ~ProgramCoefficientReset() {
        if (primal_diags)
            nlp.set_primal_diags(0.0);
        if (slack_diags)
            nlp.set_slack_diags(0.0);
        if (pivots) {
            nlp.set_e_pivots(0.0);
            nlp.set_i_pivots(0.0);
        }
    }
};
} // namespace

// THE FUNNEL. Both public solve() overloads pass through this one statement
// list, and neither the phase loop nor `run_phase_sequence` writes a record --
// the record's `wall_seconds` is the ENTRY clock's, which only the public
// overload holds, and `phases_run` is read off the finished result.
void hven::detail::IpmSolverImpl::record_solve(const IpmResult &result,
                                               Index factorize_count_at_entry) {
    if (this->ledger_ == nullptr) {
        return;
    }
    IpmSolveRecord rec;
    rec.label = fmt::format("{}_{}", this->label_prefix_, this->solve_counter_);
    rec.status = result.status;
    rec.iterations = result.iterations;
    Index ran = 0;
    for (const IpmPhaseReport &phase : result.phases) {
        ran += phase.ran ? 1 : 0;
    }
    rec.phases_run = ran;
    rec.total_time = result.timing.total_seconds;
    // A PER-CALL DELTA, not a total: on a solver reused for a second solve a
    // running total would charge this record for the first call's work too.
    //
    // READ OFF THIS SOLVER'S OWN `lifetime_factorize_count()`, NOT OFF
    // `kkt_factor_counters`. The snapshot in
    // the result is `SymmetricFactor::Counters`, which counts per ENGINE
    // INSTANCE and starts again at zero whenever `set_qp_params()` replaces the
    // engine -- which a solve of a DIFFERENT program does, at its entry.
    // Differencing that snapshot across such a call read a smaller number than
    // the call started with and recorded a NEGATIVE count;
    // `IpmLedger.ThePerCallDeltaSurvivesAReAnalysisInsideTheCall` is that case.
    // The accessor this reads adds the retired engines' counts back, so it is
    // monotone over this solver's life and the difference is this call's own
    // factorizations whether or not the analysis moved.
    //
    // READ FROM THE FACTOR, not from the result: nothing between
    // `run_phase_sequence`'s return and this statement factorizes, so the two
    // are the same instant, and the result carries only the per-instance
    // snapshot.
    rec.factorizations = this->lifetime_factorize_count() - factorize_count_at_entry;
    // Already per call -- the engine's own counter, not a delta.
    rec.analyses = result.counters.symbolic_analyses;
    rec.soc_steps_taken = result.counters.soc_steps;
    rec.counters = result.counters;
    rec.watchdog_activations = result.counters.watchdog_activations;
    rec.wall_seconds = result.wall_seconds;
    this->ledger_->record(std::move(rec));
    ++this->solve_counter_;
}

// release() was REMOVED along with set_nlp(): a solver holds no
// program between calls, so there is none to release. What release() also did
// -- dropping the factorization, the analysis and its epoch, and returning
// kkt_analysis_count_ to zero -- has no caller-facing purpose left either: the
// analysis is re-laid on demand for any program whose identity token does not
// match, and the analysis count is reported as a per-result SNAPSHOT
// (IpmResult::kkt_analyses_total / ::counters.symbolic_analyses) rather than as a
// live counter a caller resets.

// Barrier math helpers

void hven::detail::IpmSolverImpl::apply_reset_slacks(Eigen::Ref<Eigen::VectorXd> S,
                                                     Eigen::Ref<Eigen::VectorXd> FXI) const {
    detail::complete_slack_residuals(S, FXI, this->slack_vars_, opts_.advanced.negative_slack_reset,
                                     this->slack_reset_rule(), nullptr, this->slack_relaxation());
}

// max_step_to_boundary lives on BacktrackingLineSearch
// (src/ipm/ipm_solver_globalization.cpp).

void hven::detail::IpmSolverImpl::complementarity(Eigen::Ref<Eigen::VectorXd> X,
                                                  Eigen::Ref<Eigen::VectorXd> S,
                                                  Eigen::Ref<Eigen::VectorXd> LI, double &avgcomp,
                                                  double &mincomp, double &maxcomp) const {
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
        this->stli_scratch_.resize(S.size());
        this->stli_scratch_ = S.cwiseProduct(LI);
        mincomp = this->stli_scratch_.minCoeff();
        maxcomp = this->stli_scratch_.maxCoeff();
        avgcomp = this->stli_scratch_.sum() / double(this->stli_scratch_.size());
        base_count = static_cast<int>(this->stli_scratch_.size());
    }

    // Variable-bound pairs join the account the barrier oracles and the barrier
    // residual read: a bounded variable's (x-l)*z_L and (u-x)*z_U are
    // complementarity products in exactly the sense s*lambda is, and mu has to
    // be driven by all of them or the bounded coordinates never centre. Dead on
    // a problem with no bound set.
    if (this->bounds_)
        detail::augment_bound_complementarity(X, *this->bounds_, this->bound_duals_, base_count,
                                              avgcomp, mincomp, maxcomp);
}

int hven::detail::IpmSolverImpl::complementarity_pair_count(int slack_count) const {
    if (!this->bounds_)
        return slack_count;
    return slack_count + static_cast<int>(this->bounds_->lower_idx_.size()) +
           static_cast<int>(this->bounds_->upper_idx_.size());
}

void hven::detail::IpmSolverImpl::augment_complementarity_nested(double &avgcomp, double &mincomp,
                                                                 double &maxcomp,
                                                                 int base_count) const {
    // Off the nested restoration path this is a pure no-op: the aggregates keep
    // the exact values complementarity() produced, so the default/proximal
    // barrier machinery is byte-identical (the CBWR gate depends on it).
    if (!(this->restoration_ && this->restoration_->is_active() && this->restoration_->is_nested()))
        return;

    // The elastic (n,p,z) bound pairs of the restoration barrier subproblem are
    // complementary at restoration scale even after the ORIGINAL slack/multiplier
    // pairs collapse to solve-tolerance; feeding only the original pairs to the
    // barrier-parameter oracle would drive mu to its floor and freeze the phase.
    // Aggregate the elastic pairs separately, then combine WITHOUT re-reducing
    // the original pairs: union min is the min of the two mins, union max the max
    // of the two maxes, and the union average is the count-weighted average
    // (original sum reconstructed as avgcomp*base_count).
    double esum = 0.0;
    double emin = 0.0;
    double emax = 0.0;
    int ecount = 0;
    this->restoration_->nested_complementarity(esum, emin, emax, ecount);
    if (ecount == 0)
        return;

    if (base_count > 0) {
        mincomp = std::min(mincomp, emin);
        maxcomp = std::max(maxcomp, emax);
        avgcomp = (avgcomp * double(base_count) + esum) / double(base_count + ecount);
    } else {
        mincomp = emin;
        maxcomp = emax;
        avgcomp = esum / double(ecount);
    }
}

void hven::detail::IpmSolverImpl::barrier_hessian(
    Eigen::SparseMatrix<double, Eigen::RowMajor> &KKTmat, Eigen::Ref<Eigen::VectorXd> S,
    Eigen::Ref<Eigen::VectorXd> LI, double mu) {
    this->hp_scratch_.resize(S.size());
    this->hp_scratch_ = LI.cwiseQuotient(S);
    for (int i = 0; i < this->inequal_cons_; i++) {
        if (this->hp_scratch_[i] < 0.0) {
            this->hp_scratch_[i] = mu / (S[i] * S[i]);
        }
        // A far pair's curvature is zero to working precision; a subnormal one
        // (s near the top of the double range) is written as exactly zero, the
        // equality-row saddle every backend pivots, so the assembled matrix does
        // not depend on the platform's denormal mode.
        if (S[i] >= detail::kFarSlackWidth &&
            this->hp_scratch_[i] < std::numeric_limits<double>::min()) {
            this->hp_scratch_[i] = 0.0;
        }
    }
    this->nlp_->assign_kkt_slack_hessian(this->hp_scratch_, KKTmat);
}

// loqo_mu / mpc_mu live on ClassicAdaptiveGovernor
// (src/ipm/ipm_solver_globalization.cpp); the barrier-parameter
// update runs through governor_->update_barrier().

// Native variable-bound helpers. Every one is a no-op when bounds_ is null,
// which is the whole story on a problem that declares no variable bounds.

void hven::detail::IpmSolverImpl::push_initial_point_interior(EigenRef<Eigen::VectorXd> x,
                                                              double mu0) {
    this->bound_duals_ = BoundDualState{};
    if (!this->bounds_)
        return;

    if (x.size() != this->primal_vars_)
        throw std::logic_error(fmt::format("hven interior-point solver: interior push expected a "
                                           "{0}-element reduced primal vector "
                                           "(got {1})",
                                           this->primal_vars_, x.size()));

    const BoundSet &b = *this->bounds_;
    const int nl = static_cast<int>(b.lower_idx_.size());
    const int nu = static_cast<int>(b.upper_idx_.size());

    // Dense by-variable view of the recorded bounds. The two lists are built in
    // one pass over the variables and so happen to be sorted, but nothing in
    // BoundSet's contract says so, and the two-sided cap needs BOTH endpoints of
    // the same variable -- so the pairing goes through an explicit lookup rather
    // than an assumed merge. Allocated once per solve; the push runs once.
    constexpr double kInf = std::numeric_limits<double>::infinity();
    Eigen::VectorXd lower = Eigen::VectorXd::Constant(this->primal_vars_, -kInf);
    Eigen::VectorXd upper = Eigen::VectorXd::Constant(this->primal_vars_, kInf);
    for (int k = 0; k < nl; k++)
        lower[b.lower_idx_[k]] = b.lower_val_[k];
    for (int k = 0; k < nu; k++)
        upper[b.upper_idx_[k]] = b.upper_val_[k];

    const double kappa1 = opts_.bound_push;
    const double kappa2 = opts_.bound_interval_push;

    // Lower pushes first, then upper, matching the reference order. A two-sided
    // variable takes p_L + p_U <= 2*kappa2*(u-l) of its own interval, so with
    // kappa2 below one half the projections cannot cross each other. Bounds a few units in the last
    // place apart leave a push that rounds to nothing: the point still ends strictly between them.
    for (int k = 0; k < nl; k++) {
        const int i = b.lower_idx_[k];
        const double l = b.lower_val_[k];
        double p = kappa1 * std::max(1.0, std::abs(l));
        if (upper[i] < kInf)
            p = std::min(p, kappa2 * (upper[i] - l));
        x[i] = std::max(x[i], std::max(l + p, std::nextafter(l, kInf)));
    }
    for (int k = 0; k < nu; k++) {
        const int i = b.upper_idx_[k];
        const double u = b.upper_val_[k];
        double p = kappa1 * std::max(1.0, std::abs(u));
        if (lower[i] > -kInf)
            p = std::min(p, kappa2 * (u - lower[i]));
        x[i] = std::min(x[i], std::min(u - p, std::nextafter(u, -kInf)));
    }

    // Multipliers seeded from the barrier parameter and the (now interior)
    // distances, capped so a point started very close to a bound cannot seed an
    // enormous multiplier.
    this->bound_duals_.z_lower_.resize(nl);
    this->bound_duals_.dz_lower_ = Eigen::VectorXd::Zero(nl);
    for (int k = 0; k < nl; k++) {
        const int i = b.lower_idx_[k];
        this->bound_duals_.z_lower_[k] =
            std::min(kBoundMultInitCap, mu0 / (x[i] - b.lower_val_[k]));
    }
    this->bound_duals_.z_upper_.resize(nu);
    this->bound_duals_.dz_upper_ = Eigen::VectorXd::Zero(nu);
    for (int k = 0; k < nu; k++) {
        const int i = b.upper_idx_[k];
        this->bound_duals_.z_upper_[k] =
            std::min(kBoundMultInitCap, mu0 / (b.upper_val_[k] - x[i]));
    }
    // The experimental `ipm.unit_multiplier_start` (on by default since 0.2.1 under the monotone
    // barrier schedule; see resolve_ipm_experimental): the constant start z = 1 (Waechter &
    // Biegler 2006 Sec. 3.6; Ipopt's default bound_mult_init_method "constant",
    // bound_mult_init_val 1). The mu0/d start above (the v0.2.0 start) makes every product
    // (x - l) z equal to mu0, so the free-mode LOQO oracle reads xi = 1 and returns sigma = 0 at
    // the first update. A warm start's bound-multiplier extension still replaces these values
    // afterwards (run_phase_sequence).
    if (this->experimental_.unit_multiplier_start) {
        this->bound_duals_.z_lower_.setOnes();
        this->bound_duals_.z_upper_.setOnes();
    }
}

void hven::detail::IpmSolverImpl::compute_bound_dual_direction(ConstEigenRef<Eigen::VectorXd> x,
                                                               ConstEigenRef<Eigen::VectorXd> dx,
                                                               double mu) {
    if (!this->bounds_)
        return;
    detail::bound_dual_direction(x, dx, *this->bounds_, this->bound_duals_, mu);
}

void hven::detail::IpmSolverImpl::apply_bound_dual_step(double alphad, KktVector &xsl_new,
                                                        double mu, bool monotone_mu,
                                                        bool nested_step) {
    // The experimental `ipm.slack_multiplier_clamp` extends the kappa_sigma clamp below to the
    // inequality-slack multipliers (Ipopt corrects v_L/v_U with z_L/z_U); off it, a problem with
    // no variable bounds returns here as before.
    const bool clamp_slack_mults =
        this->experimental_.slack_multiplier_clamp && this->slack_vars_ > 0;
    // Only on a step taken INSIDE the phase (nested_step: the phase was active when the
    // iteration began, so mu is the phase's and the elastic step was committed): the iteration
    // that enters a phase commits no elastic step and stands at the outer mu, and the elastic
    // pairs, just centred at the entry mu, must not be clamped against it.
    const bool clamp_elastic_mults = this->experimental_.slack_multiplier_clamp && nested_step;
    if (!this->bounds_ && !clamp_slack_mults && !clamp_elastic_mults)
        return;
    static const BoundSet kNoBounds{};
    const BoundSet &b = this->bounds_ ? *this->bounds_ : kNoBounds;
    const int nl = static_cast<int>(b.lower_idx_.size());
    const int nu = static_cast<int>(b.upper_idx_.size());
    auto x_new = xsl_new.primals();

    // Take the step first: the clamp below is a correction applied to the
    // multipliers this iterate actually landed on, and the free-mu barrier
    // parameter it uses is measured from them.
    for (int k = 0; k < nl; k++)
        this->bound_duals_.z_lower_[k] += alphad * this->bound_duals_.dz_lower_[k];
    for (int k = 0; k < nu; k++)
        this->bound_duals_.z_upper_[k] += alphad * this->bound_duals_.dz_upper_[k];

    // The barrier parameter the clamp is taken at (Ipopt IpIpoptAlg.cpp,
    // correct_bound_multiplier): the barrier parameter itself under a monotone
    // schedule, and otherwise the average complementarity at the new point --
    // over EVERY complementary pair, the inequality slack/multiplier pairs as
    // well as the bound pairs -- capped at kFreeModeClipMuCap.
    double mu_clip = mu;
    if (!monotone_mu) {
        double sum = 0.0;
        int count = 0;
        auto s = xsl_new.slacks();
        auto li = xsl_new.iq_lmults();
        for (int i = 0; i < this->slack_vars_; i++) {
            sum += s[i] * li[i];
            count++;
        }
        for (int k = 0; k < nl; k++) {
            sum += this->bound_duals_.z_lower_[k] * (x_new[b.lower_idx_[k]] - b.lower_val_[k]);
            count++;
        }
        for (int k = 0; k < nu; k++) {
            sum += this->bound_duals_.z_upper_[k] * (b.upper_val_[k] - x_new[b.upper_idx_[k]]);
            count++;
        }
        // An active nested restoration phase's elastic pairs belong in this
        // average for exactly the reason they belong in complementarity()'s:
        // they are complementary at restoration scale long after the original
        // pairs collapse to solve-tolerance, and an average that omits them
        // describes a central path the iterate is nowhere near. The aggregate
        // this clamp uses is then the same one the barrier oracle is being
        // driven by. Dead off the nested path.
        if (this->restoration_ && this->restoration_->is_active() &&
            this->restoration_->is_nested()) {
            double esum = 0.0;
            double emin = 0.0;
            double emax = 0.0;
            int ecount = 0;
            this->restoration_->nested_complementarity(esum, emin, emax, ecount);
            sum += esum;
            count += ecount;
        }

        // count > 0 is guaranteed: bounds_ is non-null only for a non-empty set; without bounds
        // this runs only under `ipm.slack_multiplier_clamp`, with slacks or elastic pairs.
        // Every product in the average is positive, because the
        // fraction-to-boundary rule keeps every slack, every inequality
        // multiplier and every bound multiplier strictly positive -- which is
        // what makes the average a usable barrier parameter at all.
        mu_clip = std::min(sum / double(count), kFreeModeClipMuCap);
    }

    // The clamp is measured at the NEW x: it is a safeguard on how far the
    // committed multipliers may sit off the primal-dual central path of the
    // point they now belong to, not of the point they were computed at.
    auto clamp = [mu_clip](double z, double d) {
        return std::max(std::min(z, kKappaSigma * mu_clip / d), mu_clip / (kKappaSigma * d));
    };
    for (int k = 0; k < nl; k++) {
        const int i = b.lower_idx_[k];
        this->bound_duals_.z_lower_[k] =
            clamp(this->bound_duals_.z_lower_[k], x_new[i] - b.lower_val_[k]);
    }
    for (int k = 0; k < nu; k++) {
        const int i = b.upper_idx_[k];
        this->bound_duals_.z_upper_[k] =
            clamp(this->bound_duals_.z_upper_[k], b.upper_val_[k] - x_new[i]);
    }
    // The same clamp, at the same mu_clip (taken before any multiplier was corrected, as Ipopt's
    // one trial average serves all four of its families), on each slack multiplier against its
    // slack, and inside a nested phase on each elastic multiplier against its elastic variable
    // (the caller has committed the elastic step first, so the average above and the clamp read
    // the new elastic point).
    if (clamp_slack_mults) [[unlikely]] {
        auto s = xsl_new.slacks();
        auto li = xsl_new.iq_lmults();
        for (int i = 0; i < this->slack_vars_; i++)
            li[i] = clamp(li[i], s[i]);
    }
    if (clamp_elastic_mults) [[unlikely]] {
        this->restoration_->clamp_elastic_multipliers(mu_clip, kKappaSigma);
    }

    // The direction has been consumed; clear it. dz is only meaningful between
    // the Newton solve that produced it and this commit, and the
    // fraction-to-boundary rule now READS it -- so a direction left standing
    // here would be re-consumed by the next iteration's PROBE predictor scaling,
    // which runs before that iteration's direction is computed. Zeroing makes
    // that staleness structurally impossible rather than merely unlikely: an
    // all-zero dz caps nothing, which is the right answer for a predictor step
    // that takes no bound-dual step at all.
    this->bound_duals_.dz_lower_.setZero();
    this->bound_duals_.dz_upper_.setZero();
}

void hven::detail::IpmSolverImpl::add_bound_sigma(ConstEigenRef<Eigen::VectorXd> x,
                                                  EigenRef<Eigen::VectorXd> diag) const {
    if (!this->bounds_)
        return;
    detail::accumulate_bound_sigma(x, *this->bounds_, this->bound_duals_, diag);
}

void hven::detail::IpmSolverImpl::install_primal_diags_with_sigma(ConstEigenRef<Eigen::VectorXd> x,
                                                                  double base) {
    if (!this->bounds_) {
        this->nlp_->set_primal_diags(base);
        return;
    }
    this->bound_sigma_scratch_ = Eigen::VectorXd::Constant(this->primal_vars_, base);
    this->add_bound_sigma(x, this->bound_sigma_scratch_);
    this->nlp_->set_primal_diags(this->bound_sigma_scratch_);
}

double hven::detail::IpmSolverImpl::dual_infeasibility_inf(
    ConstEigenRef<Eigen::VectorXd> prim_base) const {
    if (!this->bounds_)
        return hven::detail::nan_sticky_inf_norm(prim_base);
    this->bound_resid_scratch_ = prim_base;
    detail::accumulate_bound_dual_terms(*this->bounds_, this->bound_duals_,
                                        this->bound_resid_scratch_);
    return hven::detail::nan_sticky_inf_norm(this->bound_resid_scratch_);
}

// NLP eval dispatch methods

void hven::detail::IpmSolverImpl::assemble_dispatch(
    EvalRequest request, double obj_scale, ConstEigenRef<VectorXd> XSL, double &val,
    EigenRef<VectorXd> GX, EigenRef<VectorXd> AGXS_FX,
    Eigen::SparseMatrix<double, Eigen::RowMajor> &KKTmat) {
    constexpr EvalRequest kKktBearing = EvalRequest::kObjectiveHessian |
                                        EvalRequest::kConstraintJacobian |
                                        EvalRequest::kConstraintAdjointHessian;
    const bool kkt_bearing = (request & kKktBearing) != EvalRequest::kNone;

    const CandidatePoint point{
        detail::declaration_primals(*this->nlp_, this->declaration_primals_scratch_,
                                    XSL.head(this->primal_vars_)),
        XSL.segment(this->primal_vars_ + this->slack_vars_, this->equal_cons_),
        XSL.tail(this->inequal_cons_), obj_scale};
    const RhsScatterView rhs = detail::compound_rhs_scatter_view(
        *this->nlp_, val, GX, AGXS_FX, this->primal_vars_, this->slack_vars_, this->equal_cons_,
        this->inequal_cons_);

    if (!kkt_bearing) {
        this->nlp_->assemble(point, request, KktScatterView{}, rhs);
        return;
    }

    this->nlp_->assemble(point, request, detail::kkt_scatter_view(*this->nlp_, KKTmat), rhs);

    // The consumer-owned coefficient scatter: the primal and slack diagonals,
    // the constraint-row pivots and the slack Jacobian this solver set on its
    // own storage. assemble() does not write them.
    //
    // Sequenced after the evaluation rather than run alongside it. The contract
    // permits a consumer to overlap its own coefficient steps with assemble()
    // when the two write disjoint destinations, and these do not: a primal
    // diagonal is added onto the Hessian (1,1) diagonal element, which a
    // Hessian piece claims as well. The two therefore accumulate into the same
    // doubles, and overlapping them would race. Pinned by
    // SolverCoefficientBlocksAgainstPieceClaims in tests/interior.
    this->nlp_->fill_solver_coeffs(KKTmat);
}

void hven::detail::IpmSolverImpl::assemble_objective(double obj_scale,
                                                     ConstEigenRef<VectorXd> primals, double &val) {
    RhsScatterView rhs;
    rhs.objective = &val;
    // A values-only request reads no multipliers, so both blocks are empty.
    this->nlp_->assemble(
        CandidatePoint{
            detail::declaration_primals(*this->nlp_, this->declaration_primals_scratch_, primals),
            detail::no_multipliers(), detail::no_multipliers(), obj_scale},
        kRequestObjectiveOnly, KktScatterView{}, rhs);
}

double hven::detail::IpmSolverImpl::measure_phase_objective(double obj_scale,
                                                            ConstEigenRef<VectorXd> primals) {
    double f = 0.0;
    try {
        this->assemble_objective(obj_scale, primals, f);
    } catch (const EvaluationError &e) {
        this->eval_error_log_.record(
            std::string("EvaluationError in the objective where a restoration or feasibility "
                        "phase stood: ") +
            e.what());
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (!detail::is_finite(f)) [[unlikely]] {
        this->eval_error_log_.record(
            "non-finite objective value where a restoration or feasibility phase stood");
        return std::numeric_limits<double>::quiet_NaN();
    }
    return f;
}

bool hven::detail::IpmSolverImpl::measure_returned_gradient(double obj_scale,
                                                            ConstEigenRef<VectorXd> XSL,
                                                            EigenRef<VectorXd> prim_grad) {
    double val = 0.0;
    Eigen::VectorXd gradient = Eigen::VectorXd::Zero(this->primal_vars_);
    Eigen::VectorXd rhs = Eigen::VectorXd::Zero(this->kkt_dim_);
    try {
        this->assemble_dispatch(kRequestFirstOrderRhs, obj_scale, XSL, val, gradient, rhs,
                                this->kkt_sol_.matrix());
        prim_grad = gradient + rhs.head(this->primal_vars_);
        if (detail::is_finite(val) && detail::all_finite(gradient) && detail::all_finite(rhs))
            [[likely]]
            return true;
        this->eval_error_log_.record("non-finite first-order evaluation at the returned point");
    } catch (const EvaluationError &e) {
        this->eval_error_log_.record(
            std::string("EvaluationError in the first-order evaluation at the returned point: ") +
            e.what());
    }
    prim_grad.setConstant(std::numeric_limits<double>::quiet_NaN());
    return false;
}

void hven::detail::IpmSolverImpl::eval_kkt(double obj_scale, ConstEigenRef<VectorXd> XSL,
                                           double &val, EigenRef<VectorXd> GX,
                                           EigenRef<VectorXd> AGXS_FX,
                                           Eigen::SparseMatrix<double, Eigen::RowMajor> &KKTmat) {
    this->assemble_dispatch(kRequestFullKkt, obj_scale, XSL, val, GX, AGXS_FX, KKTmat);
}

void hven::detail::IpmSolverImpl::eval_kkt_no(
    double obj_scale, ConstEigenRef<VectorXd> XSL, double &val, EigenRef<VectorXd> GX,
    EigenRef<VectorXd> AGXS_FX, Eigen::SparseMatrix<double, Eigen::RowMajor> &KKTmat) {
    // No-objective mode: this request names no objective output, so obj_scale
    // and val are unused. Both stay in the signature to keep one shape across
    // the four wrappers.
    this->assemble_dispatch(kRequestConstraintKkt, obj_scale, XSL, val, GX, AGXS_FX, KKTmat);
}

void hven::detail::IpmSolverImpl::eval_aug(double obj_scale, ConstEigenRef<VectorXd> XSL,
                                           double &val, EigenRef<VectorXd> GX,
                                           EigenRef<VectorXd> AGXS_FX,
                                           Eigen::SparseMatrix<double, Eigen::RowMajor> &KKTmat) {
    this->assemble_dispatch(kRequestFirstOrderKkt, obj_scale, XSL, val, GX, AGXS_FX, KKTmat);
}

void hven::detail::IpmSolverImpl::eval_soe(double obj_scale, ConstEigenRef<VectorXd> XSL,
                                           double &val, EigenRef<VectorXd> GX,
                                           EigenRef<VectorXd> AGXS_FX,
                                           Eigen::SparseMatrix<double, Eigen::RowMajor> &KKTmat) {
    // Constraint-only mode, as eval_kkt_no above: neither obj_scale nor val is
    // read by this request.
    this->assemble_dispatch(kRequestConstraintResidualsAndJacobian, obj_scale, XSL, val, GX,
                            AGXS_FX, KKTmat);
}

// Solver initialization and NLP setup

void hven::detail::IpmSolverImpl::ensure_solver_initialized() {
    double initMs = ::hven::detail::ensure_solver_initialized();
    if (initMs > 0.0) {
        this->result_.timing.solver_initialization_seconds = initMs / 1000.0;
        // THE NOTICE IS AN EVENT. It used to be a
        // direct print, and it is not construction-time: this function is
        // called from `run_phase_sequence`, INSIDE the solve, after
        // `ipm.solve.begin` -- so a transcript with it in it was not the
        // console's alone. The emit is UNCONDITIONAL on `print_level`: the
        // console applies the old `> 0.5 ms` suppression and the old tier, and
        // a caller's own sink now learns that initialization ran at all.
        //
        // `phase` IS ABSENT HERE and that is a reading: no phase has begun.
        this->emit_message([&] {
            MessageTraceEvent msg;
            msg.kind = MessageKind::kSolverInitialized;
            msg.a = initMs;
            msg.severity = default_message_severity(msg.kind);
            return msg;
        });
    }
}

// The caller's options as given: options() reports what the caller set, 0
// included. The thread count a backend runs at is resolved at use through
// resolved_threads(), never written back into opts_.
int hven::detail::IpmSolverImpl::resolve_threads(int requested) noexcept {
    if (requested > 0)
        return requested;
    return std::max(1, std::min(HVEN_DEFAULT_IPM_THREADS, hven::detail::get_core_count()));
}

// Constructors and destructor are defined here (not inline in the
// header) because the std::unique_ptr<AcceptanceStrategy>,
// std::unique_ptr<GlobalizationMechanism>, and std::unique_ptr<BarrierGovernor>
// members need their complete concrete types for their destructors — reached
// through both the destructor and the constructors' exception-cleanup paths.
hven::detail::IpmSolverImpl::IpmSolverImpl(IpmOptions opts) : opts_(std::move(opts)) {
    hven::validate(this->opts_);
    experimental_ = resolve_ipm_experimental(opts_);
}

// The model-taking constructor was REMOVED with set_nlp(): a
// solver binds no program, so there is nothing for a constructor to bind. It
// had no caller outside this TU.

// The options as a value: read them, edit the copy, hand the whole thing back.
//
// Three things happen here and nothing else does. (1) validate(o) runs FIRST,
// so a rejected value leaves the solver exactly as it was -- the previous
// options in force and every downstream member untouched. (2) A replacement
// while a solve is in flight is a logic_error: run_phase_sequence() snapshots
// the objective scale and builds the globalization components from the value it
// validated at entry, so a mid-call replacement would split one call between two
// configurations. (3) A change to a field that set_qp_params() reads once, at
// transcription, marks the analysis stale, so the next solve re-runs
// set_qp_params() and re-analyses instead of reusing an analysis laid under the
// old value. The fields are the ones compared below; a new one joins that list.
// common.threads is NOT one: each solve entry hands the count to the factor, which
// knows whether its analysis serves it and analyzes again if not (refactorize_kkt()).
void hven::detail::IpmSolverImpl::set_options(IpmOptions o) {
    if (this->solve_in_flight_ || this->public_solve_in_flight_)
        throw std::logic_error(
            "IpmSolver::set_options: a solve is in flight on this solver; options may "
            "only be replaced between calls");
    hven::validate(o);
    const bool transcription_field_moved =
        o.linear.ordering != opts_.linear.ordering ||
        o.linear.pivot_perturbation_exponent != opts_.linear.pivot_perturbation_exponent ||
        o.linear.max_refinement_steps != opts_.linear.max_refinement_steps ||
        o.linear.weighted_matching != opts_.linear.weighted_matching ||
        o.linear.matrix_scaling != opts_.linear.matrix_scaling ||
        o.linear.pivot_strategy != opts_.linear.pivot_strategy ||
        o.linear.solve_parallelism != opts_.linear.solve_parallelism ||
        o.linear.dense_policy != opts_.linear.dense_policy ||
        o.linear.conditional_reproducibility != opts_.linear.conditional_reproducibility
#ifdef USE_ACCELERATE_SPARSE
        || o.linear.accelerate_zero_tol != opts_.linear.accelerate_zero_tol
#endif
        ;
    if (transcription_field_moved) {
        this->qp_params_dirty_ = true;
    }
    experimental_ = resolve_ipm_experimental(o);
    this->opts_ = std::move(o);
}

hven::detail::IpmSolverImpl::~IpmSolverImpl() = default;

// Re-reads the problem dimensions from the NLP. The primal width is the SOLVER's
// -- the NLP's variable count minus whatever the fixed-variable treatment
// eliminated -- so every vector this solver sizes, every KktVector segment and
// the KKT matrix all agree on one space. full_primal_vars_ keeps the problem's
// own count, which is the only width the outside world ever sees: it is what an
// initial guess must have and what a returned solution is expanded back to.
// Called by set_nlp and again at solve entry whenever a configuration changed
// the reduction.
void hven::detail::IpmSolverImpl::refresh_nlp_dimensions() {
    this->full_primal_vars_ = this->nlp_->primal_vars_;
    this->primal_vars_ = this->nlp_->reduced_primal_vars();
    this->equal_cons_ = this->nlp_->equal_cons_;
    this->inequal_cons_ = this->nlp_->inequal_cons_;
    this->slack_vars_ = this->nlp_->slack_vars_;
    this->kkt_dim_ = this->nlp_->kkt_dim_;
    if (kkt_dim_ != primal_vars_ + slack_vars_ + equal_cons_ + inequal_cons_)
        throw std::logic_error(fmt::format("hven interior-point solver: NLP kkt_dim ({}) != solver "
                                           "primal_vars ({}) + slack_vars ({}) "
                                           "+ equal_cons ({}) + inequal_cons ({})",
                                           kkt_dim_, primal_vars_, slack_vars_, equal_cons_,
                                           inequal_cons_));
}

// THE TRANSCRIPTION STEP, which used to be set_nlp().
//
// Runs from the solve entry, on a program this solver has NOT already analysed
// -- or on any program when a transcription-time option moved since the last
// analysis. What it does is unchanged from set_nlp(): drop the state that
// belonged to whatever was analysed before, re-read the dimensions, lay the
// KKT pattern, configure the factor, and schedule its analysis.
//
// PRECONDITION: nlp_ is bound (the entry binds it before calling).
void hven::detail::IpmSolverImpl::transcribe_bound_program() {
    // Any bound set this solver was pointing at belonged to the previous
    // program, and the multipliers indexed it. The next configuration step
    // re-reads both. result_.z is reset alongside them so a solver reused
    // across a bounded program and then an unbounded one does not leave the
    // previous solve's z standing (its "empty when no finite variable bounds"
    // doc would otherwise not hold across that reuse), and the four
    // constraint-indexed blocks go with it for the same reason: they describe
    // row spaces belonging to the program being replaced.
    this->bounds_ = nullptr;
    this->bound_duals_ = BoundDualState{};
    this->result_.z.resize(0);
    this->clear_reported_constraint_blocks();

    // The analysis in hand is given up before the factor, the dimensions and the
    // buffer it describes are replaced: owner id 0 matches no program, so a throw
    // on the way leaves the next solve to transcribe again, whichever program it
    // is handed. analyze_kkt_sparsity() issues the new id last.
    this->analyzed_owner_id_ = 0;
    this->refresh_nlp_dimensions();

    // acceptance_/mechanism_/governor_/recovery_ are rebuilt from the options by
    // rebuild_globalization_components(), NOT here: that construction runs
    // once per solve invocation (at every run_phase_sequence() entry) rather
    // than only on (re)transcription, so construction-time knobs
    // (acceptance_mode, max_soc, ls_extended_iters, watchdog,
    // merit_penalty_rule) take effect on the very next solve.
#ifdef USE_ACCELERATE_SPARSE
    // Retained because the sparse linear surface applies no Accelerate thread
    // control of its own — see detail/ipm/accelerate_threads.h.
    // There is no MKL counterpart here any more: on that backend the factor
    // applies its own thread count at backend-call scope and undoes it
    // afterwards, so a driver-level thread-local set would only be reaching
    // past it to touch other components' work.
    const AccelerateThreadScope accelerate_threads(this->resolved_threads());
#endif

    // The pattern is laid out directly into the assembly buffer; the symbolic
    // analysis over it runs at the next compute().
    this->analyze_kkt_sparsity(/*reconfigure_factor=*/true);
    this->qp_params_dirty_ = false;
}

void hven::detail::IpmSolverImpl::analyze_kkt_sparsity(bool reconfigure_factor) {
    using hven::linear::DensePolicy;
    using hven::linear::FactorArm;
    // The old analysis ends before its pattern goes, for this solver and for whichever solver laid
    // this program's tables: a throw below leaves both to transcribe again.
    this->qp_analyzed_ = false;
    this->nlp_->set_analyzed_owner_id(0);
    auto &matrix = this->kkt_sol_.matrix();
    this->nlp_->analyze_sparsity(matrix);

    DensePolicy dense_policy = opts_.linear.dense_policy;
    if (dense_policy == DensePolicy::kAuto) {
        dense_policy = ipm_auto_factor_arm(matrix.rows(), matrix.nonZeros()) == FactorArm::kDense
                           ? DensePolicy::kAlways
                           : DensePolicy::kNever;
    }
    if (reconfigure_factor || dense_policy != this->configured_dense_policy_) {
        this->set_qp_params(dense_policy);
    }

    // Read AFTER the lay, not before: analyze_sparsity does not bump the
    // epoch (only a re-lay does), so the two orders agree today -- and reading
    // after is the one that stays correct if a future analysis path ever
    // re-lays on its way through. What is recorded is the epoch the pattern
    // now in the buffer belongs to.
    this->analyzed_structure_epoch_ = this->nlp_->structure_epoch();
    this->has_analyzed_structure_epoch_ = true;
    // The other two conjuncts of the identity token, recorded at
    // the same moment and for the same reason: an epoch alone identifies "no
    // structural event since" on ONE program, and with the program borrowed per
    // call the question a later solve asks is "the same program, unchanged".
    this->analyzed_structure_key_ = this->nlp_->model_structure_key();
    this->has_analyzed_structure_key_ = true;
    this->analyzed_treatment_ = opts_.fixed_variable_treatment;
    this->analyzed_kkt_values_ = this->kkt_sol_.matrix().valuePtr();
    // AND THE OWNER, ON THE PROGRAM. The program records
    // WHICH solver laid the analysis its location tables describe; the query
    // and the reuse path compare that id against this solver's. An id is never
    // reused, so no later solver can inherit the answer by being allocated
    // where this one was.
    this->analyzed_owner_id_ = next_owner_id();
    this->nlp_->set_analyzed_owner_id(this->analyzed_owner_id_);
    ++this->kkt_analysis_count_;
    this->factor_analyses_at_lay_ = this->kkt_sol_.counters().analyze_count;
}

void hven::detail::IpmSolverImpl::refactorize_kkt() {
    // The lay has counted the first analysis of its pattern, even if a non-finite matrix left it
    // owed until now.
    const Index counted =
        std::max(this->kkt_sol_.counters().analyze_count, this->factor_analyses_at_lay_ + 1);
    this->kkt_sol_.refactorize(this->kkt_pattern_check());
    this->kkt_analysis_count_ +=
        std::max<Index>(this->kkt_sol_.counters().analyze_count - counted, 0);
}

void hven::detail::IpmSolverImpl::clear_reported_constraint_blocks() {
    hven::detail::engine_rows(this->result_).lambda_e.resize(0);
    hven::detail::engine_rows(this->result_).lambda_i.resize(0);
    hven::detail::engine_rows(this->result_).ce.resize(0);
    hven::detail::engine_rows(this->result_).ci.resize(0);
}

// THE PUBLIC QUERY, which now names the program it is asking about. What is compared is the
// LIFETIME-SAFE IDENTITY TOKEN --
// the program's structure key, its structure epoch and the fixed-variable
// treatment the analysis was laid under -- never an address, because there is
// no retained address to compare and a new program may sit where an old one
// did.
bool hven::detail::IpmSolverImpl::kkt_pattern_is_analyzed(const NonLinearProgram &model) const {
    return this->qp_analyzed_ && this->analysis_matches(model) && !this->qp_params_dirty_;
}

// The same question the entry asks, without the option-staleness conjunct and
// without asking whether the backend has analyzed the pattern yet: is the pattern
// in hand the one THIS program's current structure was laid against? Split out
// because the entry has to distinguish "a different program" (which must be
// transcribed) from "the same program under stale backend options" or "a pattern
// nobody analyzed" (which must be re-transcribed too, but for reasons worth
// keeping separable), and because a solve asks it between the lay and the analysis.
bool hven::detail::IpmSolverImpl::analysis_matches(const NonLinearProgram &model) const {
    // THE FOURTH CONJUNCT IS AN OWNER ID, NOT AN ADDRESS.
    // An earlier version compared `model.bound_kkt_destination()` against this solver's
    // captured value-array address, which answers "did I lay this program's
    // tables" only while no OTHER solver can be handed the same address. It
    // can: solver A dies while the program it analysed lives on, solver B is
    // constructed and its assembly buffer lands on the freed allocation, B
    // analyses a program of identical structure -- and A's old program then
    // passed every conjunct while its retained analyzed_kkt_matrix_ still
    // named A's destroyed matrix, which the provider would go on to use.
    // A never-reused id cannot be coincided with, and it rejects the fresh
    // identical-structure impostor for the same reason the address did (a
    // program nobody has analysed carries id 0). It is issued PER ANALYSIS
    // rather than per solver, because this solver holds exactly one analysis
    // and the query has to answer false for a program a later lay displaced --
    // see analyzed_owner_id_'s own note.
    return this->has_analyzed_structure_epoch_ && this->has_analyzed_structure_key_ &&
           model.structure_epoch() == this->analyzed_structure_epoch_ &&
           model.model_structure_key() == this->analyzed_structure_key_ &&
           this->analyzed_treatment_ == opts_.fixed_variable_treatment &&
           this->analyzed_kkt_values_ != nullptr && this->analyzed_owner_id_ != 0 &&
           model.analyzed_owner_id() == this->analyzed_owner_id_;
}

hven::detail::KktFactorization::PatternCheck
hven::detail::IpmSolverImpl::kkt_pattern_check() const {
    // A CALL THAT HANDS THE MATRIX OUT VERIFIES FROM THAT POINT ON. The early
    // callback receives the assembly buffer by mutable reference, and an edit
    // made there is not a model event: it changes the buffer's pattern without
    // re-laying anything, so the structure epoch stands and would vouch for a
    // pattern that is no longer the analyzed one. The epoch answers "has the
    // model re-laid", which is the whole question only while nothing else can
    // re-pattern the buffer. verify_kkt_pattern_for_solve_ is not a decision
    // taken only at entry: a callback already armed there sets it before the
    // entry init_impl() factorization runs, covering the whole call, but a
    // callback armed mid-call (nothing in the API forbids installing one from
    // inside the late callback) sets the flag itself at its own first
    // hand-out, so every factorization from that hand-out through the end of
    // the call verifies even though earlier ones -- which never had the
    // matrix out -- did not need to. Once set, never cleared before the call
    // ends: the only reset site is the entry assignment above, so a
    // clear_kkt_hook() mid-call cannot hand the skip back.
    if (this->verify_kkt_pattern_for_solve_) {
        return KktFactorization::PatternCheck::kVerify;
    }

    // Otherwise declared, not assumed: the same predicate the solve-entry
    // re-analysis is gated on. When it holds, a re-lay since the analysis is
    // impossible, so the buffer's pattern IS the analyzed one and the full-KKT
    // hash the guard would take is a walk over the whole matrix to confirm it.
    // When it does not hold, the guard runs -- which is what turns a
    // stale-structure bug into a refusal instead of a factorization over the
    // wrong symbolic.
    return this->analysis_matches(*this->nlp_) ? KktFactorization::PatternCheck::kAssumeAnalyzed
                                               : KktFactorization::PatternCheck::kVerify;
}

// (Re)builds the five globalization components from the CURRENT options
// (acceptance_/mechanism_/governor_/recovery_, always constructed, plus the
// optional restoration_). Called once per run_phase_sequence(), right after the
// variable-treatment configuration and before the first phase — i.e. once per
// solve invocation (optimize()/solve()/solve_optimize()/etc. all route through
// run_phase_sequence()) — rather than only from set_nlp() (which runs only on
// (re)transcription). This makes construction-time knobs
// (acceptance_mode, max_soc, ls_extended_iters, watchdog,
// merit_penalty_rule, barrier_governor_mode, restoration_mode) live at the next
// solve even when no set_nlp() call intervenes, matching every other option
// field (which alg_impl/governor_/etc. already read live off opts_ each
// iteration). Before this fix, these knobs were snapshotted at whichever
// (re)transcription last ran set_nlp() and silently ignored by a later
// solve() call that changed them without retranscribing — see the pre-migration
// component-rebuild-takes-effect-without-retranscription test
// for the reachable-from-a-binding repro (the two acceptance strategies
// produce different iteration counts from the same cold start, so a stale
// acceptance_ is directly observable).
//
// Neutrality of the move (2026-07-18, before this engine was migrated here): it
// was neutral for the option values that existed when it was made -- for those,
// this call constructs the concrete types set_nlp() constructed, and only the
// MOMENT of construction moved (every run_phase_sequence() entry rather than
// every (re)transcription). The components added after the move -- FunnelAcceptance,
// FilterAcceptance, MonitoredBarrierGovernor and both restoration strategies -- have only ever been
// constructed here. Today the default (kFilter over kMonitored since v0.2.0, no recovery link)
// builds FilterAcceptance, BacktrackingLineSearch, MonitoredBarrierGovernor and NoopRecovery;
// ipm_preset("classic") (the pre-v0.2.0 default, kClassicMerit over kClassicAdaptive) builds
// ClassicMeritAcceptance, BacktrackingLineSearch, ClassicAdaptiveGovernor and NoopRecovery. For the
// values that predate the move, no consumer can observe the difference:
// nothing reads acceptance_/mechanism_/governor_/recovery_ between set_nlp()
// returning and run_phase_sequence() reaching this call (the only
// consumers are alg_impl's dispatch and the per-phase reset() calls, both
// inside run_phase_sequence()'s own call graph), and ClassicMeritAcceptance's
// SolverContext captures (this->nlp_, and primal_vars_/slack_vars_/
// equal_cons_/inequal_cons_/kkt_dim_ by const reference) reproduce
// bit-identical captures to the old per-transcription construction.
//
// Those dimension captures are BY REFERENCE, which is load-bearing now that the
// fixed-variable treatment can narrow the problem after this call: the
// configuration step later in run_phase_sequence() may rewrite primal_vars_ and
// kkt_dim_, and every component reads the updated values through its reference.
// A component that copied them here would be left describing a problem that no
// longer exists.
void hven::detail::IpmSolverImpl::rebuild_globalization_components() {
    // (Re)build the optional feasibility-restoration mode-switch FIRST, so the
    // ClassicMeritAcceptance SolverContext below captures a valid (or null)
    // restoration_ pointer. Default (off) leaves it null — no RestorationStrategy
    // is constructed and every restoration branch in the solver stays dead.
    // proximal_switch builds a ProximalSwitchRestoration; l1_nested builds a
    // NestedL1Restoration instead (the condensed l1 elastic reformulation,
    // detail/ipm/globalization/l1_restoration.h) — either way the matching outermost
    // FeasibilitySwitchRecovery link is wrapped around the recovery chain
    // below. No strategy-compatibility validation is needed for either mode:
    // every shipped acceptance strategy (classic_merit, merit, funnel, filter)
    // implements RestorationStrategy's exit test (is_infeasibility_
    // sufficiently_reduced / the strategy-specific equivalent), which is what
    // FeasibilitySwitchRecovery and alg_impl's restoration-active branches
    // rely on to end a restoration episode — so restoration_mode_ composes
    // with all four unconditionally, by construction.
    if (this->opts_.advanced.restoration_mode == IpmRestorationMode::kProximalSwitch) {
        this->restoration_ = std::make_unique<ProximalSwitchRestoration>();
    } else if (this->opts_.advanced.restoration_mode == IpmRestorationMode::kL1Nested) {
        this->restoration_ = std::make_unique<NestedL1Restoration>();
    } else {
        this->restoration_.reset();
    }

    // (Re)build the step-acceptance strategy. The default (kFilter, since
    // v0.2.0) builds FilterAcceptance; kMerit and kFunnel build their own
    // strategies. All three drive through the GENERIC compute_step path and
    // carry no SolverContext (the mechanism owns trial-point eval); merit's
    // penalty state is seeded from merit_penalty_rule, while funnel/filter
    // derive their bounds lazily from the first iterate they see each phase.
    // kClassicMerit (the pre-v0.2.0 default; the classic,
    // soc_recovery_l1 and soc_proximal presets set it) builds
    // ClassicMeritAcceptance wired to a SolverContext view of this solver — the
    // only strategy on the fused classic path.
    if (this->opts_.advanced.acceptance_mode == IpmAcceptanceMode::kMerit) {
        this->acceptance_ =
            std::make_unique<ModernMeritAcceptance>(this->opts_.advanced.merit_penalty_rule);
    } else if (this->opts_.advanced.acceptance_mode == IpmAcceptanceMode::kFunnel) {
        this->acceptance_ = std::make_unique<FunnelAcceptance>();
    } else if (this->opts_.advanced.acceptance_mode == IpmAcceptanceMode::kFilter) {
        // HARD CONTRACT: seed the restoration-exit constraint-tolerance floor
        // from the live settings tolerance. FilterAcceptance's exit test
        // (is_infeasibility_sufficiently_reduced) floors the relative
        // θ-reduction with restoration_constraint_tol_; leaving it at the
        // header default would silently decouple the filter exit floor from the
        // user-configured econ_tol_. Set unconditionally when a FilterAcceptance
        // is built (independent of restoration_mode_) — it is inert unless a
        // restoration episode actually drives the exit test.
        auto filter =
            std::make_unique<FilterAcceptance>(this->experimental_.violation_limit_factor);
        filter->set_restoration_constraint_tol(this->opts_.common.feasibility_tol);
        // The nested l1 phase's return test is Ipopt's TestOrigProgress (no barrier-objective
        // ceiling); inert unless a nested episode drives the exit test.
        filter->set_nested_return_test(this->opts_.advanced.restoration_mode ==
                                       IpmRestorationMode::kL1Nested);
        this->acceptance_ = std::move(filter);
    } else {
        this->acceptance_ = std::make_unique<ClassicMeritAcceptance>(SolverContext{
            this->nlp_, this->kkt_sol_, this->opts_, this->primal_vars_, this->slack_vars_,
            this->equal_cons_, this->inequal_cons_, this->kkt_dim_, this->stli_scratch_,
            this->declaration_primals_scratch_, this->restoration_.get(), &this->eval_error_log_,
            this->bounds_, &this->bound_duals_, &this->nested_ls_});
    }
    // The round-off relaxation of the acceptance comparisons (W&B 2006 §3.10) rides the
    // experimental `ipm.line_search_alpha_min`; off it is never set and every comparison is the
    // plain one.
    if (this->experimental_.line_search_alpha_min) {
        this->acceptance_->set_roundoff_relaxation(true);
        // So does the funnel's published width update (KLV 2026 Eq. (13)).
        this->acceptance_->set_published_width_update(true);
        // So does the filter's published augmentation rule (W&B 2006 A-7): augment unless (19)
        // and (20) both hold at the accepted step. The experimental
        // `ipm.filter_augment_above_theta_min` selects the stricter rule instead: every accept at
        // θ_k > θ_min augments too (off this key that is already the rule).
        this->acceptance_->set_published_filter_augmentation(
            !this->experimental_.filter_augment_above_theta_min);
        // And θ_min/θ_max fixed for the phase of the solve (W&B 2006: from x_0; Ipopt: once per
        // acceptor), not re-derived at every mu event.
        this->acceptance_->set_fixed_switching_bounds(true);
    }
    // The original problem's θ_min/θ_max come back at a restoration return: always for the
    // nested l1 phase (its own ceiling is the factor itself at θ_0 = 0 and could reject trials of
    // the original problem), and for the proximal switch only under the experimental
    // `ipm.line_search_alpha_min` (off it the v0.2.0 behaviour).
    if (this->opts_.advanced.restoration_mode == IpmRestorationMode::kL1Nested ||
        this->experimental_.line_search_alpha_min)
        this->acceptance_->set_restore_switching_bounds_on_return(true);

    // The step-length globalization mechanism. Stateless (holds
    // NO solver state per GlobalizationMechanism's ownership rule) — every call
    // receives the live SolverContext as an explicit parameter — so it is
    // constructed with no context here; alg_impl builds the SolverContext view
    // it passes to compute_step / max_primal_dual_step.
    this->mechanism_ = std::make_unique<BacktrackingLineSearch>();

    // The barrier-parameter governor. The default (kMonitored, since v0.2.0)
    // builds MonitoredBarrierGovernor, default-constructed (it composes its own
    // ClassicAdaptiveGovernor free-mode delegate internally — see
    // monitored_governor.h); it carries its own monotone-mode bookkeeping (the
    // KKT-error reference window, current mode, current monotone mu) as private
    // state, cleared by reset() at each phase boundary like every other
    // governor's phase-change hook. kClassicAdaptive (the pre-v0.2.0 default, kept
    // for the classic and merit_l1 presets) builds ClassicAdaptiveGovernor,
    // which is stateless (holds NO solver state per BarrierGovernor's ownership
    // rule) — every update_barrier() call receives the live SolverContext and
    // the GlobalizationMechanism as explicit parameters — so it is constructed
    // with no context here; alg_impl builds the SolverContext view and passes
    // *mechanism_ to update_barrier.
    // The experimental `ipm.monotone_barrier` replaces either governor with WB06's monotone
    // schedule from the first iteration (MonotoneBarrierGovernor, monitored_governor.h).
    if (this->experimental_.monotone_barrier) [[unlikely]] {
        this->governor_ = std::make_unique<MonotoneBarrierGovernor>();
    } else if (this->opts_.advanced.barrier_governor_mode == IpmBarrierGovernorMode::kMonitored) {
        this->governor_ = std::make_unique<MonitoredBarrierGovernor>();
    } else {
        this->governor_ = std::make_unique<ClassicAdaptiveGovernor>();
    }

    // The post-rejection recovery chain. Every concrete implementation
    // (NoopRecovery, SocRecovery, ExtendedBacktrackRecovery, ChainedRecovery)
    // except WatchdogRecovery is stateless (holds no solver state, per
    // RecoveryChain's ownership rule) and needs no context at construction;
    // alg_impl builds the SolverContext view and passes the live working set
    // to on_step_rejected. Default (max_soc_ == 0, ls_extended_iters_ == 0,
    // watchdog_ == false — all off) installs plain NoopRecovery, which always
    // returns kAcceptAsIs so the solve path is bit-identical to its
    // pre-recovery-chain behavior.
    //
    // Opting in to SOC and/or extended backtracking composes them (in that
    // fixed order — see ChainedRecovery's class doc,
    // detail/ipm/globalization/watchdog.h) into a ChainedRecovery; either link may be individually
    // enabled. The watchdog, if enabled, then wraps whatever chain resulted
    // (even plain NoopRecovery) as an outer decorator, per WatchdogRecovery's
    // class doc.
    if (this->opts_.advanced.max_second_order_corrections > 0 ||
        this->opts_.advanced.max_extended_backtracks > 0) {
        std::unique_ptr<SocRecovery> soc_link =
            this->opts_.advanced.max_second_order_corrections > 0 ? std::make_unique<SocRecovery>()
                                                                  : nullptr;
        this->soc_link_ = soc_link.get();
        std::unique_ptr<RecoveryChain> extended_link =
            this->opts_.advanced.max_extended_backtracks > 0
                ? std::make_unique<ExtendedBacktrackRecovery>()
                : nullptr;
        this->recovery_ =
            std::make_unique<ChainedRecovery>(std::move(soc_link), std::move(extended_link));
    } else {
        this->soc_link_ = nullptr;
        this->recovery_ = std::make_unique<NoopRecovery>();
    }
    if (this->opts_.advanced.watchdog) {
        this->recovery_ = std::make_unique<WatchdogRecovery>(std::move(this->recovery_));
    }

    // Feasibility restoration wraps the OUTERMOST recovery link (built only when
    // restoration_mode_ != off, i.e. exactly when restoration_ above is
    // non-null — proximal_switch or l1_nested). It delegates to the whole
    // inner chain (Noop/Chained/Watchdog) and intercepts only its
    // ladder-exhausted kAcceptAsIs to hand off to restoration — see
    // feasibility_switch_recovery.h (the nested-vs-non-nested soft-pre-stage
    // branch inside it is driven by restoration_->is_nested(), so this wrap
    // condition itself does not need to distinguish the two modes). Off by
    // default, so the recovery chain is unchanged on the default path.
    if (this->opts_.advanced.restoration_mode != IpmRestorationMode::kOff) {
        this->recovery_ = std::make_unique<FeasibilitySwitchRecovery>(std::move(this->recovery_));
    }
}

// max_primal_dual_step lives on BacktrackingLineSearch
// (src/ipm/ipm_solver_globalization.cpp). alg_impl drives it
// through mechanism_ (fused into compute_step on the main path; via the public
// method at the PROBE predictor call site).

// fill_residual_info() deliberately excludes barr_obj_/mu_/p_pivots_. barr_obj_ is only
// evaluated by the caller AFTER the barrier-parameter update block (barrier_objective()
// runs on the just-updated `mu`); for IpmBarrierMode::kProbe that update itself needs the
// KKT solve (mpc_mu() consumes the predictor DXSL). p_pivots_ similarly only reflects a
// real value once this iteration's factor_impl() has run. All three are therefore NOT
// "residuals" in the sense converge_check()/return_best_/print_exit_stats consume them
// (none of those three read mu_/barr_obj_/p_pivots_ -- verified: converge_check() reads
// only kkt_inf_/econ_inf_/icon_inf_/barr_inf_; return_best_ reads econ_inf_/icon_inf_/
// kkt_inf_/prim_obj_; print_exit_stats reads prim_obj_/kkt_inf_/barr_inf_/econ_inf_/
// icon_inf_). Every field this function DOES set is fully determined by rhs/xsl alone,
// unconditionally available right after eval_nlp + the barrier/complementarity block --
// before any factorization -- and provably unchanged for the remainder of the
// iteration (RHS's prim_grad()/eq_cons()/iq_cons()/all_cons() blocks and XSL's
// slacks()/iq_lmults()/eq_lmults() are not written again until `XSL += alpha*DXSL`,
// which only executes strictly after this iteration's earliest possible break).
void hven::detail::IpmSolverImpl::fill_residual_info(AlgorithmMode algmode, KktVector &xsl,
                                                     KktVector &rhs, double pobj,
                                                     IpmIterate &iter) const {

    iter.prim_obj = pobj;
    // The z-FORM dual infeasibility. On a problem without variable bounds this
    // is the prim_grad() norm it always was; with bounds it additionally carries
    // -z_L + z_U, which the RHS block itself deliberately does not (that block
    // has to serve as the condensed Newton right-hand side, in the mu-form).
    // The callers run outside alg_impl's Newton bracket, so prim_grad() is the base block here.
    iter.kkt_inf = this->dual_infeasibility_inf(rhs.prim_grad());
    // Solve-equations mode has no primal stationarity equation. Its WB06 (5) error uses the
    // constraint rows and centered complementarity. Give the absent term zero weight in the
    // barrier and termination tests and retain the non-finite check on the bound terms.
    // Restoration measures the stationarity of its own problem.
    if (algmode == AlgorithmMode::kSoe && !this->cur_eval_prov_.restoration_active &&
        std::isfinite(iter.kkt_inf))
        iter.kkt_inf = 0.0;

    double avgcomp = 0;
    double mincomp = 0;
    double maxcomp = 0;
    if (inequal_cons_ > 0) {
        iter.icon_inf = hven::detail::nan_sticky_inf_norm(rhs.iq_cons());
        iter.max_i_mult = xsl.iq_lmults().lpNorm<Eigen::Infinity>();
    }
    // The barrier account covers the inequality slack pairs AND the variable-
    // bound pairs, so it runs whenever either exists. A bounded problem with no
    // inequality constraints still has complementarity to report, and leaving
    // barr_inf_ at zero there would make the convergence check's barrier tier
    // pass vacuously -- the solve would report converged with its bound
    // multipliers still far off the central path. Byte-identical off the bound
    // path: same statements, same order, same guard value. A nested phase counts its elastic
    // pairs even when the problem has neither (has_barrier_terms).
    if (this->has_barrier_terms()) {
        this->complementarity(xsl.primals(), xsl.slacks(), xsl.iq_lmults(), avgcomp, mincomp,
                              maxcomp);
        // While a nested restoration phase is active, the barrier error the
        // convergence check and the monitored governor's KKT-error monitor read
        // must reflect the elastic pairs too (dead no-op otherwise).
        this->augment_complementarity_nested(
            avgcomp, mincomp, maxcomp,
            this->complementarity_pair_count(static_cast<int>(xsl.slacks().size())));

        iter.barr_inf = maxcomp;
    }
    if (equal_cons_ > 0) {
        iter.econ_inf = hven::detail::nan_sticky_inf_norm(rhs.eq_cons());
        iter.max_e_mult = xsl.eq_lmults().lpNorm<Eigen::Infinity>();
    }
    // An active nested l1 restoration phase converges on its own problem's optimality error
    // (Waechter & Biegler 2006 Sec. 3.3; Ipopt's restoration problem is an ordinary barrier
    // problem): the constraint rows' error is the elastic row residual c + n - p, and the
    // stationarity error also covers the eliminated elastic variables (rho +- y - z). The
    // constraint rows of `rhs` carry the condensed r~ instead, which is not an error of that
    // problem and does not vanish at a locally infeasible point. The complementarity already
    // covers the elastic pairs (augment_complementarity_nested above). Dead off the nested path.
    if (this->restoration_ && this->restoration_->is_active() && this->restoration_->is_nested()) {
        double eq_primal = 0.0;
        double iq_primal = 0.0;
        double elastic_dual = 0.0;
        this->restoration_->elastic_kkt_residuals(this->resto_ec_scratch_, this->resto_ic_scratch_,
                                                  xsl.eq_lmults(), xsl.iq_lmults(), eq_primal,
                                                  iq_primal, elastic_dual);
        if (equal_cons_ > 0)
            iter.econ_inf = eq_primal;
        if (inequal_cons_ > 0)
            iter.icon_inf = iq_primal;
        iter.kkt_inf = hven::detail::nan_sticky_max(iter.kkt_inf, elastic_dual);
    }
    // The same rows in the caller's units, beside the row (dead when nothing scales the solve).
    if (this->caller_units_tested_) [[unlikely]] {
        const detail::ProblemScaling &g = this->grad_scaling_;
        CallerUnitMeasures m;
        m.iteration = iter.iteration;
        m.econ_inf = iter.econ_inf;
        m.icon_inf = iter.icon_inf;
        const bool phase = this->restoration_ && this->restoration_->is_active() &&
                           this->restoration_->is_nested();
        m.tested = !phase;
        double eq = 0.0;
        double iq = 0.0;
        double iq_viol = 0.0;
        if (!g.active) {
            // objective_scale alone: the rows are the caller's, and the record's feasibility stays
            // the row's own.
            eq = iter.econ_inf;
            for (Index j = 0; !phase && j < inequal_cons_; ++j) {
                const double c = this->row_value(rhs, xsl, j);
                iq_viol = std::isnan(c) || std::isnan(iq_viol)
                              ? std::numeric_limits<double>::quiet_NaN()
                              : std::max(iq_viol, c);
            }
        } else if (phase) {
            this->restoration_->elastic_primal_inf_divided(
                this->resto_ec_scratch_, this->resto_ic_scratch_, g.eq_rows, g.ineq_rows, eq, iq);
        } else {
            if (equal_cons_ > 0)
                eq = hven::detail::nan_sticky_inf_norm(
                    (rhs.eq_cons().array() / g.eq_rows.array()).matrix());
            if (inequal_cons_ > 0) {
                iq = hven::detail::nan_sticky_inf_norm(
                    (rhs.iq_cons().array() / g.ineq_rows.array()).matrix());
                // c_I(x) = r_I - s on the engine's (relaxed, scaled) rows c_I(x) <= 0: Ipopt's
                // d(x) against its upper bound, in the caller's units.
                for (Index j = 0; j < inequal_cons_; ++j) {
                    const double c = this->row_value(rhs, xsl, j) / g.ineq_rows[j];
                    iq_viol = std::isnan(c) || std::isnan(iq_viol)
                                  ? std::numeric_limits<double>::quiet_NaN()
                                  : std::max(iq_viol, c);
                }
            }
        }
        m.feasibility = g.active ? hven::detail::nan_sticky_max(eq, iq)
                                 : hven::detail::nan_sticky_max(iter.econ_inf, iter.icon_inf);
        m.constr_viol = hven::detail::nan_sticky_max(eq, iq_viol);
        m.eq_viol = eq;
        m.iq_viol = iq_viol;
        if (iter.iteration >= 0) {
            const auto k = static_cast<std::size_t>(iter.iteration);
            if (this->caller_measures_.size() <= k)
                this->caller_measures_.resize(k + 1);
            this->caller_measures_[k] = m;
        }
    }
    if (this->bounds_ != nullptr || this->nlp_->internal_fixed_constraints() > 0 ||
        this->nlp_->inequality_relaxed())
        this->record_declared_bounds(xsl.primals(), xsl, rhs, iter);
}

void hven::detail::IpmSolverImpl::record_declared_bounds(ConstEigenRef<Eigen::VectorXd> x,
                                                         const ConstKktVector &xsl,
                                                         const ConstKktVector &rhs,
                                                         const IpmIterate &it) const {
    // Kept in iteration order, so a lookup is a binary search. A fill is almost always the newest
    // iteration's; an exit that fills the row before it inserts one place earlier.
    double row_violation = 0.0;
    if (this->nlp_->inequality_relaxed())
        row_violation = this->declared_row_violation(xsl, rhs);
    auto &all = this->declared_bound_measures_;
    const auto at =
        std::upper_bound(all.begin(), all.end(), Index{it.iteration},
                         [](Index i, const DeclaredBoundMeasure &m) { return i < m.iteration; });
    all.insert(at, {it.iteration, it.kkt_inf, it.barr_inf, it.econ_inf, it.icon_inf,
                    this->declared_bound_violation(x), row_violation});
}

double hven::detail::IpmSolverImpl::row_value(const ConstKktVector &rhs, const ConstKktVector &xsl,
                                              Index j) const {
    double g = rhs.iq_cons()[j] - xsl.slacks()[j];
    if (this->slack_relaxation_.size() > 0 && this->slack_relaxation_.size() == xsl.slacks().size())
        g += this->slack_relaxation_[j];
    return g;
}

Eigen::VectorXd hven::detail::IpmSolverImpl::row_values(const ConstKktVector &rhs,
                                                        const ConstKktVector &xsl) const {
    Eigen::VectorXd g = rhs.iq_cons() - xsl.slacks();
    if (this->slack_relaxation_.size() > 0 && this->slack_relaxation_.size() == xsl.slacks().size())
        g += this->slack_relaxation_;
    return g;
}

double hven::detail::IpmSolverImpl::declared_row_violation(const ConstKktVector &xsl,
                                                           const ConstKktVector &rhs) const {
    const Eigen::VectorXd &eps = this->nlp_->inequality_relaxation();
    if (this->inequal_cons_ == 0 || eps.size() != this->inequal_cons_)
        return 0.0;
    const detail::ProblemScaling &g = this->grad_scaling_;
    double worst = 0.0;
    for (Index j = 0; j < this->inequal_cons_; ++j) {
        double c = this->row_value(rhs, xsl, j);
        if (g.active)
            c /= g.ineq_rows[j];
        c += eps[j];
        worst = hven::detail::nan_sticky_max(worst, c);
    }
    return worst;
}

double
hven::detail::IpmSolverImpl::declared_bound_violation(ConstEigenRef<Eigen::VectorXd> x) const {
    const Eigen::VectorXd &lower = this->nlp_->x_lower_;
    const Eigen::VectorXd &upper = this->nlp_->x_upper_;
    double worst = 0.0;
    if (this->bounds_) {
        const BoundSet &b = *this->bounds_;
        const bool reduced = this->nlp_->is_reduced();
        const auto &r2f = this->nlp_->reduced_to_full();
        for (Eigen::Index k = 0; k < b.lower_idx_.size(); ++k) {
            const int i = b.lower_idx_[k];
            worst = hven::detail::nan_sticky_max(worst, lower[reduced ? r2f[i] : i] - x[i]);
        }
        for (Eigen::Index k = 0; k < b.upper_idx_.size(); ++k) {
            const int i = b.upper_idx_[k];
            worst = hven::detail::nan_sticky_max(worst, x[i] - upper[reduced ? r2f[i] : i]);
        }
    }
    // A fixed variable under kMakeConstraint has no entry in the bound set; nothing is
    // eliminated there, so its index is the declared one.
    if (this->nlp_->internal_fixed_constraints() > 0) {
        for (const int i : this->nlp_->fixed_variable_indices())
            worst = hven::detail::nan_sticky_max(worst, std::abs(x[i] - lower[i]));
    }
    return worst;
}

const hven::detail::IpmSolverImpl::DeclaredBoundMeasure *
hven::detail::IpmSolverImpl::declared_measure_of(const IpmIterate &it) const {
    // Bitwise, as caller_measures_of; the newest matching fill first.
    const auto same = [](double a, double b) {
        return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
    };
    const auto &all = this->declared_bound_measures_;
    auto m = std::upper_bound(
        all.begin(), all.end(), Index{it.iteration},
        [](Index i, const DeclaredBoundMeasure &entry) { return i < entry.iteration; });
    while (m != all.begin() && (--m)->iteration == it.iteration) {
        if (same(m->kkt_inf, it.kkt_inf) && same(m->barr_inf, it.barr_inf) &&
            same(m->econ_inf, it.econ_inf) && same(m->icon_inf, it.icon_inf))
            return &*m;
    }
    return nullptr;
}

double hven::detail::IpmSolverImpl::declared_bound_violation_of(const IpmIterate &it) const {
    if (it.recovering ||
        (this->bounds_ == nullptr && this->nlp_->internal_fixed_constraints() == 0))
        return 0.0;
    const DeclaredBoundMeasure *m = this->declared_measure_of(it);
    return m != nullptr ? m->violation : std::numeric_limits<double>::quiet_NaN();
}

double hven::detail::IpmSolverImpl::declared_row_violation_of(const IpmIterate &it) const {
    if (it.recovering || !this->nlp_->inequality_relaxed())
        return 0.0;
    const DeclaredBoundMeasure *m = this->declared_measure_of(it);
    return m != nullptr ? m->row_violation : std::numeric_limits<double>::quiet_NaN();
}

void hven::detail::IpmSolverImpl::note_label_refusal(const IpmIterate &it, SolveStatus verdict,
                                                     bool optimality_phase) {
    this->label_refusal_.clear();
    if (verdict == SolveStatus::kOptimal)
        return;
    // The better label whose tolerances the four scaled measures meet; without one the measures
    // themselves say why.
    const auto scaled_meets = [&](const CallerUnitBounds &t) {
        return interior_point_iterate_acceptable(it, t.stationarity, t.equality, t.inequality,
                                                 t.complementarity);
    };
    const CallerUnitBounds acceptable = this->caller_acceptable_bounds();
    const CallerUnitBounds optimal{opts_.common.optimality_tol, opts_.common.feasibility_tol,
                                   opts_.common.feasibility_tol,
                                   effective_complementarity_tol(opts_)};
    const bool from_optimal = scaled_meets(optimal);
    if (!from_optimal && !scaled_meets(acceptable))
        return;
    const double tolerance = from_optimal ? optimal.inequality : acceptable.inequality;
    const char *const tier = from_optimal ? "" : "acceptable ";
    const char *const whose = optimality_phase ? "" : "feasibility phase's ";
    const double box = this->declared_bound_violation_of(it);
    const bool box_refused = box >= tolerance;
    const double row = this->declared_row_violation_of(it);
    // Negation-safe: a NaN fails the test and is refused, never silently passed.
    const bool row_refused = !(row < tolerance);

    // The caller-unit tests that failed, each with its value and its bound
    // (caller_unit_tests_pass).
    const CallerUnitMeasures *m = this->caller_measures_of(it);
    std::string caller;
    if (m != nullptr && m->tested) {
        const CallerUnitBounds bounds = from_optimal ? caller_convergence_bounds() : acceptable;
        const auto test = [&](const char *measure, double value, double bound) {
            if (value > bound)
                caller += fmt::format("{}{} is {:.3g}, above {:.3g}", caller.empty() ? "" : "; ",
                                      measure, value, bound);
        };
        const double scale = std::abs(this->solve_obj_scale_);
        if (optimality_phase || it.recovering)
            test("stationarity", it.kkt_inf / scale, bounds.stationarity);
        test("the violation of an equality row", m->eq_viol, bounds.equality);
        test("the violation of an inequality row", m->iq_viol, bounds.inequality);
        if (!row_refused)
            test("the violation of a declared inequality row", row, bounds.inequality);
        if (!box_refused)
            test("the violation of a declared variable bound", box, bounds.inequality);
        test("complementarity", it.barr_inf / scale, bounds.complementarity);
    }

    if (box_refused && !row_refused) {
        this->label_refusal_ = fmt::format("; the point violates a declared variable bound by "
                                           "{:.3g}, above the {}tolerance {:.3g}",
                                           box, tier, tolerance);
        if (caller.empty()) {
            // Nothing is claimed of caller-unit tests whose measures this row does not have.
            if (!this->caller_units_tested_ || m != nullptr)
                this->label_refusal_ +=
                    fmt::format(", and meets the {}other {}tolerances", whose, tier);
            this->label_refusal_ += ": bound_relax_factor moved the bound";
        } else {
            this->label_refusal_ += fmt::format(
                " (bound_relax_factor moved the bound), and in the caller's units {}", caller);
        }
    } else if (row_refused && !box_refused) {
        this->label_refusal_ = fmt::format("; the point violates a declared inequality row by "
                                           "{:.3g}, above the {}tolerance {:.3g}",
                                           row, tier, tolerance);
        if (caller.empty()) {
            if (!this->caller_units_tested_ || m != nullptr)
                this->label_refusal_ +=
                    fmt::format(", and meets the {}other {}tolerances", whose, tier);
            this->label_refusal_ += ": bound_relax_factor moved the row";
        } else {
            this->label_refusal_ += fmt::format(
                " (bound_relax_factor moved the row), and in the caller's units {}", caller);
        }
    } else if (box_refused && row_refused) {
        this->label_refusal_ = fmt::format(
            "; the point violates a declared variable bound by {:.3g}, above the {}tolerance "
            "{:.3g}, and a declared inequality row by {:.3g}, above the same tolerance",
            box, tier, tolerance, row);
        if (caller.empty()) {
            if (!this->caller_units_tested_ || m != nullptr)
                this->label_refusal_ +=
                    fmt::format(", and meets the {}other {}tolerances", whose, tier);
            this->label_refusal_ += ": bound_relax_factor moved the bound and the row";
        } else {
            this->label_refusal_ += fmt::format(
                " (bound_relax_factor moved the bound and the row), and in the caller's units {}",
                caller);
        }
    } else if (!caller.empty()) {
        this->label_refusal_ = fmt::format("; the point meets the {}{}tolerances in the scaled "
                                           "problem, but in the caller's units {}",
                                           whose, tier, caller);
    }
}

double hven::detail::IpmSolverImpl::tested_feasibility(const IpmIterate &it) const {
    return hven::detail::nan_sticky_max(
        hven::detail::nan_sticky_max(it.econ_inf, it.icon_inf),
        hven::detail::nan_sticky_max(this->declared_bound_violation_of(it),
                                     this->declared_row_violation_of(it)));
}

const hven::detail::IpmSolverImpl::CallerUnitMeasures *
hven::detail::IpmSolverImpl::caller_measures_of(const IpmIterate &it) const {
    if (!this->caller_units_tested_ || it.iteration < 0 ||
        static_cast<std::size_t>(it.iteration) >= this->caller_measures_.size())
        return nullptr;
    const CallerUnitMeasures &m = this->caller_measures_[static_cast<std::size_t>(it.iteration)];
    // Bitwise: the fill that produced this row (a NaN row has no match, and its tests fail).
    const auto same = [](double a, double b) {
        return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
    };
    if (m.iteration != it.iteration || !same(m.econ_inf, it.econ_inf) ||
        !same(m.icon_inf, it.icon_inf))
        return nullptr;
    return &m;
}

bool hven::detail::IpmSolverImpl::caller_unit_tests_pass(const IpmIterate &it,
                                                         const CallerUnitBounds &bounds) const {
    if (!this->caller_units_tested_) [[likely]]
        return true;
    const CallerUnitMeasures *m = this->caller_measures_of(it);
    if (m == nullptr)
        return false;
    if (!m->tested)
        return true;
    // The stationarity and complementarity of the scaled problem are the caller's times the
    // objective factor (the rows' factors cancel in J' lambda and in s lambda; variables are not
    // scaled). Each comparison in the negation-safe form: a NaN reading fails it.
    const double scale = std::abs(this->solve_obj_scale_);
    const double dual = it.kkt_inf / scale;
    const double compl_inf = it.barr_inf / scale;
    return dual <= bounds.stationarity && m->eq_viol <= bounds.equality &&
           m->iq_viol <= bounds.inequality &&
           this->declared_bound_violation_of(it) <= bounds.inequality &&
           this->declared_row_violation_of(it) <= bounds.inequality &&
           compl_inf <= bounds.complementarity;
}

hven::detail::IpmSolverImpl::CallerUnitBounds
hven::detail::IpmSolverImpl::caller_convergence_bounds() {
    return {1.0, 1e-4, 1e-4, kCallerComplInfTol};
}

hven::detail::IpmSolverImpl::CallerUnitBounds
hven::detail::IpmSolverImpl::caller_acceptable_bounds() const {
    // The one place the acceptable tolerances are read: each is the larger of its own value and
    // its convergence counterpart, so the tier is never tighter than convergence in the scaled
    // measures (in the caller's units it can be tighter than caller_convergence_bounds()).
    const IpmTerminationOptions &t = opts_.termination;
    return {std::max(t.acceptable_stationarity_tol, opts_.common.optimality_tol),
            std::max(t.acceptable_equality_tol, opts_.common.feasibility_tol),
            std::max(t.acceptable_inequality_tol, opts_.common.feasibility_tol),
            std::max(t.acceptable_complementarity_tol, effective_complementarity_tol(opts_))};
}

bool hven::detail::IpmSolverImpl::iterate_acceptable(const IpmIterate &it) const {
    const CallerUnitBounds bounds = this->caller_acceptable_bounds();
    return interior_point_iterate_acceptable(it, bounds.stationarity, bounds.equality,
                                             bounds.inequality, bounds.complementarity) &&
           this->declared_bound_violation_of(it) < bounds.inequality &&
           this->declared_row_violation_of(it) < bounds.inequality &&
           this->caller_unit_tests_pass(it, bounds);
}

std::string hven::detail::IpmSolverImpl::acceptable_window_detail() const {
    return fmt::format("{} consecutive iterates inside the acceptable tolerances",
                       opts_.termination.acceptable_iterations);
}

void hven::detail::IpmSolverImpl::fill_iter_info(double bobj, IpmIterate &iter) const {
    iter.barr_obj = bobj;
    iter.p_pivots = this->kkt_sol_.ppivs();
    // R2: the projection above substitutes 0 for an ABSENT backend count, so
    // the trace needs to know which of the two a 0 is. Read from the
    // unprojected evidence the factor keeps; the projected int is untouched.
    iter.p_pivots_observed = this->kkt_sol_.inertia_evidence().perturbed_pivots.has_value();
}

void hven::detail::IpmSolverImpl::eval_nlp(AlgorithmMode algmode, double obj_scale,
                                           ConstEigenRef<VectorXd> XSL, double &val,
                                           EigenRef<VectorXd> GX, EigenRef<VectorXd> AGXS_FX,
                                           Eigen::SparseMatrix<double, Eigen::RowMajor> &KKTmat,
                                           double mu) {
    std::fill_n(KKTmat.valuePtr(), KKTmat.nonZeros(), 0.0);

    // Feasibility-restoration evaluation seam. Dead on the default path
    // (restoration_ is null unless a restoration mode is selected). While
    // restoration is active the true objective is uniformly replaced by a
    // solver-internal restoration objective: route through the objective-free
    // KKT (constraints + their Hessians, the objective-free shape), then
    // inject the restoration objective value, its gradient into the (now-zero)
    // objective-gradient block, and its diagonal Hessian via the solver
    // primal-diagonal slot the SOE/INIT modes already use. The auxiliary/barrier
    // terms are untouched, and obj_scale never multiplies the restoration
    // objective. The convergence check needs no mode code: it reads whatever
    // lands in prim_grad() downstream (the objective-free-mode precedent).
    if (this->restoration_ && this->restoration_->is_active()) {
        // Nested condensed l1 restoration. The elastic pair (n,p) and their bound
        // multipliers are eliminated analytically: their curvature lands on the
        // constraint-row pivot slots — NEGATED, because the (y,y) diagonal of the
        // condensed system is −pivot while the solver scatters the pivot slot as a
        // +coefficient onto that diagonal (finalize_data / fill_solver_coeffs) —
        // their proximal term substitutes the objective exactly as the proximal
        // switch does, and each constraint-row RHS carries the condensed residual
        // r̃ in place of the raw residual. μ is the live phase barrier parameter
        // (η(μ) is recomputed on every evaluation). Pivots and the primal diagonal
        // are set before eval_kkt_no (assemble_dispatch's fill_solver_coeffs
        // step scatters them) and reset to 0.0 when the block ends, a throw from
        // the provider included (ProgramCoefficientReset).
        if (this->restoration_->is_nested()) {
            const int ec = this->equal_cons_;
            const int ic = this->inequal_cons_;
            {
                const ProgramCoefficientReset reset{
                    .nlp = *this->nlp_, .primal_diags = true, .pivots = true};
                this->resto_pdiag_scratch_.resize(this->primal_vars_);
                this->restoration_->nested_primal_diagonal(mu, this->resto_pdiag_scratch_);
                this->add_bound_sigma(XSL.head(primal_vars_), this->resto_pdiag_scratch_);
                this->nlp_->set_primal_diags(this->resto_pdiag_scratch_);
                this->resto_epiv_scratch_ = -this->restoration_->e_pivots();
                this->resto_ipiv_scratch_ = -this->restoration_->i_pivots();
                this->nlp_->set_e_pivots(this->resto_epiv_scratch_);
                this->nlp_->set_i_pivots(this->resto_ipiv_scratch_);
                eval_kkt_no(0.0, XSL, val, GX, AGXS_FX, KKTmat);
            }
            val = this->restoration_->nested_objective(mu, XSL.head(primal_vars_));
            this->restoration_->add_nested_gradient(mu, XSL.head(primal_vars_),
                                                    GX.head(primal_vars_));
            // Replace the raw constraint residuals with the condensed r̃. Copy the
            // raw residual c out first: condensed_residuals reads c and writes r̃,
            // and the target segments alias the raw-c source in the RHS vector. The
            // inequality residual for the elastic row is the slack-completed g(x)+s
            // (the same residual the ordinary path forms via apply_reset_slacks,
            // which is suppressed for the nested phase so it cannot clobber r̃);
            // eval_kkt_no leaves only the raw g(x) in the RHS, so add the slacks
            // here. This is also the true original-problem inequality infeasibility
            // the exit ratchet/classification reads back from resto_ic_scratch_.
            this->resto_ec_scratch_ = AGXS_FX.segment(primal_vars_ + slack_vars_, ec);
            this->resto_ig_scratch_ = AGXS_FX.tail(ic);
            this->resto_ic_scratch_ = AGXS_FX.tail(ic) + XSL.segment(primal_vars_, slack_vars_);
            this->restoration_->condensed_residuals(
                mu, this->resto_ec_scratch_, this->resto_ic_scratch_,
                XSL.segment(primal_vars_ + slack_vars_, ec), XSL.tail(ic),
                AGXS_FX.segment(primal_vars_ + slack_vars_, ec), AGXS_FX.tail(ic));
            return;
        }

        // Proximal mode-switch: uniform proximal-objective substitution, no
        // constraint-row modification (the constraints are unchanged in this
        // mode). Byte-identical to the pre-nested seam.
        {
            const ProgramCoefficientReset reset{.nlp = *this->nlp_, .primal_diags = true};
            if (this->bounds_) {
                this->bound_sigma_scratch_ = this->restoration_->proximal_diagonal();
                this->add_bound_sigma(XSL.head(primal_vars_), this->bound_sigma_scratch_);
                this->nlp_->set_primal_diags(this->bound_sigma_scratch_);
            } else {
                this->nlp_->set_primal_diags(this->restoration_->proximal_diagonal());
            }
            eval_kkt_no(0.0, XSL, val, GX, AGXS_FX, KKTmat);
        }
        val = this->restoration_->proximal_objective(XSL.head(primal_vars_));
        this->restoration_->add_proximal_gradient(XSL.head(primal_vars_), GX.head(primal_vars_));
        return;
    }

    // Condensed variable-bound curvature. Eliminating the bound-multiplier rows
    // leaves Sigma on the Hessian (1,1) diagonal, which is exactly the
    // primal-diagonal slot the modes below already write -- so it composes with
    // whatever base each mode wants (0 for the optimality modes, 1 for SOE, the
    // restoration bases above) instead of needing rows of its own, and the KKT
    // dimension does not grow. The inertia ladder's own perturb_kkt_p_diags
    // accumulates on top of it afterwards, unchanged.
    //
    // The OPT arm guards on bounds_ rather than routing through the shared
    // helper: its base is 0.0, which is what the slots already hold, so without
    // bounds they must issue no diagonal write at all.
    //
    // AlgorithmMode::kInit is deliberately absent. It is not an iteration -- it
    // is init_impl's one-shot multiplier initializer, which sets the primal
    // diagonal to 1.0 itself and solves a least-squares system for the equality
    // multipliers; folding bound curvature into that system would change the
    // multipliers a solve starts from, which is not what condensing the bound
    // rows out of the ITERATION's KKT system is about.
    switch (algmode) {
    case AlgorithmMode::kOpt: {
        const ProgramCoefficientReset reset{.nlp = *this->nlp_,
                                            .primal_diags = this->bounds_ != nullptr};
        if (this->bounds_)
            this->install_primal_diags_with_sigma(XSL.head(primal_vars_), 0.0);
        eval_kkt(obj_scale, XSL, val, GX, AGXS_FX, KKTmat);
        break;
    }
    case AlgorithmMode::kInit:
        eval_aug(obj_scale, XSL, val, GX, AGXS_FX, KKTmat);
        break;
    case AlgorithmMode::kSoe: {
        {
            const ProgramCoefficientReset reset{.nlp = *this->nlp_, .primal_diags = true};
            this->install_primal_diags_with_sigma(XSL.head(primal_vars_), 1.0);
            eval_soe(0.0, XSL, val, GX, AGXS_FX, KKTmat);
        }
        GX.head(primal_vars_).setZero();
        AGXS_FX.head(primal_vars_).setZero();
        break;
    }
    default:
        throw std::invalid_argument("Unknown AlgorithmMode");
    }
}

// Feasibility-restoration exit measures. Dead on the default path (only
// called from restoration-active branches, all guarded on
// `restoration_ && restoration_->is_active()`). The current iterate's
// prim_obj_/cur.objective is φ_prox (the proximal objective substituted by the
// eval seam in eval_nlp above) while restoration is active — it must never be
// handed to notify_switch_to_optimality or reported as obj_val_, since both
// consumers expect true-objective scale. The caller measures the true objective
// at the live primals (measure_phase_objective) and hands it in.
hven::detail::ProgressMeasures hven::detail::IpmSolverImpl::build_restoration_exit_measures(
    double true_objective, double infeasibility, double barr_obj) {
    ProgressMeasures measures;
    measures.infeasibility = infeasibility;
    measures.objective = true_objective;
    measures.auxiliary = barr_obj;
    return measures;
}

// Shared feasibility-restoration entry orchestration for the
// kSwitchToFeasibility case. Dead on the default path (only reached with
// restoration_ non-null). Factors the entry sub-steps once so the proximal and
// nested families do not duplicate the notify/recovery-reset scaffolding.
void hven::detail::IpmSolverImpl::enter_feasibility_restoration(Eigen::VectorXd &XSL,
                                                                const Eigen::VectorXd &RHS,
                                                                double prim_obj, double barr_obj,
                                                                double &mu) {
    KktVector v_xsl = kkt_view(XSL);
    // RHS is read five times below and written never, so it is viewed through
    // the READ-ONLY twin. XSL keeps the mutable view: the entry
    // multiplier init writes its two multiplier blocks.
    ConstKktVector v_rhs = kkt_view(RHS);

    // The entry measures are the TRUE-objective (θ, f) at the current iterate —
    // this point was evaluated in optimality mode; restoration begins next
    // iteration. θ is the L1 norm of the current KKT constraint block, matching
    // what FeasibilitySwitchRecovery's entry_permitted guard consulted.
    ProgressMeasures entry;
    entry.infeasibility = this->constraint_violation_l1(v_rhs);
    entry.objective = prim_obj;
    entry.auxiliary = barr_obj;

    this->emit_message([&] {
        MessageTraceEvent msg;
        msg.kind = MessageKind::kRestorationEntered;
        msg.phase = this->trace_phase_;
        msg.iteration = this->trace_iter_;
        msg.a = entry.infeasibility;
        msg.severity = default_message_severity(msg.kind);
        return msg;
    });

    if (this->restoration_->is_nested()) {
        // Nested l1 restoration: full elastic initialization from the current
        // residual vectors (equality h(x); inequality g(x)+s), then the verified
        // entry init (Ipopt RestoIterateInitializer::SetInitialIterates). Only
        // enter_nested is called — NOT also enter_restoration — since each
        // increments the per-phase entry counter and the nested path owns its
        // own snapshot.
        this->restoration_->enter_nested(entry, v_xsl.primals(), v_rhs.eq_cons(), v_rhs.iq_cons(),
                                         mu);

        // Stash the outer barrier parameter (restored by the multiplier re-entry
        // on exit), then set μ to the restoration barrier parameter and reset the
        // governor so the phase gets a fresh in-phase barrier schedule. Seed the
        // κ_resto ratchet with the entry-point original-problem infeasibility and
        // arm the first-iteration guard.
        this->stashed_mu_ = mu;
        mu = this->restoration_->entry_mu();
        this->governor_->reset();
        this->resto_first_iter_ = true;
        this->resto_tol_factor_ = 1.0;
        this->resto_history_mu_valid_ = false;
        // Re-arm the one-shot second-level re-center budget for this episode.
        this->resto_recentered_ = false;
        // Seed the raw-residual copies the exit tests and the max-iterations
        // teardown read. The eval seam refreshes them every active iteration,
        // but if the outer loop exhausts its iteration budget on the very
        // iteration that entered the phase, no nested evaluation runs — without
        // this seed the teardown would read empty (first phase) or stale
        // (later phases) buffers.
        this->resto_ec_scratch_ = v_rhs.eq_cons();
        this->resto_ic_scratch_ = v_rhs.iq_cons();
        this->resto_ig_scratch_ = this->row_values(v_rhs, v_xsl);
        double theta_orig = 0.0;
        if (this->equal_cons_ > 0)
            theta_orig = std::max(theta_orig, v_rhs.eq_cons().template lpNorm<Eigen::Infinity>());
        if (this->inequal_cons_ > 0)
            theta_orig = std::max(theta_orig, v_rhs.iq_cons().template lpNorm<Eigen::Infinity>());
        this->resto_theta_orig_prev_ = theta_orig;

        // The entry iterate the return's multiplier step starts from, before the init below.
        this->resto_entry_slacks_ = v_xsl.slacks();
        this->resto_entry_iq_mults_ = v_xsl.iq_lmults();
        this->resto_entry_primals_ = v_xsl.primals();
        if (this->bounds_) {
            this->resto_entry_z_lower_ = this->bound_duals_.z_lower_;
            this->resto_entry_z_upper_ = this->bound_duals_.z_upper_;
        }

        // Verified entry multiplier init. In this engine's slack-complementarity
        // formulation the inequality multipliers ARE the slack/bound multipliers
        // (s·λ = μ, strictly positive), so they take Ipopt's min(ρ, current)
        // clamp on the bound multipliers (keeps them positive); the free-sign
        // equality constraint multipliers are the y that Ipopt starts at zero
        // (least_square_mults at the shipped default reset threshold 0).
        if (this->equal_cons_ > 0)
            v_xsl.eq_lmults().setZero();
        if (this->inequal_cons_ > 0)
            v_xsl.iq_lmults() = v_xsl.iq_lmults().cwiseMin(kRestoPenaltyParameter);
        // The variable-bound multipliers take the same clamp: W&B 2006 Sec. 3.3.1 starts the
        // phase at z̄_0 = min{ρ, z_k} (Ipopt RestoIterateInitializer: z_L, z_U, v_L, v_U alike).
        if (this->bounds_) {
            this->bound_duals_.z_lower_ =
                this->bound_duals_.z_lower_.cwiseMin(kRestoPenaltyParameter);
            this->bound_duals_.z_upper_ =
                this->bound_duals_.z_upper_.cwiseMin(kRestoPenaltyParameter);
        }
    } else {
        // Proximal mode-switch: snapshot the center, freeze ζ from the live μ.
        this->restoration_->enter_restoration(entry, v_xsl.primals(), mu);
    }

    this->acceptance_->notify_switch_to_feasibility(entry);
    // A nested phase keeps its own inertia-correction memory, as Ipopt's restoration algorithm
    // has its own PDPerturbationHandler, initialized at each call: delta_w^last and the degeneracy
    // latch start fresh in the phase, and the original problem's come back on the return
    // (leave_restoration).
    if (this->restoration_->is_nested()) {
        this->resto_stashed_ic_delta_last_ = this->ic_delta_last_;
        this->resto_stashed_dc_latched_ = this->dc_latched_;
        this->ic_delta_last_ = 0.0;
        this->dc_latched_ = false;
    }
    // Reset the recovery chain across the mode switch (see the entry rationale at
    // the kSwitchToFeasibility case). Once per transition.
    this->recovery_->reset();
}

// Restoration-entry dispatch: one owner of the note_dispatch / entry /
// reset_window ordering. See the declaration in ipm_solver.h.
void hven::detail::IpmSolverImpl::dispatch_restoration_entry(
    Eigen::VectorXd &XSL, const Eigen::VectorXd &RHS, double prim_obj, double barr_obj, double &mu,
    double theta, FeasibilityStallDetector &feas_stall, const IpmIterate &entry_row,
    bool newton_form_installed) {
    // THE RESTORATION-ENTRY STASH, taken here -- the one function
    // every entry door goes through -- and BEFORE enter_feasibility_restoration
    // writes anything (its nested arm zeroes the equality multipliers and clamps
    // the slack ones). Armed when a stop can arrive inside restoration: a token
    // that can fire, or a callback (restoration rows reach it under either scope;
    // a stop on them returns this point too). Otherwise nothing below runs.
    // Observation only; it writes no solver state but the stash.
    if (this->stop_token_.stop_possible() || this->iteration_callback_) {
        RestorationStash &stash = this->resto_stash_;
        stash.xsl = XSL;
        stash.rhs = RHS;
        if (newton_form_installed && this->bounds_) {
            // Every post-factorization door sees the primal block with the
            // mu-form bound terms installed ([NEWTON FORM IN]); the stash holds
            // the form an iteration top builds, so the declared stationarity read
            // from it is the iterate's own.
            KktVector v_stash_rhs = kkt_view(stash.rhs);
            v_stash_rhs.prim_grad() = this->bound_grad_scratch_;
        }
        stash.bound_duals = this->bound_duals_;
        stash.slack_relaxation = this->slack_relaxation_;
        stash.prov = this->cur_eval_prov_;
        stash.row = entry_row;
        stash.mu = mu;
        stash.valid = true;
    }
    // A stage resumed after an episode restarts its stall window, and this entry
    // becomes the handback the stall exit measures net progress against.
    feas_stall.note_dispatch(theta);
    this->enter_feasibility_restoration(XSL, RHS, prim_obj, barr_obj, mu);
    feas_stall.reset_window();
}

const char *hven::detail::IpmSolverImpl::teardown_exit_s() const noexcept {
    switch (this->last_stop_reason_) {
    case IpmPhaseStop::kCallbackStop:
    case IpmPhaseStop::kStopRequested:
        return "interrupted";
    case IpmPhaseStop::kNonFiniteStart:
    case IpmPhaseStop::kNonFiniteIterate:
    case IpmPhaseStop::kEvaluationFailure:
        return "non_finite";
    default:
        return "failed";
    }
}

// Restoration-exit protocol. See the declaration in ipm_solver.h for why this order
// is load-bearing.
void hven::detail::IpmSolverImpl::leave_restoration(const ProgressMeasures &measures,
                                                    bool restore_stashed_mu, double &mu,
                                                    const char *exit_s) {
    if (exit_s != nullptr) {
        this->emit_message([&] {
            MessageTraceEvent msg;
            msg.kind = MessageKind::kRestorationExited;
            msg.phase = this->trace_phase_;
            msg.iteration = this->trace_iter_;
            msg.a = measures.infeasibility;
            msg.b = kRestoFailureFeasibilityFactor * opts_.common.feasibility_tol;
            msg.s = exit_s;
            msg.severity = std::string_view(exit_s) == "resumed" ? MessageSeverity::kNotice
                                                                 : MessageSeverity::kWarning;
            return msg;
        });
    }
    if (restore_stashed_mu) {
        mu = this->stashed_mu_;
        this->governor_->reset();
    }
    // The original problem's inertia-correction memory, kept at the nested entry.
    if (this->restoration_->is_nested()) {
        this->ic_delta_last_ = this->resto_stashed_ic_delta_last_;
        this->dc_latched_ = this->resto_stashed_dc_latched_;
    }
    // A tightened phase tolerance belongs to the phase (exact no-op when it was not tightened);
    // so does the phase acceptance history's mu (it must never reach the original problem's).
    this->resto_tol_factor_ = 1.0;
    this->resto_history_mu_valid_ = false;
    this->restoration_->exit_restoration();
    this->acceptance_->notify_switch_to_optimality(measures);
    this->recovery_->reset();
}

// The nested phase's multiplier re-entry sequence (Ipopt
// MinC_1NrmRestorationPhase::PerformRestoration, strict order). Dead on the
// default path. Shared byte-for-byte by the κ_resto ratchet exit and the
// near-feasible stall exit.
void hven::detail::IpmSolverImpl::exit_feasibility_restoration_nested(
    Eigen::VectorXd &XSL, const ProgressMeasures &exit_measures, double &mu) {
    KktVector v_xsl = kkt_view(XSL);

    // (1) The phase's final x/s are already in XSL: the trial point. (2) The bound-multiplier
    // step of a primal-dual Newton step from the ENTRY iterate to it, under the STASHED outer μ
    // (W&B 2006 Sec. 3.3.1: "we pretend that the entire progress during the restoration phase
    // was one single step", z_{k+1} from (12), (14c), (15b); Ipopt
    // MinC_1NrmRestorationPhase::ComputeBoundMultiplierStep on the original problem's current
    // iterate, frozen at the entry) for EVERY family the solver carries -- the inequality slacks
    // and both sides of the variable bounds:
    //   Δz = [μ_outer + z_entry (d_entry − d_trial)] / d_entry − z_entry,
    // z_entry the entry iterate's multiplier (not the phase's, nor the clamped phase start) and
    // d the distance to the bound at the entry and at the trial point.
    //
    // ONE shared dual fraction-to-boundary damping across all families, against the entry
    // multipliers (Ipopt takes a single alpha_dual over all four of its), so the family whose cap
    // binds shortens the step for every family — τ the outer problem's. (3) If the largest
    // updated multiplier ACROSS ALL FAMILIES exceeds kBoundMultResetThreshold, reset them all to
    // 1 (Ipopt resets every family, not just the one that tripped it). The reset value survives
    // the next commit's κ_Σ clip untouched — that bracket is ten orders wide on each side — so it
    // is faithful and inert rather than immediately undone.
    //
    // Every family's step is formed BEFORE any is applied: the shared fraction is a minimum over
    // all of them.
    // The outer problem's tau at the restored mu (WB06 (8) under the experimental
    // `ipm.monotone_barrier`; otherwise the constant).
    const double tau = this->fraction_to_boundary(this->stashed_mu_);
    const double mu_outer = this->stashed_mu_;
    const BoundSet *bounds = this->bounds_;
    const int nl = bounds ? static_cast<int>(bounds->lower_idx_.size()) : 0;
    const int nu = bounds ? static_cast<int>(bounds->upper_idx_.size()) : 0;
    double alpha_dual = 1.0;
    const auto entry_step = [mu_outer](double z_e, double d_e, double d_t) {
        return (mu_outer + z_e * (d_e - d_t)) / d_e - z_e;
    };

    if (this->inequal_cons_ > 0) {
        auto s = v_xsl.slacks();
        this->resto_dz_scratch_.resize(this->inequal_cons_);
        for (int i = 0; i < this->inequal_cons_; i++)
            this->resto_dz_scratch_[i] =
                entry_step(this->resto_entry_iq_mults_[i], this->resto_entry_slacks_[i], s[i]);
        alpha_dual = std::min(alpha_dual, detail::max_step_to_boundary(this->resto_entry_iq_mults_,
                                                                       this->resto_dz_scratch_, tau,
                                                                       this->inequal_cons_));
    }
    if (nl > 0) {
        auto x = v_xsl.primals();
        this->resto_bound_dz_lower_scratch_.resize(nl);
        for (int k = 0; k < nl; k++) {
            const int i = bounds->lower_idx_[k];
            const double l = bounds->lower_val_[k];
            this->resto_bound_dz_lower_scratch_[k] = entry_step(
                this->resto_entry_z_lower_[k], this->resto_entry_primals_[i] - l, x[i] - l);
        }
        alpha_dual = std::min(
            alpha_dual, detail::max_step_to_boundary(this->resto_entry_z_lower_,
                                                     this->resto_bound_dz_lower_scratch_, tau, nl));
    }
    if (nu > 0) {
        auto x = v_xsl.primals();
        this->resto_bound_dz_upper_scratch_.resize(nu);
        for (int k = 0; k < nu; k++) {
            const int i = bounds->upper_idx_[k];
            const double u = bounds->upper_val_[k];
            this->resto_bound_dz_upper_scratch_[k] = entry_step(
                this->resto_entry_z_upper_[k], u - this->resto_entry_primals_[i], u - x[i]);
        }
        alpha_dual = std::min(
            alpha_dual, detail::max_step_to_boundary(this->resto_entry_z_upper_,
                                                     this->resto_bound_dz_upper_scratch_, tau, nu));
    }

    double bound_mult_max = 0.0;
    if (this->inequal_cons_ > 0) {
        auto z = v_xsl.iq_lmults();
        z = this->resto_entry_iq_mults_ + alpha_dual * this->resto_dz_scratch_;
        bound_mult_max = std::max(bound_mult_max, z.cwiseAbs().maxCoeff());
    }
    if (nl > 0) {
        this->bound_duals_.z_lower_ =
            this->resto_entry_z_lower_ + alpha_dual * this->resto_bound_dz_lower_scratch_;
        bound_mult_max =
            std::max(bound_mult_max, this->bound_duals_.z_lower_.cwiseAbs().maxCoeff());
    }
    if (nu > 0) {
        this->bound_duals_.z_upper_ =
            this->resto_entry_z_upper_ + alpha_dual * this->resto_bound_dz_upper_scratch_;
        bound_mult_max =
            std::max(bound_mult_max, this->bound_duals_.z_upper_.cwiseAbs().maxCoeff());
    }
    if (bound_mult_max > kBoundMultResetThreshold) {
        if (this->inequal_cons_ > 0)
            v_xsl.iq_lmults().setConstant(1.0);
        if (nl > 0)
            this->bound_duals_.z_lower_.setConstant(1.0);
        if (nu > 0)
            this->bound_duals_.z_upper_.setConstant(1.0);
    }

    // (4) Equality constraint multipliers ← 0 (Ipopt least_square_mults at the
    // shipped-default reset threshold 0 sets y_c/y_d to zero; verified against
    // IpDefaultIterateInitializer).
    if (this->equal_cons_ > 0)
        v_xsl.eq_lmults().setZero();

    // (5) The shared exit protocol, with the stashed outer μ restored: exit
    // restoration and notify the acceptance strategy of the switch back to
    // optimality with the original problem's measures at the returned point (l1 θ,
    // the true objective and the barrier at the outer μ: the loop's prim_obj is φ_l1
    // and its barr_obj the phase's -- never valid for the optimality filter/funnel),
    // taken by the caller before the multipliers moved (nested_original_measures reads
    // only x, s and the raw residuals), then reset the recovery chain. BestXSL tracking
    // resumes implicitly once is_active() flips false.
    this->restoration_->note_returned();
    this->leave_restoration(exit_measures, true, mu, "resumed");
}

// The κ_resto test: the original-problem infeasibility must fall to at most
// max(kKappaResto · the entry iterate's, econ_tol_) (Ipopt
// RestoConvCheck::CheckConvergence's orig_inf_pr_max, single-tolerance floor: its
// orig_curr_inf_pr is the ORIGINAL problem's current iterate, which stays at the
// entry point for the whole phase -- only the trial is set from the phase iterate).
bool hven::detail::IpmSolverImpl::resto_ratchet_passes(double theta_orig) const {
    return theta_orig <=
           std::max(kKappaResto * this->resto_theta_orig_prev_, opts_.common.feasibility_tol);
}

// ‖c‖₁ over a KKT vector's constraint block. See the declaration in ipm_solver.h.
double hven::detail::IpmSolverImpl::constraint_violation_l1(const ConstKktVector &v) const {
    return v.all_cons().template lpNorm<1>();
}

// Original-problem infeasibility (∞-norm) from the nested restoration eval
// seam's saved raw residuals. Two separate reductions, deliberately not fused;
// see the declaration in ipm_solver.h.
bool hven::detail::IpmSolverImpl::has_barrier_terms() const {
    return this->inequal_cons_ > 0 || this->bounds_ != nullptr ||
           (this->restoration_ && this->restoration_->is_active() &&
            this->restoration_->is_nested());
}

double hven::detail::IpmSolverImpl::original_infeasibility_inf() const {
    double theta_orig = 0.0;
    if (this->equal_cons_ > 0)
        theta_orig =
            std::max(theta_orig, this->resto_ec_scratch_.template lpNorm<Eigen::Infinity>());
    if (this->inequal_cons_ > 0)
        theta_orig =
            std::max(theta_orig, this->resto_ic_scratch_.template lpNorm<Eigen::Infinity>());
    return theta_orig;
}

double
hven::detail::IpmSolverImpl::declared_violation_in_restoration(const ConstKktVector &v_xsl,
                                                               const ConstKktVector &v_rhs) const {
    // A nested phase condenses the elastics into the right-hand side's rows; the seam keeps the
    // original values.
    const bool nested = this->restoration_->is_nested();
    Eigen::VectorXd ce;
    Eigen::VectorXd ci;
    if (this->equal_cons_ > 0)
        ce = (nested ? this->resto_ec_scratch_ : Eigen::VectorXd(v_rhs.eq_cons()))
                 .head(this->nlp_->user_equal_cons_)
                 .eval();
    if (this->inequal_cons_ > 0)
        ci = this->resto_ig_scratch_;
    this->unscale_row_blocks(nullptr, nullptr, &ce, &ci);
    double worst = this->declared_bound_violation(v_xsl.primals());
    for (Index i = 0; i < ce.size(); ++i)
        worst = hven::detail::nan_sticky_max(worst, std::abs(ce[i]));
    for (Index i = 0; i < ci.size(); ++i)
        worst = hven::detail::nan_sticky_max(worst, ci[i]);
    return worst;
}

bool hven::detail::IpmSolverImpl::confirms_local_infeasibility(const ConstKktVector &v_xsl,
                                                               const ConstKktVector &v_rhs,
                                                               const SpMatRM &kkt) const {
    const bool nested = this->restoration_->is_nested();
    const Index me = this->equal_cons_;
    const Index mi = this->inequal_cons_;
    Vec rows(me + mi);
    if (me > 0)
        rows.head(me) = nested ? this->resto_ec_scratch_ : Eigen::VectorXd(v_rhs.eq_cons());
    if (mi > 0)
        rows.tail(mi) = this->resto_ig_scratch_;
    // The phase's multipliers, per unit of the violation's weight. The proximal phase has none for
    // the sum of the violations: the signs of the violated rows.
    Vec y(me + mi);
    if (nested) {
        y.head(me) = v_xsl.eq_lmults() / kRestoPenaltyParameter;
        y.tail(mi) = v_xsl.iq_lmults() / kRestoPenaltyParameter;
    } else {
        y = violated_row_signs(rows, me);
    }
    const Vec x = v_xsl.primals();
    Vec below = Vec::Constant(x.size(), std::numeric_limits<double>::infinity());
    Vec above = below;
    if (this->bounds_ != nullptr) {
        const auto &lower = this->bounds_->lower_idx_;
        const auto &upper = this->bounds_->upper_idx_;
        for (Index k = 0; k < static_cast<Index>(lower.size()); ++k)
            below[lower[k]] = bound_room(this->bounds_->lower_val_[k], x[lower[k]]);
        for (Index k = 0; k < static_cast<Index>(upper.size()); ++k)
            above[upper[k]] = bound_room(x[upper[k]], this->bounds_->upper_val_[k]);
    }
    return violation_cannot_be_reduced({.kkt = kkt,
                                        .first_row = this->primal_vars_ + this->slack_vars_,
                                        .equalities = me,
                                        .rows = rows,
                                        .x = x,
                                        .below = below,
                                        .above = above,
                                        .reference = this->violation_reference_},
                                       y);
}

// The trial evaluator's residual completion (modern_eval_trial_point; the classic evaluators
// share it through apply_reset_slacks), at the current point, without writing XSL. See the
// declaration in ipm_solver_impl.h.
void hven::detail::IpmSolverImpl::nested_completed_residuals(ConstEigenRef<Eigen::VectorXd> XSL,
                                                             bool phase_row) {
    const int ec = this->equal_cons_;
    const int ic = this->inequal_cons_;
    const double nsr = opts_.advanced.negative_slack_reset;
    this->resto_completed_cons_scratch_.resize(ec + ic);
    this->resto_completed_cons_scratch_.head(ec) = this->resto_ec_scratch_;
    this->resto_completed_slacks_scratch_ = XSL.segment(this->primal_vars_, this->slack_vars_);
    // The experimental `ipm.slack_reset_rule` 1 or 2: the original problem's rows complete by the
    // rule the outer iteration top applies on return; the phase's own rows (phase_row) are the
    // committed g + s, which the phase top has already completed against g + n - p.
    if (const SlackResetRule rule = this->slack_reset_rule(); rule != SlackResetRule::kReset)
        [[unlikely]] {
        this->resto_completed_cons_scratch_.tail(ic) = this->resto_ig_scratch_;
        detail::complete_slack_residuals(
            this->resto_completed_slacks_scratch_, this->resto_completed_cons_scratch_.tail(ic), ic,
            nsr, phase_row ? SlackResetRule::kNone : rule, nullptr, this->slack_relaxation());
        return;
    }
    for (int i = 0; i < ic; i++) {
        const double g = this->resto_ig_scratch_[i];
        double &s = this->resto_completed_slacks_scratch_[i];
        if (g < 0.0) {
            this->resto_completed_cons_scratch_[ec + i] = 0.0;
            s = std::max(std::abs(g), nsr);
        } else {
            this->resto_completed_cons_scratch_[ec + i] = g + std::max(s, nsr);
        }
    }
}

// The experimental grow-only slack rule inside a nested phase, at the iteration top: each slack
// with s < -(g + n - p) takes that value in XSL (the reset the trials apply, so the committed
// point is the tested one), and the slack-completed g + s and the condensed r~ are formed again.
void hven::detail::IpmSolverImpl::nested_grow_slacks(Eigen::VectorXd &XSL, Eigen::VectorXd &RHS,
                                                     double mu) {
    const int pv = this->primal_vars_;
    const int sv = this->slack_vars_;
    const int ec = this->equal_cons_;
    const int ic = this->inequal_cons_;
    this->resto_grow_shift_scratch_.resize(ec + ic);
    this->restoration_->trial_residual_shift(0.0, this->resto_grow_shift_scratch_.head(ec),
                                             this->resto_grow_shift_scratch_.tail(ic));
    this->resto_ic_scratch_ = this->resto_ig_scratch_;
    detail::complete_slack_residuals(XSL.segment(pv, sv), this->resto_ic_scratch_, ic,
                                     opts_.advanced.negative_slack_reset, SlackResetRule::kGrowOnly,
                                     this->resto_grow_shift_scratch_.data() + ec);
    this->restoration_->condensed_residuals(mu, this->resto_ec_scratch_, this->resto_ic_scratch_,
                                            XSL.segment(pv + sv, ec), XSL.tail(ic),
                                            RHS.segment(pv + sv, ec), RHS.tail(ic));
}

hven::detail::ProgressMeasures
hven::detail::IpmSolverImpl::nested_original_measures(double true_objective,
                                                      ConstEigenRef<Eigen::VectorXd> XSL) {
    this->nested_completed_residuals(XSL);
    ProgressMeasures m;
    m.infeasibility = this->resto_completed_cons_scratch_.template lpNorm<1>();
    m.objective = true_objective;
    m.auxiliary = detail::barrier_objective(this->resto_completed_slacks_scratch_,
                                            this->stashed_mu_, this->inequal_cons_);
    if (this->bounds_)
        m.auxiliary += detail::bound_barrier_objective(XSL.head(this->primal_vars_), *this->bounds_,
                                                       this->stashed_mu_);
    return m;
}

// Second-level elastic re-centering fallback (nested l1 phase, disclosure (f) in
// l1_restoration.h). Dead on the default path. One-shot per consecutive-failure
// run: the resto_recentered_ flag blocks a re-center loop (a re-center takes a
// zero primal/dual step, so an unbounded retry could stall). Reads the raw
// residuals the eval seam saved this iteration (resto_ec_/ic_scratch_) and
// re-solves the elastic pairs in closed form at the current phase μ.
bool hven::detail::IpmSolverImpl::try_recenter_elastics(double mu) {
    if (this->resto_recentered_)
        return false; // budget already consumed this failure run — fall through.
    this->restoration_->recenter_elastics(mu, this->resto_ec_scratch_, this->resto_ic_scratch_);
    this->resto_recentered_ = true;
    return true;
}

// Primal-dual system error at μ: the ∞-norm of the phase's residual. See the
// declaration in ipm_solver.h for the Ipopt mapping. Dead on the default path.
double hven::detail::IpmSolverImpl::primal_dual_error(KktVector &xsl, KktVector &rhs,
                                                      ConstEigenRef<Eigen::VectorXd> prim_base,
                                                      double mu, bool solve_equations,
                                                      const BoundDualState *z) const {
    double err = 0.0;
    if (!solve_equations && this->primal_vars_ > 0)
        err = this->dual_infeasibility_inf(prim_base);
    if (this->equal_cons_ > 0)
        err = detail::nan_sticky_max(err, detail::nan_sticky_inf_norm(rhs.eq_cons()));
    if (this->inequal_cons_ > 0) {
        err = detail::nan_sticky_max(err, detail::nan_sticky_inf_norm(rhs.iq_cons()));
        // Complementarity deviation max|s_i·z_i − μ| (Ipopt's primal_dual_system_
        // error uses the shifted complementarity residual, not the raw product).
        const double comp = detail::nan_sticky_inf_norm(
            (xsl.slacks().cwiseProduct(xsl.iq_lmults()).array() - mu).matrix());
        err = detail::nan_sticky_max(err, comp);
    }
    if (solve_equations && this->bounds_ && z != nullptr) {
        double avgcomp = 0.0, mincomp = 0.0, maxcomp = 0.0;
        detail::augment_bound_complementarity(xsl.primals(), *this->bounds_, *z, 0, avgcomp,
                                              mincomp, maxcomp);
        err = detail::nan_sticky_max(err, std::max(maxcomp - mu, mu - mincomp));
    }
    return err;
}

// WB06 Sec. 3.3.2 R-3's ||F_mu||_1. See the declaration in ipm_solver_impl.h. NaN-sticky through
// the sums (a NaN sum fails the caller's reduction test).
double hven::detail::IpmSolverImpl::primal_dual_error_l1(KktVector &xsl, KktVector &rhs,
                                                         ConstEigenRef<Eigen::VectorXd> prim_base,
                                                         const BoundDualState *z, double mu,
                                                         bool solve_equations) const {
    double err = 0.0;
    if (!solve_equations && this->primal_vars_ > 0) {
        this->bound_resid_scratch_ = prim_base;
        if (this->bounds_ && z != nullptr)
            detail::accumulate_bound_dual_terms(*this->bounds_, *z, this->bound_resid_scratch_);
        err += this->bound_resid_scratch_.template lpNorm<1>();
    }
    if (this->equal_cons_ > 0)
        err += rhs.eq_cons().template lpNorm<1>();
    if (this->inequal_cons_ > 0) {
        err += rhs.iq_cons().template lpNorm<1>();
        err += (xsl.slacks().cwiseProduct(xsl.iq_lmults()).array() - mu).abs().sum();
    }
    if (this->bounds_ && z != nullptr) {
        const BoundSet &b = *this->bounds_;
        const auto x = xsl.primals();
        for (Eigen::Index k = 0; k < static_cast<Eigen::Index>(b.lower_idx_.size()); k++)
            err += std::abs((x[b.lower_idx_[k]] - b.lower_val_[k]) * z->z_lower_[k] - mu);
        for (Eigen::Index k = 0; k < static_cast<Eigen::Index>(b.upper_idx_.size()); k++)
            err += std::abs((b.upper_val_[k] - x[b.upper_idx_[k]]) * z->z_upper_[k] - mu);
    }
    return err;
}

// Nested soft feasibility pre-stage trial. See the declaration in ipm_solver.h. Dead
// on the default path (only reached with a nested restoration strategy, via the
// kSoftFeasibilityStep recovery action; restoration is NOT yet active here).
bool hven::detail::IpmSolverImpl::try_soft_feasibility_step(
    AlgorithmMode algmode, double obj_scale, double mu, Eigen::VectorXd &XSL, Eigen::VectorXd &DXSL,
    Eigen::VectorXd &XSL2, Eigen::VectorXd &RHS, Eigen::VectorXd &RHS2, Eigen::VectorXd &GX,
    double &alphap, double &alphad) {
    KktVector v_xsl = kkt_view(XSL);
    KktVector v_rhs = kkt_view(RHS);
    // Under the experimental `ipm.line_search_alpha_min`, WB06 Sec. 3.3.2 R-2: ONE step length
    // beta = min(alphap, alphad) for the primal and the dual variables, applied to every block of
    // DXSL once whatever the step rule scaled it with (apply_soft_step_length). The commit reads
    // alphap, alphad (the bound multipliers), both set to beta.
    const bool paper = this->experimental_.line_search_alpha_min;
    const bool solve_equations = algmode == AlgorithmMode::kSoe;
    if (paper) [[unlikely]] {
        KktVector v_dxsl = kkt_view(DXSL);
        const double beta = detail::apply_soft_step_length(
            v_dxsl, this->opts_.advanced.step_length_rule, alphap, alphad);
        alphap = beta;
        alphad = beta;
    }
    // The live RHS already carries the current constraint residuals and, in an optimality
    // phase, the stationarity block, so no re-evaluation is needed.
    //
    // Its primal block is staged in the mu-form, though -- this call sits inside
    // alg_impl's Newton bracket -- so the BASE block comes from the snapshot the
    // bracket took. Measuring the current point mu-form while the trial below is
    // measured base-form would put extra -mu/(x-l) + mu/(u-x) mass on one side
    // of the reduction test only, biasing it toward accepting the soft step and
    // away from escalating to restoration. Off the bound path the staging is a
    // no-op and the two expressions name the same numbers.
    ConstEigenRef<Eigen::VectorXd> curr_base =
        this->bounds_ ? ConstEigenRef<Eigen::VectorXd>(this->bound_grad_scratch_)
                      : ConstEigenRef<Eigen::VectorXd>(v_rhs.prim_grad());
    // Both errors, the current point's and the trial's, are taken at the one @p mu the caller
    // chose (alg_impl's soft_mu); off the nested path nothing else here reads a barrier parameter.
    const double curr_pd =
        paper ? this->primal_dual_error_l1(v_xsl, v_rhs, curr_base, &this->bound_duals_, mu,
                                           solve_equations)
              : this->primal_dual_error(v_xsl, v_rhs, curr_base, mu, solve_equations,
                                        &this->bound_duals_);
    // Already at the KKT point for this μ: trivially reduced, the trial unevaluated. Under the
    // experimental `ipm.line_search_alpha_min` the trial is evaluated and tested like any other
    // (R-3 then asks for an exactly zero trial error): a never-evaluated point is never committed.
    // UNREACHABLE through a solve off the key: there the pre-stage runs only where the
    // restoration entry is permitted (FeasibilitySwitchRecovery), which needs the constraint
    // violation above kNearFeasibleGuardFactor * feasibility_tol >= 0 (RestorationStrategy::
    // near_feasible), and curr_pd includes the infinity norm of those same constraint residuals,
    // so it is positive here. Kept as the v0.2.0 text. Under the key the pre-stage precedes the
    // entry test and may meet curr_pd = 0; the trial is then evaluated and tested.
    if (curr_pd == 0.0 && !this->experimental_.line_search_alpha_min)
        return true;

    // Full fraction-to-boundary trial step: DXSL already carries compute_step's
    // fraction-to-boundary scaling, so the full step is the whole of DXSL. The
    // step keeps the slacks and bound multipliers strictly positive, so the
    // trial complementarity term is well defined.
    XSL2 = XSL + DXSL;
    KktVector v_xsl2 = kkt_view(XSL2);
    KktVector v_rhs2 = kkt_view(RHS2);
    RHS2.setZero();
    GX.setZero();
    double trial_obj = 0.0;
    // Evaluate exactly as the main loop populates the current iterate's RHS: the
    // objective/constraint eval, then fold the objective gradient into the
    // primal stationarity block, then slack-complete the inequality residual.
    // The throwaway KKT matrix is re-zeroed and re-filled at the next iteration's
    // eval, so reusing the assembly buffer here is safe.
    // An un-evaluable trial is not a reduced one: report no reduction so the
    // caller escalates to the full restoration entry.
    // EvaluationError alone is absorbed; any other exception propagates.
    try {
        this->eval_nlp(algmode, obj_scale, XSL2, trial_obj, GX, RHS2, this->kkt_sol_.matrix(), mu);
    } catch (const EvaluationError &e) {
        this->eval_error_log_.record(e.what());
        return false;
    }
    // A non-finite trial is an un-evaluable one, exactly as a thrown
    // EvaluationError is: the full evaluation is screened, derivatives included.
    if (const char *quantity = this->nonfinite_quantity(trial_obj, GX, RHS2); quantity != nullptr)
        [[unlikely]] {
        this->eval_error_log_.record(std::string("non-finite ") + quantity + " at a trial point");
        return false;
    }
    v_rhs2.prim_grad() += GX;
    if (this->inequal_cons_ > 0)
        this->apply_reset_slacks(v_xsl2.slacks(), v_rhs2.iq_cons());
    // The trial RHS was just built by the eval above and never staged, so its
    // primal block IS the base block -- the same form the current point is
    // measured in above.
    const BoundDualState *z = nullptr;
    if ((paper || solve_equations) && this->bounds_) {
        // The trial's variable-bound multipliers are the ones the commit sets, z + beta dz (WB06
        // R-3 tests (x, lambda, z) + beta d; the commit's kappa_sigma correction (16) follows
        // acceptance, as in Ipopt).
        this->soft_trial_bound_duals_ = this->bound_duals_;
        this->soft_trial_bound_duals_.z_lower_ += alphad * this->bound_duals_.dz_lower_;
        this->soft_trial_bound_duals_.z_upper_ += alphad * this->bound_duals_.dz_upper_;
        z = &this->soft_trial_bound_duals_;
    }
    const double trial_pd =
        paper
            ? this->primal_dual_error_l1(v_xsl2, v_rhs2, v_rhs2.prim_grad(), z, mu, solve_equations)
            : this->primal_dual_error(v_xsl2, v_rhs2, v_rhs2.prim_grad(), mu, solve_equations, z);

    return trial_pd <= kSoftRestoPdErrorReductionFactor * curr_pd;
}

hven::SolveStatus hven::detail::IpmSolverImpl::converge_check(std::vector<IpmIterate> &iters) {
    assert(!iters.empty() && "converge_check called with empty iteration history");
    SolveStatus Flag = SolveStatus::kOptimal;
    IpmIterate last = iters.back();
    // resto_tol_factor_ is 1 except inside a restoration phase that tightened its
    // tolerances (exact: x * 1.0 == x).
    const double tf = this->resto_tol_factor_;
    bool KKTFeas = (last.kkt_inf < opts_.common.optimality_tol * tf);
    bool EConFeas = (last.econ_inf < opts_.common.feasibility_tol * tf);
    bool IConFeas = (last.icon_inf < opts_.common.feasibility_tol * tf);
    bool BarFeas = (last.barr_inf < effective_complementarity_tol(opts_) * tf);

    // Per-iterate divergent predicate: any monitored residual either non-finite
    // or past its divergence threshold. This is the exact condition that used to
    // abort the solve outright; it now splits into two disjoint verdicts. A
    // non-finite residual (nan_inf) is an immediate, unrecoverable abort. A
    // finite residual merely past threshold (beyond_thresholds) is treated as a
    // possibly-recoverable transient and only aborts once it has persisted for
    // kDivergencePersistIters iterations in a row (see the constant's rationale
    // in ipm_solver.h). Splitting the two keeps the hard-error path immediate while
    // giving genuinely recoverable overshoots (Maratos-class) room to recover.
    // Under the experimental `ipm.primal_divergence_test` the stationarity and complementarity
    // thresholds take no part at their defaults (Ipopt and W&B 2006 have no dual-based divergence
    // test; the size of the primal iterate decides, below); a smaller value the caller set still
    // ends the solve. Their non-finite checks stay.
    const IpmTerminationOptions default_termination{};
    const bool stat_threshold = !this->experimental_.primal_divergence_test ||
                                opts_.termination.divergence_stationarity_tol <
                                    default_termination.divergence_stationarity_tol;
    const bool comp_threshold = !this->experimental_.primal_divergence_test ||
                                opts_.termination.divergence_complementarity_tol <
                                    default_termination.divergence_complementarity_tol;
    auto iterate_divergent = [this, stat_threshold, comp_threshold](const IpmIterate &it) {
        return (stat_threshold && it.kkt_inf > opts_.termination.divergence_stationarity_tol) ||
               !std::isfinite(it.kkt_inf) ||
               (it.econ_inf > opts_.termination.divergence_equality_tol) ||
               !std::isfinite(it.econ_inf) ||
               (it.icon_inf > opts_.termination.divergence_inequality_tol) ||
               !std::isfinite(it.icon_inf) ||
               (comp_threshold && it.barr_inf > opts_.termination.divergence_complementarity_tol) ||
               !std::isfinite(it.barr_inf);
    };

    bool nan_inf = !std::isfinite(last.kkt_inf) || !std::isfinite(last.econ_inf) ||
                   !std::isfinite(last.icon_inf) || !std::isfinite(last.barr_inf);
    bool beyond_thresholds =
        (stat_threshold && last.kkt_inf > opts_.termination.divergence_stationarity_tol) ||
        (last.econ_inf > opts_.termination.divergence_equality_tol) ||
        (last.icon_inf > opts_.termination.divergence_inequality_tol) ||
        (comp_threshold && last.barr_inf > opts_.termination.divergence_complementarity_tol);

    if (nan_inf) {
        // Non-finite residual: unrecoverable, abort immediately regardless of
        // history length. Preserves the original hard-error semantics.
        Flag = SolveStatus::kDiverging;
        return Flag;
    }
    // The primal test (experimental `ipm.primal_divergence_test`): Ipopt's DIVERGING_ITERATES,
    // at once, on the iterate whose residuals `last` holds.
    if (this->experimental_.primal_divergence_test && this->primal_amax_ > kDivergingIteratesTol)
        [[unlikely]] {
        this->stop_detail_ =
            fmt::format("the iterate diverged: its largest primal component {:.3e} exceeds {:.0e}",
                        this->primal_amax_, kDivergingIteratesTol);
        return SolveStatus::kDiverging;
    }
    if (beyond_thresholds) {
        // Finite overshoot. Declare DIVERGING only once the trailing window of
        // kDivergencePersistIters iterates is ALL divergent (this iterate is the
        // newest of that window, and is divergent by construction). Histories
        // shorter than the window cannot declare DIVERGING. Scans trailing
        // history exactly as the acceptable-classification loop below does. Only
        // runs when a threshold has tripped, so the common (non-diverging) path
        // pays nothing beyond the comparisons above.
        if (int(iters.size()) >= kDivergencePersistIters) {
            bool window_all_divergent = true;
            for (int i = 0; i < kDivergencePersistIters; i++) {
                if (!iterate_divergent(iters[int(iters.size()) - i - 1])) {
                    window_all_divergent = false;
                    break;
                }
            }
            if (window_all_divergent) {
                Flag = SolveStatus::kDiverging;
                return Flag;
            }
        }
        // Window not yet full of divergent iterates: fall through to the ordinary
        // convergence classification (below) and keep iterating. A residual past
        // the divergence threshold cannot satisfy the convergence or acceptable
        // tolerances (validate() orders each convergence and each acceptable
        // tolerance <= its divergence tolerance, so the larger of the two, the
        // acceptable tier's effective tolerance, is <= it too), so this
        // necessarily yields NOTCONVERGED.
    }

    // The declared bounds and inequality rows, last: the four measures above are taken at the
    // values the barrier was given, which bound_relax_factor moved outward. Variables are not
    // scaled; the row measure is in the caller's units.
    if (KKTFeas && EConFeas && IConFeas && BarFeas &&
        this->declared_bound_violation_of(last) < opts_.common.feasibility_tol &&
        this->declared_row_violation_of(last) < opts_.common.feasibility_tol &&
        this->caller_unit_tests_pass(last, caller_convergence_bounds())) {
        Flag = SolveStatus::kOptimal;
        return Flag;
    } else if (int(iters.size()) > opts_.termination.acceptable_iterations) {
        int nfeas = 0;
        for (int i = 0; i < opts_.termination.acceptable_iterations; i++) {
            if (this->iterate_acceptable(iters[int(iters.size()) - i - 1]))
                nfeas++;
            else
                break;
        }
        if (nfeas == opts_.termination.acceptable_iterations) {
            Flag = SolveStatus::kAcceptable;
            return Flag;
        }
    }
    Flag = SolveStatus::kIterationLimit;
    return Flag;
}

// Inertia-correcting factorization: if the LDLT factorization has incorrect
// inertia (more negative eigenvalues than expected from the constraint block),
// perturb the primal diagonal by increasing amounts until correct inertia is
// achieved or max_refac_ attempts are exhausted.
int hven::detail::IpmSolverImpl::factor_impl(bool docompute, bool Zfac, double ipurt,
                                             double incpurt0, double incpurt, double &finalpert,
                                             double &cumpert, double base_prox, double dual_shift,
                                             bool &exhausted, bool base_singular, bool &dc_applied,
                                             const std::atomic<bool> *stop) {
    auto Inertia = [&]() {
        return this->kkt_sol_.neigs() - (this->equal_cons_ + this->inequal_cons_);
    };
    // Full Ipopt inertia-correction condition (Algorithm IC, Wächter & Biegler
    // 2006): accept only inertia exactly (kkt_dim - m, m, 0). Singular() is the
    // rank-deficiency part; Inertia() != 0 covers both excess (the only case the
    // pre-2026-07 ladder corrected) and missing negative eigenvalues.
    auto Singular = [&]() {
        return (this->kkt_sol_.neigs() + this->kkt_sol_.peigs() - this->kkt_dim_) != 0;
    };
    auto RankDef = [&]() {
        if ((this->kkt_sol_.neigs() + this->kkt_sol_.peigs() - this->kkt_dim_) != 0) {
            // ONE EVENT PER OCCURRENCE. This lambda is invoked at
            // THREE ladder sites per call, so several messages in one iteration
            // are normal and a count pin counts by kind, not by iteration.
            this->emit_message([&] {
                MessageTraceEvent msg;
                msg.kind = MessageKind::kRankDeficiency;
                msg.phase = this->trace_phase_;
                msg.iteration = this->trace_iter_;
                msg.severity = default_message_severity(msg.kind);
                return msg;
            });
        }
    };
    // kkt_sol_.info() is computed by every Compute()/Refactor() call below. This
    // records the last non-Success status into phase_kkt_info_ (surfaced
    // by `ipm.phase.exit`'s `kkt_factor_status` key, which alg_impl resets once per
    // PHASE at its entry -- so the field is per-phase, not per-call) and, for
    // hard failures only, emits an immediate diagnostic gated the same as the
    // sibling RankDef()/perturbation-exhausted warnings in this function.
    // NumericalIssue (Pardiso info -4/-7:
    // zero/near-zero pivot; Accelerate factorization-failed/singular) is a NORMAL,
    // expected condition while probing perturbations during inertia correction
    // below -- printing on every occurrence would spam the console for any problem
    // with an indefinite KKT system, so it is recorded but not printed by default.
    // Purely observational: no return value or branch below is touched by this
    // check.
    auto CheckInfo = [&]() {
        Eigen::ComputationInfo info = this->kkt_sol_.info();
        if (info != Eigen::Success) {
            this->phase_kkt_info_ = info;
            if (info != Eigen::NumericalIssue) {
                this->emit_message([&] {
                    MessageTraceEvent msg;
                    msg.kind = MessageKind::kFactorizationHardError;
                    msg.phase = this->trace_phase_;
                    msg.iteration = this->trace_iter_;
                    msg.k = static_cast<Index>(info);
                    msg.severity = default_message_severity(msg.kind);
                    return msg;
                });
            }
        }
    };
    auto Perturb = [&](double p) { this->nlp_->perturb_kkt_p_diags(p, this->kkt_sol_.matrix()); };
    // The inertia ladder's refactorizations, of which there may be several per
    // iteration, all run over one pattern: the ladder perturbs DIAGONAL values
    // that the analysis already laid slots for, and nothing inside a solve can
    // re-lay the model. The gate is the structure epoch all the same rather
    // than that argument written out here -- it is the model's own signal, it
    // is one atomic load, and it is the same signal the solve-entry
    // re-analysis is gated on, so the two cannot come to different conclusions
    // about whether the buffer holds the analyzed pattern.
    auto Refactor = [&]() { this->refactorize_kkt(); };
    auto Compute = [&]() { this->kkt_sol_.compute(); };
    auto PerturbC = [&](double p) { this->nlp_->perturb_kkt_c_diags(p, this->kkt_sol_.matrix()); };
    // On-demand dual regularization (delta_c). dual_shift is the magnitude
    // available to this call (0.0 while a nested l1 restoration phase owns the
    // constraint-row diagonals -- the caller suppresses it). The proximal branch
    // applies it up-front as part of the base matrix; the classic branch applies
    // it here, at most once per call, the first time a factorization reports
    // the singularity signal (rank deficiency, or neigs < m -- see
    // SingularitySignal below) -- it lands in the matrix and takes effect at the next
    // Refactor(), so a singular base costs one ladder rung (a small delta_w
    // rides along with delta_c, matching Ipopt, which raises both on
    // singularity). dc_latched_ is the Ipopt hess/jac-degenerate adaptation:
    // sticky per phase, it makes later calls pre-apply delta_c at the base
    // attempt instead of re-paying the singular factorization every iteration.
    dc_applied = false;
    auto EngageDualReg = [&]() {
        if (!dc_applied && dual_shift != 0.0) {
            PerturbC(-dual_shift);
            dc_applied = true;
            this->dc_latched_ = true;
        }
    };
    int IncEigs = 0;
    cumpert = 0.0;
    // Engagement signal for on-demand delta_c: fires on Singular() (rank
    // deficiency, zeigs != 0) OR IncEigs < 0 (neigs < m). By Gould's inertia
    // theorem, In(KKT) = In(Z^T H Z) + (m, m, 0) for a full-rank constraint
    // Jacobian, so neigs < m with zeigs == 0 cannot occur for a full-rank J --
    // it is a masked rank-deficiency report from a pivot-perturbing backend
    // (e.g. MKL Pardiso's static pivot perturbation). delta_w cannot correct
    // this case (Weyl's inequality: +p*I on the primal diagonal is PSD, so
    // neigs is non-increasing in p, never able to grow to m), so treat it as
    // the singularity signal it is and let delta_c (the one shift that raises
    // neigs) engage.
    auto SingularitySignal = [&]() { return Singular() || IncEigs < 0; };

    // Latched pre-apply, classic mode only: once dc_latched_ is set (a prior
    // call this phase observed SingularitySignal()), pre-apply delta_c before
    // this rung's factorization even runs -- hoisted above the Zfac/docompute
    // gate below (unlike the mode branches, this must fire on EVERY classic
    // call regardless of the fast_factor_alg_ cycling heuristic, or the latch
    // would be bypassed on ~3 of every 4 iterations, defeating its purpose).
    // Proximal applies delta_c itself (see its branch below) and never
    // consults the latch.
    if (opts_.advanced.inertia_mode != IpmInertiaMode::kProximalRegularization && this->dc_latched_)
        EngageDualReg();

    if (opts_.advanced.inertia_mode == IpmInertiaMode::kProximalRegularization) {
        // Proximal primal-dual base shift. The persistent primal shift base_prox
        // (ρ_k, decayed across iterations by alg_impl) is added to the (1,1)
        // Hessian-block diagonal, and the barrier-scaled dual shift dual_shift
        // (δ_c) is subtracted from every constraint-row diagonal, ONCE per
        // iteration before the first factorization -- so both are part of the
        // base matrix for the whole ladder and stable across every
        // back-substitution on the live factorization (SOC, elastic recovery).
        // This informed base attempt replaces the classic zero-perturbation
        // attempt; the Zfac cycling heuristic is not consulted (the base attempt
        // IS the informed attempt, so there is no wasted unperturbed
        // factorization for it to skip). The ladder's finalpert/cumpert
        // accounting below is unchanged -- it counts only the ladder increments,
        // never the base shifts, which alg_impl tracks separately.
        Perturb(base_prox);
        if (dual_shift != 0.0) {
            PerturbC(-dual_shift);
            dc_applied = true;
        }
        if (!base_singular) {
            if (!docompute)
                Refactor();
            else
                Compute();
            CheckInfo();
            RankDef();
            IncEigs = Inertia();
            finalpert = 0.0;
            // A singular or wrong-inertia base factorization enters the ladder.
            if (IncEigs == 0 && !Singular())
                return 0;
        }
    } else if (base_singular) {
        // The singularity signal, declared rather than observed.
        EngageDualReg();
    } else if (Zfac || docompute) {
        if (!docompute)
            Refactor();
        else
            Compute();
        CheckInfo();
        RankDef();
        IncEigs = Inertia();
        finalpert = 0.0;
        if (SingularitySignal())
            EngageDualReg();
        if (IncEigs == 0 && !Singular())
            return 0;
    }
    double p = ipurt;
    int attempts_taken = opts_.advanced.max_inertia_correction_attempts;

    if (this->published_ic()) {
        // The experimental `ipm.published_inertia_correction`: Waechter-Biegler 2006 Algorithm IC
        // IC-3..IC-5. `ipurt` is the first trial the caller chose (IC-2, or the guard's next
        // trial); every rung sets the primal diagonal to base + trial (the shifts are additive in
        // the matrix, so the increment is applied), and the correction fails past kIcDeltaMax.
        const double last = this->ic_delta_last_;
        double trial = ipurt;
        int i = 0;
        for (; trial <= hven::detail::kIcDeltaMax; ++i) {
            if (hven::detail::poll_stop(stop, hven::detail::StopPollSite::kIpmLadder)) [[unlikely]]
                return kLadderStopped;
            Perturb(trial - cumpert);
            cumpert = trial;
            Refactor();
            CheckInfo();
            RankDef();
            IncEigs = Inertia();
            finalpert = trial;
            if (SingularitySignal())
                EngageDualReg();
            if (IncEigs == 0 && !Singular())
                return i + 1;
            trial = hven::detail::ic_next_trial(trial, last);
        }
        attempts_taken = i;
    }

    for (int i = 0; !this->published_ic() && i < opts_.advanced.max_inertia_correction_attempts;
         i++) {
        // THE STOP, BETWEEN LADDER ATTEMPTS: the iteration is
        // abandoned before the next factorization; nothing but the KKT buffer's
        // values has moved, so the caller returns the iteration's start point.
        if (hven::detail::poll_stop(stop, hven::detail::StopPollSite::kIpmLadder)) [[unlikely]]
            return kLadderStopped;
        Perturb(p);
        // Display-only accumulator: the running sum of every
        // Perturb() delta applied so far this call -- i.e. the actual total added
        // to the KKT diagonal. Tracked purely for the HPert column; `finalpert`
        // below (the last delta, consumed by the Hpert0 warm-start) is untouched.
        cumpert += p;
        Refactor();
        CheckInfo();
        RankDef();
        IncEigs = Inertia();
        finalpert = p;

        if (SingularitySignal())
            EngageDualReg();
        if (IncEigs == 0 && !Singular())
            return i + 1;
        if (i == 0)
            p *= incpurt0;
        else
            p *= incpurt;
        p -= finalpert;
    }
    // SIX INTEGERS, which is why the message payload is not a flat {a, b, k}
    //: the attempts, the observed inertia triple, and the pair
    // the ladder expected. The console prints the trailing expected zero as a
    // literal, exactly as the old format string did.
    {
        this->emit_message([&] {
            MessageTraceEvent msg;
            msg.kind = MessageKind::kInertiaExhausted;
            msg.phase = this->trace_phase_;
            msg.iteration = this->trace_iter_;
            msg.k = attempts_taken;
            msg.p = this->kkt_sol_.peigs();
            msg.n = this->kkt_sol_.neigs();
            msg.z = this->kkt_dim_ - this->kkt_sol_.peigs() - this->kkt_sol_.neigs();
            msg.expected_p = this->kkt_dim_ - (this->equal_cons_ + this->inequal_cons_);
            msg.expected_n = this->equal_cons_ + this->inequal_cons_;
            msg.severity = default_message_severity(msg.kind);
            return msg;
        });
    }
    exhausted = true;
    return attempts_taken;
}

double hven::detail::IpmSolverImpl::dense_residual_ratio(const Eigen::VectorXd &rhs,
                                                         const Eigen::VectorXd &x) {
    Eigen::VectorXd &r = this->dense_residual_scratch_;
    r.resize(rhs.size());
    r.noalias() = this->kkt_sol_.matrix().selfadjointView<Eigen::Upper>() * x;
    r -= rhs;
    const double res = r.norm();
    const double rhs_norm = rhs.norm();
    if (rhs_norm == 0.0)
        return res == 0.0 ? 0.0 : std::numeric_limits<double>::infinity();
    return res / rhs_norm;
}

int hven::detail::IpmSolverImpl::dense_step_singularity_guard(
    const Eigen::VectorXd &rhs, Eigen::VectorXd &x, double ipurt, double incpurt, double &finalpert,
    double &cumpert, double base_prox, double dual_shift, bool &exhausted, bool &dc_applied) {
    const bool proximal = opts_.advanced.inertia_mode == IpmInertiaMode::kProximalRegularization;
    int extra = 0;
    for (int attempt = 0; attempt < hven::detail::kDenseSingularAttempts; ++attempt) {
        if (this->kkt_sol_.arm() != hven::linear::FactorArm::kDense)
            break;
        // NaN (a non-finite solution) fails the test too.
        if (this->dense_residual_ratio(rhs, x) <= hven::detail::kDenseResidualRatioSingular)
            break;
        ++this->result_.counters.dense_solve_residual_refusals;
        // Back to the base matrix: the ladder's shifts are additive, so the strip
        // recovers each H_ii to O(ulp) of its shifted value.
        const double applied = cumpert + (proximal ? base_prox : 0.0);
        if (applied != 0.0)
            this->nlp_->perturb_kkt_p_diags(-applied, this->kkt_sol_.matrix());
        if (dc_applied)
            this->nlp_->perturb_kkt_c_diags(dual_shift, this->kkt_sol_.matrix());
        // Under the experimental `ipm.published_inertia_correction` the next delta_w is Algorithm
        // IC's: the first trial when nothing was applied yet, else the grown one.
        const double target =
            this->published_ic()
                ? (cumpert > 0.0 ? hven::detail::ic_next_trial(cumpert, this->ic_delta_last_)
                                 : ipurt)
            : attempt == 0
                ? std::max({ipurt, opts_.advanced.inertia_correction_initial, incpurt * cumpert})
                : incpurt * cumpert;
        finalpert = 0.0;
        bool rerun_exhausted = false;
        extra += this->factor_impl(false, false, target, incpurt, incpurt, finalpert, cumpert,
                                   base_prox, dual_shift, rerun_exhausted, true, dc_applied);
        exhausted = rerun_exhausted;
        // A re-run that left no numerics ends the guard (as the init guard does)
        // and the step it was for is not taken (a review finding).
        if (this->kkt_sol_.info() != Eigen::Success) {
            exhausted = true;
            break;
        }
        this->kkt_sol_.solve(rhs, x);
        if (rerun_exhausted)
            break;
    }
    return extra;
}

double hven::detail::IpmSolverImpl::step_residual_ratio(const Eigen::VectorXd &rhs,
                                                        const Eigen::VectorXd &x) {
    Eigen::VectorXd &r = this->dense_residual_scratch_;
    r.resize(rhs.size());
    r.noalias() = this->kkt_sol_.matrix().selfadjointView<Eigen::Upper>() * x;
    r -= rhs;
    const double den = nan_sticky_inf_norm(x) + nan_sticky_inf_norm(rhs);
    const double num = nan_sticky_inf_norm(r);
    if (!std::isfinite(num) || !std::isfinite(den))
        return std::numeric_limits<double>::infinity();
    return den == 0.0 ? 0.0 : num / den;
}

double hven::detail::IpmSolverImpl::step_refine(const Eigen::VectorXd &rhs, Eigen::VectorXd &x) {
    auto &store = this->result_.counters.diagnostics.experimental;
    double ratio = this->step_residual_ratio(rhs, x);
    Eigen::VectorXd r(rhs.size()), d(rhs.size()), prev;
    for (int k = 0; k < hven::detail::kStepRefinementMax; ++k) {
        if (k > 0 && !(ratio > hven::detail::kStepResidualRatioMax))
            break;
        // The residual of the system the step was solved on (delta_w and delta_c included).
        r.noalias() = this->kkt_sol_.matrix().selfadjointView<Eigen::Upper>() * x;
        r = rhs - r;
        this->kkt_sol_.solve(r, d);
        exp_slot(store, kExpSlotIpmStepRefinementSolves)++;
        prev = x;
        x += d;
        const double next = this->step_residual_ratio(rhs, x);
        if (!(next < ratio)) {
            // No progress: the last iterate stands (Ipopt gives up on the same test).
            x = prev;
            break;
        }
        ratio = next;
    }
    return ratio;
}

int hven::detail::IpmSolverImpl::step_residual_test(const Eigen::VectorXd &rhs, Eigen::VectorXd &x,
                                                    double ipurt, double incpurt, double &finalpert,
                                                    double &cumpert, double base_prox,
                                                    double dual_shift, bool &exhausted,
                                                    bool &dc_applied) {
    // The dense arm has its own residual guard (dense_step_singularity_guard).
    if (this->kkt_sol_.arm() != hven::linear::FactorArm::kSparse)
        return 0;
    if (this->step_refine(rhs, x) <= hven::detail::kStepResidualRatioSingular)
        return 0;
    // Refinement could not repair the solve: the factorization itself is poor. A fresh analysis
    // recomputes the ordering, the weighted matching and the pivot order from the current matrix
    // (Ipopt's Pardiso interface redoes its symbolic factorization whenever pivots were
    // perturbed; Waechter-Biegler 2006 Sec. 3.10 raise the pivot tolerance once per iteration).
    exp_slot(this->result_.counters.diagnostics.experimental, kExpSlotIpmStepReanalyses)++;
    const bool proximal = opts_.advanced.inertia_mode == IpmInertiaMode::kProximalRegularization;
    const double applied = cumpert + (proximal ? base_prox : 0.0);
    if (applied != 0.0)
        this->nlp_->perturb_kkt_p_diags(-applied, this->kkt_sol_.matrix());
    if (dc_applied)
        this->nlp_->perturb_kkt_c_diags(dual_shift, this->kkt_sol_.matrix());
    finalpert = 0.0;
    bool rerun_exhausted = false;
    const int extra = this->factor_impl(true, true, ipurt, incpurt, incpurt, finalpert, cumpert,
                                        base_prox, dual_shift, rerun_exhausted, false, dc_applied);
    exhausted = rerun_exhausted;
    if (this->kkt_sol_.info() != Eigen::Success) {
        exhausted = true;
        return extra;
    }
    this->kkt_sol_.solve(rhs, x);
    // If the fresh factorization is no better, the step is used as it stands (WB06 Sec. 3.10).
    this->step_refine(rhs, x);
    return extra;
}

bool hven::detail::IpmSolverImpl::curvature_test_holds(const Eigen::VectorXd &x,
                                                       const Eigen::VectorXd &xsl) {
    // Chiang & Zavala 2016 Eq. (28) with the constraint term read as J d, not c (they differ
    // under the dual shift delta_c this guard runs under; curvature_condition.h states why). Runs
    // on the RAW solution: before DXSL is negated, before the far-slack multiplier recovery, the
    // bound/elastic recoveries and the fraction-to-boundary scaling.
    return hven::detail::curvature_condition_holds(
        this->kkt_sol_.matrix(), x, xsl, this->primal_vars_ + this->slack_vars_,
        this->equal_cons_ + this->inequal_cons_, hven::detail::kCurvatureTestKappa,
        this->curvature_dir_scratch_, this->curvature_kd_scratch_);
}

int hven::detail::IpmSolverImpl::perturbed_pivot_curvature_guard(
    const Eigen::VectorXd &rhs, Eigen::VectorXd &x, const Eigen::VectorXd &xsl, double ipurt,
    double incpurt, double &finalpert, double &cumpert, double base_prox, double dual_shift,
    bool &exhausted, bool &dc_applied) {
    const bool proximal = opts_.advanced.inertia_mode == IpmInertiaMode::kProximalRegularization;
    auto &store = this->result_.counters.diagnostics.experimental;
    int extra = 0;
    for (int attempt = 0;; ++attempt) {
        // The evidence of the factorization `x` was solved on. Absent (Accelerate has no
        // perturbed-pivot counter, and its zeroTolerance may replace small pivots) is not zero:
        // the count may be that of a perturbed matrix, so the direction is tested. The dense arm
        // reports no count either, but its count is KNOWN: LAPACK's Bunch-Kaufman (or rook)
        // LDL^T perturbs no pivot -- an exactly singular block refuses the factorization -- and a
        // shifted dense factorization reports every pivot as perturbed (dense_evidence_of).
        std::optional<Index> perturbed = this->kkt_sol_.inertia_evidence().perturbed_pivots;
        if (!perturbed.has_value() && this->kkt_sol_.arm() == hven::linear::FactorArm::kDense)
            perturbed = 0;
        const bool unknown = !perturbed.has_value();
        if (!unknown && *perturbed <= 0)
            break;
        exp_slot(store, kExpSlotIpmCurvatureTests)++;
        if (unknown)
            exp_slot(store, kExpSlotIpmCurvatureTestsUnknownPivots)++;
        if (this->curvature_test_holds(x, xsl))
            break;
        exp_slot(store, kExpSlotIpmCurvatureTestFailures)++;
        // Under the experimental `ipm.published_inertia_correction` the cap is the ladder's own
        // kIcDeltaMax (each re-run starts above the last total, so it is reached).
        if (!this->published_ic() && attempt >= opts_.advanced.max_inertia_correction_attempts) {
            exhausted = true;
            break;
        }
        // Back to the base matrix (the ladder's shifts are additive), then a larger delta_w:
        // Chiang & Zavala's IFR-2..IFR-4 on the existing ladder.
        const double applied = cumpert + (proximal ? base_prox : 0.0);
        if (applied != 0.0)
            this->nlp_->perturb_kkt_p_diags(-applied, this->kkt_sol_.matrix());
        if (dc_applied)
            this->nlp_->perturb_kkt_c_diags(dual_shift, this->kkt_sol_.matrix());
        // Under the experimental `ipm.published_inertia_correction` the next delta_w is Algorithm
        // IC's: the first trial when nothing was applied yet, else the grown one.
        const double target =
            this->published_ic()
                ? (cumpert > 0.0 ? hven::detail::ic_next_trial(cumpert, this->ic_delta_last_)
                                 : ipurt)
            : attempt == 0
                ? std::max({ipurt, opts_.advanced.inertia_correction_initial, incpurt * cumpert})
                : incpurt * cumpert;
        finalpert = 0.0;
        bool rerun_exhausted = false;
        extra += this->factor_impl(false, false, target, incpurt, incpurt, finalpert, cumpert,
                                   base_prox, dual_shift, rerun_exhausted, false, dc_applied);
        exhausted = rerun_exhausted;
        if (this->kkt_sol_.info() != Eigen::Success) {
            exhausted = true;
            break;
        }
        this->kkt_sol_.solve(rhs, x);
        if (rerun_exhausted)
            break;
    }
    return extra;
}

// Best-iterate scoring + snapshot for the return_best_ path. See the declaration
// in ipm_solver.h; the return_best_ / restoration-active guard stays at each call
// site.
// THE ANALYSIS-OWNER ID GENERATOR. Process-wide, monotonic,
// never reused: an id handed out here is not handed out again -- not to a later
// analysis by this solver, and not after the solver that holds it is destroyed.
// That is the whole property the analysis-identity check needs and the one a
// recycled ADDRESS cannot offer. Atomic because two solvers may analyse at
// once; relaxed because nothing is published through this counter -- only its
// uniqueness is used.
std::uint64_t hven::detail::IpmSolverImpl::next_owner_id() {
    static std::atomic<std::uint64_t> counter{0};
    return counter.fetch_add(1, std::memory_order_relaxed) + 1;
}

bool hven::detail::IpmSolverImpl::track_best_iterate(const std::vector<IpmIterate> &iters, int i,
                                                     const VectorXd &XSL, const VectorXd &RHS,
                                                     double &BestCriteriaVal, bool &recorded) {
    const IpmIterate &iter = iters.back();
    // The feasibility the convergence test reads: the rows' residuals and the violation of the
    // declared variable bounds; NaN if any is.
    const double critval = this->tested_feasibility(iter);
    // A finite criterion competes with a finite incumbent; a phase's first iterate
    // is stored whatever it scores, and a non-finite incumbent (or none) yields to
    // the first finite one. `recorded` is true exactly when the stored iterate's
    // criterion is finite.
    // The shared order: strict, banded at feasibility_tol, objective second.
    const bool beats =
        detail::best_improves(critval, iter.prim_obj, BestCriteriaVal, this->best_prim_obj_scratch_,
                              opts_.common.feasibility_tol);
    if (i == 0 || (std::isfinite(critval) && (!recorded || beats))) {
        BestCriteriaVal = critval;
        recorded = std::isfinite(critval);
        this->best_xsl_scratch_ = XSL;
        this->best_rhs_scratch_ = RHS;
        // The bound duals and the slack-bound shifts carry no XSL/RHS-embedded
        // counterpart, so they need their own snapshots here -- see the note on
        // best_bound_duals_scratch_'s declaration in the header.
        this->best_bound_duals_scratch_ = this->bound_duals_;
        this->best_slack_relaxation_scratch_ = this->slack_relaxation_;
        // THE BEST ITERATE'S OWN OBJECTIVE AND ITS RIGHT-HAND SIDE'S
        // PROVENANCE, snapshotted with the pair above and
        // for the same reason: a return_best_ exit reports THIS point, so the
        // objective it prints and the evaluation its declared diagnostics are
        // read from must both describe this point and not the last iterate the
        // phase happened to reach.
        this->best_prim_obj_scratch_ = iter.prim_obj;
        this->best_eval_prov_ = this->cur_eval_prov_;
        // THROUGH THE BUILDER: the snapshot's scalars and `ipm` block are the record's.
        this->best_record_scratch_ = this->make_live_record(iters);
        this->best_elapsed_scratch_ =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - this->entry_time_)
                .count();
        return true;
    }
    return false;
}

void hven::detail::IpmSolverImpl::publish_phase_best(bool recorded) {
    IpmResult &r = this->result_;
    r.best_iterate.reset();
    if (!recorded) {
        return;
    }
    // The tracked pair read through the event's own conversion, composed into
    // the row space by the event's own map.
    const ExitEvalProvenance &prov = this->best_eval_prov_;
    // The saved pair is read with its own slack-bound shift, the live one put back afterwards,
    // also when declared_point throws.
    struct SlackRelaxationSwap {
        Eigen::VectorXd &live;
        Eigen::VectorXd &saved;
        SlackRelaxationSwap(Eigen::VectorXd &l, Eigen::VectorXd &s) : live(l), saved(s) {
            live.swap(saved);
        }
        ~SlackRelaxationSwap() { live.swap(saved); }
    };
    DeclaredPoint pt;
    {
        SlackRelaxationSwap shift(this->slack_relaxation_, this->best_slack_relaxation_scratch_);
        pt = this->declared_point(this->best_xsl_scratch_, this->best_rhs_scratch_,
                                  this->best_bound_duals_scratch_, prov, prov.restoration_active,
                                  true, true, true);
    }
    const double scale = this->solve_obj_scale_;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const bool objective_measured = prov.objective_bearing && !prov.restoration_active;
    IterationSnapshot snap;
    const IterationRecord &rec = this->best_record_scratch_;
    snap.iteration = rec.iteration;
    snap.recovering = false;
    snap.f = objective_measured ? this->best_prim_obj_scratch_ / scale : nan;
    snap.stationarity = pt.diag.stationarity;
    snap.feasibility = detail::combine_feasibility(pt.diag.feasibility_e, pt.diag.feasibility_i);
    snap.complementarity = pt.diag.complementarity;
    snap.step_norm = rec.step_norm;
    snap.elapsed_seconds = this->best_elapsed_scratch_;
    snap.x = std::move(pt.x);
    snap.z = std::move(pt.z);
    detail::compose_event_lambda(this->callback_rows_, pt.lambda_e, pt.lambda_i, snap.lambda);
    detail::compose_event_rows(this->callback_rows_, snap.x, pt.ce, pt.ci, snap.g,
                               snap.row_violation);
    snap.z_lower = std::move(pt.z_lower);
    snap.z_upper = std::move(pt.z_upper);
    snap.ipm = rec.ipm;
    r.best_iterate = std::move(snap);
}

// ---------------------------------------------------------------------------
// THE DECLARED-SPACE DIAGNOSTIC CONVERSION, ONCE. The result seam in run_phase_sequence and the
// event builder below
// each carried their own copy of this: the reduced->declared scatter, the
// objective-scale division, the eliminated coordinates' exclusion, the fixing
// rows' fold out of the Lagrangian gradient, and provenance clause (a)'s
// stationarity gate. The formulas agreed; the CODE did not, and two copies
// drift. Both call it now, so the event a caller is handed and the result it
// eventually gets are one arithmetic rather than two that happen to agree.
//
// THE RESULT PATH IS A BITWISE NO-OP under the move -- the statements are the
// same statements in the same order -- and the interior leg's 41 rows and U0's
// `ipm` arm are what prove it.
// ---------------------------------------------------------------------------
hven::detail::DeclaredDiagnostics
hven::detail::IpmSolverImpl::declared_diagnostics_from_reduced_grad_lag(
    const Eigen::VectorXd &x_declared, const Eigen::VectorXd &lambda_i,
    const Eigen::VectorXd &z_declared, const Eigen::VectorXd &grad_lag_reduced,
    const Eigen::VectorXd &fixed_lambda, const Eigen::VectorXd &ce_declared,
    const Eigen::VectorXd &ci_declared, double scale, bool objective_bearing) const {
    const Eigen::Index n = this->full_primal_vars_;
    const auto &fixed_idx = this->nlp_->fixed_variable_indices();
    const Eigen::Index fixing_rows = fixed_lambda.size();

    Eigen::VectorXd grad_lag = Eigen::VectorXd::Zero(n);
    std::vector<Index> excluded;
    if (this->nlp_->is_reduced()) {
        const auto &r2f = this->nlp_->reduced_to_full();
        for (Eigen::Index k = 0; k < this->primal_vars_; ++k) {
            grad_lag[r2f[k]] = grad_lag_reduced[k] / scale;
        }
        // An ELIMINATED coordinate has no row: the reduced gradient reports
        // nothing there, and a 0 meaning "no row" must not enter the inf-norm
        // beside 0s meaning "stationary".
        excluded.reserve(static_cast<std::size_t>(fixed_idx.size()));
        for (Eigen::Index k = 0; k < fixed_idx.size(); ++k) {
            excluded.push_back(fixed_idx[k]);
        }
    } else {
        grad_lag = grad_lag_reduced / scale;
    }
    // The fixing row leaves the declared Lagrangian gradient with its
    // multiplier: its Jacobian is +1 in that one coordinate. What stays is
    // grad_lag - z, unchanged -- z absorbed the same term with the opposite
    // sign at the caller -- which is why the declared stationarity of a
    // MakeConstraint solve equals the engine's own residual there rather than
    // differing from it by the price of the fixing row.
    if (fixing_rows > 0 && fixed_idx.size() == fixing_rows) {
        for (Eigen::Index k = 0; k < fixing_rows; ++k) {
            grad_lag[fixed_idx[k]] -= fixed_lambda[k];
        }
    }
    // CLAUSE (a) APPLIES TO ONE FIELD. `stationarity` is the only one of the
    // four that reads the Lagrangian gradient, so it is the only one a phase
    // carrying no declared objective gradient fails to measure. The gradient is taken out before
    // the call: one that could not be evaluated is NaN, and the call then measures nothing at all.
    const bool stationarity_measured = objective_bearing && detail::all_finite(grad_lag);
    if (!stationarity_measured)
        grad_lag.setZero();
    // So with a row block that could not be evaluated: it costs what is formed from it, the
    // block's feasibility and, unless its prices are zero, the complementarity.
    const bool eq_measured = detail::all_finite(ce_declared);
    const bool iq_measured = detail::all_finite(ci_declared);
    const Eigen::VectorXd no_ce = Eigen::VectorXd::Zero(eq_measured ? 0 : ce_declared.size());
    const Eigen::VectorXd no_ci = Eigen::VectorXd::Zero(iq_measured ? 0 : ci_declared.size());
    detail::DeclaredDiagnostics d = detail::compute_declared_diagnostics_from_grad_lag(
        x_declared, lambda_i, z_declared, grad_lag, eq_measured ? ce_declared : no_ce,
        iq_measured ? ci_declared : no_ci, this->nlp_->x_lower_, this->nlp_->x_upper_, excluded);
    constexpr double unmeasured = std::numeric_limits<double>::quiet_NaN();
    if (!stationarity_measured)
        d.stationarity = unmeasured;
    if (!eq_measured)
        d.feasibility_e = unmeasured;
    if (!iq_measured) {
        d.feasibility_i = unmeasured;
        if (!lambda_i.isZero(0.0))
            d.complementarity = unmeasured;
    }
    return d;
}

hven::detail::IpmSolverImpl::DeclaredPoint hven::detail::IpmSolverImpl::declared_point(
    const Eigen::VectorXd &XSL, const Eigen::VectorXd &RHS, const BoundDualState &duals,
    const ExitEvalProvenance &prov, bool restoration_contaminated, bool want_diagnostics,
    bool want_rows, bool want_sides) const {
    const double scale = this->solve_obj_scale_;
    DeclaredPoint pt;
    Eigen::VectorXd &x_declared = pt.x;
    Eigen::VectorXd &lambda_e_declared = pt.lambda_e;
    Eigen::VectorXd &lambda_i_declared = pt.lambda_i;
    Eigen::VectorXd &z_declared = pt.z;
    detail::DeclaredDiagnostics &diag = pt.diag;
    ConstKktVector v_xsl = this->kkt_view(XSL);
    ConstKktVector v_rhs = this->kkt_view(RHS);

    const Eigen::Index n = this->full_primal_vars_;
    const Eigen::Index user_eq = this->nlp_->user_equal_cons_;
    const Eigen::Index fixing_rows = static_cast<Eigen::Index>(this->equal_cons_) - user_eq;
    const auto &fixed_idx = this->nlp_->fixed_variable_indices();
    const bool have_fixing_rows = fixing_rows > 0 && fixed_idx.size() == fixing_rows;

    // (1) The primals, scattered to declared width. A positive objective
    //     scale does not move a point, so nothing is divided out here.
    if (this->nlp_->is_reduced()) {
        x_declared.resize(n);
        this->nlp_->scatter_full_x(Eigen::VectorXd(v_xsl.primals()), x_declared);
    } else {
        x_declared = v_xsl.primals();
    }

    // (2) The equality prices, with the treatment's own rows taken off the
    //     tail and held for the bound price and the gradient below.
    Eigen::VectorXd fixed_lambda;
    if (this->equal_cons_ > 0) {
        const Eigen::VectorXd all_e = v_xsl.eq_lmults();
        if (have_fixing_rows) {
            fixed_lambda = all_e.tail(fixing_rows) / scale;
        }
        lambda_e_declared = all_e.head(user_eq) / scale;
    }
    if (this->inequal_cons_ > 0) {
        lambda_i_declared = Eigen::VectorXd(v_xsl.iq_lmults()) / scale;
    }
    // `ipm.gradient_scaling`: the caller's rows' prices (no-op off). The fixing rows sit after the
    // user rows, so their factors are the tail.
    if (this->grad_scaling_.active) {
        this->unscale_row_blocks(&lambda_e_declared, &lambda_i_declared, nullptr, nullptr);
        if (fixed_lambda.size() > 0 && this->grad_scaling_.eq_rows.size() == this->equal_cons_)
            fixed_lambda.array() *= this->grad_scaling_.eq_rows.tail(fixing_rows).array();
    }

    // (3) The bound price, folded from the two per-side multipliers with
    //     the signs the stationarity convention forces, scattered to
    //     declared width, and given the fixing row's own price where a
    //     MakeConstraint coordinate has one.
    z_declared = Eigen::VectorXd::Zero(n);
    if (this->bounds_) {
        Eigen::VectorXd z_reduced = Eigen::VectorXd::Zero(this->primal_vars_);
        const int nl = static_cast<int>(this->bounds_->lower_idx_.size());
        const int nu = static_cast<int>(this->bounds_->upper_idx_.size());
        for (int k = 0; k < nl; k++)
            z_reduced[this->bounds_->lower_idx_[k]] += duals.z_lower_[k];
        for (int k = 0; k < nu; k++)
            z_reduced[this->bounds_->upper_idx_[k]] -= duals.z_upper_[k];
        z_reduced /= scale;
        if (this->nlp_->is_reduced()) {
            const auto &r2f = this->nlp_->reduced_to_full();
            if (r2f.size() == z_reduced.size()) {
                for (Eigen::Index k = 0; k < z_reduced.size(); ++k) {
                    z_declared[r2f[k]] = z_reduced[k];
                }
            }
        } else if (z_reduced.size() == n) {
            z_declared = z_reduced;
        }
    }
    if (have_fixing_rows) {
        for (Eigen::Index k = 0; k < fixing_rows; ++k) {
            z_declared[fixed_idx[k]] = -fixed_lambda[k];
        }
    }

    // (3b) The two per-side bound multipliers, declared width, by the same
    //      scatter; a coordinate with no engine bound side (eliminated, or a
    //      fixing row's) takes the sign split of its z.
    if (want_sides) {
        pt.z_lower = Eigen::VectorXd::Zero(n);
        pt.z_upper = Eigen::VectorXd::Zero(n);
        if (this->bounds_) {
            Eigen::VectorXd lo = Eigen::VectorXd::Zero(this->primal_vars_);
            Eigen::VectorXd up = Eigen::VectorXd::Zero(this->primal_vars_);
            const int nl = static_cast<int>(this->bounds_->lower_idx_.size());
            const int nu = static_cast<int>(this->bounds_->upper_idx_.size());
            for (int k = 0; k < nl; k++)
                lo[this->bounds_->lower_idx_[k]] += duals.z_lower_[k];
            for (int k = 0; k < nu; k++)
                up[this->bounds_->upper_idx_[k]] += duals.z_upper_[k];
            lo /= scale;
            up /= scale;
            if (this->nlp_->is_reduced()) {
                const auto &r2f = this->nlp_->reduced_to_full();
                if (r2f.size() == lo.size()) {
                    for (Eigen::Index k = 0; k < lo.size(); ++k) {
                        pt.z_lower[r2f[k]] = lo[k];
                        pt.z_upper[r2f[k]] = up[k];
                    }
                }
            } else if (lo.size() == n) {
                pt.z_lower = lo;
                pt.z_upper = up;
            }
        }
        if (have_fixing_rows) {
            for (Eigen::Index k = 0; k < fixing_rows; ++k) {
                detail::split_bound_multiplier(z_declared[fixed_idx[k]], pt.z_lower[fixed_idx[k]],
                                               pt.z_upper[fixed_idx[k]]);
            }
        }
    }

    if (want_diagnostics || want_rows) {
        // (4) The two constraint blocks, declared rows only: the diagnostics'
        //     input and the event's kConstraints views.
        Eigen::VectorXd &ce_declared = pt.ce;
        Eigen::VectorXd &ci_declared = pt.ci;
        if (this->equal_cons_ > 0) {
            ce_declared = Eigen::VectorXd(v_rhs.eq_cons()).head(user_eq);
        }
        if (this->inequal_cons_ > 0) {
            ci_declared = this->row_values(v_rhs, v_xsl);
        }
        // `ipm.gradient_scaling` and `ipm.relax_inequality_rows`: the caller's rows (no-op off).
        this->unscale_row_blocks(nullptr, nullptr, &ce_declared, &ci_declared);
        if (restoration_contaminated) {
            // The rows this right-hand side carries are the restoration
            // subproblem's condensed residuals, not the declared ones.
            // Emptied rather than copied -- an empty block reads as
            // unmeasured, a copied one would read as a feasible point.
            ce_declared.resize(0);
            ci_declared.resize(0);
        }
        const bool measured = prov.has_eval && !restoration_contaminated &&
                              v_rhs.prim_grad().size() == this->primal_vars_;
        if (want_diagnostics && measured) {
            // THE RESULT'S OWN CONVERSION, CALLED AND NOT COPIED. Clause (a) -- a feasibility
            // phase measures every
            // declared quantity except the objective gradient, so
            // stationarity ALONE is unmeasured there -- is applied inside
            // it, exactly as the result applies it.
            diag = this->declared_diagnostics_from_reduced_grad_lag(
                x_declared, lambda_i_declared, z_declared, Eigen::VectorXd(v_rhs.prim_grad()),
                have_fixing_rows ? fixed_lambda : Eigen::VectorXd(), ce_declared, ci_declared,
                scale, prov.objective_bearing);
        }
    }
    return pt;
}

// ---------------------------------------------------------------------------
// ONE ITERATION EVENT, IN DECLARED SPACE AND CALLER UNITS.
//
// THE ARITHMETIC IS run_phase_sequence's DECLARED-SPACE SEAM, applied to the
// LIVE iterate instead of to the result: the reduced primal space is scattered
// back, the internal fixing rows come off the tail of the equality block and
// reappear in the bound price as z = -lambda_fix, the objective scale this call
// runs at is divided out of f, mu and the three multiplier blocks, and the four
// shared diagnostics come from the one definition, through the `grad_lag` door,
// with the result's provenance rule applied unchanged. It is deliberately the
// same arithmetic and not a second one: a caller comparing an event against the
// result it eventually gets must not find two answers to one question.
//
// IT EVALUATES NOTHING. Every quantity is read off storage the iteration
// already wrote, so an armed callback moves no evaluation counter -- which is
// what makes the interior corpus leg's second run (identical rows, callback
// attached) a real identity proof rather than a coincidence.
//
// THE VIEWS ARE LOCALS OF THIS FUNCTION, which is the whole of
// IterationEvent's "valid for the call only": the callback runs inside this
// frame and the storage dies with it.
//
// AND ONLY WHAT THE CONSUMER DECLARED IS PREPARED. Everything
// this function does below the null guard is attached-only and O(n) per event.
// The payload mask the callback was attached with is read once, here, and a
// kScalars consumer runs none of it: empty views, NaN diagnostics, and the
// scalars the event always carried.
//
// WHAT THAT IS WORTH, AND WHAT IT IS NOT. Declaring kScalars removes 57 % of
// the measured cost of attaching a cheap callback to this engine
// (`docs/notes/data/2026-09-m7-w0-t2-callback-payload/reading.md`), and the
// part it removes is measured to scale with the problem, which is the shape
// the work in this function has. THE REST IS NOT REMOVED AND IS NOT
// UNDERSTOOD: about +0.6 % of the whole corpus leg survives kScalars, does not
// scale with the problem, and is not accounted for by the O(1) work left on
// this path. It is registered with its number; that reading's section 5 names
// one unproved candidate OUTSIDE this function and says what the leg could not
// separate. This comment claims nothing more.
// See IpmSolver::set_iteration_callback.
// ---------------------------------------------------------------------------
void hven::detail::IpmSolverImpl::fire_iteration_event(const std::vector<IpmIterate> &iters,
                                                       const Eigen::VectorXd &XSL,
                                                       const Eigen::VectorXd &RHS, double prim_obj,
                                                       LiveRecord which) {
    if (!this->iteration_callback_) {
        return;
    }
    const IpmIterate &iter = iters.back();
    // WHAT THIS CONSUMER DECLARED IT READS. Everything below the
    // guard is ATTACHED-ONLY preparation and it is O(n) per event -- the
    // scatter, the three unit maps, the folded bound price, the two constraint
    // blocks and the declared-diagnostics pass -- which is the LARGER PART of
    // the measured cost of attaching an observer to this engine, and the part
    // that scales with the problem. It is not the whole of it: see this
    // function's header note for the residual that survives kScalars and is
    // registered rather than explained. So it is prepared only when the mask
    // asks for it.
    //
    // THE VECTORS AND THE DIAGNOSTICS SHARE ONE BLOCK because the diagnostics
    // are computed FROM the declared vectors: a kDiagnostics-only mask still
    // runs the expansion, and hands out empty views at the end. A kScalars
    // mask runs none of it.
    const bool want_vectors =
        payload_requests(this->iteration_payload_, IterationPayload::kVectors);
    const bool want_diagnostics =
        payload_requests(this->iteration_payload_, IterationPayload::kDiagnostics);
    const bool want_constraints =
        payload_requests(this->iteration_payload_, IterationPayload::kConstraints);
    const bool want_sides =
        payload_requests(this->iteration_payload_, IterationPayload::kBoundMultipliers);

    const double scale = this->solve_obj_scale_;
    const double nan = std::numeric_limits<double>::quiet_NaN();

    // THE PROVENANCE GATE, the result's own. The evaluation this
    // event reads is the one THIS iteration took at the top of the loop, so
    // `cur_eval_prov_` describes it exactly. O(1), and it gates the objective
    // -- a SCALAR, delivered under every mask -- so it is read above the
    // payload block rather than inside it.
    const ExitEvalProvenance &prov = this->cur_eval_prov_;
    const bool restoration_contaminated =
        prov.restoration_active ||
        (this->restoration_ != nullptr && this->restoration_->is_active());
    // A restoration iterate has no caller-space rows or bound sides.
    const bool rows_out = want_constraints && !restoration_contaminated;
    const bool sides_out = want_sides && !restoration_contaminated;
    const bool want_declared = want_vectors || want_diagnostics || rows_out || sides_out;

    DeclaredPoint pt;
    if (want_declared) {
        pt = this->declared_point(XSL, RHS, this->bound_duals_, prov, restoration_contaminated,
                                  want_diagnostics, rows_out, sides_out);
    }
    Eigen::VectorXd &x_declared = pt.x;
    Eigen::VectorXd &lambda_e_declared = pt.lambda_e;
    Eigen::VectorXd &lambda_i_declared = pt.lambda_i;
    Eigen::VectorXd &z_declared = pt.z;
    const detail::DeclaredDiagnostics &diag = pt.diag;

    // THE VIEWS, or empty ones. `no_vector` is an empty Eigen::VectorXd that
    // allocates nothing, so an unrequested view binds to size-0 storage -- the
    // documented "not requested" shape.
    const Eigen::VectorXd no_vector;
    const Eigen::VectorXd &event_x = want_vectors ? x_declared : no_vector;
    // The multipliers in the problem's row space: composed (into the engine's
    // scratch) only when the vectors were asked for.
    if (want_vectors) {
        detail::compose_event_lambda(this->callback_rows_, lambda_e_declared, lambda_i_declared,
                                     this->event_lambda_scratch_);
    }
    const Eigen::VectorXd &event_lambda = want_vectors ? this->event_lambda_scratch_ : no_vector;
    const Eigen::VectorXd &event_z = want_vectors ? z_declared : no_vector;
    if (rows_out) {
        detail::compose_event_rows(this->callback_rows_, pt.x, pt.ce, pt.ci, this->event_g_scratch_,
                                   this->event_violation_scratch_);
    }
    const Eigen::VectorXd &event_g = rows_out ? this->event_g_scratch_ : no_vector;
    const Eigen::VectorXd &event_violation = rows_out ? this->event_violation_scratch_ : no_vector;
    const Eigen::VectorXd &event_z_lower = sides_out ? pt.z_lower : no_vector;
    const Eigen::VectorXd &event_z_upper = sides_out ? pt.z_upper : no_vector;

    // THE OBJECTIVE, UNDER THE RESULT'S OWN PROVENANCE RULE. `iter.prim_obj_` is NOT the caller's
    // objective at this
    // point on the SOE phase, which never evaluates the declared objective,
    // so the field still carries IpmIterate's initialised zero -- and a zero
    // objective would read as a measured one -- and while restoration is active
    // it carries the restoration subproblem's own objective (phi_prox), which
    // is not the caller's function at all. The RESULT reports the true declared
    // objective on both of those paths, but only because it EVALUATES for it
    // (assemble_objective at the exit); an event evaluates nothing, by
    // construction, so what it can honestly report there is NaN. Unmeasured is
    // NaN and never zero -- solver/solve_result.h's rule, applied to `f`.
    const bool objective_measured = prov.objective_bearing && !restoration_contaminated;
    const double f_declared = objective_measured ? prim_obj / scale : nan;

    // THROUGH THE BUILDER: the event's step members and `ipm` block are the record's.
    const IterationRecord record = this->make_live_record(iters, which);

    IterationEvent event{
        .iteration = static_cast<Index>(iter.iteration),
        .event_index = this->event_count_++,
        .recovering = restoration_contaminated,
        .f = f_declared,
        .stationarity = diag.stationarity,
        .feasibility = detail::combine_feasibility(diag.feasibility_e, diag.feasibility_i),
        .complementarity = diag.complementarity,
        .step_norm = record.step_norm,
        .elapsed_seconds =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - this->entry_time_)
                .count(),
        .x = event_x,
        .lambda = event_lambda,
        .z = event_z,
        .g = event_g,
        .row_violation = event_violation,
        .z_lower = event_z_lower,
        .z_upper = event_z_upper,
        .ipm = record.ipm,
        .sqp = std::nullopt,
    };
    // THROUGH THE IN-FLIGHT GUARD, so
    // that set_iteration_callback()/clear_iteration_callback() called from
    // INSIDE the callback are deferred to the statement after it returns rather
    // than destroying the callable during its own invocation. On a throw the
    // guard is dropped and the deferral is left standing; run_phase_sequence's
    // entry applies it before anything reads the callable again.
    this->callback_in_flight_ = true;
    CallbackAction action = CallbackAction::kContinue;
    try {
        action = this->iteration_callback_(event);
    } catch (...) {
        this->callback_in_flight_ = false;
        throw;
    }
    this->callback_in_flight_ = false;
    // BOTH PARKED KINDS. A callback may set the KKT HOOK as well
    // as itself, and such a call parks rather than taking the
    // direct branch -- so this is where it lands, one statement after the
    // invocation that made it, exactly as its own replacement does.
    this->apply_pending_iteration_callback();
    this->apply_pending_kkt_hook();
    if (action != CallbackAction::kContinue) {
        this->interrupt_requested_ = true;
        this->stop_return_best_ = action == CallbackAction::kStopReturnBest;
    }
}

void hven::detail::IpmSolverImpl::apply_pending_iteration_callback(bool at_solve_entry) {
    if (!this->pending_callback_.has_value()) {
        return;
    }
    // NOT MINE TO APPLY: a value parked by a SINK method belongs
    // to the next solve's entry, not to the statement after a callback
    // invocation that happens to run first. The entry call applies both kinds.
    if (this->pending_callback_at_entry_ && !at_solve_entry) {
        return;
    }
    this->iteration_callback_ = std::move(*this->pending_callback_);
    // THE MASK LANDS WITH THE CALLABLE. The two are parked at the
    // same statement in every setter, so applying one without the other would
    // hand the new consumer the previous one's payload.
    this->iteration_payload_ = this->pending_payload_;
    this->iteration_scope_ = this->pending_scope_;
    this->pending_callback_.reset();
    this->pending_payload_ = kDefaultIterationPayload;
    this->pending_scope_ = CallbackScope::kTopLevel;
    this->pending_callback_at_entry_ = false;
}

void hven::detail::IpmSolverImpl::apply_pending_kkt_hook(bool at_solve_entry) {
    if (!this->pending_kkt_hook_.has_value()) {
        return;
    }
    if (this->pending_kkt_hook_at_entry_ && !at_solve_entry) {
        return;
    }
    KktHook next = std::move(*this->pending_kkt_hook_);
    this->pending_kkt_hook_.reset();
    this->pending_kkt_hook_at_entry_ = false;
    // An EMPTY function is the deferred CLEAR: it disarms as well as clears,
    // exactly as clear_kkt_hook() does when it runs outside the hook.
    this->kkt_hook_enabled_ = static_cast<bool>(next);
    this->kkt_hook_ = std::move(next);
}

template <class Build> void hven::detail::IpmSolverImpl::emit_message(Build &&build) {
    if (TraceSink *const sink = this->trace_; sink != nullptr) {
        sink->on_message(build());
    }
}

void hven::detail::IpmSolverImpl::stamp_row(IpmIterate &row) const {
    row.recovering = this->cur_eval_prov_.restoration_active ||
                     (this->restoration_ != nullptr && this->restoration_->is_active());
    row.objective_bearing = this->cur_eval_prov_.objective_bearing;
}

void hven::detail::IpmSolverImpl::emit_iter(TraceSink &sink, const std::vector<IpmIterate> &iters,
                                            LiveRecord which) const {
    const IterationRecord record = this->make_live_record(iters, which);
    sink.on_iter(IterTraceEvent{record});
}

hven::IterationRecord
hven::detail::IpmSolverImpl::make_live_record(const std::vector<IpmIterate> &iters,
                                              LiveRecord which) const {
    // THE TERMINAL RECORD (12b-3): the last row's state, and as its step members the attempt
    // stored on that same row -- the attempt made FROM the point, which ended the phase.
    if (which == LiveRecord::kTerminal) {
        return this->make_iteration_record(iters.back(), &iters.back());
    }
    return this->make_iteration_record(iters.back(),
                                       iters.size() >= 2 ? &iters[iters.size() - 2] : nullptr);
}

// THE ONE BUILDER (12b): a record is the STATE at its point (`r`) and the STEP that reached
// it -- the step members `p`, the phase's previous row, stored for the step it took FROM its
// point. `p` is nullptr on a phase's first row, whose step members are all absent. A row's
// step members never describe the step leaving it.
hven::IterationRecord
hven::detail::IpmSolverImpl::make_iteration_record(const IpmIterate &r, const IpmIterate *p) const {
    const double scale = this->solve_obj_scale_;
    const bool recovering = r.recovering;
    // A line-searched step reached the point (the predecessor's step was committed as a step:
    // restoration dispatches, re-centres and a non-finite direction leave it NaN).
    const bool stepped = p != nullptr && !std::isnan(p->step_norm);
    IterationRecord rec;
    rec.iteration = r.iteration;
    rec.recovering = recovering;
    rec.tier = recovering ? IterationTier::kRestoration : IterationTier::kBarrier;
    if (recovering) {
        rec.f_recovery = r.prim_obj;
    } else if (r.objective_bearing) {
        rec.f = r.prim_obj / scale;
    }
    // Stationarity is unmeasured outside restoration in a solve-equations phase.
    rec.stationarity_caller = recovering || r.objective_bearing
                                  ? r.kkt_inf / scale
                                  : std::numeric_limits<double>::quiet_NaN();
    rec.feasibility_caller = hven::detail::nan_sticky_max(r.econ_inf, r.icon_inf);
    // `ipm.gradient_scaling`: the same rows divided by their factors (no-op off).
    if (const CallerUnitMeasures *m = this->caller_measures_of(r); m != nullptr) [[unlikely]]
        rec.feasibility_caller = m->feasibility;
    rec.complementarity_caller = r.barr_inf / scale;
    rec.stationarity = r.kkt_inf;
    rec.feasibility = hven::detail::nan_sticky_max(r.econ_inf, r.icon_inf);
    rec.complementarity = r.barr_inf;
    rec.rolled_back = r.rolled_back;
    rec.factorizations = r.factorizations_at_point;
    IpmIterationInfo row;
    IpmIterationDiagnostics diag;
    row.phase = this->trace_phase_;
    row.mu = r.mu_at_point / scale;
    diag.mu_internal = r.mu_at_point;
    diag.feasibility_eq = r.econ_inf;
    diag.feasibility_ineq = r.icon_inf;
    // Caller units, like every other price on the row (the result path divides by the same
    // objective scale the solve ran at).
    diag.max_multiplier_eq = r.max_e_mult / scale;
    diag.max_multiplier_ineq = r.max_i_mult / scale;
    // At THIS point, under the barrier parameter of the step taken FROM it (the next record's
    // `ipm.mu`): present only on a row a line-searched step left.
    if (!std::isnan(r.step_norm)) {
        diag.barrier_objective_next_mu = r.barr_obj;
    }
    if (p != nullptr) {
        // The factorization of the iteration that reached the point.
        rec.soc = p->soc;
        rec.watchdog = p->watchdog;
        row.regularization_primal = p->h_pert;
        diag.regularization_primal_total = p->h_pert_cum;
        row.regularization_dual = p->regularization_dual;
        if (p->h_facs >= 0) {
            row.inertia_corrections = p->h_facs;
        }
        if (p->prox_reg_primal >= 0.0) {
            diag.proximal_primal = p->prox_reg_primal;
        }
        if (p->p_pivots_observed) {
            diag.perturbed_pivots = p->p_pivots;
        }
        diag.eval_exceptions = p->eval_exceptions;
        if (p->first_rejection_iter >= 0) {
            diag.first_rejected_trial = p->first_rejection_iter;
        }
        if (p->theta_at_first_rejection >= 0.0) {
            diag.theta_first_rejected = p->theta_at_first_rejection;
        }
    }
    if (stepped) {
        rec.step_norm = p->step_norm;
        rec.accepted = p->accepted;
        row.alpha_primal = p->alpha_t * p->alpha_p;
        // Under the experimental `ipm.undamped_bound_multiplier_step` the multipliers moved by
        // alpha_d itself on a step that moved the point.
        row.alpha_dual = this->experimental_.undamped_bound_multiplier_step && p->alpha_t > 0.0
                             ? p->alpha_d
                             : p->alpha_t * p->alpha_d;
        diag.alpha_scale = p->alpha_t;
        diag.alpha_primal_boundary = p->alpha_p;
        diag.alpha_dual_boundary = p->alpha_d;
        row.line_search_trials = p->ls_iters;
        diag.merit = p->merit_val;
        diag.merit_penalty_1 = p->pen_par1;
        diag.merit_penalty_2 = p->pen_par2;
    }
    rec.ipm = row;
    rec.diagnostics.ipm = diag;
    return rec;
}

/// `Eigen::ComputationInfo` -> the schema's named vocabulary.
///
/// FILE-LOCAL, and it lives here rather than beside the enum because this is
/// the one place the two vocabularies meet: `core/solver_status.h` must not
/// name an Eigen type, and nothing outside this engine records an Eigen
/// computation status at all.
static hven::IpmKktFactorStatus ipm_kkt_factor_status(Eigen::ComputationInfo info) {
    switch (info) {
    case Eigen::Success:
        return hven::IpmKktFactorStatus::kSuccess;
    case Eigen::NumericalIssue:
        return hven::IpmKktFactorStatus::kNumericalIssue;
    case Eigen::NoConvergence:
        return hven::IpmKktFactorStatus::kNoConvergence;
    case Eigen::InvalidInput:
        return hven::IpmKktFactorStatus::kInvalidInput;
    }
    // Eigen declares exactly those four; anything else is a value this build
    // does not know, reported as the status the old console printed for
    // everything that was not NumericalIssue.
    return hven::IpmKktFactorStatus::kInvalidInput;
}

// IpmTiming's one writer of the derived timing (its declaration says why it is stored).
namespace hven {
struct IpmTimingWriter {
    static void store_other_seconds(IpmTiming &tm) {
        tm.other_seconds_ = tm.total_seconds - tm.preprocessing_seconds - tm.kkt_seconds -
                            tm.evaluation_seconds - tm.print_seconds;
    }
};
} // namespace hven

Eigen::VectorXd hven::detail::IpmSolverImpl::alg_impl(AlgorithmMode algmode, IpmBarrierMode barmode,
                                                      IpmLineSearchMode lsmode, double obj_scale,
                                                      double MuI, Eigen::Ref<Eigen::VectorXd> xsl) {
    Eigen::VectorXd XSL = xsl;
    Eigen::VectorXd RHS(this->kkt_dim_);
    Eigen::VectorXd DXSL(this->kkt_dim_);
    Eigen::VectorXd RHS2(this->kkt_dim_);
    Eigen::VectorXd PGX(this->primal_vars_);

    // Per-phase: `ipm.phase.exit` reports this phase's factorization status, so
    // a status left over from an earlier phase in the sequence must not leak
    // in. THIS RESET IS WHAT MAKES `kkt_factor_status` A PER-PHASE FACT; the event's doc, the
    // console's comment and
    // schema section 4.18 all say so.
    this->phase_kkt_info_ = Eigen::Success;
    this->phase_prox_primal_.reset();
    this->phase_prox_dual_.reset();
    // Fresh phase: re-probe rank rather than inheriting the previous phase's
    // degeneracy diagnosis.
    this->dc_latched_ = false;
    this->ic_delta_last_ = 0.0;
    // Fresh phase, fresh provenance: a phase that returns
    // before evaluating anything must not leave the PREVIOUS phase's
    // provenance standing beside this phase's right-hand side.
    this->cur_eval_prov_ = ExitEvalProvenance{};
    this->best_eval_prov_ = ExitEvalProvenance{};
    // Fresh phase, no restoration episode yet: a stash from an earlier phase is
    // never the entry point of this one.
    this->resto_stash_.valid = false;
    // A restoration phase never outlives the solve phase it began in, but an exception can end
    // one without its exit: its tightened tolerances and acceptance-history mu are dropped here,
    // also for a solve with no restoration (whose phase-boundary reset skips them).
    this->resto_tol_factor_ = 1.0;
    this->resto_history_mu_valid_ = false;

    Eigen::VectorXd Temp(this->kkt_dim_);

    // Reserve-once: bind to persistent member scratch instead of a fresh empty
    // local, so repeated alg_impl calls (one per phase) don't re-allocate from
    // scratch when opts_.return_best is enabled.
    Eigen::VectorXd &BestXSL = this->best_xsl_scratch_;
    Eigen::VectorXd &BestRHS = this->best_rhs_scratch_;
    this->declared_bound_measures_.clear();
    double BestCriteriaVal = 1.0e10;
    // The best iterate's own row, kept with it: a restoration's entry point is recorded before the
    // entry, and the row the table keeps for it is written after.
    IpmIterate best_row;
    // Whether common.return_best substitutes the best iterate for an exit whose raw verdict
    // is @p raw: the shared rule over the RESOLVED status, so an exit that
    // reports kInfeasible, kInterrupted or a status outside the mode never does.
    // An exit that reports kAcceptable says the RETURNED point meets the acceptable tolerances, and
    // the best iterate is ordered by violation and objective alone: it replaces the iterate the
    // acceptable test read only when it meets them itself. One reading (iterate_acceptable, the
    // exits' own predicate) decides: the label says that the returned point meets the tier, not
    // how many consecutive iterates of the walk did (termination.acceptable_iterations).
    bool best_acceptable = false;
    const auto rb_applies = [this, &best_acceptable](SolveStatus raw) {
        const SolveStatus status = detail::resolve_ipm_phase_status(raw, this->last_stop_reason_);
        return detail::return_best_applies(opts_.common.return_best, status) &&
               (status != SolveStatus::kAcceptable || best_acceptable);
    };
    // Whether one of the three return_best_ sites below actually substituted
    // the best pair for the last one. Read by the objective
    // assembly at this function's tail, which must report the BEST iterate's
    // objective when it did.
    bool best_substituted = false;
    // Whether the phase's last iteration entered a restoration before its step (a feasibility
    // phase's stall): the entry dropped that iteration's row, the returned point's own.
    bool entry_dropped_row = false;
    // Whether a callback's kStopReturnBest replaced the pair with the best
    // iterate: the restoration-entry stash then does not.
    bool stop_best_applied = false;
    // Whether a token stop inside restoration replaced the pair with the
    // restoration-entry stash. Read at the result assembly below.
    bool stash_exit = false;
    // Whether a finite best iterate was recorded by this phase (set where the
    // tracker runs). Read by the non-finite abort exit: with return_best on it
    // returns that iterate in full, and without one it returns the failed point.
    bool best_recorded = false;

    // THE TRUE OBJECTIVE WHERE A RESTORATION OR FEASIBILITY PHASE STANDS. Those phases do not
    // measure it, so the exits below do, at a point already reached: a failure there has no step
    // to roll back. It reads NaN, is counted once, and failed_primals_ keeps the model from being
    // asked again at the point whose evaluation failed last. The mark is that point's: where a
    // best or a stashed iterate replaces it, the replacement is asked for.
    const auto phase_objective = [&](ConstEigenRef<Eigen::VectorXd> primals) {
        if (this->failed_primals_.size() > 0 && this->failed_primals_ == primals) [[unlikely]]
            return std::numeric_limits<double>::quiet_NaN();
        const double f = this->measure_phase_objective(obj_scale, primals);
        if (!detail::is_finite(f)) [[unlikely]]
            this->failed_primals_ = primals;
        return f;
    };
    // The objective a restoration's return is tested with and hands back. A feasibility phase
    // carries no objective: its reference pair and the filter it returns to hold 0 there, and the
    // model is not asked.
    // The value is kept: where the return spends the phase's last iteration, it is the returned
    // point's.
    double return_f = std::numeric_limits<double>::quiet_NaN();
    const auto return_objective = [&](ConstEigenRef<Eigen::VectorXd> primals) {
        return_f = algmode == AlgorithmMode::kOpt ? phase_objective(primals) : 0.0;
        return return_f;
    };
    // The last iterate as a return_best exit below replaced it, kept only where the returned
    // point's objective is still to be measured: when that measurement fails, the exit returns
    // the last iterate and not the best one.
    struct ReplacedIterate {
        bool valid = false;
        Eigen::VectorXd xsl;
        Eigen::VectorXd rhs;
        BoundDualState bound_duals;
        Eigen::VectorXd slack_relaxation;
        ExitEvalProvenance prov;
    } replaced;
    const auto keep_replaced_iterate = [&] {
        if (algmode == AlgorithmMode::kOpt &&
            !(this->restoration_ && this->restoration_->is_active()))
            return;
        replaced.valid = true;
        replaced.xsl = XSL;
        replaced.rhs = RHS;
        replaced.bound_duals = this->bound_duals_;
        replaced.slack_relaxation = this->slack_relaxation_;
        replaced.prov = this->cur_eval_prov_;
    };

    // THE NON-FINITE STEP ROLLBACK'S STATE (see the committed point's
    // evaluation at the top of the loop). The snapshot is the iterate a step
    // was committed from -- the point, its bound multipliers, the slack-bound
    // relaxations, the step fraction and the cap it was taken under -- valid
    // only for the step just committed and only off restoration: anything
    // else that moves the iterate (a restoration entry or return) invalidates
    // it. step_cap scales every step after a rollback until a step that MOVED
    // the point is followed by a screened evaluation of that point
    // (cap_reset_pending); it is 1 otherwise.
    Eigen::VectorXd rollback_xsl;
    Eigen::VectorXd rollback_z_lower;
    Eigen::VectorXd rollback_z_upper;
    // The slack-bound relaxations as the step found them (experimental `ipm.slack_reset_rule` 2),
    // saved by the commit only when it relaxes a bound (rollback_relaxation_saved): the completed
    // residual g + s - relax of the restored point is then the one it was accepted with. Empty
    // when the solve had relaxed nothing yet; restored by swap.
    Eigen::VectorXd rollback_slack_relaxation;
    // The other point of a watchdog revert (exchange_watchdog_points); sized only under the option.
    Eigen::VectorXd watchdog_other_xsl;
    BoundDualState watchdog_other_duals;
    Eigen::VectorXd watchdog_other_relaxation;
    bool rollback_relaxation_saved = false;
    double rollback_alpha = 0.0;
    double rollback_cap = 1.0;
    bool rollback_valid = false;
    // THE TINY-STEP RULE'S STATE (W&B 2006 §3.9; experimental `ipm.line_search_alpha_min` only,
    // never moved off): the run of consecutive iterations that took a tiny step, and the request
    // the second of them leaves for the next barrier update (reduce mu; at its floor, stop).
    int tiny_step_run = 0;
    bool tiny_step_pending = false;
    double step_cap = 1.0;
    bool cap_reset_pending = false;
    // The floor is the line search's own smallest fraction: off, backtrack_divisor to the power
    // max_line_search_backtracks (the v0.2.0 two-trial ladder); under the experimental
    // `ipm.line_search_alpha_min` the ladder accepts steps down to its minimum step, so the floor
    // is the smallest minimum step any strategy reports (kLineSearchAlphaMinFloor) -- a rollback
    // of an accepted rung below the old floor is a rollback, not a phase end.
    const double step_cap_floor = this->experimental_.line_search_alpha_min
                                      ? kLineSearchAlphaMinFloor
                                      : std::pow(1.0 / opts_.advanced.backtrack_divisor,
                                                 opts_.advanced.max_line_search_backtracks);

    double mu = MuI;

    // Create KktVector views over the working vectors
    KktVector v_xsl = kkt_view(XSL);
    KktVector v_rhs = kkt_view(RHS);
    // v_dxsl / v_temp: the former view over DXSL and the PROBE-predictor view
    // (Temp = XSL + DXSL -> mpc_mu) moved into ClassicAdaptiveGovernor, which
    // rebuilds them internally from the raw DXSL/Temp blocks; no alg_impl
    // caller remains.

    // References-only view of this solver, passed to the
    // step-length mechanism (mechanism_) at its call sites below. Built once
    // here (dims/settings/scratch are stable for the solve); it must not
    // outlive this alg_impl frame or the IpmSolver members it references.
    SolverContext ctx{this->nlp_,
                      this->kkt_sol_,
                      this->opts_,
                      this->primal_vars_,
                      this->slack_vars_,
                      this->equal_cons_,
                      this->inequal_cons_,
                      this->kkt_dim_,
                      this->stli_scratch_,
                      this->declaration_primals_scratch_,
                      this->restoration_.get(),
                      &this->eval_error_log_,
                      this->bounds_,
                      &this->bound_duals_,
                      &this->nested_ls_};
    // The experimental minimum-step ladder (`ipm.line_search_alpha_min`, on by default since 0.2.1;
    // an unset key is off under kClassicMerit) and the report the main step's ladder leaves for
    // the line-search counters below.
    ctx.alpha_min_ladder_ = this->experimental_.line_search_alpha_min;
    // The experimental free-mode centring safeguard (`ipm.free_mu_sigma_min`, default 0 = off).
    ctx.free_mu_sigma_min_ = this->experimental_.free_mu_sigma_min;
    // Whether this phase's tests also read the caller's units: the problem is scaled by
    // `ipm.gradient_scaling`, or by objective_scale in a phase that carries the objective (the
    // measures of a phase that solves the equations do not carry the factor).
    this->caller_units_tested_ = this->grad_scaling_.active ||
                                 (algmode == AlgorithmMode::kOpt && this->solve_obj_scale_ != 1.0);
    // The barrier floor's caller-unit complementarity term.
    if (this->caller_units_tested_) [[unlikely]]
        ctx.mu_floor_compl_tol_ = kCallerComplInfTol * std::abs(this->solve_obj_scale_);
    // The experimental barrier model slope (`ipm.barrier_model_slope`, on by default since 0.2.1;
    // an unset key is off under kClassicMerit).
    ctx.barrier_model_slope_ = this->experimental_.barrier_model_slope;
    // The experimental slack completion rule (`ipm.slack_reset_rule`, 2 = kNone by default since
    // 0.2.1; an unset key is 0 = kReset, the v0.2.0 rule, under kClassicMerit).
    ctx.slack_reset_rule_ = this->slack_reset_rule();
    // The fraction to the boundary (re-set after every barrier update; see fraction_to_boundary).
    ctx.fraction_to_boundary_ = this->fraction_to_boundary(mu);
    ctx.slack_relaxation_ = this->slack_relaxation();
    ctx.slack_relaxation_store_ = &this->slack_relaxation_;
    // Under the minimum-step ladder a second-order correction runs inside the main ladder, right
    // after its first trial (W&B 2006 A-5.4 to A-5.10), not after the whole ladder.
    if (this->experimental_.line_search_alpha_min && this->soc_link_ != nullptr) {
        ctx.early_soc_ = this->soc_link_;
        ctx.early_soc_steps_ = &this->result_.counters.soc_steps;
    }
    LineSearchLadderReport ladder_report;
    ctx.ladder_report_ = &ladder_report;

    // Windowed sustained-worsening detector for the feasibility-only stage (see
    // feasibility_stall.h). Consulted only when a restoration strategy is
    // configured and inactive; the default path never observes it. Per-phase
    // lifetime, like every other alg_impl-local mode state.
    FeasibilityStallDetector feas_stall;

    hven::detail::Timer Runtimer;
    hven::detail::Timer Funtimer;
    hven::detail::Timer QPtimer;
    hven::detail::Timer CBtimer; // Callback time falls into misc_time_ implicitly (misc = total -
                                 // pre - kkt - func - print)
    hven::detail::Timer Printtimer;

    double Hpert0 = opts_.advanced.inertia_correction_initial;
    // Persistent primal base shift ρ_k for the proximal_regularization inertia
    // mode. Per-phase lifetime, exactly like the ladder's Hpert0/FirstPert
    // warm-start memory (one alg_impl call = one phase; NOT reset at restoration
    // episode entry/exit, which run in-phase). Initialized at the
    // Cipolla–Gondzio floor; dead (never read) on the classic path.
    double rho_k = hven::detail::kProxRegFloor;
    // Last shifts actually applied at a factorization this phase (sentinel -1
    // until the first factorized iteration). The convergence probe appended to
    // `iters` on a converged exit never factorizes, so the trailing history
    // entry does NOT carry the final applied shifts -- these locals do.
    double last_prox_primal = -1.0;
    double last_prox_dual = -1.0;
    std::vector<IpmIterate> iters;
    iters.reserve(this->effective_max_iters_);
    SolveStatus ExitCode = SolveStatus::kIterationLimit;

    // THE POINT AN EXCEPTION INTERRUPTS. An exception that escapes this
    // phase -- a user callback's own, never an EvaluationError at a trial point,
    // which the catch sites absorb -- unwinds through this frame; the recorder's
    // destructor sees it in flight and records the committed iterate XSL holds
    // (trial points live in RHS2/Temp, never in XSL) and the rows this phase
    // took, while both are still alive. No work on the normal path: the
    // destructor compares two exception counts and returns.
    struct InterruptedPointRecorder {
        IpmSolverImpl &self;
        const Eigen::VectorXd &xsl;
        const std::vector<IpmIterate> &rows;
        int exceptions_at_entry = std::uncaught_exceptions();
        ~InterruptedPointRecorder() {
            if (std::uncaught_exceptions() > exceptions_at_entry)
                self.record_interrupted_point(xsl, static_cast<Index>(rows.size()));
        }
    } interrupted_point_recorder{*this, XSL, iters};
    bool FirstPert = true;

    // Feasibility-restoration obj_val_ override. Dead on the default path
    // (never set true unless restoration_ is non-null). Three terminal
    // restoration exits leave the loop with the last-filled
    // iters.back().prim_obj_ still at φ_prox (the proximal objective
    // substituted while restoration was active): the nested mode's in-loop
    // "converged to a locally infeasible point" break, the proximal mode's
    // equivalent in-loop break, and the post-loop max-iters/DIVERGING-while-
    // active catch-all. All three record the true objective (re-evaluated via
    // build_restoration_exit_measures) here so the unconditional algmode==OPT
    // obj_val_ assignment below the main loop can be corrected afterward,
    // once, in a single place.
    bool restoration_was_active = false;
    double restoration_true_obj = 0.0;
    // Whether the phase would have ended kInfeasible, and the solve had evaluated a feasible point.
    bool feasible_point_seen = false;
    // Whether the phase would have ended kInfeasible, and confirms_local_infeasibility refused.
    bool unconfirmed = false;

    Runtimer.start();
    // The loop index is hoisted so the post-loop cap door below can tell
    // EXHAUSTION (i == max_iters_) from any of the three outer breaks, which all
    // leave with i <= max_iters_ - 1. Nothing else after the loop reads it.
    // Terminal records emitted this phase (0 or 1; see the loop tail): the history gets one
    // more record than `iters` exactly when the trace and the event stream did.
    Index terminal_rows = 0;
    int i = 0;
    // Offers the iterate of the table's last row to the best-iterate tracker, and keeps its row and
    // its reading by the acceptable tier where it is recorded.
    const auto offer_last_row = [&] {
        if (!this->track_best_iterate(iters, i, XSL, RHS, BestCriteriaVal, best_recorded))
            return;
        best_row = iters.back();
        best_acceptable = this->iterate_acceptable(best_row);
    };
    // A RESTORATION'S ENTRY, from every door. The point it is entered from is an iterate like any
    // other, but the tracker is suspended by the end of its iteration: it is offered here, before
    // the entry changes the measure of the rows and the multipliers. `row` holds the original
    // problem's residuals from the top of the iteration. A door after the factorization sees the
    // mu-form bound terms in the primal block; the tracker keeps the form an iteration's top
    // builds.
    const auto enter_restoration = [&](const IpmIterate &row, double prim_obj, double barr_obj,
                                       double theta) {
        if (this->best_tracking_armed()) {
            if (this->bounds_)
                v_rhs.prim_grad().swap(this->bound_grad_scratch_);
            iters.push_back(row);
            offer_last_row();
            iters.pop_back();
            if (this->bounds_)
                v_rhs.prim_grad().swap(this->bound_grad_scratch_);
        }
        this->dispatch_restoration_entry(XSL, RHS, prim_obj, barr_obj, mu, theta, feas_stall, row,
                                         true);
    };
    // THE LAST POINT AS A CANDIDATE. The tracker scores a point at the end of the iteration that
    // starts from it. Where a phase spends its last iteration on a restoration's return, or on a
    // restoration's entry before that iteration's step, the point it stands on starts none, so it
    // is offered here, by the tracker's own order and from a row filled as every other
    // candidate's: otherwise return_best could give up the better point. A point whose objective
    // cannot be evaluated is no candidate; a feasibility phase orders by the violation alone and
    // measures the objective only of a point that would be returned.
    bool last_point_best = false;
    double last_f = std::numeric_limits<double>::quiet_NaN();
    IpmIterate last_point_row;
    const auto last_point_improves = [&](const IpmIterate &row) {
        const double violation = this->tested_feasibility(row);
        if (!this->best_tracking_armed() || !detail::is_finite(violation) ||
            (best_recorded &&
             !detail::best_improves(violation, row.prim_obj, BestCriteriaVal,
                                    this->best_prim_obj_scratch_, opts_.common.feasibility_tol)))
            return false;
        if (algmode != AlgorithmMode::kOpt && !rb_applies(SolveStatus::kIterationLimit))
            return true;
        last_f = algmode == AlgorithmMode::kOpt ? row.prim_obj : phase_objective(v_xsl.primals());
        return detail::is_finite(last_f);
    };
    const auto record_last_point = [&](const IpmIterate &row) {
        // The row is not one of the phase's iterations: it is in the table for the tracker alone.
        iters.push_back(row);
        offer_last_row();
        iters.pop_back();
        last_point_row = row;
        last_point_best = true;
    };

    for (; i < this->effective_max_iters_; i++) {
        IpmIterate Citer;
        Citer.iteration = i;
        // WHICH ITERATION A MESSAGE BELONGS TO. `factor_impl`
        // raises three of the eleven message kinds and does not see `i` at all;
        // this one store per iteration is what lets those events carry it
        // without an instrumentation parameter in that function's signature.
        // Cleared below the loop, so a message raised outside an iteration
        // reports the absence rather than the last iteration's number.
        this->trace_iter_ = i;

        double avgcomp = 0;
        double mincomp = 0;
        double maxcomp = 0;
        double alpha = 1.0;
        double alphap = 1.0;
        double alphad = 1.0;

        double prim_obj = 0;
        double barr_obj = 0;

        // Evaluate NLP and build barrier terms
        Funtimer.start();

        // THE COMMITTED POINT'S EVALUATION, SCREENED. The line search
        // judged the step that reached this point on its objective and
        // constraint values alone; the derivatives are first evaluated here. A
        // non-finite value anywhere in this evaluation -- objective, gradient,
        // constraints, Jacobian or Hessian -- or an EvaluationError thrown by the
        // model, makes the point un-evaluable, and the step that reached it is
        // REJECTED AFTER THE FACT, as the SQP engine's non-finite step rollback
        // does: the previous iterate, its bound multipliers and the slack-bound
        // relaxations it was accepted with are restored, the acceptance
        // strategy gives back what accepting the step registered, the
        // next step is capped below the rejected one (step_cap), and the
        // iteration runs again from the restored point.
        //
        // BOUNDED. A rollback sets the cap to cap * alpha / backtrack_divisor,
        // where cap and alpha are the rolled-back step's, so each rollback at
        // least divides the cap by backtrack_divisor. The cap returns to 1 only
        // once a step that moved the point is followed by a clean screen of the
        // point it reached; alpha = 0 iterations in between leave it alone. So a
        // run of rollbacks with no such step between them reaches the floor --
        // the line search's own smallest fraction, backtrack_divisor to the
        // power max_line_search_backtracks (under the experimental
        // `ipm.line_search_alpha_min`, kLineSearchAlphaMinFloor) -- within
        // max_line_search_backtracks rollbacks (under the key, within
        // floor(ln(1e12) / ln(backtrack_divisor)) rollbacks: the caps run 1,
        // 1/divisor, ... down to the last power at or above 1e-12, the
        // 1 + floor(ln(1e12) / ln(backtrack_divisor)) rungs of a ladder at that
        // floor -- 39 rollbacks, caps 1 down to 2^-39, 40 rungs, at the default
        // divisor 2, where ln(1e12) / ln(2) = 39.86), and the rollback that would
        // cross it ends the phase instead.
        //
        // Where no rollback is possible -- the start point, a phase's first
        // iterate, an active restoration (or a point restoration just moved
        // to), the floor -- the phase ends kNumericalError at the point whose
        // evaluation failed (IpmPhaseStop::kNonFiniteStart /
        // kNonFiniteIterate), with its multipliers cleared: nothing at that
        // point is trusted. With IpmOptions::return_best on and a finite best
        // iterate recorded, the exit returns THAT iterate in full instead (x,
        // multipliers and every residual column, returned_best_iterate set);
        // with none recorded (the start, a phase's first iterate) it is the
        // failed point with returned_best_iterate false. An EvaluationError at
        // the solve's start point propagates.
        bool nonfinite_abort = false;
        // Whether the failure is the model's: false when the solver's own terms overflowed.
        bool model_failed = false;
        // Whether it was thrown: the assembly then wrote none of its outputs.
        bool evaluation_threw = false;
        // An entry failure init_impl left (a non-finite start-point evaluation
        // or a failed initial factorization) ends the phase at this, its first
        // iterate, whatever this evaluation finds.
        std::string entry_failure = std::move(this->pending_entry_failure_);
        this->pending_entry_failure_.clear();
        bool entry_factorization_failed = this->pending_entry_factorization_failed_;
        this->pending_entry_factorization_failed_ = false;
        const bool entry_slacks_unset = !entry_failure.empty() && !entry_factorization_failed;
        for (;;) {
            RHS.setZero();
            PGX.setZero();
            prim_obj = 0;
            std::string failure;
            model_failed = false;
            evaluation_threw = false;
            try {
                this->eval_nlp(algmode, obj_scale, XSL, prim_obj, PGX, RHS, this->kkt_sol_.matrix(),
                               mu);
                if (const char *quantity = this->nonfinite_quantity(prim_obj, PGX, RHS);
                    quantity != nullptr) [[unlikely]] {
                    model_failed = this->solver_diagonals_finite();
                    failure = std::string("non-finite ") + quantity +
                              (this->solve_at_start_ ? " at the start point"
                                                     : fmt::format(" at iteration {}", i));
                }
            } catch (const EvaluationError &e) {
                if (this->solve_at_start_)
                    throw;
                model_failed = true;
                evaluation_threw = true;
                failure = fmt::format("EvaluationError at iteration {}: {}", i, e.what());
            }
            if (!entry_failure.empty()) [[unlikely]] {
                // This evaluation's own failure, when it has one, names the exit.
                entry_factorization_failed = entry_factorization_failed && failure.empty();
                // The initialization evaluates without the solver's own diagonals: its failure is
                // the model's, unless it is the factorization's.
                model_failed = model_failed || (failure.empty() && !entry_factorization_failed);
                this->stop_detail_ =
                    failure.empty() ? std::move(entry_failure) : std::move(failure);
                nonfinite_abort = true;
                break;
            }
            if (failure.empty()) [[likely]] {
                // From here on a failure at the start point is contained too: an iteration that
                // takes no step (every trial rejected) evaluates the same point again.
                this->solve_at_start_ = false;
                // A clean screen of a point a step moved to: the cap is spent.
                if (cap_reset_pending) {
                    step_cap = 1.0;
                    cap_reset_pending = false;
                }
                break;
            }
            const double next_cap =
                rollback_cap * rollback_alpha / opts_.advanced.backtrack_divisor;
            if (!rollback_valid || next_cap < step_cap_floor) {
                if (rollback_valid)
                    failure += "; the step to it could not be rolled back (step cap floor)";
                this->stop_detail_ = std::move(failure);
                nonfinite_abort = true;
                break;
            }
            // Roll back: the restored point was evaluated finite once already.
            this->eval_error_log_.record(failure + "; the step to it was rolled back");
            rollback_valid = false;
            cap_reset_pending = false;
            XSL = rollback_xsl;
            if (this->bounds_) {
                this->bound_duals_.z_lower_ = rollback_z_lower;
                this->bound_duals_.z_upper_ = rollback_z_upper;
            }
            if (rollback_relaxation_saved) [[unlikely]] {
                this->slack_relaxation_.swap(rollback_slack_relaxation);
                ctx.slack_relaxation_ = this->slack_relaxation();
                rollback_relaxation_saved = false;
            }
            this->acceptance_->retract_last_acceptance();
            ++this->result_.counters.nonfinite_step_rollbacks;
            Citer.rolled_back = true;
            step_cap = next_cap;
        }
        // THE PROVENANCE OF WHAT THAT CALL JUST WROTE, taken
        // HERE because here is where the two facts live: which algmode ran,
        // and whether the restoration seam was substituting for the declared
        // objective and constraint rows at the time. See ExitEvalProvenance's
        // own note (ipm_solver.h) for what each flag decides. Above the abort, whose
        // point it describes too: an evaluation that threw wrote nothing.
        const bool resto_active = this->restoration_ != nullptr && this->restoration_->is_active();
        const bool nested_resto_active = resto_active && this->restoration_->is_nested();
        this->cur_eval_prov_.has_eval = !evaluation_threw;
        this->cur_eval_prov_.objective_bearing = (algmode == AlgorithmMode::kOpt) && !resto_active;
        this->cur_eval_prov_.restoration_active = resto_active;
        this->cur_eval_prov_.at_returned_point = true;
        this->cur_eval_prov_.substituted = false;

        if (nonfinite_abort) [[unlikely]] {
            // THE PHASE ENDS HERE, kNumericalError, at the point XSL holds: the
            // point whose evaluation failed. Its multipliers are cleared, as on
            // the SQP engine's non-finite exit, because nothing measured at the
            // point is trusted (a best iterate replaces the whole pair below).
            // The row and the right-hand side describe that pair: what this
            // evaluation measured, NaN where it was not finite. Nothing is
            // evaluated again, factorized or stepped from it.
            if (this->equal_cons_ > 0)
                v_xsl.eq_lmults().setZero();
            if (this->inequal_cons_ > 0)
                v_xsl.iq_lmults().setZero();
            if (this->bounds_) {
                this->bound_duals_.z_lower_.setZero();
                this->bound_duals_.z_upper_.setZero();
            }
            constexpr double unmeasured = std::numeric_limits<double>::quiet_NaN();
            if (evaluation_threw) {
                // Nothing the model returned at this point reached the engine: unmeasured, not 0.
                prim_obj = unmeasured;
                RHS.setConstant(unmeasured);
            } else {
                // At zero multipliers the Lagrangian's gradient is the objective's.
                v_rhs.prim_grad() = PGX;
                if (this->inequal_cons_ > 0 && !nested_resto_active) {
                    // An initialization that failed left its slacks at a constant: its own rule.
                    if (entry_slacks_unset)
                        v_xsl.slacks() = (-v_rhs.iq_cons()).cwiseMax(opts_.bound_push);
                    // g(x) completed to g(x) + s, as below: every reader takes s out again.
                    this->apply_reset_slacks(v_xsl.slacks(), v_rhs.iq_cons());
                }
            }
            Funtimer.stop();
            this->fill_residual_info(algmode, v_xsl, v_rhs, prim_obj, Citer);
            if (evaluation_threw) {
                // A nested phase measures its rows from its own copy, which is of the last point.
                if (this->equal_cons_ > 0)
                    Citer.econ_inf = unmeasured;
                if (this->inequal_cons_ > 0)
                    Citer.icon_inf = unmeasured;
            }
            Citer.mu = mu;
            Citer.factorizations =
                this->lifetime_factorize_count() - this->factorizations_at_entry_;
            Citer.factorizations_at_point = Citer.factorizations;
            Citer.mu_at_point = mu;
            iters.push_back(Citer);
            // The exits below never ask the model for its objective at this point.
            if (model_failed)
                this->failed_primals_ = v_xsl.primals();
            if (rb_applies(SolveStatus::kNumericalError) && best_recorded) {
                // RETURN_BEST ON AND A FINITE BEST ITERATE RECORDED: it is
                // returned in full, as on every other non-optimal exit -- the
                // point, its multipliers and every residual column are the
                // best iterate's, and returned_best_iterate says so. The failed
                // point and its evaluation are not what the result describes.
                XSL = BestXSL;
                RHS = BestRHS;
                this->bound_duals_ = this->best_bound_duals_scratch_;
                this->slack_relaxation_ = this->best_slack_relaxation_scratch_;
                ctx.slack_relaxation_ = this->slack_relaxation();
                this->cur_eval_prov_ = this->best_eval_prov_;
                this->cur_eval_prov_.substituted = true;
                best_substituted = true;
            }
            // Else nothing to return but the failed point (the start, a phase's
            // first iterate, or return_best off): no best-iterate claim.
            if (entry_factorization_failed) {
                // kNumericalError with no reason of its own, as a singular KKT
                // system is; the message carries what failed. The phase-entry
                // reset cleared the record the initial factorization wrote.
                this->last_stop_reason_ = IpmPhaseStop::kNone;
                this->phase_kkt_info_ = this->kkt_sol_.info();
            } else {
                this->last_stop_reason_ = this->solve_at_start_ ? IpmPhaseStop::kNonFiniteStart
                                                                : IpmPhaseStop::kNonFiniteIterate;
                // A point the solve reached and could not go back from is one rejection; the
                // start point is not one (its failure is the status itself), nor is an overflow
                // in the solver's own terms.
                if (!this->solve_at_start_ && model_failed)
                    this->eval_error_log_.record(this->stop_detail_);
            }
            // The record pushed above is counted in `iterations`, so it owns one trace line
            // and one callback event like every other counted record. Below the return_best
            // substitution, so the event describes the point the phase returns.
            this->stamp_row(iters.back());
            if (TraceSink *const sink = this->trace_; sink != nullptr) {
                Printtimer.start();
                this->emit_iter(*sink, iters);
                Printtimer.stop();
            }
            if (this->iteration_callback_) {
                CBtimer.start();
                this->fire_iteration_event(iters, XSL, RHS,
                                           best_substituted ? this->best_prim_obj_scratch_
                                                            : iters.back().prim_obj);
                CBtimer.stop();
            }
            ExitCode = SolveStatus::kNumericalError;
            this->result_.status = ExitCode;
            break;
        }

        if (this->inequal_cons_ > 0) {
            // apply_reset_slacks completes the raw inequality residual g(x) into the
            // slack form g(x)+s (and resets negative slacks). The nested restoration
            // eval seam has ALREADY formed the condensed residual r̃ from the
            // slack-completed residual and written it into the iq RHS; running the
            // completion again here would add the slack a second time or (when r̃ is
            // negative) zero the row outright, destroying the elastic Newton
            // direction. Skip it while a nested restoration phase is active — the
            // slacks stay strictly positive through the elastic fraction-to-boundary
            // caps, so barrier_hessian/complementarity still consume valid slacks.
            if (!nested_resto_active) {
                // A restoration verdict reads the rows as evaluated: the completion does not
                // always leave g + s, so s cannot be taken out again.
                if (resto_active)
                    this->resto_ig_scratch_ = v_rhs.iq_cons();
                this->apply_reset_slacks(v_xsl.slacks(), v_rhs.iq_cons());
            } else if (this->slack_reset_rule() == SlackResetRule::kGrowOnly) [[unlikely]]
                this->nested_grow_slacks(XSL, RHS, mu);
            this->barrier_hessian(this->kkt_sol_.matrix(), v_xsl.slacks(), v_xsl.iq_lmults(), mu);
        }
        // The complementarity account and the barrier-parameter update below run
        // whenever there is ANY barrier term to drive -- inequality slacks or
        // variable bounds. The slack-reset and slack-Hessian work above stays
        // behind the narrower guard: those are about the slack block alone, and
        // there is no slack block here. Byte-identical off the bound path. Inside a nested phase
        // the elastic pairs are barrier terms too (has_barrier_terms).
        if (this->has_barrier_terms()) {
            this->complementarity(v_xsl.primals(), v_xsl.slacks(), v_xsl.iq_lmults(), avgcomp,
                                  mincomp, maxcomp);
            // avgcomp/mincomp feed the free-mode barrier-parameter oracle
            // (update_barrier below). This augmentation is load-bearing on every
            // path that reaches that oracle while a nested phase is active: the
            // monitored governor still consults it in its own guarded free mode,
            // where omitting the elastic pairs would let the oracle collapse mu.
            // Under a free (classic_adaptive) governor the in-phase update is
            // instead routed to update_barrier_monotone (which ignores these
            // aggregates); there the elastic complementarity that matters is the
            // copy folded into barr_inf_ via fill_residual_info, read by the
            // Fiacco-McCormick subproblem-convergence gate and converge_check. Dead
            // no-op off the nested path (original aggregates returned untouched).
            this->augment_complementarity_nested(
                avgcomp, mincomp, maxcomp,
                this->complementarity_pair_count(static_cast<int>(v_xsl.slacks().size())));
        }

        Funtimer.stop();
        // The test behind kInfeasible reads the Jacobian as evaluated: the hook may write into the
        // matrix, so the test's points are recorded before it runs, and where a restoration is
        // active, which may end at this iterate, a copy is kept.
        if (this->restoration_ && (i == 0 || (nested_resto_active && this->resto_first_iter_)))
            this->violation_reference_.record(this->kkt_sol_.matrix(), v_xsl.primals(), i == 0);
        std::optional<SpMatRM> pre_hook_kkt;
        if (this->kkt_hook_enabled_) {
            CBtimer.start();
            if (resto_active)
                pre_hook_kkt.emplace(this->kkt_sol_.matrix());
            // Set at the hand-out itself, not only trusted to have been set at
            // solve entry: kkt_hook_enabled_ is re-read every iteration, so
            // a hook armed mid-call (set_kkt_hook() called from inside the
            // shared iteration callback below, which nothing in the API forbids)
            // reaches
            // this statement with the entry assignment still false. Setting the
            // flag right beside the hand-out, unconditionally, is what makes "the
            // matrix was handed out => every subsequent factorization this call
            // verifies" true by construction regardless of when the callback was
            // armed -- this iteration's own upcoming factor_impl() included.
            // Nothing clears it again before the call ends (see
            // run_phase_sequence()'s entry assignment, the only reset site), so a
            // later clear_kkt_hook() cannot hand the skip back either.
            this->verify_kkt_pattern_for_solve_ = true;
            // THROUGH THE IN-FLIGHT GUARD.
            // clear_kkt_hook() assigns nullptr to this std::function, and
            // `TheVerdictOnTheGuardIsTakenOnceAtEntryAndHeldForTheCall` calls
            // it from INSIDE the hook -- destroying the running callable's
            // storage, and every capture in it, during its own invocation.
            // disable_early_callback() only flipped a flag and so was safe to
            // call there; the guard is what gives that safety back. On a throw
            // the guard is dropped and the deferral is left standing;
            // run_phase_sequence's entry applies it.
            this->kkt_hook_in_flight_ = true;
            try {
                this->kkt_hook_(i, obj_scale, XSL, prim_obj, PGX, RHS, this->kkt_sol_.matrix());
            } catch (...) {
                this->kkt_hook_in_flight_ = false;
                throw;
            }
            this->kkt_hook_in_flight_ = false;
            this->apply_pending_kkt_hook();
            this->apply_pending_iteration_callback();
            CBtimer.stop();
        }

        // Assemble KKT gradient and factorize with inertia correction
        QPtimer.start();
        v_rhs.prim_grad() += PGX;

        // RHS PRIMAL-BLOCK STAGING (native variable bounds). From here the
        // primal block holds grad f + J'lambda and NOTHING bound-related. That is
        // deliberate, and it is the same vector in three different roles this
        // iteration:
        //
        //   1. RESIDUAL. The convergence account wants the dual infeasibility
        //      grad f + J'lambda - z_L + z_U. It is never accumulated here --
        //      dual_infeasibility_inf() adds the z-form in scratch instead, at
        //      its consuming site (fill_residual_info, now).
        //   2. AFFINE NEWTON RIGHT-HAND SIDE. The PROBE predictor solve inside
        //      update_barrier() below is the mu = 0 system, whose condensed
        //      primal right-hand side is exactly grad f + J'lambda -- the bound
        //      terms cancel out at mu = 0, precisely as the slack block's
        //      predictor form (lambda, not lambda - mu/s) does. So the predictor
        //      needs no bound work at all, and gets none.
        //   3. CORRECTOR NEWTON RIGHT-HAND SIDE. The real step solve needs the
        //      mu-form, grad f + J'lambda - mu/(x-l) + mu/(u-x). It is installed
        //      just before that solve, at the barrier parameter the solve is
        //      formed at, and copied back out after the step is settled.
        //
        // Roles 1 and 3 disagree away from the central path, which is why the
        // mu-form lives in a bracket rather than being written once here.

        // Check convergence before factorizing the converged iterate: every
        // residual converge_check() consumes is now
        // fully determined -- kkt_inf_ reads prim_grad() (just updated above; the
        // barrier writes later this iteration target the *disjoint* dual_grad()
        // block, see hven::detail::KktVector::prim_grad()/dual_grad()
        // (include/hven/detail/ipm/kkt_vector.h) for their segment
        // boundaries), econ_inf_/icon_inf_ read eq_cons()/iq_cons() (set by
        // eval_nlp + apply_reset_slacks above, before this point), and barr_inf_ is
        // the complementarity(slacks, iq_lmults) computed above from XSL, which
        // itself is not written again until `XSL += alpha*DXSL` below this loop's
        // exit check -- i.e. strictly after this iteration's earliest possible
        // break. So converge_check() sees byte-identical residual inputs whether
        // it runs here or at its original post-line-search position: firing here
        // cannot change WHICH verdict is reached, it only skips the
        // factor+solve+line-search that a CONVERGED/ACCEPTABLE/DIVERGING iterate
        // never needed (that work only ever feeds `XSL += alpha*DXSL`, which those
        // three exit codes never reach).
        this->fill_residual_info(algmode, v_xsl, v_rhs, prim_obj, Citer);
        if (this->experimental_.primal_divergence_test) [[unlikely]]
            this->primal_amax_ =
                this->primal_vars_ > 0 ? v_xsl.primals().template lpNorm<Eigen::Infinity>() : 0.0;
        Citer.factorizations = this->lifetime_factorize_count() - this->factorizations_at_entry_;
        // The record's at-point facts (12b), kept beside the fields the step from this point
        // overwrites (`factorizations` below, `mu` by the barrier update).
        Citer.factorizations_at_point = Citer.factorizations;
        Citer.mu_at_point = mu;
        // The row's provenance AT the point (12b: `recovering` / the objective are state), stamped
        // when the point is measured -- the moment this iteration's event describes. An exit door
        // below re-stamps the row it ends on (with its event, after any substitution); the
        // ordinary step row keeps this stamp through its re-push, so a restoration entered DURING
        // the step from this point marks the record that step reaches, not this one.
        this->stamp_row(Citer);
        iters.push_back(Citer);
        SolveStatus PreExitCode = this->converge_check(iters);

        // Feasibility-restoration mode handling. Dead on the default path
        // (restoration_ is null). While active, the KKT gradient/objective this
        // iterate was evaluated under is the PROXIMAL one (the eval seam swapped
        // it), so a converge_check "converged/acceptable" verdict here means the
        // PROXIMAL subproblem converged, NOT that the true NLP is solved — it
        // must never be reported as a solve. Intercept before the early-exit
        // block below.
        if (this->restoration_ && this->restoration_->is_active()) {
            // Set by whichever arm below finds the restoration subproblem
            // converged/stalled at a still-infeasible point. Both arms then share
            // the single teardown-and-report block after the if/else: the arms
            // differ only in how θ is measured (nested reads the seam's saved raw
            // residuals; proximal reads the live KKT constraint block) and in
            // whether the stashed outer μ has to be restored — which the shared
            // block reads straight off is_nested(), since exit_restoration() has
            // not run yet at that point.
            bool locally_infeasible = false;
            // With locally_infeasible: the converged point is feasible within the phase's
            // failure threshold but refused by the outer acceptance test (nested phase only).
            bool restoration_failed = false;
            // With locally_infeasible: the converged point is feasible within the phase's failure
            // threshold, and the return was refused because its objective cannot be evaluated.
            bool resume_point_failed = false;
            double locally_infeasible_theta = 0.0;
            double locally_infeasible_threshold = 0.0;

            if (this->restoration_->is_nested()) {
                // Nested l1 restoration exit tests, in Ipopt RestoConvCheck::CheckConvergence's
                // order (Waechter & Biegler 2006 Sec. 3.3): first-iteration guard; then the
                // return test -- the kappa_resto reduction of the original infeasibility against
                // the ENTRY iterate (max-norm; Ipopt's original current iterate stays frozen at
                // the entry point during the phase) AND the outer acceptance strategy's
                // sufficient-reduction test on the original problem's measures (Ipopt
                // TestOrigProgress: the l1 theta and the barrier objective at the outer mu, in
                // the units of the restoration reference); only when the point is not yet
                // returnable, the subproblem's own convergence (stall at a feasible point,
                // or local infeasibility). θ_orig is the ORIGINAL-problem infeasibility (max-norm)
                // at the current point, from the seam's saved raw residuals
                // (resto_ec_/ic_scratch_, populated this iteration before the r̃ overwrite).
                const double theta_orig = this->original_infeasibility_inf();
                const double resto_failure_threshold =
                    kRestoFailureFeasibilityFactor * opts_.common.feasibility_tol;
                // The original measures cost one objective evaluation; taken only when the
                // kappa_resto test passes (Ipopt evaluates the original barrier objective only
                // then too), and reused by the return below, which only that test permits.
                ProgressMeasures orig;
                bool returnable = false;
                bool return_unmeasured = false;

                if (this->resto_first_iter_) {
                    // First phase iteration: no exit test, so the phase takes at least one step.
                    // Re-seed the entry baseline.
                    this->resto_first_iter_ = false;
                    this->resto_theta_orig_prev_ = theta_orig;
                    this->restoration_->note_iteration();
                    // The elastic variables close the violated rows at the entry, so this point can
                    // already pass the PHASE's convergence test. That says nothing about the
                    // original problem: the phase goes on, and its next point is classified below.
                    // More cautious than Ipopt 3.14, which on its first restoration iteration skips
                    // only the return test (first_resto_iter_) and still runs the subproblem's
                    // convergence test: a point that passes it there tightens the phase's
                    // tolerance or ends the phase as failed or locally infeasible, before any step.
                    // Such a point is the one the phase was entered at, and with loose tolerances
                    // it can pass although a step would reduce the violation.
                    if (PreExitCode == SolveStatus::kOptimal ||
                        PreExitCode == SolveStatus::kAcceptable)
                        PreExitCode = SolveStatus::kIterationLimit;
                } else if (PreExitCode == SolveStatus::kOptimal ||
                           PreExitCode == SolveStatus::kAcceptable ||
                           PreExitCode == SolveStatus::kIterationLimit) {
                    if (this->resto_ratchet_passes(theta_orig)) {
                        // An objective that cannot be evaluated refuses the return, and the phase
                        // goes on.
                        const double f_orig = return_objective(v_xsl.primals());
                        return_unmeasured = !detail::is_finite(f_orig);
                        if (!return_unmeasured) [[likely]] {
                            orig = this->nested_original_measures(f_orig, XSL);
                            returnable = this->acceptance_->is_infeasibility_sufficiently_reduced(
                                this->restoration_->reference(), orig);
                        }
                    }
                    // A converged subproblem whose point the return test refuses never resumes
                    // the original problem untested (Ipopt RestoConvergenceCheck, after
                    // CheckConvergence): within 1e2 times the phase tolerance the phase
                    // tightens its tolerances once by 1e-2 and continues; converged again
                    // within 1e2 times the (tightened) tolerance -- a feasible point the outer
                    // acceptance test refuses -- the phase fails (Ipopt
                    // RESTORATION_CONVERGED_TO_FEASIBLE_POINT, reported RESTORATION_FAILURE:
                    // here kStalled, kStageStalled); beyond it the point is a candidate for
                    // local infeasibility: the word is given only after the test of the
                    // violation has confirmed it (Ipopt LOCALLY_INFEASIBLE: kInfeasible,
                    // kRestorationLocallyInfeasible).
                    const bool converged = PreExitCode == SolveStatus::kOptimal ||
                                           PreExitCode == SolveStatus::kAcceptable;
                    if (!returnable && converged) {
                        const double phase_threshold =
                            resto_failure_threshold * this->resto_tol_factor_;
                        if (theta_orig <= phase_threshold && this->resto_tol_factor_ == 1.0) {
                            this->resto_tol_factor_ = kRestoToleranceTightening;
                            // The phase goes on: its converged verdict is not the solve's.
                            PreExitCode = SolveStatus::kIterationLimit;
                        } else {
                            locally_infeasible = true;
                            restoration_failed = theta_orig <= phase_threshold;
                            resume_point_failed = restoration_failed && return_unmeasured;
                            locally_infeasible_theta = theta_orig;
                            locally_infeasible_threshold = phase_threshold;
                        }
                    }
                    if (returnable) {
                        this->restoration_->note_iteration();
                        this->exit_feasibility_restoration_nested(XSL, orig, mu);
                        // (b) OF THE PROVENANCE RULE: this
                        // path re-anchors multipliers into XSL and goes round
                        // the loop again, so the right-hand side just
                        // evaluated no longer describes the iterate that would
                        // be returned if the loop is EXHAUSTED here. Marked
                        // stale; exit door 2 below measures that iterate.
                        this->cur_eval_prov_.at_returned_point = false;
                        iters.pop_back();
                        QPtimer.stop();
                        // The return moved the iterate (multipliers re-anchored):
                        // the snapshot no longer describes the step to it.
                        rollback_valid = false;
                        continue;
                    }
                    // Staying in restoration mode this iteration (the locally-infeasible
                    // teardown below counts its own iteration).
                    if (!locally_infeasible)
                        this->restoration_->note_iteration();
                }
                // DIVERGING while active falls through to the early-exit block below;
                // the post-loop teardown clears restoration before alg_impl returns.
            } else {
                ProgressMeasures cur;
                cur.infeasibility = this->constraint_violation_l1(v_rhs);
                cur.objective = prim_obj; // = φ_prox while active (set by the eval seam).
                cur.auxiliary = barr_obj;
                // Stall classification uses the FAILURE threshold (1e2 · tol), not
                // the far-stricter entry guard: a proximal-subproblem stall at
                // violation <= 1e2 · tol is the recoverable "reached a
                // (near-)feasible point" outcome, and only beyond it is local
                // infeasibility declared (see kRestoFailureFeasibilityFactor's
                // citation block in proximal_restoration.h).
                const double resto_failure_threshold =
                    kRestoFailureFeasibilityFactor * opts_.common.feasibility_tol;

                if (PreExitCode == SolveStatus::kOptimal ||
                    PreExitCode == SolveStatus::kAcceptable) {
                    const bool near_feasible = cur.infeasibility <= resto_failure_threshold;
                    const double f_exit = near_feasible ? return_objective(v_xsl.primals())
                                                        : std::numeric_limits<double>::quiet_NaN();
                    if (detail::is_finite(f_exit)) {
                        // Proximal subproblem converged AND the true constraints are
                        // near-feasible: leave restoration and resume the true
                        // objective. The same iterate is re-evaluated in optimality
                        // mode next iteration (the per-phase budget prevents cycling).
                        // notify_switch_to_optimality augments this pair into the
                        // restored OPTIMALITY filter/funnel, whose accumulated pairs
                        // are all true-objective-scale -- cur.objective (= φ_prox) is
                        // never valid there, so the true objective is re-evaluated at
                        // the live primals via the shared exit-measures helper.
                        // Count this exit iteration in the in-mode total (it was a
                        // feasibility-mode iterate; the stay-in-mode note_iteration
                        // below only counts iterations that keep going).
                        this->restoration_->note_iteration();
                        this->leave_restoration(this->build_restoration_exit_measures(
                                                    f_exit, cur.infeasibility, barr_obj),
                                                false, mu, "resumed");
                        // (b) OF THE PROVENANCE RULE: this
                        // path re-anchors multipliers into XSL and goes round
                        // the loop again, so the right-hand side just
                        // evaluated no longer describes the iterate that would
                        // be returned if the loop is EXHAUSTED here. Marked
                        // stale; exit door 2 below measures that iterate.
                        this->cur_eval_prov_.at_returned_point = false;
                        iters.pop_back();
                        QPtimer.stop();
                        // The return moved the iterate (multipliers re-anchored):
                        // the snapshot no longer describes the step to it.
                        rollback_valid = false;
                        continue;
                    }
                    if (near_feasible && this->resto_tol_factor_ == 1.0) {
                        // Near-feasible, and the return refused because the objective cannot be
                        // evaluated: as in the nested phase, the phase tightens its tolerances
                        // once and goes on; converged there again without an objective, the
                        // failed evaluation is the verdict, not local infeasibility.
                        this->resto_tol_factor_ = kRestoToleranceTightening;
                        PreExitCode = SolveStatus::kIterationLimit;
                    } else {
                        // Proximal subproblem converged/stalled at a still-infeasible
                        // point: a candidate for local infeasibility, the word given only
                        // after the test of the violation confirms it (Ipopt's
                        // restoration-convergence failure classification). Hand off to
                        // the shared teardown below, which tears restoration down BEFORE
                        // returning so the phase-boundary reset() sees optimality mode,
                        // then stops with the NOT-converged verdict.
                        locally_infeasible = true;
                        resume_point_failed = near_feasible;
                        locally_infeasible_theta = cur.infeasibility;
                        locally_infeasible_threshold = resto_failure_threshold;
                    }
                }

                if (PreExitCode == SolveStatus::kIterationLimit) {
                    // Subproblem not converged: has infeasibility fallen enough,
                    // relative to the restoration entry point, to leave restoration?
                    // Runs from an accepted feasibility-mode iterate; at the entry
                    // point cur == reference so this cannot fire (θ_trial == θ_ref).
                    // An objective that cannot be evaluated refuses the return, and the phase goes
                    // on.
                    const double f_exit = this->acceptance_->is_infeasibility_sufficiently_reduced(
                                              this->restoration_->reference(), cur)
                                              ? return_objective(v_xsl.primals())
                                              : std::numeric_limits<double>::quiet_NaN();
                    if (detail::is_finite(f_exit)) {
                        // Count this exit iteration in the in-mode total (the
                        // stay-in-mode note_iteration below is skipped on exit).
                        this->restoration_->note_iteration();
                        this->leave_restoration(this->build_restoration_exit_measures(
                                                    f_exit, cur.infeasibility, barr_obj),
                                                false, mu, "resumed");
                        // (b) OF THE PROVENANCE RULE: this
                        // path re-anchors multipliers into XSL and goes round
                        // the loop again, so the right-hand side just
                        // evaluated no longer describes the iterate that would
                        // be returned if the loop is EXHAUSTED here. Marked
                        // stale; exit door 2 below measures that iterate.
                        this->cur_eval_prov_.at_returned_point = false;
                        iters.pop_back();
                        QPtimer.stop();
                        // The return moved the iterate (multipliers re-anchored):
                        // the snapshot no longer describes the step to it.
                        rollback_valid = false;
                        continue;
                    }
                    // Staying in restoration mode this iteration.
                    this->restoration_->note_iteration();
                }
                // DIVERGING while active falls through to the early-exit block below;
                // the post-loop teardown clears restoration before alg_impl returns.
            }

            // The phase reads the size of g(x) + s on an inequality row, slack and rounding
            // included. A point that meets the declared rows and bounds is no evidence of
            // infeasibility, whatever that residual says: the phase failed to resume from a
            // feasible point, the kStalled exit above.
            if (locally_infeasible && !restoration_failed && !resume_point_failed &&
                this->declared_violation_in_restoration(v_xsl, v_rhs) <=
                    opts_.common.feasibility_tol) {
                restoration_failed = true;
                this->stop_detail_ =
                    "feasibility restoration converged at a point that meets the constraints and "
                    "the variable bounds within feasibility_tol, and could not return from it to "
                    "the original problem";
            }

            // Nor is convergence alone: the phase's tolerances are absolute, and its proximal term
            // can balance the gradient of the violation. A feasible point evaluated before (judge_)
            // has the word below.
            unconfirmed = locally_infeasible && !restoration_failed && !resume_point_failed &&
                          !(this->judge_ != nullptr && this->judge_->held()) &&
                          !this->confirms_local_infeasibility(
                              v_xsl, v_rhs, pre_hook_kkt ? *pre_hook_kkt : this->kkt_sol_.matrix());
            if (unconfirmed) {
                restoration_failed = true;
                this->stop_detail_ =
                    "feasibility restoration converged at a point that looks locally infeasible, "
                    "but this could not be confirmed: to first order, a step within the variable "
                    "bounds may still reduce the violation of the constraints by more than 1%";
                if (this->nlp_->inequality_relaxed())
                    this->stop_detail_ += kRelaxedRowsNotice;
            }

            if (locally_infeasible) {
                // The restoration subproblem converged/stalled at a still-infeasible
                // point: the problem is locally infeasible (Ipopt's restoration-
                // convergence failure classification). Tear restoration down BEFORE
                // returning so the phase-boundary reset() sees optimality mode, then
                // stop with the NOT-converged verdict. Shared by both modes; the
                // nested arm additionally restores the stashed outer μ and resets
                // the governor (the proximal arm never stashed one).
                {
                    // The notify measures record the point restoration exited (the
                    // live iterate) — the filter augment describes the exit point
                    // itself, independent of the return_best_ reporting substitution
                    // below.
                    // The nested phase's are the original problem's measures (l1 theta, barrier
                    // at the outer mu), in the units of the outer filter/funnel it re-enters.
                    restoration_true_obj = phase_objective(v_xsl.primals());
                    ProgressMeasures exit_measures =
                        this->restoration_->is_nested()
                            ? this->nested_original_measures(restoration_true_obj, XSL)
                            : this->build_restoration_exit_measures(
                                  restoration_true_obj, locally_infeasible_theta, barr_obj);
                    restoration_was_active = true;
                    // Count this exit iteration in the in-mode total (see the
                    // near-feasible exits above).
                    this->restoration_->note_iteration();
                    this->leave_restoration(exit_measures, this->restoration_->is_nested(), mu,
                                            nullptr);
                }
                iters.back().mu = mu;
                QPtimer.stop();
                ExitCode = SolveStatus::kIterationLimit;
                // The first of the two labelled NOTCONVERGED doors; see
                // last_stop_reason(). A store into a member nothing else reads.
                this->last_stop_reason_ = restoration_failed
                                              ? IpmPhaseStop::kStageStalled
                                              : IpmPhaseStop::kRestorationLocallyInfeasible;
                // No kInfeasible once a feasible point was evaluated (judge_). This is the one
                // place that gives it, for the phase's report and for the solve.
                feasible_point_seen = !restoration_failed && !resume_point_failed &&
                                      this->judge_ != nullptr && this->judge_->held();
                if (feasible_point_seen) {
                    ExitCode = SolveStatus::kStalled;
                    this->last_stop_reason_ = IpmPhaseStop::kNone;
                    this->stop_detail_ =
                        "feasibility restoration ended where the constraints are still violated, "
                        "but this solve had evaluated feasible points (constraint violation within "
                        "feasibility_tol), so no infeasibility is claimed; the returned point need "
                        "not be one of them";
                }
                if (resume_point_failed) [[unlikely]] {
                    ExitCode = SolveStatus::kNumericalError;
                    this->last_stop_reason_ = IpmPhaseStop::kNonFiniteIterate;
                    this->stop_detail_ = this->eval_error_log_.last_message_;
                }
                // THE ROW THIS DOOR RETURNS, ON THE `ipm.iter` STREAM. This exit KEEPS the record
                // pushed at the top of this iteration -- `result_.iterations`
                // counts it -- and it once emitted no line for it and
                // fired no event, so the trace was one row short of the
                // iterations it reported and the callback was never shown the
                // point the phase hands back. The other two `on_ipm_iter` sites
                // emit above the return_best substitution and this one does
                // too, because the LINE describes the iterate RECORD, which no
                // substitution replaces.
                //
                // THE ROW IS RENDERED FROM THIS EVENT: the direct
                // `print_last_iterate` call that used to follow the callback
                // below is gone, and `ConsoleTraceSink` writes the row when a
                // console is attached. `Printtimer` brackets the EMIT rather
                // than a print, so a caller's own sink is now inside
                // `IpmResult::print_time` too -- informational either way, and
                // never asserted.
                //
                // THE MEMBER IS READ ONCE, INTO A LOCAL. This is the one site that emits TWICE,
                // and the
                // second emit used to re-read `trace_` after a call-out to
                // caller code: a sink whose `on_ipm_iter` detached itself made
                // the next line a null dereference. `attach_trace` now refuses
                // in flight, which closes that route at its source; the local
                // makes the pair read ONE pointer whatever a callee does, so
                // the marker and the row it belongs to always reach the same
                // sink. The other three sites take the same form for one rule
                // rather than two.
                this->stamp_row(iters.back());
                if (TraceSink *const sink = this->trace_; sink != nullptr) {
                    Printtimer.start();
                    this->emit_iter(*sink, iters);
                    Printtimer.stop();
                }
                // Only a recorded best is substituted: a phase that offered no finite iterate has
                // none, and BestXSL is then empty or a previous phase's (as at the G-RB door).
                // Nor is it when the exit point's own objective could not be evaluated, or where
                // feasible_point_seen or unconfirmed and a phase follows: it starts from the point
                // of restoration, as after kInfeasible.
                const bool next_phase_starts_here =
                    (feasible_point_seen || unconfirmed) && !this->interrupt_requested_ &&
                    static_cast<std::size_t>(this->trace_phase_) + 1 < opts_.phases.size();
                if (detail::is_finite(restoration_true_obj) && rb_applies(ExitCode) &&
                    best_recorded && !next_phase_starts_here) {
                    replaced = {true,
                                XSL,
                                RHS,
                                this->bound_duals_,
                                this->slack_relaxation_,
                                this->cur_eval_prov_};
                    XSL = BestXSL;
                    RHS = BestRHS;
                    this->bound_duals_ = this->best_bound_duals_scratch_;
                    this->slack_relaxation_ = this->best_slack_relaxation_scratch_;
                    ctx.slack_relaxation_ = this->slack_relaxation();
                    // THE PROVENANCE MOVES WITH THE PAIR:
                    // the diagnostics are read from this right-hand side, so
                    // whether it is objective-bearing, at its point and clear
                    // of restoration is a fact about the BEST iterate now.
                    this->cur_eval_prov_ = this->best_eval_prov_;
                    this->cur_eval_prov_.substituted = true;
                    best_substituted = true;
                }
                // obj_val_ must describe the RETURNED primals. Without a substitution that is the
                // exit point, measured already; an optimality phase has measured the best iterate
                // too. With feasible_point_seen the assembly below the loop has the best iterate's.
                if (best_substituted && !feasible_point_seen)
                    restoration_true_obj = this->best_eval_prov_.objective_bearing
                                               ? this->best_prim_obj_scratch_
                                               : phase_objective(v_xsl.primals());
                this->result_.status = ExitCode;
                // THE TERMINAL DISPATCH ON THIS DOOR, below the return_best substitution above for
                // the
                // reason the converge-check exit states: the event must
                // describe the point the phase RETURNS. The provenance gate
                // inside the builder reports the four diagnostics and `f` as
                // NaN with the two constraint blocks empty here -- restoration
                // was active at the evaluation this right-hand side came from
                // -- which is exactly what the result reports at this exit.
                if (this->iteration_callback_) {
                    CBtimer.start();
                    this->fire_iteration_event(iters, XSL, RHS,
                                               best_substituted ? this->best_prim_obj_scratch_
                                                                : iters.back().prim_obj);
                    CBtimer.stop();
                }
                {
                    this->emit_message([&] {
                        MessageTraceEvent msg;
                        msg.kind = MessageKind::kRestorationExited;
                        msg.phase = this->trace_phase_;
                        msg.iteration = this->trace_iter_;
                        msg.a = locally_infeasible_theta;
                        msg.b = locally_infeasible_threshold;
                        msg.s = resume_point_failed                         ? "non_finite"
                                : restoration_failed || feasible_point_seen ? "failed"
                                                                            : "locally_infeasible";
                        msg.severity = default_message_severity(msg.kind);
                        return msg;
                    });
                }
                break;
            }
        }

        if (PreExitCode == SolveStatus::kOptimal || PreExitCode == SolveStatus::kAcceptable ||
            PreExitCode == SolveStatus::kDiverging) {
            // Converged/acceptable/(residual-)diverging before ever factorizing
            // this iterate. mu_ is set below (the loop's current barrier
            // parameter -- the value this iterate was evaluated under -- is
            // meaningful and display-only). The remaining un-set fields --
            // barr_obj_, alpha_p/d/t_,
            // h_facs_, h_pert_/_cum_, p_pivots_, ls_iters_, merit_val_ -- stay at
            // IpmIterate's fresh per-iteration defaults (0, or 1.0 for the
            // alphas): there is no factorization, barrier update, or line search to
            // report. This is the one accepted, cosmetic change versus today: the
            // final printed row's Mu/Bar Obj/AlphaP/AlphaD/AlphaT/LS/PPS/HF/HPert
            // columns read as defaults rather than a wasted factorization's real
            // values. Nothing that feeds the verdict, the returned primals, or
            // print_exit_stats reads any of those fields (converge_check() and
            // print_exit_stats read only prim_obj_/kkt_inf_/barr_inf_/econ_inf_/
            // icon_inf_, and return_best_'s criteria switch below reads only
            // econ_inf_/icon_inf_/kkt_inf_/prim_obj_ -- all of which
            // fill_residual_info() already set correctly above).
            iters.back().mu = mu;
            QPtimer.stop();
            ExitCode = PreExitCode;
            // converge_check's one kAcceptable is its window: say so.
            if (ExitCode == SolveStatus::kAcceptable && this->stop_detail_.empty())
                this->stop_detail_ = this->acceptable_window_detail();

            // Suspend best-iterate tracking while restoration is active (dead on
            // the default path: restoration_ null). A feasibility-mode iterate's
            // prim_obj/kkt_inf are proximal-scale and must not compete with
            // true-objective iterates for "best" — otherwise return_best_ could
            // report a mixed-scale winner. Only DIVERGING-while-active reaches
            // this early-exit block (CONVERGED/ACCEPTABLE are intercepted by the
            // restoration handling above).
            if (this->best_tracking_armed() &&
                !(this->restoration_ && this->restoration_->is_active())) {
                offer_last_row();
            }

            // SITE 1 OF 2 (`ipm.iter`): the CONVERGE-CHECK EARLY EXIT,
            // reached before this iterate is factorized, so its line carries the
            // fresh defaults for everything a factorization would have written.
            // The iteration callback's TERMINAL dispatch is below the
            // return_best substitution, for the reason stated there.
            // THE ROW IS RENDERED FROM THIS EVENT; see the
            // restoration door above for the `Printtimer` note.
            this->stamp_row(iters.back());
            if (TraceSink *const sink = this->trace_; sink != nullptr) {
                Printtimer.start();
                this->emit_iter(*sink, iters);
                Printtimer.stop();
            }

            if (rb_applies(ExitCode) && best_recorded) {
                keep_replaced_iterate();
                XSL = BestXSL;
                RHS = BestRHS;
                this->bound_duals_ = this->best_bound_duals_scratch_;
                this->slack_relaxation_ = this->best_slack_relaxation_scratch_;
                ctx.slack_relaxation_ = this->slack_relaxation();
                // The provenance moves with the pair; see the first of these
                // three sites for why.
                this->cur_eval_prov_ = this->best_eval_prov_;
                this->cur_eval_prov_.substituted = true;
                best_substituted = true;
            }

            // THE TERMINAL DISPATCH OF THE SHARED ITERATION CALLBACK, where the late callback used
            // to fire and for the same
            // reason: this block IS the phase's exit, so the event it hands out
            // describes the point the phase returns.
            //
            // BELOW THE return_best SUBSTITUTION,
            // where the late callback once fired ABOVE it. On an acceptable or
            // diverging exit with return_best on, the substitution above
            // REPLACES the returned iterate, and an event fired before it
            // described a point the caller never gets back. Fired here, `XSL`,
            // `RHS`, `bound_duals_` and `cur_eval_prov_` are all the RETURNED
            // point's, and `best_prim_obj_scratch_` is its objective -- the
            // same three-way choice `result_.f` makes below. The event's
            // `iteration`, `mu` and `step_norm` stay the PHASE's, exactly as
            // `result_.iterations` counts the phase's iterates while the
            // result's own fields describe the substituted point.
            //
            // ITS kStop IS READ, and it does one thing: it ends the PHASE
            // SEQUENCE. This phase's own verdict is already settled -- a
            // converged iterate reports kOptimal, "converged beats stop" -- and
            // run_phase_sequence's short-circuit is what the stop reaches.
            if (this->iteration_callback_) {
                CBtimer.start();
                this->fire_iteration_event(iters, XSL, RHS,
                                           best_substituted ? this->best_prim_obj_scratch_
                                                            : iters.back().prim_obj);
                CBtimer.stop();
            }

            this->result_.status = ExitCode;
            break;
        }

        // Set only by the feasibility-stage stall dispatch below, when the stage
        // is stalled, restoration is refused, and recovery bought it
        // nothing: it forces this iteration to be the last one of the phase,
        // without touching the convergence verdict. Read once, next to the
        // exit_at_acceptable upgrade at the bottom of the loop. Provably false
        // whenever restoration is off — the only write is inside the guarded
        // block.
        bool exit_stage_stalled = false;

        // Feasibility-stage stall detection. The zero-objective stage accepts
        // every step under the default no-line-search stage configuration,
        // so the rejected-trial recovery gate does not dispatch
        // restoration from here; this is the missing signal (see
        // feasibility_stall.h). Guarded so the default path (restoration off)
        // performs no work at all, and an active restoration episode is left
        // to run its own course — the detector neither observes nor exits
        // while an episode is running. The detector is consulted exactly once
        // per iteration, and a stall only ends the phase once recovery has
        // been given its chance and has bought nothing.
        //
        // What the detector certifies is SUSTAINED WORSENING: a violation
        // sitting at least 25% above the stage's own best for a full window of
        // consecutive iterations. Nothing below dispatches into a plateaued or
        // an improving stage — those burn their iteration budget exactly as
        // they did before this seam existed. That is deliberate: worsening is
        // the only class in which a dispatched episode has measured value, and
        // episodes injected into quietly succeeding stages measurably cost
        // verdicts. The outcomes:
        //
        //   1. Not worsening: nothing happens.
        //   2. Worsening and entry permitted: enter restoration exactly as the
        //      optimize path's switch does, discard this iteration's
        //      residual-only history entry, and re-enter the loop so the next
        //      evaluation runs the restoration subproblem; the window re-arms
        //      so the resumed stage restarts it from the post-restoration
        //      point, while the violation at THIS dispatch is recorded as the
        //      yardstick for outcomes 3b/3c below.
        //   3. Worsening and entry refused. What that means depends on where the
        //      stage is:
        //      a. Already near-feasible: the constraints are at their floor and
        //         the barrier residual is still grinding down with mu, so the
        //         violation cannot improve and, once it has drifted up off that
        //         floor, the detector will keep firing every iteration.
        //         This is an endgame, not a stall — do nothing and let the
        //         stage finish. The repeated no-op is deliberate; per iteration
        //         it costs the L1 norm, the detector's observe(), the virtual
        //         entry_permitted() and the near_feasible() test, and a couple
        //         of compares — negligible beside the factorization.
        //      b. Still below the violation at its LAST restoration dispatch:
        //         the stage has gained ground since recovery last handed it
        //         back and is still consuming those gains, so it is winning
        //         slowly even though restoration is refused. Do
        //         nothing and let it run.
        //      c. Otherwise: restoration is refused AND the stage is no better off
        //         than where recovery last left it, so recovery has proven it
        //         cannot help — no mechanism left to consult and no progress to
        //         protect. End the phase instead of burning the rest of the
        //         iteration budget. The iteration finishes its normal
        //         bookkeeping and the loop exits through the standard teardown,
        //         so converge_check reports the honest verdict and (with
        //         return_best_ on) the exit hands back the best-seen iterate,
        //         exactly like every other non-CONVERGED exit. In a multi-phase
        //         sequence the next phase resumes from there. The detector is
        //         deliberately NOT re-armed: the phase is ending.
        //      Measuring against the LAST dispatch rather than the first is
        //      what makes 3b/3c ask the right question: has the stage gained
        //      anything since recovery last handed it back? The rule composes
        //      with the detector's worsening test. After an episode the window
        //      re-arms against the post-restoration point, so the only stage
        //      that can reach 3b/3c at all is one that went on worsening from
        //      there: a stage that levelled off after its episode, or that is
        //      crawling down from it, never fires again and runs on untouched.
        //      Of the stages that do fire again, one still under the violation
        //      recorded at that dispatch is consuming ground the episode bought
        //      and keeps running (3b), while one that has climbed back to or
        //      above where recovery found it has nothing left to show for the
        //      episode and ends (3c). The graceful end therefore reaches
        //      exactly the class the dispatch does — a stage that keeps getting
        //      worse — and no other.
        //      A phase whose entry was refused from the very start never
        //      recorded a dispatch at all, so 3b's comparison against infinity
        //      holds and the phase never ends here. For a near-feasible stage
        //      that is 3a anyway; for max_feas_rest_ == 0 it means a user who
        //      turned restoration episodes off keeps the pre-existing
        //      burn-the-budget behaviour, which is the right default — this
        //      exit exists to stop a stage that recovery could not save, and
        //      recovery was never allowed to try.
        if (algmode == AlgorithmMode::kSoe && this->restoration_ &&
            !this->restoration_->is_active()) {
            const double theta_fs = this->constraint_violation_l1(v_rhs);
            if (feas_stall.observe(theta_fs)) {
                // On the phase's last iteration nothing evaluates the reference point any more, so
                // a cancel below is taken back: the phase ends at the point this row measured.
                const bool last_iteration = i + 1 >= this->effective_max_iters_;
                if (opts_.advanced.watchdog && last_iteration) {
                    watchdog_other_xsl = XSL;
                    watchdog_other_duals = this->bound_duals_;
                    watchdog_other_relaxation = this->slack_relaxation_;
                }
                if (this->restoration_->entry_permitted(theta_fs, ctx) &&
                    this->recovery_->cancel_watchdog(XSL, ctx)) {
                    // An open watchdog window cancels to its reference point instead of entering
                    // restoration from a relaxed trial point (Ipopt: StopWatchDog before any
                    // restoration call), as at the other entry doors. The iterate moved, so this
                    // iteration's evaluation describes a point the method left: the record is
                    // discarded and the loop re-evaluates at the reference point, where the
                    // detector reads again (its window is not re-armed: a stall it still sees
                    // there enters at once).
                    if (last_iteration) {
                        XSL = watchdog_other_xsl;
                        this->bound_duals_ = watchdog_other_duals;
                        this->slack_relaxation_ = watchdog_other_relaxation;
                        ctx.slack_relaxation_ = this->slack_relaxation();
                        QPtimer.stop();
                        rollback_valid = false;
                        continue;
                    }
                    this->cur_eval_prov_.at_returned_point = false;
                    iters.pop_back();
                    QPtimer.stop();
                    rollback_valid = false;
                    continue;
                }
                if (this->restoration_->entry_permitted(theta_fs, ctx)) {
                    // Entry measures are (theta, 0, 0) here: prim_obj and barr_obj are
                    // still their pre-factorization 0.0 initializers (eval_soe never
                    // writes the objective, and the barrier objective is computed
                    // further down), matching the other pre-factorization restoration
                    // seams above and unlike the post-line-search seams, which pass a
                    // live barrier objective.
                    if (last_iteration) {
                        IpmIterate row = iters.back();
                        this->stamp_row(row);
                        iters.pop_back();
                        if (last_point_improves(row))
                            record_last_point(row);
                        iters.push_back(row);
                    } else if (this->best_tracking_armed()) {
                        offer_last_row();
                    }
                    this->dispatch_restoration_entry(XSL, RHS, prim_obj, barr_obj, mu, theta_fs,
                                                     feas_stall, Citer, false);
                    // Same clause (b) as the four restoration RETURNS below:
                    // the entry re-anchors XSL/RHS and the loop goes round
                    // again, so this right-hand side describes the iterate
                    // before that. Belt and braces here -- an exit taken with
                    // restoration ACTIVE already fails clause (c) -- but the
                    // provenance is a statement about the evaluation, not a
                    // shortcut through the exit's flags.
                    this->cur_eval_prov_.at_returned_point = false;
                    iters.pop_back();
                    entry_dropped_row = last_iteration;
                    QPtimer.stop();
                    // The entry re-anchored the iterate: no rollback across it.
                    rollback_valid = false;
                    continue;
                }
                // Measured against the same rounding-noise floor the detector
                // itself uses, so an ulp of drift at a plateau does not read as
                // ground gained. Vacuously true (infinity reference) when the
                // phase never dispatched.
                const bool net_progress = theta_fs < (1.0 - kFeasStallMinRelImprovement) *
                                                         feas_stall.theta_at_last_dispatch_;
                if (!this->restoration_->near_feasible(theta_fs, ctx) && !net_progress) {
                    exit_stage_stalled = true;
                    // The second labelled door, recorded here rather than at the
                    // terminal conjunction so a stall on the cap iteration wins
                    // the tie by program order; see last_stop_reason().
                    this->last_stop_reason_ = IpmPhaseStop::kStageStalled;
                    this->emit_message([&] {
                        MessageTraceEvent msg;
                        msg.kind = MessageKind::kFeasibilityStall;
                        msg.phase = this->trace_phase_;
                        msg.iteration = this->trace_iter_;
                        msg.a = theta_fs;
                        msg.b = feas_stall.theta_at_last_dispatch_;
                        msg.severity = default_message_severity(msg.kind);
                        return msg;
                    });
                }
            }
        }

        // ===============================================================
        // THE CONTINUING DISPATCH OF THE SHARED ITERATION CALLBACK (the
        // callback's stop result is kInterrupted on both engines).
        //
        // HERE, AND NOT AT THE BOTTOM OF THE ITERATION, for two reasons that
        // are really one. The event has to describe the COMMITTED point with
        // the DIAGNOSTICS OF THAT POINT, and the committed point's residuals
        // are not evaluated until the top of the iteration that starts from it
        // -- which is exactly where this statement is, `fill_residual_info`
        // having run above. And a `kStop` honoured here costs nothing: the
        // factorization and KKT solve for an iteration the caller has already
        // stopped are never spent.
        //
        // AND AT THIS PARTICULAR STATEMENT, not higher: every path that
        // ABANDONS this iteration -- the four restoration dispatches and the
        // feasibility-stall entry above -- pops the record and `continue`s
        // before reaching here, and none of them emits an `ipm.iter` row
        // either. So "one event per trace row" is what this placement buys,
        // and `iters.back()` is still the record those rows are built from.
        //
        // The TERMINAL dispatch is the converge-check early-exit block's, above;
        // the two are mutually exclusive and adjacent, and between them every
        // `ipm.iter` row has exactly one event.
        if (this->iteration_callback_) {
            CBtimer.start();
            this->fire_iteration_event(iters, XSL, RHS, iters.back().prim_obj);
            CBtimer.stop();
        }
        // THE STOP, HONOURED PRE-FACTORIZATION. The point being returned is the
        // one the event above just described, so the caller gets back exactly
        // what it looked at when it said stop. NOTCONVERGED is a precondition
        // rather than a test: a converged/acceptable/diverging iterate left
        // through the early-exit block above and never reached this statement,
        // which is how "converged beats stop" holds without a second rule.
        //
        // NO return_best SUBSTITUTION, unlike the two NOTCONVERGED exits below:
        // a stop is a caller's decision about a POINT it has just been shown,
        // and handing back a different iterate than the one it stopped on would
        // make the event a lie. The verdict is kIterationLimit + kCallbackStop, which
        // resolve_ipm_phase_status maps to kInterrupted. (A callback's kStopReturnBest
        // is the caller's own request for the best; honour_stop below applies it.)
        //
        // THE STOP TOKEN (SolveBudget::stop) IS POLLED HERE TOO, on
        // the same terms: the current iterate, pre-factorization, after a
        // converged/acceptable/diverging iterate has already left. A default
        // token is a null test. A callback stop already latched wins the label;
        // a token stop latches `interrupt_requested_` so that it ends the phase
        // sequence exactly as the callback's does.
        // THE STOP'S EXIT, shared with the inertia ladder's poll, which
        // reaches it with this event's row pushed back.
        const auto honour_stop = [&](const bool callback_stop) {
            this->interrupt_requested_ = true;
            this->stop_requested_latched_ = !callback_stop;
            iters.back().mu = mu;
            // STOP PATH ONLY: the point being
            // returned is scored into the best tracker before the exit, so a stop at
            // an improving point reports it as best. The ordinary tracking runs after
            // an iteration's step, which a stop never reaches. Not in restoration,
            // where the tracker is suspended.
            if (this->best_tracking_armed() &&
                !(this->restoration_ && this->restoration_->is_active())) {
                offer_last_row();
            }
            // kStopReturnBest: the best iterate is the returned point, as at the
            // return_best exits below; an empty tracker leaves the shown point.
            if (callback_stop && this->stop_return_best_ && best_recorded) {
                XSL = BestXSL;
                RHS = BestRHS;
                this->bound_duals_ = this->best_bound_duals_scratch_;
                this->slack_relaxation_ = this->best_slack_relaxation_scratch_;
                ctx.slack_relaxation_ = this->slack_relaxation();
                this->cur_eval_prov_ = this->best_eval_prov_;
                this->cur_eval_prov_.substituted = true;
                best_substituted = true;
                stop_best_applied = true;
            }
            // A STOP INSIDE FEASIBILITY RESTORATION RETURNS THE POINT RESTORATION
            // WAS ENTERED FROM (this covers the token and a
            // callback kStop on a `recovering` event, the SQP's rule): not the
            // restoration iterate, whose multipliers are the restoration
            // subproblem's. The pair, the bound duals and the evaluation's
            // provenance are put back from the stash dispatch took before the
            // entry's multiplier initialisation, and the teardown below leaves
            // restoration exactly as it does on every other exit that finds it
            // active. A kStopReturnBest that found a best returns the best instead.
            // With no stash (nothing armed cannot reach a stop, so this is a
            // defence) the restoration iterate stands.
            if (!stop_best_applied && this->resto_stash_.valid && this->restoration_ &&
                this->restoration_->is_active()) {
                const RestorationStash &stash = this->resto_stash_;
                XSL = stash.xsl;
                RHS = stash.rhs;
                this->bound_duals_ = stash.bound_duals;
                this->slack_relaxation_ = stash.slack_relaxation;
                ctx.slack_relaxation_ = this->slack_relaxation();
                this->cur_eval_prov_ = stash.prov;
                this->cur_eval_prov_.at_returned_point = true;
                this->cur_eval_prov_.substituted = true;
                mu = stash.mu;
                stash_exit = true;
                this->stop_detail_ = "returned the point before feasibility restoration";
            }
            QPtimer.stop();
            ExitCode = SolveStatus::kIterationLimit;
            this->last_stop_reason_ =
                callback_stop ? IpmPhaseStop::kCallbackStop : IpmPhaseStop::kStopRequested;
            this->result_.status = ExitCode;
            // The row this event belongs to, so the trace still has one line per
            // event on this path too.
            // THE ROW IS RENDERED FROM THIS EVENT; see the
            // restoration door above for the `Printtimer` note.
            this->stamp_row(iters.back());
            if (TraceSink *const sink = this->trace_; sink != nullptr) {
                Printtimer.start();
                this->emit_iter(*sink, iters);
                Printtimer.stop();
            }
            {
                this->emit_message([&] {
                    MessageTraceEvent msg;
                    msg.kind = MessageKind::kStopAtIteration;
                    msg.phase = this->trace_phase_;
                    msg.iteration = iters.back().iteration;
                    msg.s = callback_stop ? "callback" : "token";
                    msg.severity = default_message_severity(msg.kind);
                    return msg;
                });
            }
        };
        if (const bool callback_stop = this->interrupt_requested_;
            callback_stop || this->stop_token_.stop_requested()) {
            honour_stop(callback_stop);
            break;
        }
        // THE WORK AND TIME LIMITS (CommonOptions::max_factorizations and
        // time_limit_seconds), honoured at the same point and on the same terms
        // as a stop: pre-factorization, at the point the iteration starts from,
        // after a converged/acceptable/diverging iterate has already left. Both
        // are empty by default, and an empty limit reads nothing. The count is
        // the whole solve's, every phase included.
        if (const IpmPhaseStop limit = this->limit_reached(); limit != IpmPhaseStop::kNone) {
            // The iterate the limit stops at is scored first, as at a stop's door.
            if (this->best_tracking_armed() &&
                !(this->restoration_ && this->restoration_->is_active()))
                offer_last_row();
            iters.back().mu = mu;
            QPtimer.stop();
            ExitCode = SolveStatus::kIterationLimit;
            this->last_stop_reason_ = limit;
            this->limit_stop_ = true;
            this->result_.status = ExitCode;
            this->stamp_row(iters.back());
            if (TraceSink *const sink = this->trace_; sink != nullptr) {
                Printtimer.start();
                this->emit_iter(*sink, iters);
                Printtimer.stop();
            }
            // THE BEST ITERATE FOR THIS DOOR, substituted on the same terms as at the other exits:
            // the result's row and its returned_best_iterate follow best_substituted.
            if (rb_applies(ExitCode) && best_recorded) {
                keep_replaced_iterate();
                XSL = BestXSL;
                RHS = BestRHS;
                this->bound_duals_ = this->best_bound_duals_scratch_;
                this->slack_relaxation_ = this->best_slack_relaxation_scratch_;
                ctx.slack_relaxation_ = this->slack_relaxation();
                this->cur_eval_prov_ = this->best_eval_prov_;
                this->cur_eval_prov_.substituted = true;
                best_substituted = true;
            }
            break;
        }
        // ===============================================================

        iters.pop_back();

        double nhpert = 0;
        // Display-only accumulator: the cumulative inertia-perturbation
        // total for this iteration's factor_impl() call, for the HPert table column.
        // Kept fully separate from nhpert (the last delta), which alone feeds the
        // Hpert0 warm-start below -- see the comment at that read site.
        double nhpert_cum = 0;
        double Incr = opts_.advanced.inertia_correction_increase;
        double Incr2 = opts_.advanced.inertia_correction_increase;
        if (FirstPert)
            Incr2 *= opts_.advanced.inertia_correction_increase;
        // Cycling heuristic: if the last 4 consecutive iterations all required
        // Hessian perturbation (h_facs_ > 0), skip the zero-perturbation attempt
        // to avoid wasted factorizations when the problem is persistently
        // near-singular. The (i*3)%4 != 0 condition samples 3/4 of iterations,
        // periodically re-probing for recovered inertia.
        bool Zfac = true;
        // The experimental `ipm.published_inertia_correction`: IC-1 factorizes the unshifted
        // matrix in every iteration, and IC-2 picks the first trial from the last shift used.
        if (this->published_ic())
            Hpert0 = hven::detail::ic_first_trial(this->ic_delta_last_);
        // An iteration that returned from restoration or was discarded has no row, so the table can
        // be shorter than i.
        constexpr int kCyclingWindow = 4;
        if (opts_.advanced.skip_unperturbed_attempts && !this->published_ic() && i > 6 &&
            ((i * 3) % 4) != 0 && iters.size() >= kCyclingWindow) {
            bool cycling = true;
            for (int j = 0; j < kCyclingWindow; j++) {
                int ns = iters[iters.size() - 1 - j].h_facs;
                if (ns == 0) {
                    cycling = false;
                    break;
                }
            }
            Zfac = !cycling;
        }

        // δ_c availability is computed for BOTH inertia modes: the classic
        // ladder engages it on demand when a factorization reports rank
        // deficiency (see factor_impl). Suppressed while a nested l1
        // restoration phase owns the constraint-row diagonals
        // (inertia_regularization.h).
        const bool dc_suppressed = this->restoration_ && this->restoration_->is_active() &&
                                   this->restoration_->is_nested();
        double base_prox = 0.0;
        double dual_shift = dc_suppressed ? 0.0 : hven::detail::dual_regularization(mu);
        if (opts_.advanced.inertia_mode == IpmInertiaMode::kProximalRegularization)
            base_prox = rho_k;

        bool kkt_exhausted = false;
        bool kkt_dc_applied = false;
        const int h_facs = this->factor_impl(
            false, Zfac, Hpert0, Incr, Incr2, nhpert, nhpert_cum, base_prox, dual_shift,
            kkt_exhausted, false, kkt_dc_applied, hven::detail::stop_flag(this->stop_token_));
        // A TOKEN STOP BETWEEN LADDER ATTEMPTS: the iteration is
        // abandoned and the solve exits as the stop above would have, at the point
        // this iteration's event described. Citer is that event's row unchanged
        // (the continuing path pops it and writes it only from here down).
        if (h_facs == kLadderStopped) [[unlikely]] {
            Citer.factorizations =
                this->lifetime_factorize_count() - this->factorizations_at_entry_;
            iters.push_back(Citer);
            honour_stop(false);
            break;
        }
        Citer.h_facs = h_facs;
        this->result_.counters.inertia_corrections += h_facs;
        // A LADDER THAT ENDED ON A FAILED FACTORIZATION LEFT NO NUMERICS. Nothing
        // below reads the factorization -- not the PROBE predictor, not the step
        // solve -- so the iteration has no direction. What happens instead is
        // decided by the failure's kind once the step solve's site has been
        // passed (the dense guard's re-run can end the same way; see
        // kkt_no_numerics_numeric there).
        bool kkt_no_numerics = this->kkt_sol_.info() != Eigen::Success;
        bool kkt_no_numerics_at_guard = false;
        // The guard whose refactorization failed was the curvature test's (experimental
        // `ipm.perturbed_pivot_curvature_test`), not the dense step guard's.
        bool kkt_no_numerics_at_curvature_guard = false;

        if (Citer.h_facs > 0) {
            // Hpert0 warm-start MUST keep consuming nhpert (the last perturbation
            // DELTA) byte-identically -- do not substitute nhpert_cum here (see
            // the display-only-accumulator comment above nhpert_cum's declaration).
            Hpert0 = std::max(opts_.advanced.inertia_correction_initial,
                              nhpert * opts_.advanced.inertia_correction_decrease);
            FirstPert = false;
        }

        Citer.h_pert = nhpert;
        Citer.h_pert_cum = nhpert_cum;

        if (opts_.advanced.inertia_mode == IpmInertiaMode::kProximalRegularization) {
            // Record the shifts applied this iteration (sentinel -1 on the
            // classic path), then decay the persistent primal base shift toward
            // its floor. If the base attempt sufficed (h_facs_ == 0) the implicit
            // trust-region radius grows while curvature stays good; if the ladder
            // fired, the decayed total successful shift (ρ_k plus the last ladder
            // delta nhpert) persists into the next iteration. The Hpert0/FirstPert
            // warm-start above is unchanged -- ρ_k is a separate, additional state.
            Citer.prox_reg_primal = base_prox;
            Citer.prox_reg_dual = dual_shift;
            last_prox_primal = base_prox;
            last_prox_dual = dual_shift;
            double applied_total = (Citer.h_facs > 0) ? (rho_k + nhpert) : rho_k;
            rho_k = hven::detail::prox_reg_decay(applied_total,
                                                 opts_.advanced.inertia_correction_decrease);
        }

        // Update barrier parameter and compute search direction. The whole
        // PROBE/LOQO switch + common clamp/objective/gradient tail is now
        // ClassicAdaptiveGovernor::update_barrier; the
        // `if (inequal_cons_ > 0)` guard stays here, exactly as the block was
        // guarded before extraction, so the governor is invoked only when there
        // are inequality constraints (barrier terms). The PROBE predictor's KKT
        // solve moves INTO the governor; the REAL step solve below (a distinct
        // second solve) stays here. avgcomp/mincomp feed the mu oracles;
        // *mechanism_ lets the PROBE predictor reuse the step-scaling. Citer
        // (this iterate's residuals, filled by the convergence check above) was
        // popped back off `iters` at the continuing-path pop above -- it is not
        // re-appended until after the line search below -- so it is passed
        // explicitly rather than through `iters` (whose back(), here, would be
        // the PREVIOUS iterate, and is empty outright on iteration 0); a
        // monitored free<->monotone governor reads Citer's residuals to decide
        // the free<->monotone switch. `mu_event` is its out-signal, initialized
        // false each iteration so the classic governor (which never writes it)
        // leaves the reset below dead — bit-identical on the default path.
        bool mu_event = false;
        // The barrier parameter this iteration's KKT system and the condensed
        // elastic system (r̃, the resto gradient, the primal-diagonal Hessian
        // piece) were all built under is `mu` at eval time. The governor may
        // advance `mu` below (only when inequal_cons_ > 0). While a NESTED
        // restoration phase is active, the recovered elastic steps and the resto
        // trial objective MUST use that same eval-time barrier parameter, or the
        // back-substituted (n,p,z) steps are inconsistent with the KKT solve
        // (the eliminated rows' RHS r̃ was formed at eval_mu). We therefore hold
        // the resto algebra at eval_mu this iteration and let the governor's
        // advanced mu take effect at the NEXT iteration's eval — mirroring the
        // default path's predictor-corrector μ discipline (the barrier Hessian is
        // assembled at eval_mu, the barrier gradient/objective the governor
        // writes are at the advanced μ). On the default and proximal paths
        // step_mu == mu (post-update), so every downstream FP op is byte-identical
        // when restoration is off or non-nested.
        const double eval_mu = mu;
        // nested_active is computed BEFORE the barrier update so the update can
        // route to the monotone schedule. Provably false on the default path
        // (restoration_ null → short-circuit); the value is the same one the
        // step_mu select below already needed, only hoisted, so no FP changes.
        const bool nested_active = this->restoration_ && this->restoration_->is_active() &&
                                   this->restoration_->is_nested();
        // Force the monotone in-phase barrier schedule only for a governor that
        // does not supply its own safeguard (the free-mode classic_adaptive
        // governor). The monitored governor already forces a safeguarded
        // Fiacco-McCormick decrease in its own update_barrier, so it drives the
        // in-phase update itself — overlaying a second, differently anchored
        // monotone schedule would perturb its established convergence.
        const bool force_monotone_barrier =
            nested_active && !governor_->provides_restoration_barrier_safeguard();
        // The tiny-step rule's barrier step (W&B 2006 §3.9: after two consecutive tiny steps "the
        // algorithm assumes that the current barrier problem has been solved as well as possible
        // given the finite precision, and reduces the barrier parameter in A-3. If mu_j is already
        // very small (tol/10), the algorithm terminates"). Set only under the experimental
        // `ipm.line_search_alpha_min`; tiny_step_floor is the termination, taken below without a
        // step.
        // Not inside a restoration phase of either kind: the rule's ending tests the iterate's
        // residuals, and there they are the phase's. A request can outlive the entry: no tiny step
        // is taken inside a phase, but the solve-equations stall above enters one between the
        // second tiny step and this statement.
        const bool tiny_step_mu =
            tiny_step_pending && !(this->restoration_ && this->restoration_->is_active());
        tiny_step_pending = false;
        bool tiny_step_floor = false;
        // The barrier parameter is updated whenever there is a barrier term to
        // drive -- an inequality slack OR a variable bound, or a nested phase's elastic
        // pairs (has_barrier_terms). Without the bound
        // disjunct a problem whose only barrier terms
        // are bound terms would hold mu at init_mu_ for the whole phase, its
        // bound complementarity would floor at that value, and the solve could
        // not reach the barrier tolerance at all. The oracles handle an empty
        // slack block on their own -- the objective sums nothing, the dual
        // gradient writes an empty segment, and loqo_mu reads the aggregates the
        // bound pairs now populate. Provably false off the bound path. Not run on
        // a factorization that left no numerics: the PROBE predictor solves on it. Under the
        // experimental `ipm.monotone_barrier` mu follows WB06 A-3 with no barrier term too (the
        // schedule reads the rest of the barrier error (5); Ipopt's MonotoneMuUpdate runs
        // whatever the problem's bounds): mu is the fraction to the boundary's tau (8) and the
        // nested phase's entry mu-bar, so a mu held at barrier_initial reaches both.
        if (!kkt_no_numerics &&
            (this->has_barrier_terms() || this->experimental_.monotone_barrier)) {
            if (force_monotone_barrier) {
                // Ipopt's default restoration mu_strategy is MONOTONE: while the
                // nested l1 phase is active the barrier parameter must follow the
                // safeguarded Fiacco-McCormick ladder anchored at the entry
                // resto_mu, NOT the free-mode oracle. Under a free oracle every
                // complementarity product (including the elastic bound pairs) chases
                // whatever mu the oracle proposes, so any mu is self-consistent and
                // mu collapses to its floor before the elastics shrink — the
                // condensed elastic pivot then explodes and the phase freezes on a
                // wrong-basin l1 minimizer. Routing here makes the free-mode oracles
                // (LOQO and PROBE's predictor) UNREACHABLE for the duration of the
                // phase under a free governor; the configured mode resumes at exit
                // (which restores the stashed mu and resets the governor). See
                // BarrierGovernor::update_barrier_monotone.
                mu = governor_->update_barrier_monotone(mu, XSL, RHS, ctx, barr_obj, Citer,
                                                        mu_event);
            } else {
                if (tiny_step_mu && governor_->handles_tiny_step_flag()) [[unlikely]]
                    governor_->set_tiny_step_flag();
                // The experimental `ipm.monotone_barrier`: no barrier problem changes inside an
                // open watchdog window (the governor reads the flag; the line search re-reads it
                // below).
                if (this->experimental_.monotone_barrier) [[unlikely]]
                    ctx.in_watchdog_ = this->recovery_->in_watchdog();
                mu = governor_->update_barrier(barmode, mu, avgcomp, mincomp, XSL, RHS, DXSL, Temp,
                                               *mechanism_, ctx, barr_obj, Citer, mu_event);
            }
            if (tiny_step_mu) [[unlikely]] {
                if (governor_->handles_tiny_step_flag()) {
                    // Ipopt's adaptive update (IpAdaptiveMuUpdate): the flag hands a free mode to
                    // the monotone mode and forces the monotone decrease; at its floor, stop.
                    tiny_step_floor = governor_->tiny_step_floor();
                } else if (!(mu < eval_mu)) {
                    // A governor with no monotone mode (kClassicAdaptive): the paper's A-3
                    // decrease (W&B 2006 Eq. (7), the Fiacco-McCormick rule), unless the governor
                    // already decreased mu; the tail it wrote is rewritten at the new mu, the
                    // arithmetic every governor's tail runs.
                    const double forced = MonitoredBarrierGovernor::fiacco_mccormick_mu(
                        eval_mu,
                        std::min(effective_complementarity_tol(opts_), ctx.mu_floor_compl_tol_),
                        opts_.common.optimality_tol, ctx.barrier_min(), opts_.barrier_max);
                    if (forced < eval_mu) {
                        mu = forced;
                        mu_event = true;
                        barr_obj =
                            detail::barrier_objective(v_xsl.slacks(), mu, this->inequal_cons_);
                        detail::barrier_gradient(v_xsl.slacks(), v_xsl.iq_lmults(), mu,
                                                 v_rhs.dual_grad());
                    } else {
                        tiny_step_floor = true;
                    }
                }
            }
        } else if (tiny_step_mu && !kkt_no_numerics) [[unlikely]] {
            // No barrier term: the barrier problem is the problem, solved as well as the finite
            // precision allows -- the rule's ending.
            tiny_step_floor = true;
        } else if (kkt_no_numerics && (this->inequal_cons_ > 0 || this->bounds_)) [[unlikely]] {
            // THE GOVERNOR'S TAIL WITHOUT ITS UPDATE: the slack barrier objective
            // and dual gradient at the CURRENT mu, the arithmetic every governor's
            // tail runs (detail::barrier_objective / barrier_gradient), so the
            // iterate row and a restoration entry below read this iterate's own
            // barrier account at the mu they are handed. mu does not move: no
            // oracle runs, and the PROBE predictor would solve. Under an active
            // nested restoration phase no entry can follow (the phase is already
            // active), so only the row's barr_obj is affected -- the plain slack
            // objective at mu, without the phase's elastic terms.
            barr_obj = detail::barrier_objective(v_xsl.slacks(), mu, this->inequal_cons_);
            detail::barrier_gradient(v_xsl.slacks(), v_xsl.iq_lmults(), mu, v_rhs.dual_grad());
        }

        // Variable-bound contribution to THIS iterate's barrier objective. Every
        // consumer of barr_obj is a merit/acceptance account, and each of them
        // compares it against a trial-point barrier objective that carries the
        // matching bound term (added at the three trial evaluators in
        // ipm_solver_globalization.cpp), so the two sides stay in the same units.
        //
        // Added here rather than inside the governors, which is where the SLACK
        // barrier objective is produced, for one reason: that whole block is
        // guarded on inequal_cons_ > 0, and a problem whose only barrier terms
        // come from variable bounds has no slacks and never reaches a governor.
        // This is the single site that produces the current iterate's barr_obj,
        // so the bound term is added exactly once whichever governor ran.
        if (this->bounds_)
            barr_obj += detail::bound_barrier_objective(v_xsl.primals(), *this->bounds_, mu);

        const double step_mu = nested_active ? eval_mu : mu;
        // Taken here for the row: entering a nested restoration below replaces mu.
        Citer.mu = mu;
        // The fraction to the boundary of this iteration's step: WB06 (8), tau_j = max(tau_min,
        // 1 - mu_j), under the experimental `ipm.monotone_barrier` (tau_min = fraction_to_boundary,
        // mu_j = step_mu, the barrier parameter the step solves for); otherwise the constant.
        ctx.fraction_to_boundary_ = this->fraction_to_boundary(step_mu);

        // THE NESTED PHASE'S CURRENT MEASURES (Waechter & Biegler 2006 Sec. 3.3; Ipopt's
        // restoration problem is an ordinary barrier problem, its line search comparing trial and
        // current values of ONE barrier function at ONE mu). The trials are evaluated at step_mu
        // (= eval_mu, the barrier parameter of this iteration's elastic algebra) with the slack-
        // reset completion and the elastic pairs; the current point's barrier objective is
        // taken the same way, at the same mu, with the elastic pairs' log-barrier, and its
        // infeasibility is the trial's elastic residual ||c + n - p||_1 at alpha = 0 -- not the
        // condensed right-hand side r~ the KKT rows carry. Dead off the nested path.
        if (nested_active && !kkt_no_numerics) {
            this->nested_completed_residuals(XSL, /*phase_row=*/true);
            barr_obj = detail::barrier_objective(this->resto_completed_slacks_scratch_, step_mu,
                                                 this->inequal_cons_);
            if (this->bounds_)
                barr_obj +=
                    detail::bound_barrier_objective(v_xsl.primals(), *this->bounds_, step_mu);
            barr_obj += this->restoration_->elastic_barrier(step_mu, 0.0);
            // ONE MU PER PHASE ITERATION: the direction's slack block too. The governor's tail
            // wrote the slack rows' barrier gradient lambda - mu/s at the mu it has just moved to,
            // while the elastic elimination (r~, its pivots), the proximal term and the bound
            // rows of this direction, phi at the current and trial points and the model slope
            // are all at step_mu (the evaluation mu: the factorized matrix carries
            // eta(eval_mu) D_R^2, so the updated mu takes effect at the next evaluation).
            // Rewritten here at step_mu, so the direction is the Newton step of one barrier
            // problem.
            if (this->inequal_cons_ > 0)
                detail::barrier_gradient(v_xsl.slacks(), v_xsl.iq_lmults(), step_mu,
                                         v_rhs.dual_grad());
            const int ec = this->equal_cons_;
            const int ic = this->inequal_cons_;
            Eigen::VectorXd shift(ec + ic);
            this->restoration_->trial_residual_shift(0.0, shift.head(ec), shift.tail(ic));
            this->nested_ls_.current_cons = this->resto_completed_cons_scratch_ + shift;
        }

        // Per-barrier-subproblem acceptance reset: when the governor's monotone
        // mode begins a new barrier subproblem (fresh mu), the acceptance
        // strategy's filter/funnel must clear. Placed here — after update_barrier
        // (complementarity -> factor -> update_barrier) and BEFORE the real step
        // solve and line search below — so the reset lands before this
        // iteration's line search consumes the acceptance strategy. Dead on the
        // classic path (mu_event stays false there).
        // Inside a nested l1 restoration phase this iteration's line search runs at step_mu =
        // eval_mu, the mu before the governor's update: the acceptance history must belong to
        // the mu its trials are tested at. A mu_event that moved mu is therefore not reset here,
        // before a line search still at the old mu; the history is reset at the iteration whose
        // line search first runs at another mu than the history's (whatever moved it: a
        // mu_event, the tiny-step decrease, the free mode's last update before a switch to the
        // monotone mode), before that line search. The history's mu is forgotten at every phase
        // entry and exit, so nothing of it reaches the original problem's strategy. Off the nested
        // path step_mu = mu and the reset is immediate, as in v0.2.0.
        if (nested_active && !kkt_no_numerics) {
            if (this->resto_history_mu_valid_ && this->resto_history_mu_ != step_mu)
                this->acceptance_->reset();
            this->resto_history_mu_ = step_mu;
            this->resto_history_mu_valid_ = true;
            this->nested_step_mu_ = step_mu;
        }
        if (mu_event && nested_active && mu != step_mu) {
            // Deferred to the next iteration's line search (above).
        } else if (mu_event) {
            this->acceptance_->reset();
        } else if (nested_active && !force_monotone_barrier && !kkt_no_numerics &&
                   !governor_->in_monotone_mode()) [[unlikely]] {
            // A nested restoration phase run by a governor with its own free mode (the monitored
            // governor; a free governor without one is routed to the monotone schedule above):
            // the free mode moves mu without a mu_event, and the phase's filter would keep
            // (phi, theta) pairs whose phi belongs to an earlier mu. Ipopt's restoration
            // algorithm under an adaptive mu strategy resets its line search on every free-mode
            // iteration (AdaptiveMuUpdate::UpdateBarrierParameter; Nocedal, Waechter & Waltz
            // 2009 Sec. 5, a filter without history in the free mode). Not keyed: restoration
            // runs only under the presets that configure it.
            this->acceptance_->reset_barrier_history();
        } else if (this->experimental_.acceptance_reset_on_free_mu && !nested_active &&
                   !kkt_no_numerics && (this->inequal_cons_ > 0 || this->bounds_) &&
                   !governor_->in_monotone_mode()) [[unlikely]] {
            // The free mode's line search, under the experimental
            // `ipm.acceptance_reset_on_free_mu`: a filter without history (Nocedal, Wächter &
            // Waltz 2009 §5; Ipopt AdaptiveMuUpdate resets its line search on every free-mode
            // iteration, the switch to the fixed mode being the mu_event above). Every free
            // iteration, not only those whose μ moved: the free mode's convergence is the
            // governor's progress test (NWW 2009 Algorithm A), not the filter's, and keeping
            // history only while the oracle happens to repeat its μ (at a clamp) would make the
            // free-mode acceptance depend on that accident, which no theory asks for. Not inside a
            // nested restoration phase: its line search runs on the phase's own filter, over the
            // restoration subproblem (Ipopt runs that phase monotone), and is left as it was.
            // With no barrier term or no numerics the barrier parameter did not move and no line
            // search follows.
            if (this->acceptance_->reset_barrier_history())
                exp_slot(this->result_.counters.diagnostics.experimental,
                         kExpSlotIpmAcceptanceFreeMuResets)++;
        }

        // [NEWTON FORM IN] Install the mu-form variable-bound terms on the primal
        // right-hand side for the corrector solve (see the staging comment above
        // the convergence check). The block is snapshotted first so the restore
        // after the step is an exact copy back rather than an add-then-subtract
        // round trip, which would not return the same bits. Uses step_mu, the
        // barrier parameter the rest of this iteration's step algebra is formed
        // at; it differs from mu only inside a nested restoration phase.
        if (this->bounds_) {
            this->bound_grad_scratch_ = v_rhs.prim_grad();
            detail::accumulate_bound_barrier_gradient(v_xsl.primals(), *this->bounds_, step_mu,
                                                      v_rhs.prim_grad());
        }

        // The REAL step solve (distinct from the PROBE predictor solve, which
        // moved into ClassicAdaptiveGovernor::update_barrier — see its solve-into
        // comment): the solution is written straight into DXSL and negated in
        // place, keeping the existing order (solve, then negate) so nothing
        // about the arithmetic moves.
        if (!kkt_no_numerics) [[likely]] {
            this->kkt_sol_.solve(RHS, DXSL);
            // The experimental `ipm.step_residual_test`: the solve is checked by its residual,
            // refined, and on a poor factorization re-solved on a fresh analysis.
            if (this->experimental_.step_residual_test && !kkt_exhausted) [[unlikely]] {
                const int extra =
                    this->step_residual_test(RHS, DXSL, Hpert0, Incr, nhpert, nhpert_cum, base_prox,
                                             dual_shift, kkt_exhausted, kkt_dc_applied);
                if (extra > 0) {
                    Citer.h_facs += extra;
                    this->result_.counters.inertia_corrections += extra;
                    Hpert0 = std::max(opts_.advanced.inertia_correction_initial,
                                      nhpert * opts_.advanced.inertia_correction_decrease);
                    FirstPert = false;
                    Citer.h_pert = nhpert;
                    Citer.h_pert_cum = nhpert_cum;
                    if (opts_.advanced.inertia_mode == IpmInertiaMode::kProximalRegularization)
                        rho_k = hven::detail::prox_reg_decay(
                            base_prox + nhpert, opts_.advanced.inertia_correction_decrease);
                }
                if (this->kkt_sol_.info() != Eigen::Success) [[unlikely]] {
                    kkt_no_numerics = true;
                    kkt_no_numerics_at_guard = true;
                }
            }
            // A dense-arm factorization's inertia cannot see numerical singularity
            // (Bunch-Kaufman counts a tiny pivot as nonzero); the solve's residual
            // ratio can. Never entered on a sparse factorization.
            if (this->kkt_sol_.arm() == hven::linear::FactorArm::kDense) [[unlikely]] {
                const int extra = this->dense_step_singularity_guard(
                    RHS, DXSL, Hpert0, Incr, nhpert, nhpert_cum, base_prox, dual_shift,
                    kkt_exhausted, kkt_dc_applied);
                if (extra > 0) {
                    Citer.h_facs += extra;
                    this->result_.counters.inertia_corrections += extra;
                    Hpert0 = std::max(opts_.advanced.inertia_correction_initial,
                                      nhpert * opts_.advanced.inertia_correction_decrease);
                    FirstPert = false;
                    Citer.h_pert = nhpert;
                    Citer.h_pert_cum = nhpert_cum;
                    if (opts_.advanced.inertia_mode == IpmInertiaMode::kProximalRegularization)
                        rho_k = hven::detail::prox_reg_decay(
                            base_prox + nhpert, opts_.advanced.inertia_correction_decrease);
                }
                // The guard's re-run left no numerics: the step the guard rejected
                // is discarded (DXSL is zeroed below, whatever the solve left in
                // it) and the iteration is routed exactly as a ladder that ended
                // without numerics.
                if (this->kkt_sol_.info() != Eigen::Success) [[unlikely]] {
                    kkt_no_numerics = true;
                    kkt_no_numerics_at_guard = true;
                }
            }
            // The experimental `ipm.perturbed_pivot_curvature_test`: an inertia count taken
            // through perturbed pivots (or with no count reported) is not trusted on its own;
            // the direction is tested (Chiang & Zavala 2016 Eq. (28)) and, on failure, delta_w is
            // raised through the ladder and the step re-solved. A factorization reporting no
            // perturbed pivot is not touched.
            if (this->experimental_.perturbed_pivot_curvature_test && !kkt_no_numerics &&
                !kkt_exhausted) [[unlikely]] {
                const int extra = this->perturbed_pivot_curvature_guard(
                    RHS, DXSL, XSL, Hpert0, Incr, nhpert, nhpert_cum, base_prox, dual_shift,
                    kkt_exhausted, kkt_dc_applied);
                if (extra > 0) {
                    Citer.h_facs += extra;
                    this->result_.counters.inertia_corrections += extra;
                    Hpert0 = std::max(opts_.advanced.inertia_correction_initial,
                                      nhpert * opts_.advanced.inertia_correction_decrease);
                    FirstPert = false;
                    Citer.h_pert = nhpert;
                    Citer.h_pert_cum = nhpert_cum;
                    if (opts_.advanced.inertia_mode == IpmInertiaMode::kProximalRegularization)
                        rho_k = hven::detail::prox_reg_decay(
                            base_prox + nhpert, opts_.advanced.inertia_correction_decrease);
                }
                if (this->kkt_sol_.info() != Eigen::Success) [[unlikely]] {
                    kkt_no_numerics = true;
                    kkt_no_numerics_at_guard = true;
                    kkt_no_numerics_at_curvature_guard = true;
                }
            }
        }
        // delta_w^last of Algorithm IC (experimental `ipm.published_inertia_correction`), once this
        // iteration's matrix is final (the guards above grow from the previous step's value): the
        // total shift this step uses, kept when it used none, and 0 after a failed correction.
        if (this->published_ic()) {
            if (kkt_exhausted)
                this->ic_delta_last_ = 0.0;
            else if (Citer.h_facs > 0)
                this->ic_delta_last_ = nhpert_cum;
        }
        // NO NUMERICS, SPLIT ON THE FAILURE'S KIND (Wächter & Biegler 2006,
        // Algorithm IC: a matrix the inertia correction cannot make usable is
        // treated like wrong inertia past the largest perturbation -- the
        // direction is abandoned, no line search runs, and the iteration goes to
        // restoration; the solve gives up only when restoration cannot help).
        //   * A numeric refusal (Eigen::NumericalIssue: Pardiso -4/-7, a dense
        //     exactly singular read, Accelerate's factorization-failed/singular)
        //     takes the exhausted-inertia dispatch below -- elastic re-centre,
        //     then restoration entry, then abort -- with no step.
        //   * Any other failure is a hard backend error: the phase ends
        //     kNumericalError at the loop tail (kkt_no_numerics_hard).
        const bool kkt_no_numerics_numeric =
            kkt_no_numerics && this->kkt_sol_.info() == Eigen::NumericalIssue;
        const bool kkt_no_numerics_hard = kkt_no_numerics && !kkt_no_numerics_numeric;
        if (kkt_no_numerics) [[unlikely]] {
            DXSL.setZero();
            alpha = 0.0;
        }
        DXSL = -DXSL;
        // No direction from a factorization that left no numerics: like a
        // non-finite one it runs no line search and no recovery.
        bool GoodStep = !kkt_no_numerics && std::isfinite(DXSL.squaredNorm());

        // Far slack pairs take their multiplier step from their own complementarity
        // equation (barrier_math.h, kFarSlackWidth). First, so every consumer below
        // -- the bound and elastic recoveries, fraction-to-boundary, the commit --
        // reads the recovered step. Untouched below the width.
        if (GoodStep && this->inequal_cons_ > 0) {
            KktVector v_dxsl_far = kkt_view(DXSL);
            detail::recover_far_slack_multiplier_steps(v_xsl.slacks(), v_xsl.iq_lmults(),
                                                       v_rhs.dual_grad(), v_dxsl_far.slacks(),
                                                       v_dxsl_far.iq_lmults());
        }

        // Bound-multiplier Newton step, recovered from the primal step the
        // condensed system just produced. Taken here, on the RAW solution, before
        // compute_step's fraction-to-boundary rule scales DXSL in place -- the
        // elimination that produced Sigma was written against the unscaled dx.
        if (this->bounds_ && GoodStep) {
            KktVector v_dxsl_bounds = kkt_view(DXSL);
            this->compute_bound_dual_direction(v_xsl.primals(), v_dxsl_bounds.primals(), step_mu);
        }

        // Nested-restoration elastic step recovery. Dead unless a nested
        // restoration strategy is active. The condensed KKT solved for the
        // constraint-multiplier steps Δy in the DXSL eq/iq blocks; recover the
        // eliminated elastic slack/bound-multiplier steps from them BEFORE the
        // fraction-to-boundary machinery scales those blocks in compute_step. The
        // recovered steps feed the elastic caps consulted inside
        // max_primal_dual_step and are committed by apply_elastic_step below.
        if (nested_active) {
            KktVector v_dxsl = kkt_view(DXSL);
            this->restoration_->recover_elastic_steps(step_mu, v_xsl.eq_lmults(), v_xsl.iq_lmults(),
                                                      v_dxsl.eq_lmults(), v_dxsl.iq_lmults());
        }
        QPtimer.stop();

        // Line search. lsobjscale is hoisted out of the GoodStep block below so
        // the recovery-chain hook can forward the identical merit objective
        // scale (obj_scale * lsobjscale) to its acceptance re-test; its value is
        // a pure select on algmode (0.0 for SOE, else 1.0), so hoisting the
        // declaration does not change the value passed to compute_step.
        //
        // While feasibility restoration is active the user objective must
        // contribute exactly 0.0 to the trial merit (the proximal objective is
        // added instead by the trial seams), so lsobjscale is 0.0 there too. The
        // added disjunct is provably false on the default path (restoration_ is
        // null → short-circuit), so the selected value — and every FP operation
        // downstream — is byte-identical when restoration is off.
        double lsobjscale = (algmode == AlgorithmMode::kSoe ||
                             (this->restoration_ && this->restoration_->is_active()))
                                ? 0.0
                                : 1.0;
        // The barrier model slope's objective term (experimental `ipm.barrier_model_slope`): PGX
        // is this iterate's objective-scaled grad f, the gradient of the objective term the trial
        // evaluations carry while lsobjscale is 1; with lsobjscale 0 that term is zero (inside
        // restoration the strategy supplies its own objective's slope). Read by no other path.
        ctx.ls_objective_gradient_ = lsobjscale != 0.0 ? &PGX : nullptr;

        // Trial evaluations from here to the end of the recovery hook may
        // absorb NLP evaluation exceptions; the delta against this snapshot
        // is this iteration's count and drives the un-evaluable-step bypass
        // below.
        const int eval_errs_before = this->eval_error_log_.count_;

        // Set by the un-evaluable-step bypass below and by the no-numerics
        // dispatch, outside restoration, when the committed
        // iterate already satisfies the acceptable tier: it forces this
        // iteration to be the last one, so the solve reports the acceptable
        // level instead of aborting. Read once, next to the !GoodStep
        // divergence override at the bottom of the loop.
        bool exit_at_acceptable = false;
        // Set by the exhausted-inertia-correction dispatch below: the KKT
        // factorization never reached correct inertia and neither an elastic
        // re-center nor a restoration entry was available to resolve it.
        // Terminates the phase as SINGULAR_KKT at the loop tail (same idiom as
        // exit_at_acceptable / exit_stage_stalled).
        bool singular_abort = false;
        // Set by the same dispatch when it was entered for a factorization that
        // left no numerics (a numeric refusal), nothing could resolve it and no
        // acceptable exit was taken (none inside restoration). Ends the phase kNumericalError
        // (stop reason kNone, the message naming the failed factorization).
        bool no_numerics_abort = false;
        // Set with exit_at_acceptable by the same dispatch's acceptable exit, so
        // the tail can say why the solve stopped there.
        bool no_numerics_acceptable = false;

        // Set by the un-evaluable dispatch below when nothing can recover: every
        // trial evaluation failed, the iterate is not acceptable and restoration
        // cannot take over. Ends the phase kNumericalError at the loop tail
        // (IpmPhaseStop::kEvaluationFailure), the same idiom as singular_abort.
        bool evaluation_abort = false;

        // Set by the recovery dispatch below under the experimental `ipm.line_search_alpha_min`
        // when an exhausted ladder nothing resolved is not committed and the iterate is short of
        // the acceptable tier: ends the phase kStalled at the loop tail
        // (IpmPhaseStop::kStageStalled), the same idiom as evaluation_abort. Never set off.
        bool line_search_abort = false;

        // The main step's ladder report, kept apart from ladder_report: a recovery link's inner
        // ladder (the second-order correction's) rewrites that one before the dispatch reads it.
        LineSearchLadderReport main_ladder;

        Funtimer.start();
        ladder_report = LineSearchLadderReport{};
        // THE TINY-STEP TEST (W&B 2006 §3.9; experimental `ipm.line_search_alpha_min` only):
        // max_i |d_i| / (1 + |x_i|) < 10 eps_mach over the primal and slack components of the
        // search direction, before the fraction-to-boundary scaling (the paper's d_k^x). The main
        // ladder then takes the full step once its point evaluates. Not applied inside an active
        // restoration phase (in the reference implementation the restoration phase is a separate
        // solve with its own line search) nor on the fused classic path (the key is refused
        // there).
        ctx.tiny_step_ = false;
        ctx.in_watchdog_ = this->recovery_->in_watchdog();
        ctx.early_soc_mechanism_ = this->mechanism_.get();
        if (this->experimental_.line_search_alpha_min && GoodStep && !tiny_step_floor &&
            lsmode != IpmLineSearchMode::kNone && !this->acceptance_->drives_classic_path() &&
            !(this->restoration_ && this->restoration_->is_active())) [[unlikely]] {
            const KktVector v_dxsl = kkt_view(DXSL);
            ctx.tiny_step_ = (v_dxsl.primals_slacks().array().abs() /
                              (1.0 + v_xsl.primals_slacks().array().abs()))
                                 .maxCoeff() < kTinyStepTol;
        }
        if (GoodStep && step_cap < 1.0) [[unlikely]] {
            // THE CAPPED STEP AFTER A ROLLBACK: compute_step's two halves,
            // with the fraction-to-boundary scaled direction shortened by
            // step_cap between them, so the line search starts below the step
            // that reached an un-evaluable point. alphap/alphad carry the cap so
            // the bound multipliers' step (alpha * alphad) is shortened with it.
            if (ctx.inequal_cons_ > 0 || ctx.bounds_ ||
                (ctx.restoration_ && ctx.restoration_->is_active() &&
                 ctx.restoration_->is_nested()))
                mechanism_->max_primal_dual_step(XSL, DXSL, ctx.fraction_to_boundary_, alphap,
                                                 alphad, ctx);
            DXSL *= step_cap;
            alphap *= step_cap;
            alphad *= step_cap;
            ctx.ladder_primal_fraction_ = primal_step_fraction(ctx, alphap, alphad);
            if (nested_active) {
                this->nested_ls_.primal_fraction *= step_cap;
                this->nested_ls_.dual_fraction *= step_cap;
            }
            alpha = mechanism_->run_acceptance_backtrack(lsmode, obj_scale * lsobjscale, step_mu,
                                                         prim_obj, barr_obj, XSL, DXSL, Temp, RHS,
                                                         RHS2, *acceptance_, Citer, iters, ctx);
        } else if (GoodStep) {
            // compute_step fuses the fraction-to-boundary scaling (former
            // `if (inequal_cons_ > 0) max_primal_dual_step(...)`, now guarded
            // identically inside compute_step and MUTATING DXSL in place) and
            // the acceptance backtrack on the scaled DXSL. This is the riskiest
            // FP-order seam: negate -> block-scale by
            // alphap/alphad -> `xsl + alpha*dxsl` trial -> `XSL += alpha*DXSL`.
            alpha = mechanism_->compute_step(lsmode, obj_scale * lsobjscale, step_mu, prim_obj,
                                             barr_obj, XSL, DXSL, Temp, RHS, RHS2, *acceptance_,
                                             alphap, alphad, Citer, iters, ctx);

        } else {
            Citer.h_facs = -1;
        }
        ctx.tiny_step_ = false;

        // The main step's line-search counters (experimental store; unowned ones are written by
        // every solve, the alpha_min one only under its key). Read before any recovery link runs,
        // so the report is the main ladder's; on the classic path the trial count is read off
        // ls_iters (a rejected ladder records every trial, an accepted one the trials before it).
        main_ladder = ladder_report;
        if (GoodStep && lsmode != IpmLineSearchMode::kNone) {
            ExperimentalCounters &xc = this->result_.counters.diagnostics.experimental;
            const Index rungs =
                this->acceptance_->drives_classic_path()
                    ? static_cast<Index>(Citer.accepted ? Citer.ls_iters + 1 : Citer.ls_iters)
                    : static_cast<Index>(main_ladder.rungs_tested);
            exp_slot(xc, kExpSlotIpmLineSearchRungsTested) += rungs;
            if (main_ladder.soc_accepted)
                exp_slot(xc, kExpSlotIpmSecondOrderCorrectionsAccepted)++;
            if (!Citer.accepted) {
                exp_slot(xc, kExpSlotIpmLineSearchExhaustedLadders)++;
                if (main_ladder.alpha_min_exit)
                    exp_slot(xc, kExpSlotIpmLineSearchAlphaMinExits)++;
            }
        }

        // Inertia-correction exhaustion (Ipopt-faithful fail-the-step): a step
        // solved on a factorization that never reached correct inertia must not
        // be accepted on merit. The rejection is forced here -- the bookkeeping
        // below (and the acceptance accounting) reads accepted_ -- and the
        // dedicated dispatch below decides what happens instead. The non-finite
        // case (!GoodStep) already exits as DIVERGING at the loop tail -- the
        // non-finite verdict dominates and needs no special-casing here.
        // `|| kkt_no_numerics` is redundant (no line search ran to accept
        // anything); it states that a no-numerics iteration is never accepted.
        if (kkt_exhausted || kkt_no_numerics) {
            // The line search has already registered its accept (filter entry, reset counters);
            // the step is not taken, so the acceptance takes the registration back. Only for an
            // accept of this iteration: with no line search, an earlier step's accept is armed.
            if (Citer.accepted)
                this->acceptance_->retract_last_acceptance();
            Citer.accepted = false;
        }

        // The tiny-step rule's run (experimental `ipm.line_search_alpha_min` only): a taken tiny
        // step extends it, anything else ends it; the second consecutive one asks the next
        // barrier update to reduce mu (or to stop at its floor).
        if (this->experimental_.line_search_alpha_min && !tiny_step_floor) [[unlikely]] {
            if (main_ladder.tiny_step && Citer.accepted) {
                exp_slot(this->result_.counters.diagnostics.experimental,
                         kExpSlotIpmLineSearchTinySteps)++;
                if (++tiny_step_run >= 2)
                    tiny_step_pending = true;
            } else {
                tiny_step_run = 0;
            }
        }

        Funtimer.stop();

        // Recovery-chain hook. This is where a rejected step's
        // recovery gets a say -- SOC -> extended-backtrack -> watchdog-revert
        // -> feasibility-switch dispatch from this point (see
        // rebuild_globalization_components's wiring comment for how the
        // chain is assembled from opts_). The
        // inertia/perturbation ladder above (factor_impl's Zfac cycling +
        // escalation) is a SEPARATE mechanism and stays out of this chain
        // (a future inertia-dispatch stage may wire it in) -- it is NOT
        // invoked or bypassed here.
        //
        // The call is GATED on an actual rejection: should_dispatch_recovery
        // fires the hook only when the line search reported the trial step
        // not-accepted (Citer.accepted_ == false, set by the merit test) AND the
        // KKT step direction was usable (GoodStep). An accepted step -- full or
        // backtracked -- never reaches the hook, and the !GoodStep path (which
        // runs no line search) is excluded too. On the default solve path every
        // step is accepted, so the hook is never invoked at all. It is
        // additionally gated on !kkt_exhausted: an exhausted factorization's
        // forced rejection is owned by the dedicated dispatch below, which runs
        // INSTEAD of the chain.
        //
        // By default recovery_ is a NoopRecovery
        // (rebuild_globalization_components() installs it whenever
        // max_soc_ == 0, ls_extended_iters_ == 0, and watchdog_ == false),
        // whose on_step_rejected() unconditionally returns kAcceptAsIs and
        // touches no state, so the kAcceptAsIs branch below is exactly
        // today's control flow (take whatever alpha/DXSL compute_step
        // produced). When any of SOC/extended-backtrack/watchdog are enabled,
        // recovery_ may instead return kRetry after replacing DXSL/alpha (and
        // alphap/alphad) in place with an accepted or reverted step — applied
        // by the XSL += alpha*DXSL commit below.
        //
        // resolved_depth is seeded to the unresolved sentinel and only
        // written by a link that actually resolves the rejection (see
        // recovery_chain.h's kRecoveryDepth* constants); it always ends up
        // valid by the time the histogram below reads it, since every link
        // on every path either writes it or leaves the seeded default.
        //
        // Exhausted inertia correction takes its own route, bypassing the chain.
        // Every merit-retry link in it -- extended backtracking and the
        // watchdog's relaxed acceptance re-test or re-accept the SAME direction
        // the exhausted factorization produced; SOC and the soft feasibility
        // pre-stage re-solve or re-trial on that same never-correct-inertia
        // factorization -- so any of them could "resolve" the forced rejection
        // by committing a step no correct-inertia system vetted (an
        // indefinite-curvature direction can decrease the merit perfectly well
        // while walking into a saddle). Only two outcomes count as genuine
        // resolutions here, and neither commits such a step: re-centering the
        // elastic pairs of an active nested l1 phase, and entering feasibility
        // restoration. Failing both, the phase aborts. The reference method
        // treats the same condition as a step-computation error and goes to
        // restoration or gives up; it never re-tests the direction. Trial
        // evaluations that threw during this iteration's line search do not
        // divert this route: SINGULAR_KKT is decisive over the un-evaluable
        // dispatch's acceptable-tier exit (see the loop tail), and the
        // exception count still lands in the iterate via eval_exceptions_.
        //
        // A FACTORIZATION THAT LEFT NO NUMERICS ON A NUMERIC REFUSAL takes this
        // route too (Algorithm IC treats a singular matrix like wrong inertia),
        // with no step at all: DXSL is zero and alpha 0, and none of its
        // outcomes solves -- the re-centre is closed-form on the saved
        // residuals, the restoration entry reads the residual vectors, the
        // iterate's barrier account (the governor's tail at the current mu, run
        // above in place of the governor) and mu. Having no wrong-inertia
        // numerics to call decisive, it takes the un-evaluable dispatch's order:
        // an iterate already at the acceptable tier stops there (outside
        // restoration only -- inside it Citer carries the restoration
        // subproblem's residuals, which say nothing about the true problem),
        // then the elastic re-centre, then restoration entry, and failing all
        // three kNumericalError with the failed factorization named. The
        // wrong-inertia order (re-centre, entry, SINGULAR_KKT) is unchanged.
        //
        // A WATCHDOG REVERT TAKES EFFECT AT THE COMMIT. The chain writes the reference point into
        // XSL (and its bound multipliers and slack relaxations into the engine), but RHS, prim_obj
        // and this iteration's row were measured at the point being left. So the left point is put
        // back for the bookkeeping and the exit test below, which then read one point, and the
        // reference point goes in at the commit site, to be evaluated by the next iteration.
        bool watchdog_reverted = false;
        if (opts_.advanced.watchdog) {
            watchdog_other_xsl = XSL;
            watchdog_other_duals = this->bound_duals_;
            watchdog_other_relaxation = this->slack_relaxation_;
        }
        auto exchange_watchdog_points = [&] {
            std::swap_ranges(XSL.data(), XSL.data() + XSL.size(), watchdog_other_xsl.data());
            std::swap(this->bound_duals_, watchdog_other_duals);
            this->slack_relaxation_.swap(watchdog_other_relaxation);
            ctx.slack_relaxation_ = this->slack_relaxation();
        };
        if (tiny_step_floor) [[unlikely]] {
            // THE TINY-STEP RULE'S ENDING (W&B 2006 §3.9; experimental
            // `ipm.line_search_alpha_min`): two consecutive tiny steps and mu already at its floor
            // (or no barrier term) -- "the algorithm terminates with a warning message" (Ipopt:
            // STOP_AT_TINY_STEP). Whatever this iteration's line search found is not taken; the
            // phase stops at this iterate, as kAcceptable when it meets the acceptable tolerances,
            // else as kStalled.
            alpha = 0.0;
            Citer.accepted = false;
            if (this->iterate_acceptable(Citer)) {
                exit_at_acceptable = true;
                this->stop_detail_ = fmt::format(
                    "stopped at an acceptable iterate: the search direction was numerically "
                    "insignificant at two consecutive iterations and the barrier parameter could "
                    "not be reduced further (iteration {})",
                    Citer.iteration);
            } else {
                this->stop_detail_ = fmt::format(
                    "the search direction was numerically insignificant (every primal component "
                    "below 10 machine epsilon relative to the iterate) at two consecutive "
                    "iterations and the barrier parameter could not be reduced further: the "
                    "problem is solved to the best accuracy the finite precision allows "
                    "(iteration {})",
                    Citer.iteration);
                line_search_abort = true;
            }
        } else if ((kkt_exhausted && GoodStep) || kkt_no_numerics_numeric) {
            int resolved_depth = kRecoveryDepthUnresolved;
            if (kkt_no_numerics_numeric &&
                !(this->restoration_ && this->restoration_->is_active()) &&
                this->iterate_acceptable(Citer)) {
                // Stop at the acceptable iterate: no step, nothing resolved.
                alpha = 0.0;
                exit_at_acceptable = true;
                no_numerics_acceptable = true;
            } else if (nested_active && this->try_recenter_elastics(step_mu)) {
                // Nested l1 restoration active: re-center the elastic pairs in
                // closed form at the current phase mu and discard the step
                // (alpha = 0 no-ops the XSL += alpha*DXSL commit below; the
                // re-centered elastics change the NEXT iteration's condensed
                // system). try_recenter_elastics enforces the one-shot budget,
                // so a second consecutive exhaustion falls through to the
                // restoration/abort decision below.
                alpha = 0.0;
                resolved_depth = kRecoveryDepthRestoration;
            } else {
                const double violation_sk = this->constraint_violation_l1(v_rhs);
                if (this->restoration_ && !this->restoration_->is_active() &&
                    this->restoration_->entry_permitted(violation_sk, ctx) &&
                    this->recovery_->cancel_watchdog(XSL, ctx)) {
                    // An open watchdog window cancels to its reference point instead of
                    // entering restoration from a relaxed trial point (Ipopt: a step
                    // computation failure inside the watchdog runs StopWatchDog first).
                    alpha = 0.0;
                    resolved_depth = kRecoveryDepthWatchdog;
                    watchdog_reverted = true;
                } else if (this->restoration_ && !this->restoration_->is_active() &&
                           this->restoration_->entry_permitted(violation_sk, ctx)) {
                    // Enter feasibility restoration, skipping the soft
                    // pre-stage, whose trial would be the very direction the
                    // exhausted factorization produced -- the same precedent as
                    // the un-evaluable-step dispatch in the chain below.
                    enter_restoration(Citer, prim_obj, barr_obj, violation_sk);
                    alpha = 0.0;
                    resolved_depth = kRecoveryDepthRestoration;
                } else if (kkt_no_numerics_numeric) {
                    // Nothing can resolve a factorization that left no numerics
                    // (the acceptable exit was tested first): abort.
                    alpha = 0.0;
                    no_numerics_abort = true;
                } else {
                    // Nothing can resolve it: discard the step and abort the
                    // phase as SINGULAR_KKT at the loop tail.
                    alpha = 0.0;
                    singular_abort = true;
                }
            }
            this->result_.counters.recovery_depth_histogram[resolved_depth]++;
        } else if (should_dispatch_recovery(GoodStep, Citer)) {
            int resolved_depth = kRecoveryDepthUnresolved;
            const Index watchdog_before = this->result_.counters.watchdog_activations;
            const RecoveryChain::Action recovery_action = this->recovery_->on_step_rejected(
                Citer, iters, ctx, *acceptance_, *mechanism_, lsmode, obj_scale * lsobjscale,
                step_mu, prim_obj, barr_obj, XSL, DXSL, Temp, RHS, RHS2, alpha, alphap, alphad,
                this->result_.counters.soc_steps, resolved_depth,
                this->result_.counters.watchdog_activations);
            switch (recovery_action) {
            case RecoveryChain::Action::kAcceptAsIs:
                // No link resolved the ordinary rejection: take the step
                // compute_step produced (DXSL/alpha unchanged). Exhausted
                // inertia correction never reaches this switch — it takes the
                // dedicated dispatch above. EXCEPTION (dead off the nested
                // path): while a nested l1 restoration phase is active and no
                // recovery link resolved the rejection (resolved_depth still the
                // unresolved sentinel — the discriminator FeasibilitySwitchRecovery
                // uses, since a watchdog-resolved kAcceptAsIs stamps its own depth),
                // the second-level fallback re-centers the elastic pairs in closed
                // form at the current phase μ INSTEAD of taking the failed step
                // (disclosure (f) in l1_restoration.h). try_recenter_elastics
                // enforces the one-shot budget: on the first exhaustion of a
                // consecutive-failure run it re-centers, discards the failed step
                // (alpha = 0 no-ops the XSL += alpha*DXSL commit — the re-centered
                // elastics change the NEXT iteration's condensed system), and marks
                // the iterate into the restoration recovery bucket; a second
                // consecutive exhaustion falls through here to accept-as-is. The
                // iteration is already counted in the in-mode total by the
                // top-of-loop stay-in-mode note_iteration(), so it is not
                // re-counted here.
                if (nested_active && resolved_depth == kRecoveryDepthUnresolved &&
                    this->try_recenter_elastics(step_mu)) {
                    alpha = 0.0;
                    resolved_depth = kRecoveryDepthRestoration;
                } else if (this->eval_error_log_.count_ > eval_errs_before) {
                    // Un-evaluable fallback step: at least one trial evaluation
                    // threw during this iteration's acceptance attempts, so
                    // committing the never-evaluated fallback step risks
                    // turning the next iteration's committed-point evaluation
                    // into a fatal error. Never accept it (this deliberately
                    // overrides a watchdog-relaxed acceptance too).
                    //
                    // What happens instead mirrors the reference interior-point
                    // method's handling of a failed line search, in its order:
                    //
                    //   1. If the CURRENT (committed) iterate already satisfies
                    //      the acceptable convergence tier -- outside restoration
                    //      only: inside it Citer carries the restoration
                    //      subproblem's residuals (the proximal gradient or the
                    //      condensed elastic residual), which say nothing about
                    //      the true problem -- stop here and report
                    //      the acceptable level rather than aborting. A single
                    //      transient evaluation excursion must not throw away a
                    //      solve that is already at a usable point — the common
                    //      case being a near-feasible warm start, where the
                    //      restoration guard below would refuse entry anyway.
                    //      The failed step is discarded (alpha = 0), the iterate
                    //      stays un-accepted, and the loop finishes this
                    //      iteration's bookkeeping before exiting normally.
                    //   2. Otherwise enter feasibility restoration, when a
                    //      strategy is configured, inactive, and entry-permitted
                    //      — skipping the soft pre-stage, whose trial is the very
                    //      step that could not be evaluated.
                    //   3. Otherwise abort with the latched evaluation error
                    //      wrapped in solver context.
                    //
                    // Citer carries this iterate's residuals here:
                    // fill_residual_info() wrote them from the committed XSL
                    // before the factorization above, and nothing since has
                    // touched XSL (the `XSL += alpha*DXSL` commit is below the
                    // loop's exit check).
                    const double violation_ue = this->constraint_violation_l1(v_rhs);
                    if (!(this->restoration_ && this->restoration_->is_active()) &&
                        this->iterate_acceptable(Citer)) {
                        alpha = 0.0;
                        Citer.accepted = false;
                        exit_at_acceptable = true;
                    } else if (this->restoration_ && !this->restoration_->is_active() &&
                               this->restoration_->entry_permitted(violation_ue, ctx) &&
                               this->recovery_->cancel_watchdog(XSL, ctx)) {
                        // An open watchdog window cancels to its reference point instead
                        // (Ipopt: an evaluation error inside the watchdog runs StopWatchDog).
                        alpha = 0.0;
                        Citer.accepted = false;
                        resolved_depth = kRecoveryDepthWatchdog;
                        watchdog_reverted = true;
                    } else if (this->restoration_ && !this->restoration_->is_active() &&
                               this->restoration_->entry_permitted(violation_ue, ctx)) {
                        enter_restoration(Citer, prim_obj, barr_obj, violation_ue);
                        alpha = 0.0;
                        Citer.accepted = false;
                        // Deliberately overwrites resolved_depth on a watchdog-resolved
                        // path too (kRecoveryDepthWatchdog -> kRecoveryDepthRestoration),
                        // so the recovery-depth histogram attributes this iteration to
                        // restoration, not to the watchdog relaxation it superseded.
                        resolved_depth = kRecoveryDepthRestoration;
                    } else {
                        // NOTHING CAN RECOVER (a status, no longer a thrown
                        // std::runtime_error -- an evaluation failure is the model's,
                        // and the exception contract reports it as one). The phase
                        // ends kNumericalError at the committed iterate.
                        //
                        // alpha was reduced once more after the last rejected rung, so
                        // the smallest fraction actually evaluated is alpha * alpha_red_.
                        this->stop_detail_ = fmt::format(
                            "the model could not be evaluated at any trial step of iteration {} "
                            "({} evaluation failure(s); smallest trial step fraction {:.3e}) and "
                            "feasibility restoration was unavailable (not configured, entry "
                            "refused, or already active); last: {}",
                            Citer.iteration, this->eval_error_log_.count_ - eval_errs_before,
                            alpha * opts_.advanced.backtrack_divisor,
                            this->eval_error_log_.last_message_);
                        alpha = 0.0;
                        Citer.accepted = false;
                        evaluation_abort = true;
                    }
                } else if (resolved_depth == kRecoveryDepthUnresolved && !Citer.accepted) {
                    // NOTHING RESOLVED AN EXHAUSTED LADDER. Off (v0.2.0): the step compute_step
                    // left -- one division below the last rejected trial, never tested -- is
                    // committed below, counted. Under the experimental `ipm.line_search_alpha_min`
                    // it is never committed (alpha = 0). Restoration, when configured and
                    // permitted, was the chain's own answer (FeasibilitySwitchRecovery) and never
                    // reaches here; what is left is Ipopt's order after it: stop at an acceptable
                    // current iterate (outside restoration only, as above), else stop kStalled.
                    ExperimentalCounters &xc = this->result_.counters.diagnostics.experimental;
                    if (!this->experimental_.line_search_alpha_min) {
                        if (alpha > 0.0)
                            exp_slot(xc, kExpSlotIpmUntestedStepCommits)++;
                    } else {
                        alpha = 0.0;
                        exp_slot(xc, kExpSlotIpmLineSearchFailureExits)++;
                        if (!(this->restoration_ && this->restoration_->is_active()) &&
                            this->iterate_acceptable(Citer)) {
                            exit_at_acceptable = true;
                            this->stop_detail_ = fmt::format(
                                "stopped at an acceptable iterate: the line search found no "
                                "acceptable trial step at iteration {}",
                                Citer.iteration);
                        } else {
                            this->stop_detail_ = fmt::format(
                                "the line search found no acceptable trial step at iteration {}: "
                                "{} trial(s) rejected, the smallest step tried {:.3e} "
                                "({}), and feasibility restoration was unavailable (not "
                                "configured, entry refused, or already active); the step was not "
                                "taken",
                                Citer.iteration, main_ladder.rungs_tested,
                                main_ladder.rungs_tested > 0
                                    ? main_ladder.primal_fraction *
                                          std::pow(opts_.advanced.backtrack_divisor,
                                                   -(main_ladder.rungs_tested - 1))
                                    : 0.0,
                                main_ladder.trial_bound_exit
                                    ? fmt::format("the ladder's bound of {} trials",
                                                  kLineSearchMaxTrials)
                                    : fmt::format("the next is below the minimum step {:.3e}",
                                                  main_ladder.alpha_min));
                            line_search_abort = true;
                        }
                    }
                } else if (this->experimental_.line_search_alpha_min &&
                           resolved_depth == kRecoveryDepthWatchdog && Citer.accepted) {
                    // THE WATCHDOG'S RELAXED STEP, a published exception to never committing a
                    // rejected trial (W&B 2006 §3.2, Case II; Chamberlain et al. 1982). Under the
                    // key it takes the first trial of the ladder -- the full fraction-to-boundary
                    // step, which was evaluated (an un-evaluable trial took the branch above; the
                    // key ignores max_line_search_backtracks, so the first trial always runs) --
                    // as Ipopt's watchdog iteration does, never an untested rung.
                    alpha = main_ladder.rungs_tested > 0 ? 1.0 : 0.0;
                    exp_slot(this->result_.counters.diagnostics.experimental,
                             kExpSlotIpmLineSearchWatchdogSteps)++;
                }
                break;
            case RecoveryChain::Action::kRetry:
                // The recovery chain committed a corrected/reverted step into
                // DXSL/alpha.
                watchdog_reverted = resolved_depth == kRecoveryDepthWatchdog;
                break;
            case RecoveryChain::Action::kSwitchToFeasibility: {
                // Enter feasibility-restoration mode. The recovery link only
                // SIGNALS (it mutates nothing); the actual mode entry happens
                // here. Discard the rejected step (alpha = 0 no-ops the
                // XSL += alpha*DXSL commit below). The shared orchestration builds
                // the TRUE-objective (θ, f) entry measures at this point (this
                // iterate was evaluated in optimality mode; restoration begins on
                // the NEXT iteration), dispatches to the proximal or nested entry
                // path (the nested path additionally stashes μ, sets μ ←
                // entry_mu(), resets the governor, and applies the verified
                // multiplier init), notifies the acceptance strategy, and resets
                // the recovery chain (WatchdogRecovery's armed-state/counters and
                // objective-scale-bound revert snapshot must not survive the
                // switch — same precedent as run_phase_sequence()'s per-phase
                // reset). FeasibilitySwitchRecovery is the only link that produces
                // this Action, and only when restoration_ is non-null and inactive
                // (so the calls below are safe).
                if (this->experimental_.line_search_alpha_min && this->restoration_->is_nested() &&
                    this->iterate_acceptable(Citer)) [[unlikely]] {
                    // Ipopt's order (see the soft step above): an acceptable current iterate
                    // ends the solve instead of entering restoration.
                    alpha = 0.0;
                    exit_at_acceptable = true;
                    this->stop_detail_ = fmt::format(
                        "stopped at an acceptable iterate: the line search found no acceptable "
                        "step at iteration {}, and restoration is not entered from an "
                        "acceptable point",
                        Citer.iteration);
                    break;
                }
                enter_restoration(Citer, prim_obj, barr_obj, this->constraint_violation_l1(v_rhs));
                alpha = 0.0;
                break;
            }
            case RecoveryChain::Action::kSoftFeasibilityStep: {
                // Nested soft feasibility pre-stage. Before committing to the
                // full l1 restoration phase, try the full fraction-to-boundary
                // step on the current search direction (DXSL already carries the
                // fraction-to-boundary scaling) under a primal-dual-error
                // reduction test. If the trial reduces the primal-dual error,
                // take the full step and stay in the pre-stage (the successive-
                // soft-iteration counter persists in FeasibilitySwitchRecovery;
                // the pre-stage exits when a later iteration's ordinary
                // acceptance test recovers on its own, resetting the counter via
                // notify_step_accepted). Otherwise escalate to the full mode
                // entry here — the same enter_feasibility_restoration the
                // kSwitchToFeasibility case runs, so the acceptance-strategy
                // feasibility notification is issued exactly once, at that entry,
                // and never during the pre-stage. The soft step is an ordinary
                // step of the outer phase, evaluated under the current algmode/obj_scale
                // and the barrier parameter soft_mu below. Only
                // FeasibilitySwitchRecovery produces this Action, and only for a
                // nested strategy that is inactive and, off the key
                // `ipm.line_search_alpha_min`, entry-permitted (on the key the
                // entry test comes after the soft step).
                // Under the experimental `ipm.line_search_alpha_min` the pre-stage is W&B 2006
                // §3.3.2 (Algorithm KKT Error Reduction, entered from A-9), a published
                // exception to never committing a rejected trial: its start augments the filter
                // with this iterate as A-9 does (Ipopt PrepareRestoPhaseStart; once per
                // pre-stage, a no-op for the funnel), so the pre-stage's exit -- the ordinary
                // acceptance test a later iteration passes (R-4) -- is against F_{k+1}.
                if (this->experimental_.line_search_alpha_min) {
                    ProgressMeasures pre_stage;
                    pre_stage.infeasibility = this->constraint_violation_l1(v_rhs);
                    pre_stage.objective = prim_obj;
                    pre_stage.auxiliary = barr_obj;
                    this->acceptance_->prepare_restoration_start(pre_stage);
                }
                // The barrier parameter both primal-dual errors are measured at. Under the key, the
                // one the step was computed for (W&B 2006 R-3: F_mu at the barrier problem the
                // regular step solves, mu_j after this iteration's update A-3), or 0 while a free
                // mode sets mu (Nocedal, Waechter & Waltz 2009 Sec. 5: the free mode's progress is
                // the original problem's KKT error; Ipopt TrySoftRestoStep likewise). Off the key,
                // eval_mu, the parameter before the update (v0.2.0).
                double soft_mu = eval_mu;
                if (this->experimental_.line_search_alpha_min)
                    soft_mu = this->governor_->in_monotone_mode() ? step_mu : 0.0;
                if (this->try_soft_feasibility_step(algmode, obj_scale, soft_mu, XSL, DXSL, Temp,
                                                    RHS, RHS2, PGX, alphap, alphad)) {
                    // Take the full fraction-to-boundary step; the outer loop's
                    // XSL += alpha*DXSL commit applies it.
                    alpha = 1.0;
                    Citer.accepted = true;
                    if (this->experimental_.line_search_alpha_min)
                        exp_slot(this->result_.counters.diagnostics.experimental,
                                 kExpSlotIpmLineSearchSoftSteps)++;
                } else if (this->experimental_.line_search_alpha_min &&
                           this->iterate_acceptable(Citer)) [[unlikely]] {
                    // Ipopt's order after a failed soft step (BacktrackingLineSearch::
                    // FindAcceptableTrialPoint): an acceptable current iterate ends the solve
                    // (ACCEPTABLE_POINT_REACHED) before the almost-feasible guard and the entry.
                    alpha = 0.0;
                    exit_at_acceptable = true;
                    this->stop_detail_ = fmt::format(
                        "stopped at an acceptable iterate: the line search and the soft "
                        "restoration step found no acceptable step at iteration {}, and "
                        "restoration is not entered from an acceptable point",
                        Citer.iteration);
                } else if (this->experimental_.line_search_alpha_min &&
                           !this->restoration_->entry_permitted(
                               this->constraint_violation_l1(v_rhs), ctx)) [[unlikely]] {
                    // Under the key the soft step precedes the entry test (Ipopt's order; see
                    // FeasibilitySwitchRecovery), so a failed soft step can meet a refused entry:
                    // the almost-feasible guard, or max_restoration_entries 0 (the soft step is
                    // the nested phase's, whose entries do not count under the key). Then stop
                    // at an acceptable current iterate, else abort (STEP_COMPUTATION_FAILED; here
                    // kStalled, as after an exhausted ladder with restoration unavailable).
                    alpha = 0.0;
                    exp_slot(this->result_.counters.diagnostics.experimental,
                             kExpSlotIpmLineSearchFailureExits)++;
                    if (this->iterate_acceptable(Citer)) {
                        exit_at_acceptable = true;
                        this->stop_detail_ = fmt::format(
                            "stopped at an acceptable iterate: the line search and the soft "
                            "restoration step found no acceptable step at iteration {}",
                            Citer.iteration);
                    } else {
                        this->stop_detail_ = fmt::format(
                            "the line search found no acceptable trial step at iteration {}, the "
                            "soft restoration step did not reduce the primal-dual error, and "
                            "feasibility restoration was refused (the point is near-feasible, or "
                            "max_restoration_entries is 0); the step was not taken",
                            Citer.iteration);
                        line_search_abort = true;
                    }
                } else {
                    enter_restoration(Citer, prim_obj, barr_obj,
                                      this->constraint_violation_l1(v_rhs));
                    alpha = 0.0;
                }
                break;
            }
            case RecoveryChain::Action::kGiveUp:
                throw std::logic_error("hven interior-point solver: recovery gave up on the step, "
                                       "but no give-up handling exists yet "
                                       "(no recovery link can produce this Action)");
            }
            Citer.soc = resolved_depth == kRecoveryDepthSoc;
            Citer.watchdog = this->result_.counters.watchdog_activations > watchdog_before;
            this->result_.counters.recovery_depth_histogram[resolved_depth]++;
        } else if (GoodStep && Citer.accepted) {
            // Mirrors should_dispatch_recovery's gate (GoodStep && !accepted_)
            // for its complement: a genuinely accepted iteration, where the
            // rejection hook above was skipped. See notify_step_accepted() on
            // RecoveryChain (recovery_chain.h) for what a link may do with
            // this -- WatchdogRecovery resets its consecutive-shortened-
            // iteration count here (watchdog.h).
            this->recovery_->notify_step_accepted();
        }

        if (watchdog_reverted)
            exchange_watchdog_points();

        // Re-arm the one-shot second-level re-center budget on any accepted step
        // (nested l1 restoration only, disclosure (f) in l1_restoration.h): an
        // accepted step ends the consecutive-failure run the one-shot guard
        // protects against, so a later ladder exhaustion may re-center again.
        // Reached by both branches above (recovery-resolved accept and the
        // no-recovery accept). Dead off the nested path (nested_active false).
        if (nested_active && Citer.accepted)
            this->resto_recentered_ = false;

        // [NEWTON FORM OUT] The step is settled -- every consumer of the mu-form
        // primal block has run (the corrector solve, the line search's
        // directional derivative, and any recovery link that re-solved on the
        // live factorization). Put the block back to grad f + J'lambda so the
        // residual account below reads what it is documented to read, and so the
        // return_best_ snapshot stores a right-hand side in the same form the
        // top of the next iteration would build.
        if (this->bounds_)
            v_rhs.prim_grad() = this->bound_grad_scratch_;

        Citer.alpha_p = alphap;
        Citer.alpha_d = alphad;
        Citer.alpha_t = alpha;
        Citer.eval_exceptions = this->eval_error_log_.count_ - eval_errs_before;

        if (GoodStep) {
            Citer.step_norm = (alpha * DXSL.head(this->primal_vars_)).lpNorm<Eigen::Infinity>();
        }
        Citer.factorizations = this->lifetime_factorize_count() - this->factorizations_at_entry_;
        // The step's dual shift on either inertia path, stored unconditionally (reporting only;
        // both operands are this iteration's factorization's).
        Citer.regularization_dual =
            opts_.advanced.inertia_mode == IpmInertiaMode::kProximalRegularization
                ? std::max(Citer.prox_reg_dual, 0.0)
                : (kkt_dc_applied ? dual_shift : 0.0);
        // The row keeps the residuals and multiplier norms measured at the top of the iteration,
        // and they are not taken again here: neither the point nor its evaluation has changed
        // since, but a nested restoration entered by this iteration has already replaced the
        // multipliers and the measure of the rows, and an elastic re-centre the elastic variables.
        this->fill_iter_info(barr_obj, Citer);
        iters.push_back(Citer);

        // Suspend best-iterate tracking while restoration is active (dead on the
        // default path: restoration_ null). A feasibility-mode iterate's
        // prim_obj/kkt_inf are proximal-scale and must not compete with
        // true-objective iterates for "best" — otherwise return_best_ could
        // report a mixed-scale winner.
        if (this->best_tracking_armed() &&
            !(this->restoration_ && this->restoration_->is_active())) {
            offer_last_row();
        }

        // SITE 2 OF 2 (`ipm.iter`): the ORDINARY END-OF-ITERATION site, after
        // fill_iter_info. Its ROW is this iteration's; the shared iteration
        // callback's matching EVENT fired at the top of this iteration, so the two are still
        // one-for-one and the callback is still the
        // event stream's oracle -- it just runs before the factorization rather
        // than after it.
        //
        // THE ROW IS RENDERED FROM THIS EVENT. It moves the row
        // EARLIER within this iteration -- the direct print sat below
        // `converge_check` -- and nothing between the two writes to the
        // console, so the transcript is unchanged. See the restoration door
        // above for the `Printtimer` note.
        if (TraceSink *const sink = this->trace_; sink != nullptr) {
            Printtimer.start();
            this->emit_iter(*sink, iters);
            Printtimer.stop();
        }
        // THE LATE CALLBACK USED TO FIRE HERE, and it does not any more. Its replacement -- the
        // shared iteration callback -- fires ONE
        // event per `ipm.iter` row at the TOP of the iteration that row belongs
        // to, pre-factorization, which is where the committed point's residuals
        // have just been measured and where a stop can be honoured without
        // spending a factorization on it. See fire_iteration_event's own note
        // and the two dispatch sites above.

        ExitCode = this->converge_check(iters);
        // While a restoration phase is active the row holds the phase's residuals, and the
        // phase's convergence is never the solve's: the verdict on it is taken by the exit tests
        // at the top of the next iteration. The state is read here, not from the top of the
        // iteration (nested_active): the iteration that ENTERS a phase is under it already, and its
        // row, the original problem's, has been judged at the top. exit_at_acceptable below cannot
        // undo this: it is set only from the original problem's residuals, on paths that neither
        // enter a phase nor run inside one.
        if (this->restoration_ && this->restoration_->is_active() &&
            (ExitCode == SolveStatus::kOptimal || ExitCode == SolveStatus::kAcceptable))
            [[unlikely]]
            ExitCode = SolveStatus::kIterationLimit;
        // A factorization that left no numerics has no direction, not a
        // non-finite one: it is never DIVERGING (it ends below, or continues
        // from the dispatch's outcome).
        if (!GoodStep && !kkt_no_numerics)
            ExitCode = SolveStatus::kDiverging;
        // Un-evaluable exhaustion at an already-acceptable iterate (see the
        // bypass above): report the acceptable level so the exit block below
        // terminates the loop. converge_check() only reaches ACCEPTABLE after a
        // sustained run of acceptable iterates; this iterate is acceptable but
        // the solve cannot continue, which is exactly the reference method's
        // "current point is acceptable, stop here" verdict. A stronger verdict
        // already reached (CONVERGED) is left alone; DIVERGING is unreachable
        // here both because the bypass only runs on a usable step direction
        // or on no direction at all (the !GoodStep override above excludes
        // both) and because an acceptable iterate is finite and inside the
        // divergence thresholds (validate() orders convergence <= divergence and
        // acceptable <= divergence, so the effective acceptable tolerance, the
        // larger of the two, is <= divergence). The
        // no-numerics dispatch sets it on the same terms, and says so in
        // stop_detail_ when this is the verdict reported.
        if (exit_at_acceptable && ExitCode == SolveStatus::kIterationLimit)
            ExitCode = SolveStatus::kAcceptable;
        if (no_numerics_acceptable && ExitCode == SolveStatus::kAcceptable) [[unlikely]]
            this->stop_detail_ = fmt::format(
                "stopped at an acceptable iterate: the {} at iteration {} left no numerics",
                kkt_no_numerics_at_guard
                    ? (kkt_no_numerics_at_curvature_guard ? "curvature test's refactorization"
                                                          : "dense step guard's refactorization")
                    : "KKT factorization",
                i);

        // SINGULAR_KKT is decisive: an inertia-correction failure is a
        // step-computation error (Ipopt Error_In_Step_Computation), reported as
        // such even at an otherwise-acceptable iterate.
        if (singular_abort)
            ExitCode = SolveStatus::kNumericalError;

        // No numerics to solve on (the ladder's or the dense guard's last
        // factorization failed) and the iteration cannot continue -- a hard
        // backend error, or a numeric refusal nothing resolved at an iterate
        // short of the acceptable tier: kNumericalError with no reason of its
        // own, as a failed initial factorization; stop_detail_ says what failed.
        // No step was taken.
        if (kkt_no_numerics_hard || no_numerics_abort) [[unlikely]] {
            ExitCode = SolveStatus::kNumericalError;
            this->last_stop_reason_ = IpmPhaseStop::kNone;
            this->stop_detail_ = fmt::format(
                "{} at iteration {} {} ({}); no step can be computed{}",
                kkt_no_numerics_at_guard ? (kkt_no_numerics_at_curvature_guard
                                                ? "the curvature test's refactorization"
                                                : "the dense step guard's refactorization")
                                         : "the inertia-correction ladder",
                i, kkt_no_numerics_at_guard ? "failed" : "ended on a failed KKT factorization",
                kkt_no_numerics_hard ? "backend error" : "numerical issue",
                kkt_no_numerics_hard ? ""
                                     : " and neither an elastic re-centre nor feasibility "
                                       "restoration was available");
        }

        // An un-evaluable iteration nothing could recover (see the dispatch
        // above): kNumericalError, labelled with the reason the message names.
        if (evaluation_abort) {
            ExitCode = SolveStatus::kNumericalError;
            this->last_stop_reason_ = IpmPhaseStop::kEvaluationFailure;
        }

        // An exhausted ladder the experimental `ipm.line_search_alpha_min` did not commit and
        // nothing resolved (see the dispatch above): the phase stops here, labelled a stall. Like
        // exit_stage_stalled it leaves ExitCode alone, so a verdict converge_check already holds
        // wins and NOTCONVERGED resolves to kStalled.
        if (line_search_abort)
            this->last_stop_reason_ = IpmPhaseStop::kStageStalled;

        // exit_stage_stalled (see the stall dispatch above) forces the exit
        // without touching ExitCode: unlike exit_at_acceptable it does not
        // upgrade the verdict, so converge_check's own answer (NOTCONVERGED,
        // or better if this iterate happens to qualify) is what gets reported.
        if (ExitCode == SolveStatus::kOptimal || ExitCode == SolveStatus::kAcceptable ||
            ExitCode == SolveStatus::kDiverging || ExitCode == SolveStatus::kNumericalError ||
            exit_stage_stalled || line_search_abort || i == (this->effective_max_iters_ - 1)) {
            // converge_check's one kAcceptable is its window (the acceptable exits taken where
            // the solve cannot continue set exit_at_acceptable): say so.
            if (ExitCode == SolveStatus::kAcceptable && !exit_at_acceptable &&
                this->stop_detail_.empty())
                this->stop_detail_ = this->acceptable_window_detail();

            // Cap door 1 of 2 (the other is below the loop): the conjunction's
            // own cap disjunct. It fires only when the cap is the ONLY reason
            // this iteration is the last one -- ExitCode is this phase's LOCAL
            // verdict (converge_check's answer for THIS iteration, upgraded in
            // place to DIVERGING/ACCEPTABLE/SINGULAR_KKT just above), so reading
            // it is phase-local by construction and keeps the label from
            // contradicting the verdict it is reported beside. What is NOT read
            // here is result_.status, whose lifetime is the CALL: a later
            // phase would otherwise inherit an earlier one's verdict to decide
            // its own label. The stall store above precedes this in program
            // order, so a stall on the cap iteration keeps kStageStalled. See
            // last_stop_reason() for what the label does and does not claim.
            //
            // A limit reached at this same boundary wins the tie, as on the SQP
            // engine: the label is the limit's and the sequence ends. With both
            // limits empty limit_reached() reads nothing.
            if (i == (this->effective_max_iters_ - 1) && ExitCode == SolveStatus::kIterationLimit &&
                this->last_stop_reason_ == IpmPhaseStop::kNone) {
                this->last_stop_reason_ = this->cap_or_limit_reason();
            }

            // THE TERMINAL RECORD (12b-3, the SQP's rule): a record carries the step that
            // REACHED its point, so an attempt made from this point that ENDS the phase would
            // sit on no record. When the attempt decided the exit -- its factorization could
            // not be corrected (singular_abort) or left no numerics (no_numerics_abort, a hard
            // backend error), its direction was not finite (the DIVERGING override), every
            // trial was un-evaluable (evaluation_abort), or one of the last two stopped the
            // solve at the acceptable iterate (exit_at_acceptable) -- one more record is
            // emitted at the SAME point carrying that attempt. Exits the state or a budget
            // decided (convergence, a stall, the cap) discard their attempt unrecorded, as
            // the SQP's do. Reporting only: outside `iters` (so `iterations` and every
            // counter are untouched), emitted before the return_best substitution so the
            // event describes the point the record does, and the callback action returned
            // on its event is ignored -- the exit and its status were decided above.
            const bool attempt_ended =
                singular_abort || no_numerics_abort || kkt_no_numerics_hard || evaluation_abort ||
                line_search_abort || exit_at_acceptable || (!GoodStep && !kkt_no_numerics);
            if (attempt_ended) {
                if (TraceSink *const sink = this->trace_; sink != nullptr) {
                    Printtimer.start();
                    this->emit_iter(*sink, iters, LiveRecord::kTerminal);
                    Printtimer.stop();
                }
                if (this->iteration_callback_) {
                    const bool interrupt_requested = this->interrupt_requested_;
                    const bool stop_return_best = this->stop_return_best_;
                    CBtimer.start();
                    this->fire_iteration_event(iters, XSL, RHS, iters.back().prim_obj,
                                               LiveRecord::kTerminal);
                    CBtimer.stop();
                    this->interrupt_requested_ = interrupt_requested;
                    this->stop_return_best_ = stop_return_best;
                }
                ++terminal_rows;
            }

            if (rb_applies(ExitCode) && best_recorded) {
                keep_replaced_iterate();
                XSL = BestXSL;
                RHS = BestRHS;
                this->bound_duals_ = this->best_bound_duals_scratch_;
                this->slack_relaxation_ = this->best_slack_relaxation_scratch_;
                ctx.slack_relaxation_ = this->slack_relaxation();
                // The provenance moves with the pair; see the first of these
                // three sites for why.
                this->cur_eval_prov_ = this->best_eval_prov_;
                this->cur_eval_prov_.substituted = true;
                best_substituted = true;
            }

            this->result_.status = ExitCode;
            break;
        }

        // THE NON-FINITE STEP ROLLBACK'S SNAPSHOT, taken before the
        // commit moves the iterate: the point, its bound multipliers, the step
        // fraction and the cap in force. Valid for the next iteration's
        // evaluation only, and only for a step that moved the point outside
        // restoration (a nested phase also moves the elastic variables, which
        // the snapshot does not carry). The cap is spent by this step. The slack-bound
        // relaxations are saved below, by the commit, only if it relaxes one.
        rollback_valid = alpha > 0.0 && !(this->restoration_ && this->restoration_->is_active());
        rollback_relaxation_saved = false;
        if (rollback_valid) {
            rollback_xsl = XSL;
            if (this->bounds_) {
                rollback_z_lower = this->bound_duals_.z_lower_;
                rollback_z_upper = this->bound_duals_.z_upper_;
            }
            rollback_alpha = alpha;
            rollback_cap = step_cap;
        }
        // The cap stays in force until the point this step reaches is screened
        // clean; an alpha = 0 iteration does not spend it.
        cap_reset_pending = alpha > 0.0;

        // Apply step. Under the experimental `ipm.undamped_bound_multiplier_step` the inequality
        // multipliers -- hven's one multiplier per inequality row is the bound multiplier of its
        // slack (the slack's stationarity is eliminated, so the row multiplier and the slack's z
        // are one variable, kept positive by the DUAL fraction-to-the-boundary rule) -- take the
        // whole of their fraction-to-boundary-scaled block (W&B 2006 (14c)), not alpha of it; the
        // primal block and the equality multipliers keep alpha (W&B (14a)-(14b), Ipopt's default
        // alpha_for_y "primal"). A zero step moves nothing.
        if (watchdog_reverted)
            exchange_watchdog_points();
        const bool undamped_duals = this->experimental_.undamped_bound_multiplier_step;
        if (undamped_duals && alpha > 0.0 && this->inequal_cons_ > 0) [[unlikely]]
            this->undamped_iq_scratch_ = v_xsl.iq_lmults();
        XSL += alpha * DXSL;
        if (undamped_duals && alpha > 0.0 && this->inequal_cons_ > 0) [[unlikely]]
            v_xsl.iq_lmults() = this->undamped_iq_scratch_ + kkt_view(DXSL).iq_lmults();
        // The multiplier step of a fraction-to-boundary length @p frac: alpha * frac (v0.2.0),
        // or, under the key, frac itself on a step that moved the point and 0 on one that did not.
        auto bound_dual_step = [&](double frac) {
            if (undamped_duals) [[unlikely]]
                return alpha > 0.0 ? frac : 0.0;
            return alpha * frac;
        };

        // The ONE iterate-commit site, and therefore the only place the bound
        // multipliers move ALONG dz. (They are written at one other site, the
        // nested restoration return, which re-anchors them on the stashed outer
        // barrier parameter applying no dz and moving no x — a different event
        // class, and the same one that has always rewritten the slack
        // multipliers. See the two-event note on bound_duals_ in ipm_solver.h.)
        // Every recovery outcome funnels through the line
        // above: an accepted first trial, a second-order correction, an extended
        // backtrack, a restoration dispatch or a re-center (both alpha = 0), and
        // the watchdog revert (which restores its snapshot into XSL -- and, so
        // the pair stays consistent, its snapshot of the bound multipliers and
        // the slack-bound relaxations too -- and leaves alpha = 0). The dual fraction is
        // alpha*alphad, matching the damping the KKT dual blocks took inside compute_step and the
        // elastic commit below (alphad itself under the experimental
        // `ipm.undamped_bound_multiplier_step`); on the alpha = 0 paths the multipliers do not
        // move, and the kappa_sigma clamp simply re-projects whatever x and z now are.
        //
        // Which barrier parameter that clamp is taken at depends on the barrier
        // schedule in force this iteration: a monotone one holds mu fixed for
        // the whole subproblem, so mu describes the iterate; a free-mode oracle
        // proposes mu for the NEXT step, so the clamp measures the iterate's own
        // average complementarity instead. A phase with no inequality
        // constraints runs no governor at all, which is a fixed-mu schedule by
        // definition; force_monotone_barrier is the nested-restoration route
        // through update_barrier_monotone; otherwise the governor reports its
        // own live mode (always free for classic_adaptive).
        //
        // Under the experimental `ipm.slack_multiplier_clamp` the clamp also covers the slack
        // multipliers and, inside a nested phase, the elastic ones; the elastic step is then
        // committed FIRST (the block below skips it), so the free-mode average and the clamp
        // read the new elastic point, as Ipopt's one trial average reads the whole trial point.
        const bool slack_clamp = this->experimental_.slack_multiplier_clamp;
        const bool elastic_first = slack_clamp && nested_active;
        if (elastic_first) [[unlikely]] {
            this->restoration_->apply_elastic_step(alpha * this->nested_ls_.primal_fraction,
                                                   bound_dual_step(this->nested_ls_.dual_fraction));
        }
        if (this->bounds_ || (slack_clamp && (this->slack_vars_ > 0 || nested_active))) {
            const bool monotone_clip_mu = this->inequal_cons_ == 0 || force_monotone_barrier ||
                                          this->governor_->in_monotone_mode();
            this->apply_bound_dual_step(bound_dual_step(alphad), v_xsl, step_mu, monotone_clip_mu,
                                        nested_active);
        }

        // Commit the recovered elastic step alongside the outer primal/dual step.
        // Dead unless a nested restoration strategy is active. The outer primal
        // block was fraction-to-boundary scaled by alphap and the dual block by
        // alphad inside compute_step, then both damped by the backtrack alpha; the
        // elastic slacks (n,p) share the primal damping alpha·alphap and their
        // bound multipliers (z_n,z_p) the dual damping alpha·alphad, so the
        // condensed elastic variables move in lockstep with the KKT variables they
        // were eliminated from. Reached only on committed steps (this line is
        // skipped on the terminating iteration, exactly like the XSL commit).
        if (nested_active && !elastic_first) {
            // At the fractions the direction under test carried (max_primal_dual_step; the
            // rollback cap; a second-order correction restores them on rejection), the ones every
            // trial of the line search took (NestedLineSearchState) -- so the committed elastic
            // pairs are the tested ones. alphap/alphad equal them except under kAllMinimum,
            // where the primal block took min(alphap, alphad).
            this->restoration_->apply_elastic_step(alpha * this->nested_ls_.primal_fraction,
                                                   bound_dual_step(this->nested_ls_.dual_fraction));
        }

        // Under the experimental `ipm.slack_reset_rule` 2 only the fraction to the boundary keeps
        // s > 0, and a slack can fall below eps_mach mu (and, after enough boundary-limited steps,
        // into the subnormal range): Waechter-Biegler 2006 Sec. 3.5 (end), the bound of such a
        // slack is relaxed (detail::relax_tiny_slacks), at the committed point, outside a nested
        // phase (whose rows are formed beside the condensed elastic algebra).
        if (alpha > 0.0 && this->slack_vars_ > 0 && !nested_active &&
            this->slack_reset_rule() == SlackResetRule::kNone) [[unlikely]] {
            auto s = v_xsl.slacks();
            const double s_min = std::numeric_limits<double>::epsilon() * std::min(1.0, step_mu);
            if (!(s.minCoeff() >= s_min)) {
                // The rollback's copy, taken before the vector is first sized or moved.
                if (rollback_valid) {
                    rollback_slack_relaxation = this->slack_relaxation_;
                    rollback_relaxation_saved = true;
                }
                // And the watchdog's, the first time a commit inside its window relaxes a bound.
                this->recovery_->note_slack_relaxation(this->slack_relaxation_);
                if (this->slack_relaxation_.size() != this->slack_vars_)
                    this->slack_relaxation_.setZero(this->slack_vars_);
                detail::relax_tiny_slacks(s, v_xsl.iq_lmults(), step_mu, this->slack_relaxation_);
                ctx.slack_relaxation_ = this->slack_relaxation();
            }
        }
    }

    // Cap door 2 of 2: EXHAUSTION. Five `continue`s above can bypass the
    // terminal conjunction on the cap iteration -- the four LEAVE-restoration
    // returns (the nested near-feasible and ratchet returns, :2289 and :2311;
    // the proximal near-feasible and sufficient-reduction returns, :2354 and
    // :2383) and the stall-triggered restoration DISPATCH (:2610) -- and the
    // loop then falls through here with i == max_iters_; every outer break
    // leaves with i <= max_iters_ - 1, so this door fires on exhaustion and on
    // nothing else. Guarded on the reason alone: a fall-through has no ExitCode
    // from a conjunction it never reached, and the cap is the only way here, so
    // there is no local verdict to agree with and nothing else to distinguish.
    // result_.status is NOT read, for the reason door 1 gives -- its
    // lifetime is the CALL and this label's is the PHASE.
    if (this->last_stop_reason_ == IpmPhaseStop::kNone && i >= this->effective_max_iters_) {
        this->last_stop_reason_ = this->cap_or_limit_reason();
    }

    // THE POINT EXHAUSTION RETURNS. The in-loop exits substitute the best iterate at their own
    // door, and the point they return has been evaluated; a fall-through has done neither. Two
    // things are left to do:
    //   * return_best, as at the terminal conjunction. The best iterate's evaluation comes with
    //     it, so nothing is measured.
    //   * Where the last iteration RETURNED from restoration, the returned point has no evaluation
    //     as an iterate of the original problem: the last row and right-hand side are the
    //     restoration's. The objective is known from the return test, and the constraint rows and
    //     their Jacobian from the restoration's own evaluation at this x; an optimality phase
    //     still needs the objective's gradient. Where that fails, what depends on it is
    //     unmeasured, and the rest stands. The verdict stays the limit's: no exit test reads this
    //     measurement.
    // An exit with restoration still active is not such a return. Its row stays the
    // restoration's (IpmConvergence), except where that restoration was entered in the last
    // iteration: nothing of the restoration's was evaluated. The iteration's row is then the
    // original problem's or, where the entry came before the step and dropped it
    // (entry_dropped_row), is filled below from the point's own residuals.
    bool returned_unmeasured = false;
    if (i >= this->effective_max_iters_) {
        const bool return_best = rb_applies(ExitCode);
        returned_unmeasured = this->cur_eval_prov_.has_eval &&
                              !this->cur_eval_prov_.at_returned_point &&
                              !(this->restoration_ && this->restoration_->is_active());
        if (returned_unmeasured) {
            Funtimer.start();
            if (this->restoration_->is_nested()) {
                v_rhs.eq_cons() = this->resto_ec_scratch_;
                v_rhs.iq_cons() = this->resto_ig_scratch_;
                if (this->inequal_cons_ > 0)
                    this->apply_reset_slacks(v_xsl.slacks(), v_rhs.iq_cons());
            }
            v_rhs.prim_grad().setZero(); // as a feasibility phase's own evaluation leaves it
            this->cur_eval_prov_.objective_bearing = false;
            this->cur_eval_prov_.restoration_active = false;
            this->cur_eval_prov_.at_returned_point = true;
            // The state at a point no iteration started from, and a fresh record's defaults for
            // everything a step would have written.
            IpmIterate row;
            row.iteration = i;
            row.mu = mu;
            row.mu_at_point = mu;
            row.factorizations = this->lifetime_factorize_count() - this->factorizations_at_entry_;
            row.factorizations_at_point = row.factorizations;
            this->fill_residual_info(algmode, v_xsl, v_rhs, return_f, row);
            const bool improves = last_point_improves(row);
            // The order needs no gradient; the point does, where it is the one returned.
            if (algmode == AlgorithmMode::kOpt && (improves || !return_best || !best_recorded)) {
                this->cur_eval_prov_.objective_bearing =
                    this->measure_returned_gradient(obj_scale, XSL, v_rhs.prim_grad());
                this->fill_residual_info(algmode, v_xsl, v_rhs, return_f, row);
            }
            this->stamp_row(row);
            last_point_row = row;
            if (improves)
                record_last_point(row);
            Funtimer.stop();
        }
        if (return_best && best_recorded) {
            keep_replaced_iterate();
            XSL = BestXSL;
            RHS = BestRHS;
            this->bound_duals_ = this->best_bound_duals_scratch_;
            this->slack_relaxation_ = this->best_slack_relaxation_scratch_;
            ctx.slack_relaxation_ = this->slack_relaxation();
            this->cur_eval_prov_ = this->best_eval_prov_;
            this->cur_eval_prov_.substituted = true;
            best_substituted = true;
        }
    }

    // Teardown invariant (dead on the default path: restoration_ is null). Any
    // return path that is still in feasibility mode (max_iters, divergence)
    // exits restoration and notifies the acceptance strategy of the switch back
    // to optimality BEFORE alg_impl returns, so the phase-boundary reset() in
    // run_phase_sequence() always sees optimality mode (the acceptance reset
    // invariant). The in-loop exit paths above already tore down; this is the
    // catch-all for the loop's break/fall-through exits (max_iters exhausted, or
    // DIVERGING, while restoration was still active).
    //
    // restoration_was_active/restoration_true_obj (declared near the top of
    // this function) are set here too, for the obj_val_ override further down:
    // by the time obj_val_ is set, exit_restoration() has already flipped
    // is_active() false, so `restoration_ && restoration_->is_active()` can no
    // longer be re-tested there.
    if (this->restoration_ && this->restoration_->is_active()) {
        // A converged verdict taken while a phase is active is the phase's, never the solve's. The
        // loop holds every such verdict; should one still arrive here, the solve is kStalled.
        const bool phase_verdict =
            ExitCode == SolveStatus::kOptimal || ExitCode == SolveStatus::kAcceptable;
        assert(!phase_verdict &&
               "a restoration phase's converged verdict reached the solve's exit");
        if (phase_verdict) [[unlikely]] {
            ExitCode = SolveStatus::kIterationLimit;
            this->result_.status = ExitCode;
            this->last_stop_reason_ = IpmPhaseStop::kStageStalled;
            this->stop_detail_ = "feasibility restoration converged without returning to the "
                                 "original problem";
        }
        // The barrier auxiliary is not recomputed here (the phase is ending
        // and the next reset() clears everything). The objective, however,
        // must be the TRUE objective, not φ_prox (this->restoration_->
        // proximal_objective(...)): notify_switch_to_optimality augments this
        // pair into the restored OPTIMALITY filter/funnel, whose accumulated
        // pairs are all true-objective-scale, and obj_val_ below must report
        // a meaningful number rather than a solver-internal one. Re-evaluated
        // once via the same helper the in-loop exit arms use.
        double teardown_theta;
        if (this->restoration_->is_nested()) {
            // Nested: the RHS constraint rows carry the condensed r̃, so the raw
            // original-problem infeasibility comes from the seam's saved residuals
            // (populated by the final active iteration's eval seam). The stashed
            // outer μ is restored (and the governor reset) by leave_restoration
            // below, so this catch-all teardown leaves the solver in optimality
            // mode with the outer barrier parameter before run_phase_sequence()'s
            // phase-boundary reset.
            teardown_theta = this->original_infeasibility_inf();
        } else {
            teardown_theta = this->constraint_violation_l1(v_rhs);
        }
        restoration_true_obj =
            best_substituted && last_point_best ? last_f : phase_objective(v_xsl.primals());
        ProgressMeasures measures =
            this->build_restoration_exit_measures(restoration_true_obj, teardown_theta, 0.0);
        restoration_was_active = true;
        // No note_iteration() here: this teardown catches the max_iters /
        // divergence exits, whose final feasibility-mode iterate was already
        // counted by the in-loop stay-in-mode note_iteration() before the loop
        // broke (the decision-driven in-loop exits, which return before that
        // point, are the ones that count their exit iteration explicitly).
        this->leave_restoration(measures, this->restoration_->is_nested(), mu,
                                this->teardown_exit_s());
    }

    if (algmode == AlgorithmMode::kOpt) {
        // THE OBJECTIVE OF THE POINT BEING RETURNED. When
        // return_best_ substituted the best pair for the last one, x and the
        // multipliers below describe the BEST iterate, and iters.back() does
        // not -- reporting its objective beside them was an inherited
        // mismatch, fixed here because IpmResult is this task's. The non-OPT
        // arm below never had it: it re-assembles the objective at the
        // returned primals, which the substitution has already replaced.
        this->result_.f = best_substituted      ? this->best_prim_obj_scratch_
                          : returned_unmeasured ? return_f
                                                : iters.back().prim_obj;
    } else {
        Funtimer.start();
        this->result_.f =
            best_substituted && last_point_best ? last_f : phase_objective(v_xsl.primals());
        Funtimer.stop();
    }

    if (restoration_was_active && !(feasible_point_seen && best_substituted)) {
        // Override the algmode==OPT branch's iters.back().prim_obj_ above,
        // which is φ_prox for the last iterate evaluated while restoration was
        // active -- obj_val_ must report the true objective at the returned
        // primals.
        this->result_.f = restoration_true_obj;
    }

    // THE RETURNED POINT'S OBJECTIVE COULD NOT BE EVALUATED (by the exits above: an optimality
    // phase's own exits read a measured one). The status changes only where the objective belongs
    // to the question the solve has yet to answer: a kOptimal or kAcceptable feasibility phase
    // whose successor is the optimality phase that would start from this point becomes
    // kNumericalError (kNonFiniteIterate). Otherwise a feasibility phase never needed the
    // objective, local infeasibility rests on the measured constraints, and a limit, a stop, a
    // stall and a failure say why the phase left: each keeps its status, with f unmeasured. The
    // last iterate is returned with its multipliers, not the best one (a kStopReturnBest's best is
    // the caller's own choice of point and stays). run_phase_sequence starts no optimality phase
    // from here.
    if (!detail::is_finite(this->result_.f) && this->failed_primals_.size() > 0) [[unlikely]] {
        if (replaced.valid) {
            XSL = std::move(replaced.xsl);
            RHS = std::move(replaced.rhs);
            this->bound_duals_ = std::move(replaced.bound_duals);
            this->slack_relaxation_ = std::move(replaced.slack_relaxation);
            ctx.slack_relaxation_ = this->slack_relaxation();
            this->cur_eval_prov_ = replaced.prov;
            best_substituted = false;
        }
        const auto next = static_cast<std::size_t>(this->trace_phase_) + 1;
        const bool objective_needed =
            algmode == AlgorithmMode::kOpt ||
            (next < opts_.phases.size() && opts_.phases[next] == IpmPhase::kOptimize);
        const SolveStatus resolved =
            detail::resolve_ipm_phase_status(this->result_.status, this->last_stop_reason_);
        if (objective_needed &&
            (resolved == SolveStatus::kOptimal || resolved == SolveStatus::kAcceptable)) {
            ExitCode = SolveStatus::kNumericalError;
            this->result_.status = ExitCode;
            this->last_stop_reason_ = IpmPhaseStop::kNonFiniteIterate;
            this->stop_detail_ = this->eval_error_log_.last_message_;
        }
    }

    this->result_.x = v_xsl.primals();

    // Proximal primal-dual regularization diagnostics: report the shifts from
    // the last FACTORIZED iteration of this phase (tracked in alg_impl locals;
    // iters.back() is the wrong source -- on a converged exit it is the
    // non-factorized convergence probe, whose fields still hold the sentinel).
    // There is no dedicated component object here with its own
    // append_diagnostics() hook to collect this from after alg_impl() returns
    // (unlike the acceptance_/governor_/restoration_ diagnostics collected in
    // run_phase_sequence()), since the shifts are alg_impl-local mode state.
    // The fields stay nullopt when the mode
    // is off, matching the classic path's byte-identical guarantee, and also
    // when the mode is on but the phase converged before its first
    // factorization (no shift was ever applied). Same last-phase-wins
    // semantics as the other diagnostic fields: a multi-phase call ends with
    // the LAST phase's alg_impl call's values.
    if (opts_.advanced.inertia_mode == IpmInertiaMode::kProximalRegularization) {
        this->phase_prox_primal_ = last_prox_primal;
        this->phase_prox_dual_ = last_prox_dual;
    }

    // THE ONE INPUT THE SHARED DECLARED DIAGNOSTICS NEED that only a phase
    // holds, taken HERE because here is where the right-hand side
    // is known to describe the RETURNED iterate: the return_best_ substitution
    // above replaced XSL and RHS together, so the pair is matched, and the
    // [NEWTON FORM OUT] seam put the primal block back to grad f*s + J'lambda
    // before either the snapshot or this read.
    //
    // NOT the model's gradient and Jacobians separately -- this engine keeps
    // neither: they are scattered straight into the compound KKT buffer, fused
    // there with the Hessian and the barrier diagonals. This vector is what it
    // has, and it is exactly what the shared stationarity is defined over. Read
    // beside result_.ce for that reason: same right-hand side, same iterate.
    this->exit_grad_lag_ = v_rhs.prim_grad();

    // AND ITS PROVENANCE BESIDE IT, which is the half that
    // says whether the vector above is a MEASUREMENT of the declared problem
    // at the point being returned or merely the last vector this phase
    // happened to write. See ExitEvalProvenance in ipm_solver.h for
    // the three clauses and what each of them costs a diagnostic.
    this->exit_eval_prov_ = this->cur_eval_prov_;

    if (this->equal_cons_ > 0) {
        hven::detail::engine_rows(this->result_).ce = v_rhs.eq_cons();
        hven::detail::engine_rows(this->result_).lambda_e = v_xsl.eq_lmults();
    }
    if (this->inequal_cons_ > 0) {
        hven::detail::engine_rows(this->result_).ci = this->row_values(v_rhs, v_xsl);
        hven::detail::engine_rows(this->result_).lambda_i = v_xsl.iq_lmults();
    }
    // Recorded unconditionally rather than under the bounds_ guard below: mu
    // describes the phase whether or not there are bound terms, and the
    // capture decides whether anything wants it. Still at the solver's
    // objective scale; the capture divides it out.
    this->solve_exit_mu_ = mu;
    // Written beside it, from the same local the obj_val_ override above
    // reads: did THIS phase end with restoration still active? The capture
    // suppresses the polish extension when it did -- see the flag's own note
    // in the header for what is contaminated and why the core blocks are not
    // the same question.
    this->solve_exit_restoration_active_ = restoration_was_active;
    // Every substituted best is such a point too: the tracker records nothing while restoration
    // is active, so an ordinary return_best at a restoration-active exit returns a declared pair.
    this->solve_exit_stash_point_ = stash_exit || best_substituted;

    if (this->bounds_) {
        // Combine the two per-side multipliers into the single signed z that
        // nlp_model.h's stationarity convention uses -- see accumulate_bound_
        // dual_terms in barrier_math.h, which folds the same z_lower_/z_upper_
        // pair into a primal residual with the identical signs (-zL, +zU).
        this->result_.z = Eigen::VectorXd::Zero(this->primal_vars_);
        const int nl = static_cast<int>(this->bounds_->lower_idx_.size());
        const int nu = static_cast<int>(this->bounds_->upper_idx_.size());
        for (int k = 0; k < nl; k++)
            this->result_.z[this->bounds_->lower_idx_[k]] += this->bound_duals_.z_lower_[k];
        for (int k = 0; k < nu; k++)
            this->result_.z[this->bounds_->upper_idx_[k]] -= this->bound_duals_.z_upper_[k];
    }

    Runtimer.stop();
    this->result_.iterations += iters.size();
    // `history` (always on): this phase's counted records, rendered once, at exit.
    this->result_.history.reserve(this->result_.history.size() + iters.size() +
                                  static_cast<std::size_t>(terminal_rows));
    for (std::size_t k = 0; k < iters.size(); ++k) {
        this->result_.history.push_back(
            this->make_iteration_record(iters[k], k > 0 ? &iters[k - 1] : nullptr));
    }
    // The terminal record, through the same builder as its trace line and event; never counted.
    if (terminal_rows > 1 || (terminal_rows == 1 && iters.empty())) {
        throw std::logic_error(fmt::format(
            "hven interior-point solver: {} terminal records emitted for a phase of {} records -- "
            "an attempt ends a phase at most once, from its last record",
            terminal_rows, iters.size()));
    }
    if (terminal_rows == 1) {
        this->result_.history.push_back(this->make_live_record(iters, LiveRecord::kTerminal));
    }
    double qptime = double(QPtimer.count<std::chrono::microseconds>()) / 1000000.0;
    double nlptime = double(Funtimer.count<std::chrono::microseconds>()) / 1000000.0;
    double tottime = double(Runtimer.count<std::chrono::microseconds>()) / 1000000.0;

    this->result_.timing.evaluation_seconds += nlptime;
    this->result_.timing.kkt_seconds += qptime;
    double printtime = double(Printtimer.count<std::chrono::microseconds>()) / 1000000.0;
    this->result_.timing.print_seconds += printtime;

    // THE CLAIM IS THE SUBSTITUTION ITSELF, never the conditions for one: every exit that returns
    // the best iterate replaced the pair with it (best_substituted), and an exit that did not --
    // no recorded best, a stop, the last iterate kept because the returned point's objective could
    // not be measured -- claims nothing and reads the last row.
    assert(best_substituted || returned_unmeasured || entry_dropped_row || !iters.empty());
    const bool return_best_applied = best_substituted;
    // A returned point whose row the entry dropped (`entry_dropped_row`): the point's own
    // residuals, at the multipliers it is returned with.
    if (entry_dropped_row && !best_substituted) {
        last_point_row = IpmIterate{};
        last_point_row.iteration = i - 1;
        last_point_row.mu = mu;
        last_point_row.mu_at_point = mu;
        last_point_row.factorizations =
            this->lifetime_factorize_count() - this->factorizations_at_entry_;
        last_point_row.factorizations_at_point = last_point_row.factorizations;
        this->fill_residual_info(algmode, v_xsl, v_rhs, this->result_.f, last_point_row);
        this->stamp_row(last_point_row);
    }
    // THE ROW THE RESULT DESCRIBES: the restoration-entry stash's when a token
    // stop inside restoration returned that point, otherwise the row
    // selected just above.
    // The best iterate's when it was substituted, the last point's own where the table has none for
    // it (as the best iterate or not), the last one otherwise.
    const bool last_point_returned =
        return_best_applied ? last_point_best : returned_unmeasured || entry_dropped_row;
    const IpmIterate &ret_row = stash_exit            ? this->resto_stash_.row
                                : last_point_returned ? last_point_row
                                : return_best_applied ? best_row
                                                      : iters.back();
    // The four residual columns of the row selected just above; written per
    // phase, last phase wins. Scales and the restoration-mode caveat:
    // SolveResult's field note.
    this->result_.returned_best_iterate = return_best_applied;
    this->result_.returned_pre_restoration_point = stash_exit;
    // A solve-equations phase has no stationarity to report outside restoration.
    const bool stationarity_unmeasured = algmode != AlgorithmMode::kOpt && !ret_row.recovering;
    this->result_.convergence.stationarity =
        stationarity_unmeasured ? std::numeric_limits<double>::quiet_NaN() : ret_row.kkt_inf;
    this->result_.convergence.complementarity = ret_row.barr_inf;
    this->result_.convergence.equality = ret_row.econ_inf;
    this->result_.convergence.inequality = ret_row.icon_inf;
    this->result_.convergence.feasibility =
        (std::isnan(ret_row.econ_inf) || std::isnan(ret_row.icon_inf))
            ? std::numeric_limits<double>::quiet_NaN()
            : std::max(ret_row.econ_inf, ret_row.icon_inf);
    this->note_label_refusal(ret_row, ExitCode, algmode == AlgorithmMode::kOpt);
    // WHAT THE PHASE-EXIT EVENT NEEDS, LEFT WHERE `print_exit_stats()` STOOD
    //. `run_phase_sequence` emits `ipm.phase.exit` one statement
    // after this function returns -- after it has filled the phase's
    // `IpmPhaseReport`, which the event EMBEDS, and before the phase's own
    // `end` line. Nothing writes to the console in between, so the transcript's
    // byte order is exactly what the direct call produced.
    //
    // THE ROW IS COPIED because `iters` is this frame's local: the event holds
    // a reference, and by the time it is emitted this vector is gone.
    this->trace_iter_ = -1;
    this->phase_exit_.row = ret_row;
    if (stationarity_unmeasured) {
        this->phase_exit_.row.kkt_inf = std::numeric_limits<double>::quiet_NaN();
        this->phase_exit_.row.prim_obj = std::numeric_limits<double>::quiet_NaN();
    }
    this->phase_exit_.best_substituted = return_best_applied;
    this->phase_exit_.total_seconds = tottime;
    this->phase_exit_.evaluation_seconds = nlptime;
    this->phase_exit_.kkt_seconds = qptime;
    this->phase_exit_.print_seconds = printtime;

    // A returned best is always published (returned_best_iterate implies
    // best_iterate); otherwise only a non-optimal, non-acceptable exit publishes.
    this->publish_phase_best(this->best_tracking_armed() && best_recorded &&
                             (return_best_applied || (ExitCode != SolveStatus::kOptimal &&
                                                      ExitCode != SolveStatus::kAcceptable)));

    return XSL;
}

Eigen::VectorXd hven::detail::IpmSolverImpl::init_impl(const Eigen::VectorXd &x, double mu,
                                                       bool docompute, bool feasibility_phase) {

    hven::detail::Timer kktt;
    kktt.start();

    Eigen::VectorXd XSL(this->kkt_dim_);
    XSL.setZero();
    XSL.head(this->primal_vars_) = x;

    Eigen::VectorXd RHS(this->kkt_dim_);
    RHS.setZero();
    double val = 0;
    // The unit primal diagonal of the multiplier system, removed at every return and on a throw.
    const ProgramCoefficientReset reset{
        .nlp = *this->nlp_, .primal_diags = true, .slack_diags = this->inequal_cons_ > 0};
    this->nlp_->set_primal_diags(1.0);
    if (this->inequal_cons_ > 0) {
        this->nlp_->set_slacks_ones();
    }
    // INIT mode never runs with restoration active (init_impl is the one-shot
    // multiplier initializer), so the μ argument is inert here; pass mu for
    // consistency with the live phase parameter.
    //
    // SCREENED BEFORE ANYTHING IS FACTORIZED. A non-finite value
    // in this evaluation -- objective, gradient, constraint value, Jacobian
    // entry -- never reaches the backend: the factorization and the multiplier
    // solve are skipped, the multipliers stay zero, and the failure is left for
    // the phase's first iterate, which ends the phase kNumericalError
    // (kNonFiniteStart at the solve's start point) without factorizing either.
    // An EvaluationError here propagates at the start point and is the same
    // failure otherwise (a re-initialization between phases).
    //
    // A LATER FEASIBILITY PHASE (@p feasibility_phase) needs the rows and their Jacobian alone: a
    // missing objective value decides nothing, and a missing gradient means no multiplier estimate
    // (zero). The program serves no gradient without the value, so where the value has failed
    // already neither is asked for. A new failure is one count.
    std::string failure;
    bool no_gradient =
        feasibility_phase && this->failed_primals_.size() > 0 && this->failed_primals_ == x;
    const char *const where = this->solve_at_start_
                                  ? " at the start point"
                                  : " at the point a phase was re-initialized from";
    const auto screen = [&]() -> const char * {
        const Eigen::VectorXd grad = RHS.head(this->primal_vars_);
        return this->nonfinite_quantity(val, grad, RHS);
    };
    if (!no_gradient) [[likely]] {
        try {
            this->eval_nlp(AlgorithmMode::kInit, this->solve_obj_scale_, XSL, val,
                           RHS.head(this->primal_vars_), RHS, this->kkt_sol_.matrix(), mu);
            if (const char *quantity = screen(); quantity != nullptr) [[unlikely]]
                failure = std::string("non-finite ") + quantity + where;
        } catch (const EvaluationError &e) {
            if (this->solve_at_start_)
                throw;
            failure = std::string("EvaluationError") + where + ": " + e.what();
        }
        if (feasibility_phase && !failure.empty()) [[unlikely]] {
            // What failed is not told apart: the objective's part is given up together, and the
            // rows, evaluated alone below, say whether the phase can start.
            this->eval_error_log_.record(std::move(failure));
            failure.clear();
            no_gradient = true;
        }
    }
    if (no_gradient) [[unlikely]] {
        RHS.setZero();
        val = 0;
        std::fill_n(this->kkt_sol_.matrix().valuePtr(), this->kkt_sol_.matrix().nonZeros(), 0.0);
        try {
            this->assemble_dispatch(kRequestConstraintResidualsAndJacobian, 0.0, XSL, val,
                                    RHS.head(this->primal_vars_), RHS, this->kkt_sol_.matrix());
            if (const char *quantity = screen(); quantity != nullptr)
                failure = std::string("non-finite ") + quantity + where;
        } catch (const EvaluationError &e) {
            failure = std::string("EvaluationError") + where + ": " + e.what();
        }
    }
    if (!failure.empty()) [[unlikely]] {
        this->pending_entry_failure_ = std::move(failure);
        this->pending_entry_factorization_failed_ = false;
        kktt.stop();
        this->result_.timing.preprocessing_seconds +=
            double(kktt.count<std::chrono::microseconds>()) / 1000000.0;
        XSL.tail(this->equal_cons_ + this->inequal_cons_).setZero();
        if (this->inequal_cons_ > 0) {
            XSL.segment(this->primal_vars_, this->slack_vars_).setConstant(opts_.bound_push);
        }
        return XSL;
    }

    KktVector v_xsl = kkt_view(XSL);
    KktVector v_rhs = kkt_view(RHS);

    Eigen::VectorXd hp(this->slack_vars_);

    for (int i = 0; i < this->slack_vars_; i++) {
        double fxi = v_rhs.iq_cons()[i];
        if (fxi < -opts_.bound_push) {
            v_xsl.slacks()[i] = std::abs(fxi);
        } else {
            v_xsl.slacks()[i] = opts_.bound_push;
        }
        hp[i] = 1.0;
        // The experimental `ipm.unit_multiplier_start` (on under the monotone schedule): lambda_I =
        // 1 (W&B 2006 Sec. 3.6; see push_initial_point_interior). Seeded multipliers replace it
        // afterwards (apply_staged_multipliers), exactly as they replace mu / s.
        v_xsl.iq_lmults()[i] =
            this->experimental_.unit_multiplier_start ? 1.0 : mu / v_xsl.slacks()[i];
    }

    RHS.tail(this->equal_cons_ + this->inequal_cons_).setZero();
    // The experimental `ipm.published_multiplier_estimate`: W&B 2006 (36) / Ipopt
    // LeastSquareMultipliers -- the right-hand side is the Lagrangian gradient without the row
    // terms, so it carries the bound multipliers: grad f - z_L + z_U on the variables, and on
    // each slack its own bound multiplier with the sign of its gradient, -z_s, z_s the starting
    // inequality multiplier (the slack's stationarity is lambda_I - z_s).
    if (this->experimental_.published_multiplier_estimate) [[unlikely]] {
        if (this->bounds_) {
            const int nl = static_cast<int>(this->bounds_->lower_idx_.size());
            const int nu = static_cast<int>(this->bounds_->upper_idx_.size());
            for (int k = 0; k < nl; k++)
                v_rhs.prim_grad()[this->bounds_->lower_idx_[k]] -= this->bound_duals_.z_lower_[k];
            for (int k = 0; k < nu; k++)
                v_rhs.prim_grad()[this->bounds_->upper_idx_[k]] += this->bound_duals_.z_upper_[k];
        }
        if (this->inequal_cons_ > 0)
            v_rhs.dual_grad() = -v_xsl.iq_lmults();
    }

    if (this->inequal_cons_ > 0)
        this->nlp_->assign_kkt_slack_hessian(hp, this->kkt_sol_.matrix());
    // THE `Beginning: KKT-Matrix Analysis` LINE IS THE CONSOLE'S NOW. It is rendered from the
    // SINGLE `ipm.kkt_analysis` event emitted
    // below, after the factorization -- which reproduces the transcript because
    // nothing between here and there writes to the console: no message site
    // lives in this function.

    const Index analyses_before = this->kkt_analysis_count_;
    if (docompute) {
        // THE MARK FOLLOWS THE ANALYSIS. It is down while the backend works and goes
        // up only below, on a factorization that has one. A call that left before
        // this line -- the model threw, or the start point was refused -- never
        // touched it, so the next solve analyzes instead of refactorizing a pattern
        // nobody analyzed.
        this->qp_analyzed_ = false;
        this->kkt_sol_.compute();
    } else {
        this->refactorize_kkt();
    }
    // A dense-arm singular report (DenseSingularPolicy::kReport): the system is
    // singular, which is an answer of this system, not a failed factorization.
    const bool dense_singular = this->kkt_sol_.info() == Eigen::NumericalIssue &&
                                this->kkt_sol_.arm() == hven::linear::FactorArm::kDense &&
                                this->kkt_sol_.inertia_evidence().numerically_singular;
    const bool entry_factorization_failed =
        this->kkt_sol_.info() != Eigen::Success && !dense_singular;
    if (docompute)
        this->qp_analyzed_ = !entry_factorization_failed;
    kktt.stop();

    double pretime = double(kktt.count<std::chrono::microseconds>()) / 1000000.0;
    this->result_.timing.preprocessing_seconds += pretime;

    this->result_.factor_flops = this->kkt_sol_.factor_flops();
    this->result_.factor_memory = this->kkt_sol_.factor_mem();

    // ONE EVENT, BOTH HALVES. The console renders the
    // `Beginning` line, the size and FLOPs lines, the analysis time and the
    // `Finished` line from this, at the tier the two deleted `print_level < 2`
    // blocks applied, and keeps the two conditionals that decided which lines
    // appeared (size/FLOPs only on a fresh analysis, FLOPs only when positive).
    //
    // ON A REFACTORIZATION the two factor figures are the LAST analysis's --
    // they are re-read from `result_` above either way -- which is why the
    // console does not print them there and the serializer writes them `null`.
    if (TraceSink *const sink = this->trace_; sink != nullptr) {
        IpmKktAnalysisTraceEvent analysis;
        analysis.kkt_dimension = this->kkt_dim_;
        analysis.kkt_nonzeros = this->kkt_sol_.matrix().nonZeros();
        analysis.factor_mem = this->result_.factor_memory;
        analysis.factor_flops = this->result_.factor_flops;
        analysis.docompute = docompute || this->kkt_analysis_count_ != analyses_before;
        analysis.analysis_seconds = pretime;
        sink->on_ipm_kkt_analysis(analysis);
    }

    // THE FACTORIZATION'S OUTCOME, READ BEFORE THE SOLVE: a
    // factorization that left no numerics is a status, never the linear
    // layer's precondition error from the solve below. The multiplier solve is
    // skipped and the failure left for the phase's first iterate, which ends
    // the phase kNumericalError at the (finite) point it evaluates there.
    //
    // Except a dense-arm singular report: that is this system's one singular
    // rule's case below, so it takes that rule's answer instead.
    if (entry_factorization_failed) [[unlikely]] {
        this->phase_kkt_info_ = this->kkt_sol_.info();
        this->pending_entry_failure_ = fmt::format(
            "the initial KKT factorization failed ({}); no step can be computed",
            this->kkt_sol_.info() == Eigen::NumericalIssue ? "numerical issue" : "backend error");
        this->pending_entry_factorization_failed_ = true;
        return XSL;
    }

    // See the solve-into comment in alg_impl: solve straight into the
    // destination, then negate in place, in that order.
    Eigen::VectorXd dx(this->kkt_dim_);
    if (!dense_singular) [[likely]]
        this->kkt_sol_.solve(RHS, dx);
    // The step solve's singularity guard, on this system's one singular rule:
    // its (1,1) block is the identity, so only the constraint rows can be
    // deficient and delta_c is the shift that answers them. A solve still above
    // the threshold after it gives no estimate (Waechter & Biegler 2006,
    // sec. 3.6: an unreliable least-squares estimate is discarded), and neither
    // does a factorization that still left no numerics.
    bool estimate_discarded = false;
    if (this->kkt_sol_.arm() == hven::linear::FactorArm::kDense) [[unlikely]] {
        bool singular = dense_singular;
        if (dense_singular) {
            this->phase_kkt_info_ = this->kkt_sol_.info();
        } else if (!(this->dense_residual_ratio(RHS, dx) <=
                     hven::detail::kDenseResidualRatioSingular)) {
            ++this->result_.counters.dense_solve_residual_refusals;
            singular = true;
        }
        if (singular) {
            this->nlp_->perturb_kkt_c_diags(-hven::detail::dual_regularization(mu),
                                            this->kkt_sol_.matrix());
            this->refactorize_kkt();
            if (this->kkt_sol_.info() == Eigen::Success)
                this->kkt_sol_.solve(RHS, dx);
            else
                this->phase_kkt_info_ = this->kkt_sol_.info();
            estimate_discarded = this->kkt_sol_.info() != Eigen::Success ||
                                 (this->kkt_sol_.arm() == hven::linear::FactorArm::kDense &&
                                  !(this->dense_residual_ratio(RHS, dx) <=
                                    hven::detail::kDenseResidualRatioSingular));
        }
    }
    if (no_gradient) [[unlikely]]
        estimate_discarded = true;
    if (estimate_discarded)
        dx.setZero();
    dx = -dx;
    KktVector v_dx = kkt_view(dx);
    // `ipm.published_multiplier_estimate`: Ipopt's least_square_mults keeps the estimate only
    // when its max-norm over the equality AND inequality multipliers is at most
    // constr_mult_init_max (1e3; W&B 2006 Sec. 3.6), and a square problem starts at 0.
    if (this->experimental_.published_multiplier_estimate && !estimate_discarded) [[unlikely]] {
        constexpr double kConstrMultInitMax = 1e3;
        const double largest =
            hven::detail::nan_sticky_max(hven::detail::nan_sticky_inf_norm(v_dx.eq_lmults()),
                                         hven::detail::nan_sticky_inf_norm(v_dx.iq_lmults()));
        // Not finite, or above the cap: no estimate (a NaN fails the <= test).
        if (!(largest <= kConstrMultInitMax) || this->equal_cons_ == this->primal_vars_)
            estimate_discarded = true;
    }

    if (equal_cons_ > 0 && !estimate_discarded)
        v_xsl.eq_lmults() = v_dx.eq_lmults();

    return XSL;
}

void hven::detail::IpmSolverImpl::validate_staged_multipliers(const Eigen::VectorXd &eq_mults,
                                                              const Eigen::VectorXd &iq_mults) {
    // eq_mults is accepted at either of two sizes: the problem's user-facing
    // equality row count (the common case -- what a caller building on
    // the retired starting_multipliers() or hand-transcribing their own rows
    // sees), or the post-treatment count that additionally counts one
    // internal fixing row per fixed variable under the MakeConstraint
    // treatment (NonLinearProgram::user_equal_cons_ vs. equal_cons_ -- see
    // install_fixed_variable_rows). apply_staged_multipliers below applies
    // the same rule when actually installing the (by-then-validated) seed.
    const int user_eq = this->nlp_->user_equal_cons_;
    const bool eq_size_ok = eq_mults.size() == user_eq || eq_mults.size() == this->equal_cons_;
    if (!eq_size_ok || iq_mults.size() != this->inequal_cons_) {
        throw std::invalid_argument(fmt::format(
            "hven interior-point solver: seeded multipliers sized ({} eq, {} iq) do not match the "
            "problem's {} user "
            "equality rows ({} eq once the fixed-variable treatment's internal rows are "
            "included, {} iq)",
            eq_mults.size(), iq_mults.size(), user_eq, this->equal_cons_, this->inequal_cons_));
    }
    if (!eq_mults.allFinite() || !iq_mults.allFinite()) {
        throw std::invalid_argument(
            "hven interior-point solver: seeded multipliers contain a non-finite value");
    }
}

void hven::detail::IpmSolverImpl::apply_staged_multipliers(Eigen::VectorXd &XSL,
                                                           const Eigen::VectorXd &eq_mults,
                                                           const Eigen::VectorXd &iq_mults) {
    // Install-only: validate_staged_multipliers() (always called first, at
    // run_phase_sequence entry) has already rejected a mis-sized or
    // non-finite seed, so eq_mults/iq_mults are known-good here. A seed sized
    // to the user equality row count is zero-padded across the
    // MakeConstraint treatment's internal fixing rows, which occupy the TAIL
    // of the equality row space (see validate_staged_multipliers and
    // install_fixed_variable_rows); a seed already sized to the
    // post-treatment count is installed as-is.
    //
    // THE SEED ARRIVES IN THE CALLER'S CONVENTION and is installed into the
    // solver's, which is the same boundary unscale_reported_outputs() sits on
    // read the other way: the caller's multipliers stand against L = f + ...,
    // the solver's against L = obj_scale*f + ..., so the seed is multiplied
    // by the scale on the way in. Scaled BEFORE the clamp, deliberately --
    // the clamp bounds the magnitude the solver starts from, which is a
    // statement about the solver's own space.
    const int user_eq = this->nlp_->user_equal_cons_;
    const double scale = this->solve_obj_scale_;
    KktVector v_xsl = kkt_view(XSL);
    if (this->equal_cons_ > 0) {
        Eigen::VectorXd engine_eq = scale == 1.0 ? eq_mults : Eigen::VectorXd(eq_mults * scale);
        // `ipm.gradient_scaling`: the caller's prices on the engine's rows, lambda~ = sf lambda /
        // s.
        if (this->grad_scaling_.active)
            engine_eq.array() /= this->grad_scaling_.eq_rows.head(engine_eq.size()).array();
        Eigen::VectorXd clamped_eq =
            engine_eq.cwiseMax(-kSeededMultiplierMax).cwiseMin(kSeededMultiplierMax);
        if (eq_mults.size() == this->equal_cons_) {
            v_xsl.eq_lmults() = clamped_eq;
        } else {
            v_xsl.eq_lmults().head(user_eq) = clamped_eq;
            if (this->equal_cons_ > user_eq) {
                v_xsl.eq_lmults().tail(this->equal_cons_ - user_eq).setZero();
            }
        }
    }
    for (int i = 0; i < this->inequal_cons_; i++) {
        double seeded = scale == 1.0 ? iq_mults[i] : iq_mults[i] * scale;
        if (this->grad_scaling_.active)
            seeded /= this->grad_scaling_.ineq_rows[i];
        v_xsl.iq_lmults()[i] =
            std::clamp(seeded, kSeededInequalityMultiplierFloor, kSeededMultiplierMax);
    }
}

// export_warm_start() and stage_warm_start() were REMOVED from this class in
// The export is `SolveResult::warm_start` (a field of the returned
// value, solver/solve_result.h), fed by the capture below;
// staging is the payload OVERLOAD, whose hand-over checks are inlined at that
// entry and whose against-the-problem checks are in run_phase_sequence.
// completed_warm_/solve_completed_ survive as the capture's own state.

void hven::detail::IpmSolverImpl::validate_warm_start_dimensions(const WarmStart &data,
                                                                 const char *entry) const {
    // Off the program, not off this solver's cached dimensions: those are
    // refreshed at set_nlp() and at solve entry, so between a re-lay and the
    // next solve they describe the previous layout.
    const int declared_primal = this->nlp_->primal_vars_;
    const int declared_eq = this->nlp_->user_equal_cons_;
    const int declared_iq = this->nlp_->inequal_cons_;

    const auto check_size = [&](const char *block, Eigen::Index held, int declared) {
        if (held != static_cast<Eigen::Index>(declared)) {
            throw std::invalid_argument(
                fmt::format("IpmSolver::{0}: warm-start block {1} holds {2} entries but "
                            "the declared problem has {3} -- every block of the currency is stated "
                            "over the DECLARED problem, at exactly its dimensions",
                            entry, block, held, declared));
        }
    };
    // THE ROW BLOCKS ARE CHECKED ON BOTH FORMS: they are what a multipliers-only
    // seed carries, so a mis-sized one is exactly the defect that matters there.
    check_size("eq_lmults_", detail::WarmStartAccess::eq(data).size(), declared_eq);
    check_size("iq_lmults_", detail::WarmStartAccess::iq(data).size(), declared_iq);
    // THE TWO PRIMAL-SPACE BLOCKS ARE SKIPPED ON THE SEED FORM,
    // whose `primal_` is EMPTY -- checking them would refuse a multipliers-only
    // payload for being one. The half-empty shape (an empty `primal_` beside a
    // populated `bound_lmults_`, or the reverse) is refused at the public
    // entry, before this runs, so an empty `primal_` here implies an empty
    // `bound_lmults_` beside it.
    if (detail::WarmStartAccess::primal(data).size() != 0) {
        check_size("primal_", detail::WarmStartAccess::primal(data).size(), declared_primal);
        check_size("bound_lmults_", detail::WarmStartAccess::bound(data).size(), declared_primal);
    }
}

// THE PAYLOAD'S OWN CONSISTENCY, checkable with no program in hand -- which is
// what makes it the half that still runs at the staging call.
void hven::detail::IpmSolverImpl::validate_warm_start_finiteness(const WarmStart &data,
                                                                 const char *entry) const {
    const auto check_finite = [&](const char *block, const Eigen::VectorXd &v) {
        if (!v.allFinite()) {
            throw std::invalid_argument(
                fmt::format("IpmSolver::{0}: warm-start block {1} holds a non-finite "
                            "value; a warm start must name a point and multipliers the next solve "
                            "can start from",
                            entry, block));
        }
    };
    check_finite("primal_", detail::WarmStartAccess::primal(data));
    check_finite("eq_lmults_", detail::WarmStartAccess::eq(data));
    check_finite("iq_lmults_", detail::WarmStartAccess::iq(data));
    check_finite("bound_lmults_", detail::WarmStartAccess::bound(data));
}

void hven::detail::IpmSolverImpl::capture_completed_warm_start() {
    // Defensive but deliberately not fatal. Every check below is an
    // internal-consistency check on state this class itself wrote, and this
    // call sits one line before a completed solve's return: throwing would
    // destroy a converged result to report a defect in a side product. A
    // failed check skips the capture instead, leaving solve_completed_ false
    // so the result carries an empty warm start. None of the conditions is reachable
    // today; they are guards, and Eigen's asserts are gone under Release.
    //
    // skip_capture clears the marker rather than leaving it alone, so a
    // skipped capture cannot leave a previous solve's payload standing to be
    // exported as this one's. A solve that threw never reaches this function.
    const auto skip_capture = [this] {
        this->completed_warm_ = WarmStart{};
        this->solve_completed_ = false;
    };

    WarmStart captured;

    // As of this solve: read here rather than at export, so a re-lay between
    // the two cannot stamp these blocks with a key they were never taken
    // under. The declaration key and not the layout key -- warmstart/
    // warmstart/warm_start.h's stamp note carries the argument.
    //
    // Guarded like every check below because it is the one statement here that
    // calls out, and both halves can refuse (declaration_key over its
    // fixing-row split, declaration() through require_master_lists_unmoved and
    // the piece materialization's narrowing check).
    try {
        detail::WarmStartAccess::key(captured) = declaration_key(this->nlp_->declaration());
    } catch (const std::exception &) {
        skip_capture();
        return;
    }

    // Already declared-space: the reinsertion seam above this call put every
    // eliminated variable back in its own coordinate at the value the
    // treatment holds it at, which is exactly what a warm payload has to carry
    // for the point to be restartable.
    detail::WarmStartAccess::primal(captured) = this->result_.x;

    // The declared equality rows exactly: result_.lambda_e is sized
    // equal_cons_, which under the MakeConstraint treatment counts one
    // internal fixing row per bound-fixed variable at the tail; those rows are
    // the treatment's, not the declaration's. A block the solve did not report
    // at all exports as the declared-width zero vector rather than as a short
    // one -- the currency's lengths are the declared ones unconditionally --
    // and any other length is impossible (the fill writes the whole block or
    // none of it), so it skips the capture rather than being trimmed.
    const auto declared_block = [](const Eigen::VectorXd &reported, int declared,
                                   Eigen::VectorXd &out) {
        if (reported.size() == 0) {
            out = Eigen::VectorXd::Zero(declared);
            return true;
        }
        if (reported.size() < static_cast<Eigen::Index>(declared)) {
            return false;
        }
        out = reported.head(declared);
        return true;
    };
    // No treatment ever adds an inequality row, so the reported inequality
    // block is the declared one.
    if (!declared_block(hven::detail::engine_rows(this->result_).lambda_e,
                        this->nlp_->user_equal_cons_, detail::WarmStartAccess::eq(captured)) ||
        !declared_block(hven::detail::engine_rows(this->result_).lambda_i,
                        this->nlp_->inequal_cons_, detail::WarmStartAccess::iq(captured))) {
        skip_capture();
        return;
    }

    // Reduced -> declared. result_.z is dense over the solver's
    // reduced primal space (an eliminated variable has no row there and so no
    // multiplier to report), so the scatter leaves a zero at every eliminated
    // coordinate: that is what the reduced block's absence there means, and it
    // is the entry a consumer ignores. An empty reported block (no finite
    // variable bounds at all) exports as the declared-width zero vector.
    const int declared_primal = this->full_primal_vars_;
    detail::WarmStartAccess::bound(captured) = Eigen::VectorXd::Zero(declared_primal);
    if (this->result_.z.size() > 0) {
        if (this->nlp_->is_reduced()) {
            // The scatter indexes reduced_to_full by k, so a reported block
            // wider than the reduced space would read past that table and
            // write past this vector in a Release build. Both widths are
            // checked: the table is the thing being indexed, and the reduced
            // count is what it is supposed to be.
            const auto &reduced_to_full = this->nlp_->reduced_to_full();
            const Eigen::Index reduced = this->nlp_->reduced_primal_vars();
            if (this->result_.z.size() != reduced || reduced_to_full.size() != reduced) {
                skip_capture();
                return;
            }
            for (Eigen::Index k = 0; k < reduced; k++) {
                detail::WarmStartAccess::bound(captured)[reduced_to_full[k]] = this->result_.z[k];
            }
        } else {
            // On the identity path the reported block is the declared one, so
            // the declared-width promise holds here by enforcement rather than
            // by construction.
            if (this->result_.z.size() != static_cast<Eigen::Index>(declared_primal)) {
                skip_capture();
                return;
            }
            detail::WarmStartAccess::bound(captured) = this->result_.z;
        }
    }

    // Only when this solve had a variable-bound set AND did not end with
    // feasibility restoration still active.
    //
    // With no bounds there is no (z_lower, z_upper) pair to carry, and an
    // extension holding two zero vectors would claim a capability that says
    // nothing. On a restoration-active exit there IS a pair, but it -- like
    // the barrier level beside it and, under l1_nested, result_.ci
    // itself -- describes the restoration subproblem rather than the declared
    // one, and the extension's contract is stated over the declared problem.
    // Same rule in both cases: no capability claimed where the blocks do not
    // say what the tag says they do. See solve_exit_restoration_active_'s note
    // in the header for why the core blocks below are not the same question.
    //
    // The inequality values the extension carries are the declared block
    // computed above, by the same rule the multiplier blocks take, so the
    // extension and the core cannot disagree about the width of the row space
    // they describe.
    if (this->bounds_ && !this->solve_exit_restoration_active_) {
        Eigen::VectorXd iq_values;
        if (!declared_block(hven::detail::engine_rows(this->result_).ci, this->nlp_->inequal_cons_,
                            iq_values)) {
            skip_capture();
            return;
        }
        // The crossover reads which rows are active from multiplier times row value, so it gets
        // the rows the solve converged on, g_j - d_j; every other reader gets the declared ones.
        if (const Eigen::VectorXd &relaxation = this->nlp_->inequality_relaxation();
            this->nlp_->inequality_relaxed() && relaxation.size() == iq_values.size())
            iq_values -= relaxation;
        WarmExtension polish;
        if (!this->build_polish_extension(iq_values, polish)) {
            skip_capture();
            return;
        }
        // Rows that could not be evaluated are none: the next solve refuses an extension that
        // holds a NaN, and the core blocks need no row.
        if (detail::all_finite(iq_values))
            detail::WarmStartAccess::extensions(captured).push_back(std::move(polish));
    }

    this->completed_warm_ = std::move(captured);
    this->solve_completed_ = true;
}

bool hven::detail::IpmSolverImpl::build_polish_extension(const Eigen::VectorXd &iq_values,
                                                         WarmExtension &out) const {
    const BoundSet &b = *this->bounds_;
    const auto nl = static_cast<Eigen::Index>(b.lower_idx_.size());
    const auto nu = static_cast<Eigen::Index>(b.upper_idx_.size());

    // Both side blocks must be the length their index list says. They are
    // written together in push_initial_point_interior and stepped together
    // afterwards, so a disagreement here is an internal defect, not an input,
    // and the loops below index one by the other's length.
    if (this->bound_duals_.z_lower_.size() != nl || this->bound_duals_.z_upper_.size() != nu) {
        return false;
    }

    // Reduced -> declared, exactly as the core's bound block is scattered: the
    // bound set's index lists name solver-space variables, while the currency
    // and this extension both speak declared space. An index the mapping
    // cannot resolve is refused rather than followed -- following it would
    // read past reduced_to_full and write past the vectors below.
    const Eigen::Index declared_primal = this->full_primal_vars_;
    const bool reduced = this->nlp_->is_reduced();
    const Eigen::Index reduced_primal = this->nlp_->reduced_primal_vars();
    const Eigen::VectorXi &reduced_to_full = this->nlp_->reduced_to_full();
    if (reduced && reduced_to_full.size() != reduced_primal) {
        return false;
    }
    const Eigen::Index solver_primal = reduced ? reduced_primal : declared_primal;

    IpmPolishData polish;
    // The objective scale, divided out here rather than at the seam: the
    // multipliers and the barrier parameter are complementary (z * distance ~
    // mu), so they carry the same factor and must lose it together or stop
    // describing one central path. The scale is this solve's, captured at its
    // entry -- not the setting as it stands now, which a callback may have
    // moved.
    const double scale = this->solve_obj_scale_;
    polish.mu = scale == 1.0 ? this->solve_exit_mu_ : this->solve_exit_mu_ / scale;
    polish.z_lower = Eigen::VectorXd::Zero(declared_primal);
    polish.z_upper = Eigen::VectorXd::Zero(declared_primal);
    polish.iq_values = iq_values;

    const auto scatter = [&](const Eigen::VectorXi &idx, const Eigen::VectorXd &z,
                             Eigen::VectorXd &out_block) {
        for (Eigen::Index k = 0; k < idx.size(); k++) {
            const Eigen::Index i_solver = idx[k];
            if (i_solver < 0 || i_solver >= solver_primal) {
                return false;
            }
            const Eigen::Index i_declared = reduced ? reduced_to_full[i_solver] : i_solver;
            if (i_declared < 0 || i_declared >= declared_primal) {
                return false;
            }
            out_block[i_declared] = scale == 1.0 ? z[k] : z[k] / scale;
        }
        return true;
    };
    if (!scatter(b.lower_idx_, this->bound_duals_.z_lower_, polish.z_lower) ||
        !scatter(b.upper_idx_, this->bound_duals_.z_upper_, polish.z_upper)) {
        return false;
    }

    out.tag = std::string(kIpmPolishTag);
    out.payload = serialize_ipm_polish(polish);
    return true;
}

void hven::detail::IpmSolverImpl::validate_staged_polish(const WarmStart &data,
                                                         const char *entry) const {
    // Null when the value simply does not carry the tag -- the ordinary
    // core-only hand-off; a throw means a duplicated one. Wrapped so that
    // every refusal this entry emits opens with the entry's own name, and a
    // consumer grepping for one prefix does not miss a refusal class; the
    // inner message is kept verbatim.
    const WarmExtension *extension = nullptr;
    try {
        extension = find_ipm_polish(data);
    } catch (const std::invalid_argument &error) {
        throw std::invalid_argument(
            fmt::format("IpmSolver::{0}: the staged warm start's extension list could "
                        "not be read -- {1}",
                        entry, error.what()));
    }
    if (extension == nullptr) {
        return;
    }

    // The decode's own refusals name the offset, the expectation and the tag;
    // the entry the caller stood at is all this wrapper adds. Re-wording the
    // inner message would put two spellings of one refusal in the tree.
    IpmPolishData polish;
    try {
        polish = deserialize_ipm_polish(extension->payload);
    } catch (const std::invalid_argument &error) {
        throw std::invalid_argument(
            fmt::format("IpmSolver::{0}: the staged warm start carries a \"{1}\" "
                        "extension whose payload could not be read -- {2}",
                        entry, kIpmPolishTag, error.what()));
    }

    // AGAINST THE PAYLOAD'S OWN CORE BLOCKS, not against a program: staging holds no program, and
    // the core blocks are themselves
    // checked against the problem at solve entry -- so an extension that agrees
    // with them agrees with the problem exactly when they do. The message still
    // names the declared problem, because that is what both widths are stated
    // over.
    const Eigen::Index declared_primal = detail::WarmStartAccess::primal(data).size();
    const Eigen::Index declared_iq = detail::WarmStartAccess::iq(data).size();
    const auto check_size = [&](const char *block, Eigen::Index held, Eigen::Index declared) {
        if (held != static_cast<Eigen::Index>(declared)) {
            throw std::invalid_argument(fmt::format(
                "IpmSolver::{0}: the staged warm start's \"{1}\" extension holds {2} "
                "entries in {3} but the declared problem has {4} -- the extension is stated over "
                "the DECLARED problem, at exactly its dimensions, like every core block beside it",
                entry, kIpmPolishTag, held, block, declared));
        }
    };
    // THE NAMED BYPASS FOR THE MULTIPLIERS-ONLY SEED: an empty
    // `primal_` is the seed form, so there is no core block of declared-variable
    // width for the two price blocks to be compared against, and the check
    // below would refuse every real extension for the core's own emptiness.
    // The extension is IGNORED at the solve instead, and COUNTED
    // (`IpmResult::counters.polish_ignored`). Everything else about it is still checked
    // here -- decoded, finite, non-negative -- so a corrupt extension stays
    // loud even when it is about to be dropped.
    if (declared_primal != 0) {
        check_size("the lower-bound multiplier block", polish.z_lower.size(), declared_primal);
        check_size("the upper-bound multiplier block", polish.z_upper.size(), declared_primal);
    }
    check_size("the inequality-value block", polish.iq_values.size(), declared_iq);

    const auto check_finite = [&](const char *block, const Eigen::VectorXd &v) {
        if (!v.allFinite()) {
            throw std::invalid_argument(fmt::format(
                "IpmSolver::{0}: the staged warm start's \"{1}\" extension holds a "
                "non-finite value in {2}; a seed the barrier divides by must be a real number",
                entry, kIpmPolishTag, block));
        }
    };
    check_finite("the lower-bound multiplier block", polish.z_lower);
    check_finite("the upper-bound multiplier block", polish.z_upper);
    check_finite("the inequality-value block", polish.iq_values);

    // COMPONENT-WISE NON-NEGATIVITY, on the two price blocks only. The
    // extension states both as prices (>= 0 at every coordinate, exactly 0
    // where a side is absent, eliminated or unpriced), so a negative entry is
    // a CORRUPT SIGN and is refused here, naming the coordinate. The
    // inequality VALUES are signed by construction (cI(x) <= 0 at a feasible
    // point) and are not checked.
    //
    // AGAINST THE APPLICATION-TIME CLAMP, which stays: staging refuses a
    // corrupt SIGN, the clamp handles MAGNITUDE. apply_polish_bound_duals
    // floors what it seeds at kSeededInequalityMultiplierFloor because a price at or below
    // zero puts the first iterate outside the interior, and an unpriced side's
    // legitimate exported 0.0 lands there on the ordinary path. Without this
    // refusal that same floor would quietly absorb a wrong-sign value as
    // though it were near-zero noise -- the corruption class this makes loud,
    // and makes loud identically on both engines.
    //
    // AFTER the finiteness pass above, deliberately: a NaN is refused by its
    // own message rather than slipping past a comparison that answers false.
    const auto check_nonnegative = [&](const char *block, const Eigen::VectorXd &v) {
        for (Eigen::Index i = 0; i < v.size(); i++) {
            if (v[i] < 0.0) {
                throw std::invalid_argument(fmt::format(
                    "IpmSolver::{0}: the staged warm start's \"{1}\" extension holds a "
                    "NEGATIVE value in {2} at index {3} ({4}); both bound-dual blocks are prices, "
                    "stated non-negative at every coordinate -- a negative entry is a corrupt "
                    "value, not a seed the barrier can be started from",
                    entry, kIpmPolishTag, block, i, v[i]));
            }
        }
    };
    check_nonnegative("the lower-bound multiplier block", polish.z_lower);
    check_nonnegative("the upper-bound multiplier block", polish.z_upper);
}

void hven::detail::IpmSolverImpl::apply_polish_bound_duals(const IpmPolishData &polish) {
    const BoundSet &b = *this->bounds_;
    const auto nl = static_cast<Eigen::Index>(b.lower_idx_.size());
    const auto nu = static_cast<Eigen::Index>(b.upper_idx_.size());
    if (this->bound_duals_.z_lower_.size() != nl || this->bound_duals_.z_upper_.size() != nu) {
        return;
    }

    // Declared -> reduced. The widths were checked at staging and the stamp at
    // solve entry, which is what makes reading polish.z_lower_ at a declared
    // coordinate meaningful: the bound digest is a conjunct of the key, so
    // both ends agree on which sides are finite and which variable each index
    // names. The mapping guards below are Release-build bounds checks, not a
    // doubt about that.
    const Eigen::Index declared_primal = this->full_primal_vars_;
    const bool reduced = this->nlp_->is_reduced();
    const Eigen::Index reduced_primal = this->nlp_->reduced_primal_vars();
    const Eigen::VectorXi &reduced_to_full = this->nlp_->reduced_to_full();
    if (polish.z_lower.size() != declared_primal || polish.z_upper.size() != declared_primal ||
        (reduced && reduced_to_full.size() != reduced_primal)) {
        return;
    }
    const Eigen::Index solver_primal = reduced ? reduced_primal : declared_primal;

    // The same three steps a staged constraint-multiplier seed takes: multiply
    // this call's objective scale back in (the barrier works on the scaled
    // problem); floor at kSeededInequalityMultiplierFloor, because a seed at or below zero
    // puts the first iterate outside the interior and an unpriced side's
    // exported 0.0 lands here, so the floor is load-bearing on the ordinary
    // path -- a MAGNITUDE guard over legitimate near-zero entries, never a
    // repair of a wrong sign, which validate_staged_polish has already refused
    // by the time anything reaches here; ceiling at kSeededMultiplierMax rather
    // than push_initial_point_interior's kBoundMultInitCap, because that cap keeps
    // the formula mu0/d from exploding at a tiny distance, while this is a
    // measured multiplier a converged solve reported.
    //
    // All or nothing, hence resolving every index before the first value is
    // written: a seeding that gave up half way would leave the bound
    // multipliers a mixture of the fresh seed and the staged one, a state no
    // argument here covers.
    const auto resolve = [&](const Eigen::VectorXi &idx, std::vector<Eigen::Index> &declared_idx) {
        declared_idx.clear();
        declared_idx.reserve(static_cast<std::size_t>(idx.size()));
        for (Eigen::Index k = 0; k < idx.size(); k++) {
            const Eigen::Index i_solver = idx[k];
            if (i_solver < 0 || i_solver >= solver_primal) {
                return false;
            }
            const Eigen::Index i_declared = reduced ? reduced_to_full[i_solver] : i_solver;
            if (i_declared < 0 || i_declared >= declared_primal) {
                return false;
            }
            declared_idx.push_back(i_declared);
        }
        return true;
    };
    std::vector<Eigen::Index> lower_declared;
    std::vector<Eigen::Index> upper_declared;
    if (!resolve(b.lower_idx_, lower_declared) || !resolve(b.upper_idx_, upper_declared)) {
        return;
    }

    const double scale = this->solve_obj_scale_;
    const auto seed = [&](const std::vector<Eigen::Index> &declared_idx,
                          const Eigen::VectorXd &declared, Eigen::VectorXd &z) {
        for (std::size_t k = 0; k < declared_idx.size(); k++) {
            const Eigen::Index i = declared_idx[k];
            const double staged = scale == 1.0 ? declared[i] : declared[i] * scale;
            z[static_cast<Eigen::Index>(k)] =
                std::clamp(staged, kSeededInequalityMultiplierFloor, kSeededMultiplierMax);
        }
    };
    seed(lower_declared, polish.z_lower, this->bound_duals_.z_lower_);
    seed(upper_declared, polish.z_upper, this->bound_duals_.z_upper_);
}

void hven::detail::IpmSolverImpl::unscale_reported_outputs() {
    // The solver minimizes obj_scale * f subject to the constraints, so its
    // Lagrangian is L = s*f + lambda_e^T cE + lambda_i^T cI - z, and every
    // quantity that stands in a stationarity relation with the objective
    // carries the s. The objective VALUE carries it too: the evaluation the
    // last phase reported is the scaled one, because the same request that
    // produces it is the one the barrier work drives.
    //
    // What leaves this class is the caller's problem, not the scaled one --
    // nlp_model.h's stationarity convention is stated at s = 1 -- so the
    // reported objective and the three multiplier blocks are divided back out
    // here. The primals are untouched: a positive scale does not move the
    // minimizer. So are the constraint residuals, which never carried it.
    //
    // NOTHING IN THIS SOLVER READS THESE FIELDS BACK, which is what lets one
    // division at the end stand in for scaling every write: alg_impl
    // overwrites all four per phase and no phase, print, or globalization
    // component consumes them.
    //
    // THE SCALE DIVIDED OUT HERE IS THE ONE THIS CALL RAN AT, taken at its
    // entry, not the setting as it stands now -- the two differ whenever a
    // callback wrote the setting mid-call, and dividing by a number nothing
    // was evaluated at would report an objective and duals belonging to no
    // problem.
    const double scale = this->solve_obj_scale_;
    if (scale == 1.0 && !this->grad_scaling_.active && !this->nlp_->inequality_relaxed()) {
        // The default, and the one case where the division would be the only
        // floating-point operation on this path. Skipped so the default path
        // is not merely bit-identical but arithmetically untouched.
        return;
    }
    this->result_.f /= scale;
    hven::detail::engine_rows(this->result_).lambda_e /= scale;
    hven::detail::engine_rows(this->result_).lambda_i /= scale;
    this->result_.z /= scale;
    // Under `ipm.gradient_scaling` the rows carry their factors too: the multipliers and the
    // constraint values go back to the caller's rows (the equality blocks still hold the fixing
    // rows here; they are split off below).
    auto &rows = hven::detail::engine_rows(this->result_);
    this->unscale_row_blocks(&rows.lambda_e, &rows.lambda_i, &rows.ce, &rows.ci);
}

void hven::detail::IpmSolverImpl::unscale_row_blocks(Eigen::VectorXd *lambda_e,
                                                     Eigen::VectorXd *lambda_i, Eigen::VectorXd *ce,
                                                     Eigen::VectorXd *ci) const {
    const detail::ProblemScaling &g = this->grad_scaling_;
    // `ipm.relax_inequality_rows`: the caller's rows are the ORIGINAL ones, c_I = c_I~ + eps.
    const Eigen::VectorXd &eps = this->nlp_->inequality_relaxation();
    const bool relaxed = eps.size() != 0 && ci != nullptr && ci->size() == eps.size();
    if (relaxed && !g.active)
        ci->array() += eps.array();
    if (!g.active)
        return;
    // A block is converted only at the width the factors were taken over (equal_cons_ rows, or
    // the user rows at its head); an emptied block stays empty.
    const auto mul = [](Eigen::VectorXd *v, const Eigen::VectorXd &f) {
        if (v != nullptr && v->size() > 0 && v->size() <= f.size())
            v->array() *= f.head(v->size()).array();
    };
    const auto div = [](Eigen::VectorXd *v, const Eigen::VectorXd &f) {
        if (v != nullptr && v->size() > 0 && v->size() <= f.size())
            v->array() /= f.head(v->size()).array();
    };
    mul(lambda_e, g.eq_rows);
    mul(lambda_i, g.ineq_rows);
    div(ce, g.eq_rows);
    div(ci, g.ineq_rows);
    if (relaxed)
        ci->array() += eps.array();
}

void hven::detail::IpmSolverImpl::install_inequality_relaxation() {
    const double f = opts_.bound_relax_factor;
    if (!this->experimental_.relax_inequality_rows || !(f > 0.0) || this->inequal_cons_ == 0) {
        this->nlp_->set_inequality_relaxation(Eigen::VectorXd());
        return;
    }
    // Same cap as the variable bounds (configure_variable_treatment): Ipopt's
    // constr_viol_tol cap of 1e-4 lowered to the solve's feasibility tolerance. The relaxation
    // runs on the unscaled rows, before the NLP scaling, as assemble() applies eps before the
    // row factor.
    const double cap = std::min(kMaxBoundShift, opts_.common.feasibility_tol);
    const Eigen::VectorXd &b = this->nlp_->source_iq_bounds_;
    const bool have_bounds = b.size() == this->inequal_cons_;
    Eigen::VectorXd eps(this->inequal_cons_);
    for (Index j = 0; j < this->inequal_cons_; ++j) {
        const double bound = have_bounds ? b[j] : 0.0;
        eps[j] = std::min(cap, f * std::max(1.0, std::abs(bound)));
    }
    this->nlp_->set_inequality_relaxation(eps);
}

void hven::detail::IpmSolverImpl::install_gradient_scaling(const Eigen::VectorXd &x) {
    this->grad_scaling_ = detail::ProblemScaling{};
    this->caller_measures_.clear();
    this->nlp_->set_row_scaling(Eigen::VectorXd(), Eigen::VectorXd());
    if (!this->experimental_.gradient_scaling)
        return;
    const int pv = this->primal_vars_;
    const int r0 = pv + this->slack_vars_;
    const int ec = this->equal_cons_;
    const int ic = this->inequal_cons_;
    // One first-order evaluation at x (multipliers zero, objective weight 1) into the KKT
    // buffer, whose values are put back afterwards: the gradient's inf-norm and each
    // constraint row's Jacobian inf-norm, read off the entries pairing a primal column with that
    // row (in either triangle; the solver's own coefficients never pair a primal column with a
    // constraint row).
    auto &K = this->kkt_sol_.matrix();
    const Eigen::VectorXd saved = Eigen::Map<const Eigen::VectorXd>(K.valuePtr(), K.nonZeros());
    Eigen::Map<Eigen::VectorXd>(K.valuePtr(), K.nonZeros()).setZero();
    Eigen::VectorXd XSL = Eigen::VectorXd::Zero(this->kkt_dim_);
    XSL.head(pv) = x;
    Eigen::VectorXd RHS = Eigen::VectorXd::Zero(this->kkt_dim_);
    double val = 0.0;
    bool evaluated = true;
    try {
        this->assemble_dispatch(kRequestFirstOrderKkt, 1.0, XSL, val, RHS.head(pv), RHS, K);
        // A non-finite value is a failed evaluation (core/errors.h).
        const Eigen::VectorXd grad = RHS.head(pv);
        if (const char *quantity = this->nonfinite_quantity(val, grad, RHS); quantity != nullptr)
            [[unlikely]]
            throw EvaluationError(std::string("non-finite ") + quantity);
    } catch (const EvaluationError &e) {
        // Ipopt: no factor from a failed evaluation. The solve goes on without its scaling, and
        // the turn-back is counted.
        evaluated = false;
        this->eval_error_log_.record(
            std::string("the gradient scaling could not be evaluated; every factor is 1: ") +
            e.what());
    }
    Eigen::VectorXd eq_norms = Eigen::VectorXd::Zero(ec);
    Eigen::VectorXd iq_norms = Eigen::VectorXd::Zero(ic);
    const auto take = [&](Eigen::Index row, double v) {
        const Eigen::Index j = row - r0;
        double &m = j < ec ? eq_norms[j] : iq_norms[j - ec];
        m = std::max(m, std::abs(v));
    };
    for (Eigen::Index r = 0; r < K.outerSize(); ++r)
        for (Eigen::SparseMatrix<double, Eigen::RowMajor>::InnerIterator it(K, r); it; ++it) {
            if (r < pv && it.col() >= r0)
                take(it.col(), it.value());
            else if (it.col() < pv && r >= r0)
                take(r, it.value());
        }
    Eigen::Map<Eigen::VectorXd>(K.valuePtr(), K.nonZeros()) = saved;
    // A non-finite norm (or a failed evaluation) maps to the factor 1 (compute_problem_scaling).
    const double g_norm = evaluated && pv > 0 ? RHS.head(pv).cwiseAbs().maxCoeff() : 0.0;
    if (!evaluated) {
        eq_norms.setZero();
        iq_norms.setZero();
    }
    // Ipopt's nlp_scaling_max_gradient and nlp_scaling_min_value defaults (W&B 2006 Sec. 3.8:
    // g_max = 100); the objective factor is one-sided as Ipopt's (never above 1).
    constexpr double kMaxGradient = 100.0;
    constexpr double kMinFactor = 1e-8;
    detail::ScalingRule rule;
    rule.max_gradient = kMaxGradient;
    rule.factor_limit = 1.0 / kMinFactor;
    rule.amplify_objective = false;
    this->grad_scaling_ =
        detail::compute_problem_scaling_from_norms(g_norm, eq_norms, iq_norms, rule);
    this->solve_obj_scale_ = opts_.objective_scale * this->grad_scaling_.obj;
    // Rows that all keep the factor 1 install nothing (Ipopt leaves dc/dd unset then).
    const bool rows_scaled = (this->grad_scaling_.eq_rows.array() != 1.0).any() ||
                             (this->grad_scaling_.ineq_rows.array() != 1.0).any();
    if (rows_scaled)
        this->nlp_->set_row_scaling(this->grad_scaling_.eq_rows, this->grad_scaling_.ineq_rows);
}

// THE PHASE-STEP LIST IpmOptions::phases names.
//
// Design §2.2's conditional rule, applied here and nowhere else: a kSolve that
// FOLLOWS a kOptimize is conditional -- it runs only if that optimize phase did
// not report kOptimal -- and everything else is unconditional. That is exactly
// what the five old entry points did: optimize_solve()'s trailing solve and
// solve_optimize_solve()'s were conditional, solve_optimize()'s optimize was
// not, and a leading solve has no preceding phase to be conditional on.
namespace {
// The public kSolve-phase mode as the engine's internal iteration mode.
hven::detail::AlgorithmMode to_algorithm_mode(hven::IpmSolvePhaseMode m) {
    switch (m) {
    case hven::IpmSolvePhaseMode::kOptimize:
        return hven::detail::AlgorithmMode::kOpt;
    case hven::IpmSolvePhaseMode::kSolveEquations:
        return hven::detail::AlgorithmMode::kSoe;
    }
    return hven::detail::AlgorithmMode::kSoe; // unreachable: validate() refuses an out-of-range
                                              // value
}
} // namespace

std::vector<hven::detail::IpmSolverImpl::PhaseStep>
hven::detail::IpmSolverImpl::phase_steps() const {
    std::vector<PhaseStep> steps;
    steps.reserve(opts_.phases.size());
    for (std::size_t i = 0; i < opts_.phases.size(); ++i) {
        const bool follows_optimize = i > 0 && opts_.phases[i - 1] == IpmPhase::kOptimize;
        switch (opts_.phases[i]) {
        case IpmPhase::kOptimize:
            steps.push_back(PhaseStep{AlgorithmMode::kOpt, opts_.advanced.optimize_barrier_mode,
                                      opts_.advanced.optimize_line_search_mode,
                                      "Optimization Algorithm ", /*conditional_=*/false});
            break;
        case IpmPhase::kSolve:
            steps.push_back(PhaseStep{to_algorithm_mode(opts_.advanced.solve_phase_mode),
                                      opts_.advanced.solve_barrier_mode,
                                      opts_.advanced.solve_line_search_mode, "Solve Algorithm ",
                                      follows_optimize});
            break;
        }
    }
    return steps;
}

hven::IpmResult hven::detail::IpmSolverImpl::run_phase_sequence(NonLinearProgram &model,
                                                                const Eigen::VectorXd &x,
                                                                const std::vector<PhaseStep> &steps,
                                                                SolveBudget budget,
                                                                const WarmStart *payload) {
    // THE INTERRUPTED-RESULT STATE, cleared first so a call refused
    // below leaves no result of a previous call standing as this one's.
    this->interrupted_result_ready_ = false;
    this->interrupted_point_recorded_ = false;
    this->in_phase_loop_ = false;
    this->solve_at_start_ = true;
    this->pending_entry_failure_.clear();
    this->pending_entry_factorization_failed_ = false;
    this->stop_detail_.clear();
    this->label_refusal_.clear();
    // The slack-bound relaxations of the experimental `ipm.slack_reset_rule` 2 belong to one solve.
    this->slack_relaxation_.resize(0);
    this->best_slack_relaxation_scratch_.resize(0);
    validate(budget);
    // The in-flight guard, and the ONE site it is set from: the public solve()
    // entry reaches this function exactly once per call. Cleared on every exit,
    // a throw included. Read by set_options() and by attach_trace(), which
    // refuse to replace the options -- and the sink -- a solve is running
    // under. A restoration phase runs IN PLACE on this object (no restoration
    // mode builds a second solver; see the member's declaration), so it never
    // re-enters this guard because it never re-enters a public entry point.
    //
    // THE MODEL-BORROW GUARD sits beside it and holds the same discipline for
    // the program: bound here, nulled on every exit including a
    // throw. Nothing outside one call may find a program pointer on this
    // solver, which is the whole of what makes "the model is borrowed for the
    // call" a structural fact rather than a promise.
    struct SolveInFlightGuard {
        bool &flag_;
        NonLinearProgram *&model_;
        SolveInFlightGuard(bool &f, NonLinearProgram *&m, NonLinearProgram &bound)
            : flag_(f), model_(m) {
            flag_ = true;
            model_ = &bound;
        }
        ~SolveInFlightGuard() {
            flag_ = false;
            model_ = nullptr;
        }
    } solve_guard(this->solve_in_flight_, this->nlp_, model);

    // THE PROGRAM'S ROW SCALING AND INEQUALITY RELAXATION ARE THIS CALL'S. The experimental
    // `ipm.gradient_scaling` and `ipm.relax_inequality_rows` install them on the program at the
    // entry (install_gradient_scaling, install_inequality_relaxation) for every phase of the call;
    // the program is shared -- with the caller, with later solves, with other solvers -- so they
    // are removed when the call ends, on every exit, a throw included. Declared after the borrow
    // guard and before the interrupted-result finisher. The reporting DOES read the program's
    // state (unscale_reported_outputs and unscale_row_blocks read its row scaling and its
    // inequality_relaxation()), so removal must not run first. It does not: the finisher is
    // declared after this guard and so is destroyed before it, and the normal return unscales
    // before any destructor runs. Do not swap the two declarations.
    struct ProgramRowScalingRemoval {
        NonLinearProgram &program;
        ~ProgramRowScalingRemoval() {
            try {
                if (program.row_scaling_active())
                    program.set_row_scaling(Eigen::VectorXd(), Eigen::VectorXd());
                if (program.inequality_relaxed())
                    program.set_inequality_relaxation(Eigen::VectorXd());
            } catch (...) {
                // Unreachable: empty blocks are the documented off value and are never refused.
            }
        }
    } row_scaling_removal{model};

    // THE INTERRUPTED SOLVE'S RESULT. Declared after the guard above, so
    // it is destroyed first and finds the program still bound: when an exception
    // escapes the phase loop, its destructor finishes what the loop reached --
    // the objective-scale and reinsertion seams and the declared-space seam,
    // the same code a returned result runs through -- into result_, which the
    // public handle then takes (take_interrupted_result). Exceptions outside the
    // phase loop leave nothing to finish.
    struct InterruptedResultFinisher {
        IpmSolverImpl &self;
        int exceptions_at_entry = std::uncaught_exceptions();
        ~InterruptedResultFinisher() {
            if (std::uncaught_exceptions() > exceptions_at_entry && self.in_phase_loop_)
                self.finish_interrupted_result();
        }
    } interrupted_result_finisher{*this};

    // THE CALL'S OWN RESULT, fresh. This is what retired reset_accumulators():
    // a default IpmResult already carries every sentinel that reset wrote, and
    // a value that starts empty cannot leak a previous call's block into this
    // one.
    this->result_ = IpmResult{};
    // The experimental counters this call's configuration owns.
    detail::activate_experimental_counters(this->result_.counters.diagnostics.experimental,
                                           this->experimental_);
    this->exit_grad_lag_.resize(0);
    this->exit_eval_prov_ = ExitEvalProvenance{};
    this->cur_eval_prov_ = ExitEvalProvenance{};
    this->best_eval_prov_ = ExitEvalProvenance{};

    // --- THE PAYLOAD, RESOLVED --------------------------------
    //
    // `payload` is an ARGUMENT, not a member: it is non-null exactly on the
    // three-argument public overload, lives in that caller's frame, and is
    // never retained. What replaced stage_warm_start()'s one-shot state is the
    // scope of a function call, so there is nothing left to disarm here and no
    // way for a value to survive a throw into an unrelated later solve.
    //
    // THE CEILING HAS FOUR RUNGS on this route, and
    // `common.start_level` is a CEILING, never a floor:
    //
    //   kCold    the payload is IGNORED and COUNTED. The lengths and the stamp
    //            are still checked -- a foreign payload is refused, not
    //            quietly discarded -- and then nothing of it is applied, so
    //            the call is the solve it would have been with no payload at
    //            all (`payload_ignored == 1` is the declared difference).
    //   kSeeded  the MULTIPLIERS only. `primal_` and the polish extension are
    //            ignored; the extension is counted (`polish_ignored`). `x0` is
    //            the start.
    //   kWarm    the whole payload: point, multipliers, polish.
    //   kHot     IDENTICAL to kWarm -- this engine has no hot handle to adopt.
    //
    // The MULTIPLIERS-ONLY SEED (an empty `primal_`) resolves at most kSeeded
    // whatever the ceiling says, because there is no point in it to apply.
    Eigen::VectorXd seed_eq_mults;
    Eigen::VectorXd seed_iq_mults;
    bool have_seed = false;
    // The phase (if any) the seed applies to: the first OPT-mode phase
    // in the requested sequence, whichever position that is. A solve-only
    // sequence (bare solve()) has no such phase, so the seed is simply never
    // applied -- SOE ignores the multiplier block it would have seeded, so
    // there is nothing meaningful to apply it to.
    int first_opt_phase_idx = -1;
    // TRUE only when the POINT and the polish extension are to be applied.
    bool have_warm = false;
    WarmStart warm;
    if (payload != nullptr) {
        // THIS CALL'S OWN COPY, so the two blocks below can be moved out of it
        // without touching the caller's value. Taken before any check, because
        // the checks that follow read it and a copy of a refused payload costs
        // nothing anybody sees.
        warm = *payload;

        // THE AGAINST-THE-PROBLEM SIZE CHECK. AS EARLY AS THE PROGRAM ALLOWS,
        // and in particular BEFORE the two blocks below are moved out of
        // `warm`: the widths it compares are the PROGRAM's own declared counts
        // -- treatment-invariant, so no configuration step has to have run
        // first -- and a check taken after the move would compare against two
        // vectors this function had just emptied.
        //
        // RUN UNCONDITIONALLY, ceiling or no ceiling: identity is not
        // something a ceiling may waive. A kCold ceiling means "ignore what
        // this payload SAYS", never "accept a payload describing a different
        // problem".
        this->validate_warm_start_dimensions(warm, "solve");

        const auto ceiling = this->opts_.common.start_level;
        const bool multipliers_only = detail::WarmStartAccess::primal(warm).size() == 0;
        if (ceiling == StartLevel::kCold) {
            // IGNORED, AND SAID SO. The alternative -- accepting it and
            // applying nothing -- is the silent failure this counter exists to
            // rule out: a caller who set the ceiling in one place and attached
            // a payload in another gets a number back rather than a mystery.
            this->result_.counters.payload_ignored = 1;
        } else {
            // THE MULTIPLIERS, at every rung above kCold. They take the seed
            // path's own validation, clamps and objective-scale handling --
            // one multiplier-install site in this class, not two.
            //
            // Moved, not copied: `warm` is this call's own copy and nothing
            // below reads these two blocks again.
            seed_eq_mults = std::move(detail::WarmStartAccess::eq(warm));
            seed_iq_mults = std::move(detail::WarmStartAccess::iq(warm));
            have_seed = true;
            // THE POINT AND THE POLISH, only at kWarm and above, and only when
            // the payload actually carries a point. A polish extension that is
            // not going to be consumed is COUNTED, for the reason the kCold
            // rung above is: its bound duals and inequality values are stated
            // at the EXPORTER's point, and a solve starting from `x0` would be
            // seeding barrier state for somewhere it is not.
            have_warm = static_cast<int>(ceiling) >= static_cast<int>(StartLevel::kWarm) &&
                        !multipliers_only;
            if (!have_warm && find_ipm_polish(warm) != nullptr) {
                this->result_.counters.polish_ignored = 1;
            }
        }
    }
    // WHAT WAS APPLIED, not what was offered (SqpCounters::start_level_used's rule):
    // the point is applied at entry; a multipliers-only seed becomes kSeeded at
    // its application site below, and only if that phase is reached.
    if (have_warm) {
        this->result_.counters.start_level_used = StartLevel::kWarm;
    }

    if (have_seed) {
        int idx = 0;
        for (const auto &step : steps) {
            if (step.alg_mode_ == AlgorithmMode::kOpt) {
                first_opt_phase_idx = idx;
                break;
            }
            ++idx;
        }
    }

    // VALIDATED FIRST, because the transcription below
    // reads the backend-configuration fields and there is no point handing an
    // unchecked value to the factor. The "no NLP has been set" refusal that
    // stood here is gone with set_nlp(): the program is an argument and a
    // reference cannot be null.
    hven::validate(this->opts_);

    // THE TRANSCRIPTION DECISION, and the whole of the cross-call reuse this
    // engine earns. A program whose identity token matches the
    // one the current analysis was laid against -- structure key, structure
    // epoch, fixed-variable treatment -- is NOT re-transcribed: this is the
    // same reuse a set_nlp()-once, solve-many caller got before, reached
    // through the program's own identity rather than through a retained
    // pointer. A different program, a bumped epoch, a changed treatment, or a
    // transcription-time option replaced since the last analysis all
    // re-transcribe, and so does a pattern whose analysis never ran because the
    // solve that laid it ended first.
    const Index analyses_before = this->kkt_analysis_count_;
    this->analyses_at_entry_ = analyses_before;
    if (!this->kkt_pattern_is_analyzed(model)) {
        this->transcribe_bound_program();
    }

    // THE PER-PHASE ITERATION CEILING for this call. min() and not max(): a
    // caller may tighten this engine's own limit and never loosen it. A zero
    // budget (the default) leaves opts_.max_iters exactly as alg_impl always
    // read it, which is what makes the whole feature trajectory-neutral on
    // every existing path.
    //
    // THE MINIMUM IS TAKEN IN `Index` AND ONLY THE BOUNDED RESULT IS NARROWED
    //. Narrowing first turned a perfectly valid 2^32 into 0,
    // which skipped the loop entirely and reached an empty-history access --
    // a large budget is a WEAK constraint and must never bind harder than a
    // small one, let alone bind at zero.
    this->effective_max_iters_ = static_cast<int>(opts_.common.max_iterations);
    if (budget.max_iterations) {
        const Index capped = std::min<Index>(*budget.max_iterations, opts_.common.max_iterations);
        this->effective_max_iters_ = static_cast<int>(capped);
    }

    this->clear_reported_constraint_blocks();
    this->eval_error_log_.reset();
    this->failed_primals_.resize(0);

    // TAKEN ONCE, HERE, and read by everything downstream. The scale governs
    // what this call minimizes, so one call has to run at one scale: the entry
    // initialization, the multiplier seed, every phase and the unscaling of
    // what leaves must all divide and multiply by the same number. Reading the
    // option live at each of those points would let the scale move between the
    // phase that produced a multiplier and the seam that reports it, so a solve
    // would report its objective and its duals on a scale nothing was evaluated
    // at. set_options() REFUSES a replacement while a solve is in flight, so
    // nothing can move it mid-call today; the snapshot stays because the reason
    // for it is the one-call-one-scale invariant, not the reachability of a
    // setter. A scale written between calls takes effect on the next one. Read
    // AFTER validate(), so what is captured is a scale that has been checked.
    this->solve_obj_scale_ = opts_.objective_scale;

    // ANY DEFERRAL LEFT STANDING is applied FIRST: a callback
    // or a hook that departed by throwing left its own set/clear parked, and
    // the guard state read one statement below must be this call's truth. This
    // is the second of the two safe points the setters' contract names.
    this->apply_pending_iteration_callback(/*at_solve_entry=*/true);
    this->apply_pending_kkt_hook(/*at_solve_entry=*/true);

    // The entry state of the guard: true only when a callback is already
    // armed at entry, so the entry init_impl() factorization -- which runs
    // before any iteration, and so before the per-iteration hand-out below
    // gets a chance to set this itself -- verifies whenever that hand-out is
    // possible from the start. NOT a decision held for the whole call: a
    // callback armed mid-call (from inside the late callback, at the
    // per-iteration hand-out) sets this flag again itself at that later
    // point -- see the hand-out site's comment and kkt_pattern_check() for
    // why the flag is never reset except here, at entry.
    this->verify_kkt_pattern_for_solve_ = this->kkt_hook_enabled_;

    // THE STOP FLAG, CLEARED ONCE PER CALL AND NOT PER PHASE. A
    // stop returned in phase 0 has to survive alg_impl's return in order to
    // reach the phase loop below that decides whether phase 1 runs at all --
    // which is precisely what "a stop ends the phase sequence" means. The
    // per-phase reset beside last_stop_reason_ is deliberately NOT the place
    // for it.
    this->interrupt_requested_ = false;
    this->stop_requested_latched_ = false;
    this->stop_return_best_ = false;
    this->publish_phase_best(false);
    this->limit_stop_ = false;
    // THE CALL'S STOP TOKEN, read at every iteration top beside the
    // callback's stop. Replaced at every entry, so no earlier call's token is
    // ever read.
    this->stop_token_ = budget.stop;
    this->best_tracking_armed_ = opts_.common.return_best != ReturnBest::kNever ||
                                 static_cast<bool>(this->iteration_callback_) ||
                                 this->stop_token_.stop_possible();
    this->limit_factorize_base_ = this->lifetime_factorize_count();
    this->limit_clock_start_ = std::chrono::steady_clock::now();

    // Re-apply the QP threading setting on every solve entry, including
    // when the factor keeps its configuration. The two backends need
    // this for different reasons and get different treatment.
    //
    // On Accelerate: a single-thread pin left on this thread by another
    // component (Jet's per-job pin — thread-local BLASSetThreading on macOS
    // 15+) must not silently single-thread reused solves. A solve driven
    // through Jet::map runs jet_run() -> solve()/optimize() ->
    // run_phase_sequence() on the pool worker thread while that pin is still
    // in scope, and this is what makes the calling thread run at this driver's
    // own qp_threads_ instead of inheriting whatever a previous occupant left
    // behind.
    //
    // On MKL: the factor applies its own thread count around each backend call
    // and restores the caller's prior thread-local value afterwards, so there
    // is no lingering pin to repair — and a driver-level repair would silently
    // re-point every other MKL user on this thread at this driver's thread
    // count. What DOES need refreshing is the count the factor itself holds:
    // it was captured at the last configuration, so a set_qp_threads() call
    // between transcription and this solve would otherwise not reach the
    // backend at all. The refresh is unconditional and costs a store; where the
    // analysis does not serve the new count, the next factorization repeats it,
    // on the new CNR count too (refactorize_kkt()).
#ifdef USE_ACCELERATE_SPARSE
    const AccelerateThreadScope accelerate_threads(this->resolved_threads());
#else
    this->kkt_sol_.set_num_threads(this->resolved_threads());
#endif

    // Classify the NLP's variable bounds for this solve, once, before any
    // evaluation: free / lower-only / upper-only / two-sided / fixed, with the
    // fixed ones handed to the configured treatment -- eliminated from the
    // solver's variable space (make_parameter, the default), given an internal
    // equality row each (make_constraint), or kept as two-sided variables with
    // their bounds pushed apart (relax_bounds). Both arguments come from the
    // Options validated at the top of this function, so a solver switching
    // treatment between two solves re-classifies here and nowhere else.
    //
    // The call is idempotent and reports whether it rebuilt anything. When it
    // did, the problem the solver is about to factorize is a different size than
    // the one set_nlp analyzed, so the dimensions have to be re-read and the
    // sparsity pattern recomputed -- and the symbolic analysis redone, since the
    // matrix it was computed for no longer exists. A solver instance solving
    // repeatedly against unchanged bounds takes none of this.
    //
    // THAT REPORT IS NOT THE WHOLE QUESTION, and the re-analysis below is
    // therefore gated on the model's structure epoch as well. The treatment
    // call reports only whether IT rebuilt anything, and takes an idempotence
    // shortcut whenever treatment, relax factor and bounds revision are all
    // unchanged. Every other structural event leaves those three alone: a
    // partition renegotiation, a re-transcription, an adoption replaying
    // identical bounds. Each of them re-lays -- which resets the NLP's KKT
    // location table to -1 and drops its analyzed-destination capture -- and
    // then reports no treatment change, so a gate reading only that report
    // would carry a location table naming no destination into the next solve
    // and scatter through it. The epoch moves for every re-lay, which is
    // exactly the set of events this analysis has to answer.
    //
    // The bound-set pointer is cleared FIRST and re-read only after the call
    // returns. A configuration that throws leaves a rejected classification
    // behind on the NLP, and a caller that catches it and solves again must not
    // find this solver still pointing at it; clearing before and re-reading
    // after makes the success path the only one that can produce a non-null
    // bounds_. A set with nothing in it is left null, so "has variable-bound
    // barrier terms" and "bounds_ != nullptr" are the same question everywhere.
    //
    // result_.z is cleared in step with it. bounds_ does not only
    // go null via set_nlp()/release() -- a treatment switch on one solver
    // instance (RelaxBounds, which records a widened bound pair for a
    // bound-fixed variable, to MakeParameter/MakeConstraint, neither of which
    // does) or a caller's own NonLinearProgram::clear_variable_bounds() call
    // both reach configure_variable_treatment() below with a now-empty bound
    // set, on the SAME solver instance, with no intervening set_nlp(). Without
    // this reset the tail fill a few phases down (guarded on `this->bounds_`,
    // with no else) would leave the PREVIOUS solve's z standing, silently
    // wrong-length against the new primal_vars_ -- exactly what the field's
    // own "empty when the problem has no finite variable bounds" doc promises
    // cannot happen.
    this->bounds_ = nullptr;
    this->result_.z.resize(0);
    // Recorded whether or not the call below rebuilds anything: configure_
    // variable_treatment either runs the requested treatment or throws, so
    // this is what ran for this solve regardless of the idempotence
    // short-circuit inside it.
    this->result_.fixed_variable_treatment = opts_.fixed_variable_treatment;
    const bool treatment_rebuilt = this->nlp_->configure_variable_treatment(
        opts_.fixed_variable_treatment, opts_.bound_relax_factor,
        std::min(kMaxBoundShift, opts_.common.feasibility_tol));
    if (treatment_rebuilt || !this->analysis_matches(*this->nlp_)) {
        // Both conjuncts are kept rather than folded into the epoch test
        // alone: a treatment that rebuilt anything re-laid, so the two agree
        // on that path today, and reading the call's own report keeps the
        // dimension refresh tied to the call that can change the dimensions
        // rather than to a signal that merely correlates with it.
        this->refresh_nlp_dimensions();
        this->analyze_kkt_sparsity();
    }

    // The stamp check, and the only place it fires. It sits after the
    // variable-treatment configuration deliberately: that call re-lays
    // whenever it eliminates or restores variables, so the key the program
    // carries before it is not the key this solve lays under, and checking at
    // the hand-over would refuse a consumer handing a value to a fresh engine
    // before its first solve. A mismatch refuses, naming both keys: dropping
    // the payload silently would cold-start a solve the caller asked to
    // warm-start, and applying it would restart a point belonging to a
    // different declared structure.
    //
    // GATED ON `payload != nullptr`, NOT ON `have_warm`: identity
    // is checked on every payload this call was handed, at every rung of the
    // `common.start_level` ceiling -- kCold included, where the payload is
    // about to be ignored. A ceiling says what of a payload to APPLY; it never
    // says a payload describing a different problem is acceptable.
    if (payload != nullptr) {
        // The declaration key, not the layout key: what is compared is the
        // problem the caller transcribed, the only thing a value crossing
        // engines or treatments can be held to (warmstart/warm_start.h).
        // Read off the program's declaration, which at this point in the call
        // is the declaration this solve lays under.
        const DeclarationKey live = declaration_key(this->nlp_->declaration());
        if (!(detail::WarmStartAccess::key(warm) == live)) {
            throw std::invalid_argument(fmt::format(
                "IpmSolver: the warm-start payload was taken under declaration key "
                "{0:#x} but the problem this solve binds keys {1:#x} -- the value describes a "
                "different declared problem. The key covers the declared dimensions (with the "
                "fixed-variable treatment's own rows subtracted) and the declared bound "
                "STRUCTURE, so one of those moved. The payload is refused rather than "
                "silently dropped; re-export against the current declaration.",
                detail::WarmStartAccess::key(warm).digest(), live.digest()));
        }
    }

    // A staged seed is validated here, right after variable-treatment
    // reconfiguration -- equal_cons_/inequal_cons_/user_equal_cons_ are final
    // for this call at this point, whether or not the block above actually
    // ran. Validating this early (rather than at the point of installation,
    // possibly deep inside a solve-first phase sequence) means a bad seed is
    // rejected before the entry init_impl/factorization even runs, on every
    // entry point -- not after paying for a whole SOE phase first on
    // solve()/solve_optimize()/solve_optimize_solve().
    if (have_seed) {
        this->validate_staged_multipliers(seed_eq_mults, seed_iq_mults);
    }

    // The else is not redundant with the unconditional clear a few phases up:
    // that clear runs before configure_variable_treatment, so it covers the
    // empty-set case only at a distance, across two intervening throw sites.
    // The else makes "bounds_ describes the bound set this call laid, or is
    // null" a local invariant. The case that needs it is a treatment switch on
    // one solver instance with no intervening set_nlp() -- RelaxBounds, which
    // records a widened bound pair for a bound-fixed variable, to
    // MakeParameter or MakeConstraint, which do not -- or a caller's own
    // NonLinearProgram::clear_variable_bounds(). Everything downstream reads
    // "bounds_ != nullptr" as "this solve has variable-bound barrier terms",
    // the capture's polish extension included, which on a stale pointer would
    // claim the hand-off with an all-zero pair.
    if (this->nlp_->variable_bound_set().any()) {
        this->bounds_ = &this->nlp_->variable_bound_set();
    } else {
        this->bounds_ = nullptr;
    }

    // Rebuild acceptance_/mechanism_/governor_/recovery_ (and, when
    // restoration_mode != off, restoration_) from the just-validated options
    // on every solve entry, not just on (re)transcription (set_nlp() no longer
    // builds them) — see rebuild_globalization_components()'s doc comment for
    // why this must run per solve rather than per transcription, and for the
    // neutrality argument for moving the construction here. nlp_ is guaranteed
    // non-null here (checked above), and set_nlp() has always already run (same
    // guarantee), so the SolverContext captures this call takes are final.
    //
    // Placed AFTER the variable-treatment configuration above, not before it:
    // ClassicMeritAcceptance is the one component that holds its SolverContext
    // by value, and that context carries the bound-set pointer BY VALUE, so it
    // has to be built once the classification that pointer refers to is settled.
    // Nothing reads any of the five components in between (their only consumers
    // are alg_impl's dispatch and the per-phase reset() calls, both below), and
    // the dimension captures were already by reference precisely because this
    // configuration step can narrow the problem.
    this->rebuild_globalization_components();

    // THE EFFECTIVE SINK FOR THIS CALL, composed HERE -- once per
    // call, above the phase loop, after `opts_` is validated and the dimensions
    // are settled -- and immutable for the solve.
    //
    // WHY COMPOSED RATHER THAN ATTACHED. The console is a sink like any other,
    // but it is the SOLVER's sink, not the caller's; a solver that simply
    // stored it would displace whatever the caller attached. Composing at entry
    // means the caller's sink receives EXACTLY the stream it receives with no
    // console at all, that `set_options` between solves is honoured without an
    // attach-order dependency, and that the console's own format cannot change
    // half way through a solve.
    //
    // THE CONSOLE IS REBUILT PER CALL rather than kept, so its per-solve state
    // -- the previous row it colours against, the tolerances it colours with --
    // starts clean even if a caller never emitted a begin.
    //
    // NOTHING IS BUILT AT print_level 3 AND ABOVE (silent), which is what the
    // replay corpus and the interior leg run at: those legs attach no console
    // and their identity is unaffected by any of this.
    this->console_.reset();
    this->fanout_.reset();
    this->trace_ = this->user_trace_;
    if (opts_.common.verbosity != Verbosity::kSilent) {
        this->console_ = std::make_unique<ConsoleTraceSink>(
            ConsoleTraceSink::Format{.verbosity = opts_.common.verbosity});
        if (this->user_trace_ != nullptr) {
            // CALLER FIRST, CONSOLE SECOND: a caller's sink that throws takes
            // the solve with it, and the console has then written nothing for
            // that event -- which is the honest record of a solve that stopped
            // there.
            this->fanout_ =
                std::make_unique<FanOutTraceSink>(this->user_trace_, this->console_.get());
            this->trace_ = this->fanout_.get();
        } else {
            this->trace_ = this->console_.get();
        }
    }

    // Into the solver's space: the eliminated coordinates are dropped from the
    // guess here, and their values live in the NLP until the solution is
    // expanded again at the return below.
    //
    // A staged warm start supplies the point in place of the caller's guess.
    // Its primal block is declared-space and the gather is the declared ->
    // reduced mapping, so an eliminated variable's entry is dropped here and
    // written nowhere -- ignored by construction, not by a special case.
    const Eigen::VectorXd &start_x = have_warm ? detail::WarmStartAccess::primal(warm) : x;
    Eigen::VectorXd x_solver(this->primal_vars_);
    this->nlp_->gather_reduced_x(start_x, x_solver);

    // The experimental `ipm.gradient_scaling`, from the caller's start point before the push
    // below moves it (Ipopt's GradientScaling evaluates the unmodified start point), and before
    // `ipm.solve.begin`, whose objective_scale is the factor the solve runs at. Off, neither
    // call evaluates anything.
    this->install_gradient_scaling(x_solver);
    // The experimental `ipm.relax_inequality_rows`: c_I(x) <= bound_relax_factor (W&B 2006 (35)).
    this->install_inequality_relaxation();

    // THE SOLVE'S OPENING LINE (`ipm.solve.begin`), placed after every
    // argument refusal and after the variable treatment settled the dimensions:
    // a REFUSED call writes nothing, and n/n_reduced are what the phases run at.
    //
    // Built only when a sink is attached, so the O(n) census is nobody's cost.
    // The console is one of those sinks, so this block is also
    // what the console table's opening block is rendered from.
    // The local, as at the four row sites: one read of the
    // member per emit, so nothing a callee does between the check and the call
    // can change which sink this event reaches.
    if (TraceSink *const sink = this->trace_; sink != nullptr) {
        SolveBeginTraceEvent begin_event;
        begin_event.engine = TraceEngine::kIpm;
        if (this->callback_rows_ != nullptr) {
            begin_event.statistics = this->callback_rows_->statistics();
        } else {
            const VariableBoundCensus box = census_variable_bounds(
                this->nlp_->x_lower_, this->nlp_->x_upper_, this->full_primal_vars_);
            ProblemStatistics &st = begin_event.statistics;
            st.variables = this->full_primal_vars_;
            st.free_variables = box.vars_free;
            st.lower_bounded_variables = box.vars_lower_only;
            st.upper_bounded_variables = box.vars_upper_only;
            st.boxed_variables = box.vars_ranged;
            st.fixed_variables = box.vars_fixed;
            st.constraints = this->equal_cons_ + this->inequal_cons_;
            st.equality_rows = this->equal_cons_;
            st.upper_bounded_rows = this->inequal_cons_; // the split form's rows are c_I(x) <= 0
            st.absent_bounds = this->nlp_->absent_bounds_ + this->nlp_->source_absent_bounds_;
        }
        begin_event.optimality_tol = opts_.common.optimality_tol;
        begin_event.feasibility_tol = opts_.common.feasibility_tol;
        begin_event.max_iterations = opts_.common.max_iterations;
        IpmSolveBeginInfo info;
        info.reduced_variables = this->primal_vars_;
        info.equality_rows = this->equal_cons_;
        info.inequality_rows = this->inequal_cons_;
        info.internal_fixed_rows = this->nlp_ ? this->nlp_->internal_fixed_constraints() : 0;
        info.phases = static_cast<Index>(steps.size());
        info.acceptable_iterations = opts_.termination.acceptable_iterations;
        info.barrier_initial = opts_.barrier_initial;
        info.objective_scale = this->solve_obj_scale_;
        info.acceptable_stationarity_tol = opts_.termination.acceptable_stationarity_tol;
        info.acceptable_complementarity_tol = opts_.termination.acceptable_complementarity_tol;
        info.acceptable_equality_tol = opts_.termination.acceptable_equality_tol;
        info.acceptable_inequality_tol = opts_.termination.acceptable_inequality_tol;
        info.inertia_mode = opts_.advanced.inertia_mode;
        info.restoration_mode = opts_.advanced.restoration_mode;
        info.kkt_dimension = this->kkt_dim_;
        info.kkt_nonzeros = this->kkt_sol_.matrix().nonZeros();
        begin_event.ipm = info;
        // Set BEFORE the call: a sink that throws out of `solve.begin` has already opened
        // its level, and the handle's abort must unwind it.
        this->trace_solve_open_ = true;
        sink->on_solve_begin(begin_event);
    }

    // THE BANNER, THE PROBLEM STATISTICS, THE RULE AND THE "Beginning:" LINE
    // are the console sink's now; they are rendered from the begin
    // event above, at the same print levels and in the same order.
    this->ensure_solver_initialized();

    hven::detail::Timer t;
    t.start();

    // Into the interior of the declared variable bounds, and seed the bound
    // multipliers there. Runs once per solve, after the gather (so it works in
    // the same reduced space the bound set is recorded in) and before any
    // evaluation -- every barrier term below divides by a distance to a bound,
    // and this is what makes those distances strictly positive to begin with. A
    // guess sitting on or outside a bound is projected, not rejected. Resets the
    // multiplier state to empty on a problem with no bounds.
    this->push_initial_point_interior(x_solver, opts_.barrier_initial);

    // The polish hand-off, over the seed the push just wrote. The core's
    // signed z does not invert into the pair the barrier holds, so this
    // extension is the only route by which a warm start reaches the bound
    // multipliers; a value without it leaves the fresh seed as it stands.
    //
    // After the push, not before: the push writes both multiplier blocks from
    // mu0 and the post-projection distances, and resizes them -- which is what
    // makes the sizes the helper checks meaningful.
    //
    // The payload is decoded again here rather than carried in parsed form
    // from staging: it was already proven readable there, the decode is O(n)
    // against a solve about to factorize, and the bytes staying the single
    // source of truth leaves no second copy to keep in step with staged_warm_.
    if (have_warm && this->bounds_) {
        if (const WarmExtension *polish = find_ipm_polish(warm); polish != nullptr) {
            this->apply_polish_bound_duals(deserialize_ipm_polish(polish->payload));
        }
    }

    const bool docompute = this->kkt_analysis_due();
    Eigen::VectorXd XSL = this->init_impl(x_solver, opts_.barrier_initial, docompute);

    // ONE REPORT PER REQUESTED PHASE, in order, INCLUDING the ones that do not
    // run: `ran` is how a caller tells a skipped conditional phase from one
    // that ran and reported, and a skipped phase's other fields keep their
    // defaults rather than borrowing a neighbour's.
    this->result_.phases.resize(steps.size());
    for (std::size_t k = 0; k < steps.size(); ++k) {
        this->result_.phases[k].phase = opts_.phases[k];
    }
    this->in_phase_loop_ = true;

    int phase_idx = 0;
    auto it = steps.begin();
    auto end = steps.end();
    while (it != end) {
        const auto &step = *it;
        ++it;
        bool is_last = (it == end);
        // Captured (and phase_idx advanced) before the conditional-skip check
        // below, so a skipped conditional step still keeps phase_idx aligned
        // with the position first_opt_phase_idx was computed against.
        const int current_phase_idx = phase_idx++;
        // WHICH PHASE THIS IS. The `ipm.iter` lines this phase writes carry it,
        // because IpmIterate::iter restarts at 0 in every phase -- and so does
        // IterationEvent::ipm->phase, whose contract is "the index into
        // IpmResult::phases".
        //
        // NO LONGER SINK-GATED. This was once made
        // statement conditional on a sink because it was instrumentation and
        // nothing else read it. The iteration callback is a second reader that has no sink:
        // a callback installed with no trace attached saw every event stamped
        // phase 0, including the events of phase 1 -- the field said the wrong
        // thing rather than saying nothing. Found writing the provenance pin
        // below, whose `{kSolve, kOptimize}` fixture needs the two phases told
        // apart. One store per phase, and the trace stream is untouched:
        // when a sink IS attached the value written is the value it always was.
        this->trace_phase_ = current_phase_idx;

        // Single application site: whichever XSL is current when the loop
        // reaches the first OPT-mode phase -- the entry init_impl's
        // XSL if that phase is first, an inter-phase re-init's XSL otherwise
        // -- gets the seed installed here, before anything else about this
        // phase (including the conditional-skip check right below) runs.
        // Skip-proof by construction: there is no separate "apply after the
        // reinit that precedes phase N" site to fall out of sync with a
        // skipped step -- the check fires (or doesn't) purely off this
        // iteration's own current_phase_idx.
        if (have_seed && current_phase_idx == first_opt_phase_idx) {
            this->apply_staged_multipliers(XSL, seed_eq_mults, seed_iq_mults);
            have_seed = false;
            if (this->result_.counters.start_level_used == StartLevel::kCold) {
                this->result_.counters.start_level_used = StartLevel::kSeeded;
            }
        }

        // Conditional steps only run if the PRECEDING phase didn't converge.
        // result_.status is that phase's verdict and only that phase's: the
        // reset a few lines below runs per phase, so this can no longer read an
        // answer two phases old.
        if (step.conditional_ && this->result_.status == SolveStatus::kOptimal)
            continue;

        // THE PHASE'S OPENING LINE (`ipm.phase.begin`), at the
        // site the direct print stood: after the conditional-skip test, so a
        // SKIPPED phase writes neither bracket line and neither event.
        if (TraceSink *const sink = this->trace_; sink != nullptr) {
            sink->on_ipm_phase_begin(
                IpmPhaseTraceEvent{current_phase_idx, step.label_,
                                   opts_.phases[static_cast<std::size_t>(current_phase_idx)]});
        }

        // Phase-boundary reset: each globalization component's μ-event/
        // phase-change hook (see e.g. recovery_chain.h's ownership-rule
        // note). reset() was never actually invoked anywhere before this. On
        // the all-default path every live implementation (ClassicMeritAcceptance,
        // BacktrackingLineSearch, ClassicAdaptiveGovernor, NoopRecovery) still
        // has an empty reset() body, so adding these calls remains
        // behavior-neutral there. Several opt-in implementations now carry
        // real per-solve state this reset genuinely clears, though:
        // WatchdogRecovery's counters/arm-state/snapshot, ModernMeritAcceptance's
        // penalty state, SwitchingAcceptance's bounds_initialized_ flag plus
        // FilterAcceptance/FunnelAcceptance's working filter/width (via the
        // virtual reset_bounds() it dispatches to), and MonitoredBarrierGovernor's
        // monotone-mode tracking — each cleared at every new phase (OPT, then a
        // conditional SOE, etc.) rather than carried over from the previous
        // phase.
        // reset_phase(): reset(), plus re-deriving what a strategy fixes for the phase of the
        // solve (θ_min/θ_max under the experimental `ipm.line_search_alpha_min`).
        this->acceptance_->reset_phase();
        this->mechanism_->reset();
        this->governor_->reset();
        this->recovery_->reset();
        // The bound-multiplier DIRECTION, cleared for the same reason the commit
        // clears it: it is meaningful only between the Newton solve that
        // produced it and the commit that consumes it, and the
        // fraction-to-boundary rule reads it. A phase's final iteration always
        // breaks ABOVE the commit, so the last direction of the phase just
        // ending is never consumed and never zeroed -- and the next phase's
        // first PROBE predictor scales before it has a direction of its own.
        // Without this, that predictor shortens the dual fraction against a
        // direction belonging to a step that was never taken, in a phase that is
        // over. The multipliers themselves carry across, as the iterate does.
        this->bound_duals_.dz_lower_.setZero();
        this->bound_duals_.dz_upper_.setZero();
        // Restoration reset is null-guarded (restoration_ exists only under a
        // restoration mode). alg_impl's teardown guarantees restoration is
        // inactive by the time this runs, so reset() here only clears the
        // per-phase entry snapshot and diagnostic counters. The solver-side
        // nested-lifecycle bookkeeping (stashed outer μ, first-iteration guard,
        // κ_resto ratchet baseline) is cleared here too — this is the
        // phase-boundary reset, distinct from the μ-event reset() mid-phase that
        // deliberately preserves the stash (see the members' reset-invariant
        // note in ipm_solver.h).
        if (this->restoration_) {
            this->restoration_->reset();
            this->stashed_mu_ = 0.0;
            this->resto_first_iter_ = false;
            this->resto_theta_orig_prev_ = 0.0;
            this->resto_tol_factor_ = 1.0;
            this->resto_recentered_ = false;
        }
        // Phase-scoped like the resets above, and placed after the conditional
        // skip so a skipped phase leaves the previous phase's reason standing
        // beside the verdict it belongs to. See last_stop_reason().
        this->last_stop_reason_ = IpmPhaseStop::kNone;
        this->stop_detail_.clear();
        // AND THE VERDICT WITH IT. This one line is the whole of
        // the fix for a defect: the
        // reason was already phase-scoped and the verdict was not, so a later
        // phase that left without assigning one reported the EARLIER phase's
        // answer beside this phase's reason. Reset together, they cannot
        // disagree. kIterationLimit is the "ran out of iterations with nothing better
        // to say" verdict -- what alg_impl's own local ExitCode starts at --
        // so a phase that somehow assigned nothing still reports something
        // true about itself rather than something true about its predecessor.
        this->result_.status = SolveStatus::kIterationLimit;
        const Index iters_before_phase = this->result_.iterations;
        hven::detail::Timer phase_timer;
        phase_timer.start();

        XSL = this->alg_impl(step.alg_mode_, step.bar_mode_, step.ls_mode_, this->solve_obj_scale_,
                             opts_.barrier_initial, XSL);

        phase_timer.stop();
        // THE PHASE'S OWN VERDICT, resolved against the reason THIS phase
        // recorded. Applied here rather than at the call's exit so that both
        // the conditional-skip test above and the short-circuit test below read
        // a resolved status, and so that the per-phase report carries the same
        // value the call would report if this were its last phase.
        this->result_.status =
            resolve_ipm_phase_status(this->result_.status, this->last_stop_reason_);
        if (this->result_.status == SolveStatus::kInfeasible && this->nlp_->inequality_relaxed()) {
            this->label_refusal_ += kRelaxedRowsNotice;
        }
        {
            IpmPhaseReport &report =
                this->result_.phases[static_cast<std::size_t>(current_phase_idx)];
            report.status = this->result_.status;
            report.iterations = this->result_.iterations - iters_before_phase;
            report.phase_seconds =
                double(phase_timer.count<std::chrono::microseconds>()) / 1000000.0;
            report.stop_reason = to_stop_reason(this->last_stop_reason_, this->result_.status);
            report.ran = true;
            report.kkt_factor_status = ipm_kkt_factor_status(this->phase_kkt_info_);
            report.proximal_regularization_primal = this->phase_prox_primal_;
            report.proximal_regularization_dual = this->phase_prox_dual_;
        }

        // THE PHASE'S EXIT STATISTICS (`ipm.phase.exit`), emitted
        // HERE -- after the report is filled, so the event can EMBED it rather
        // than mirror its six fields, and before the phase's `end` line, which
        // is where `print_exit_stats()` printed from inside `alg_impl`.
        //
        // THE STATUS IS THE RESOLVED ONE. The old verdict line keyed on
        // `alg_impl`'s raw exit code; resolution only ever rewrites kIterationLimit,
        // into kStalled or kInterrupted, and the console prints
        // `No Solution Found` for all three -- the branch the raw kIterationLimit
        // took. Same bytes, one key.
        if (TraceSink *const sink = this->trace_; sink != nullptr) {
            const IpmPhaseReport &report =
                this->result_.phases[static_cast<std::size_t>(current_phase_idx)];
            IpmPhaseExitTraceEvent exit_event{report,
                                              this->phase_exit_.row,
                                              current_phase_idx,
                                              this->phase_exit_.best_substituted,
                                              report.kkt_factor_status,
                                              this->phase_exit_.total_seconds,
                                              this->phase_exit_.evaluation_seconds,
                                              this->phase_exit_.kkt_seconds,
                                              this->phase_exit_.print_seconds};
            sink->on_ipm_phase_exit(exit_event);
        }

        // Solver-level observability: collect this phase's acceptance-
        // strategy diagnostics (funnel width / filter size+resets — see
        // AcceptanceStrategy::append_diagnostics()) right after alg_impl()
        // returns and BEFORE the next loop iteration's acceptance_->reset()
        // above clears any per-phase state (e.g. FilterAcceptance's reset
        // counters). A multi-phase call therefore ends with the LAST phase's
        // values, like every other SolveResult field alg_impl overwrites.
        // The default no-op body means this is write-only-neutral on the
        // classic/merit paths.
        this->acceptance_->append_diagnostics(
            this->result_.phases[static_cast<std::size_t>(current_phase_idx)]);

        // Same collection point, same last-phase-wins semantics, for the
        // barrier governor's own diagnostics (monotone-mode switch/iteration
        // counts — see BarrierGovernor::append_diagnostics()). The default
        // no-op body means this is write-only-neutral unless
        // barrier_governor_mode=monitored is selected.
        this->governor_->append_diagnostics(
            this->result_.phases[static_cast<std::size_t>(current_phase_idx)]);

        // Same collection point and last-phase-wins semantics for the
        // feasibility-restoration diagnostics (entry count / iterations-in-mode
        // — see RestorationStrategy::append_diagnostics()). Null-guarded: the
        // SolveResult::last_feas_rest_* fields stay nullopt when
        // restoration_mode_ == off (no strategy constructed).
        if (this->restoration_)
            this->restoration_->append_diagnostics(
                this->result_.phases[static_cast<std::size_t>(current_phase_idx)]);

        // THE PHASE'S CLOSING LINE (`ipm.phase.end`), where the
        // direct print stood. The exit event above it is what `print_exit_stats`
        // used to write from inside `alg_impl`; the two are adjacent because
        // nothing between `alg_impl`'s return and this line writes to the
        // console -- the three `append_diagnostics` calls are silent.
        if (TraceSink *const sink = this->trace_; sink != nullptr) {
            sink->on_ipm_phase_end(
                IpmPhaseTraceEvent{current_phase_idx, step.label_,
                                   opts_.phases[static_cast<std::size_t>(current_phase_idx)]});
        }

        // If a phase reached DIVERGING or anything at least as severe, skip
        // subsequent phases. For DIVERGING itself, result_.x may
        // contain garbage and feeding it into init_impl for the next phase
        // would be pointless. SINGULAR_KKT's primals are NOT garbage (the
        // forced-rejected step was discarded, alpha = 0.0), but the
        // most-severe verdict reached so far must not be silently
        // overwritten by a later phase's own converge_flag_ (severity order
        // via severity()) -- DIVERGING and anything more
        // severe ends the sequence.
        if (severity(result_.status) >= severity(SolveStatus::kDiverging)) {
            {
                this->emit_message([&] {
                    MessageTraceEvent msg;
                    msg.kind = MessageKind::kPhaseDiverged;
                    msg.phase = this->trace_phase_;
                    msg.severity = default_message_severity(msg.kind);
                    return msg;
                });
            }
            break;
        }

        // SO DOES, BEFORE AN OPTIMALITY PHASE, AN OBJECTIVE THAT COULD NOT BE EVALUATED at the
        // phase's point (its status, a stall or the iteration cap, says why the phase left): the
        // next phase would start by evaluating it there again. A feasibility phase does not need
        // it.
        const bool feasibility_next =
            !is_last && opts_.phases[static_cast<std::size_t>(phase_idx)] == IpmPhase::kSolve;
        if (!feasibility_next && !detail::is_finite(this->result_.f)) [[unlikely]] {
            break;
        }

        // AND A STOP ENDS THE SEQUENCE. Read AFTER the phase's own
        // verdict has been resolved and reported, so that phase reports what it
        // actually reached -- a phase that CONVERGED on the row the caller
        // stopped at reports kOptimal, and only the phases that never ran
        // report `ran == false`. That is the rule "converged beats
        // stop", stated once here and once in the pre-factorization exit
        // alg_impl takes on a continuing row.
        // A WORK OR TIME LIMIT ENDS THE SEQUENCE TOO: both bound the whole solve.
        if (this->limit_stop_) {
            break;
        }
        // A TOKEN REQUESTED ON A PHASE'S CONVERGING ROW: the
        // phase's converged verdict stands ("converged beats stop"), but the
        // remaining phases are skipped, as a callback stop on that row skips them --
        // without the next phase's init_impl factorization the iteration-top poll
        // would otherwise need before it could see the request.
        if (!is_last && !this->interrupt_requested_ &&
            (result_.status == SolveStatus::kOptimal ||
             result_.status == SolveStatus::kAcceptable) &&
            this->stop_token_.stop_requested()) {
            this->interrupt_requested_ = true;
            this->stop_requested_latched_ = true;
        }
        if (this->interrupt_requested_) {
            {
                this->emit_message([&] {
                    MessageTraceEvent msg;
                    msg.kind = MessageKind::kStopSkippingPhases;
                    msg.phase = this->trace_phase_;
                    msg.s = this->stop_requested_latched_ ? "token" : "callback";
                    msg.severity = default_message_severity(msg.kind);
                    return msg;
                });
            }
            break;
        }

        // Re-init for the next phase using stored primals. Still in the
        // solver's space -- the expansion happens once, at the return below.
        // (Any seed the loop-top check above just installed for THIS phase
        // is not undone here -- this re-init only runs when advancing to the
        // NEXT phase, i.e. after alg_impl has already consumed the seeded
        // XSL for the current one.)
        if (!is_last) {
            XSL = this->init_impl(result_.x, opts_.barrier_initial, false, feasibility_next);
        }
    }

    this->in_phase_loop_ = false;
    t.stop();
    double tottime = double(t.count<std::chrono::microseconds>()) / 1000.0;
    this->result_.timing.total_seconds = tottime / 1000.0;
    // THE ONE EVALUATION of the derived timing, stored: IpmTiming::other_seconds() and the
    // solve.end event both read this double, so they agree bit for bit on every platform.
    hven::IpmTimingWriter::store_other_seconds(this->result_.timing);

    // THE TIMING SUMMARY, THE TOTAL, THE "Finished:" LINE AND THE CLOSING RULE
    // are the console sink's now, rendered from `ipm.solve.end` at
    // this function's single return. Nothing between here and that emit writes
    // to the console, so the transcript is unchanged. `tottime` above is still
    // this engine's own measurement and still lands in `result_.timing.total`,
    // which is the field the end event carries.

    // THE OBJECTIVE-SCALE SEAM, and it sits here for the same reason the
    // reinsertion seam below does: this is where the solve's outputs stop
    // being the solver's and become the caller's.
    this->unscale_reported_outputs();

    // THE reinsertion seam. Everything above ran in the solver's space; from
    // here on the solution is in the caller's, with each eliminated variable
    // back in its own coordinate at its declared value. Nothing else in this
    // solver expands anything, and nothing needs to: result_.x is the one
    // primal vector that leaves.
    //
    // What is NOT expanded, deliberately: an eliminated variable's bound
    // multiplier is not reported. Its value is the stationarity residual in the
    // eliminated coordinate -- the gradient entry that the reduced problem
    // simply has no row for. result_.z (the multipliers the
    // barrier work introduces) is dense over the SOLVER's reduced space for
    // exactly this reason: it has no row to report for an eliminated
    // variable, so it is not expanded here alongside result_.x -- see
    // that field's own doc.
    if (this->nlp_->is_reduced()) {
        Eigen::VectorXd primals_full(this->full_primal_vars_);
        this->nlp_->scatter_full_x(result_.x, primals_full);
        result_.x = primals_full;
    }

    // The completed-solve marker, and the warm-start capture it arms: last,
    // after both seams above, so the captured blocks are the caller's-space,
    // caller's-scale ones this call reports -- and reached only on the path
    // that returns, so a call that threw leaves the previous capture standing
    // and never claims a completion of its own.
    this->capture_completed_warm_start();

    // =====================================================================
    // THE DECLARED-SPACE SEAM. Everything above wrote the
    // ENGINE's shapes into the result; from here the result is the CALLER's,
    // and every base field means what solver/solve_result.h says it means.
    //
    // Placed AFTER capture_completed_warm_start deliberately: the capture reads
    // result_.z at the SOLVER's reduced width and does its own scatter, so
    // converting z before it would hand it a vector of the wrong length.
    // =====================================================================
    this->finish_declared_result(analyses_before);

    // THE SOLVE'S CLOSING LINE, at this function's SINGLE RETURN and written as
    // an explicit statement, not from a scope guard (a
    // destructor is noexcept, so under an armed stream mask it would terminate).
    //
    // Every throw above skips it -- the honest record of a solve that stopped.

    // The common clock closes here, around everything the entry took on: the
    // transcription, every phase, the final reporting and the export snapshot.

    // MOVED OUT. The solver keeps no result between calls -- the member is a
    // workspace for the call in flight, and the next call default-constructs it
    // again at entry.
    return std::move(this->result_);
}

// THE ONE ENTRY POINT. The five phase-named entries it replaces --
// optimize(), solve(), solve_optimize(), optimize_solve() and
// solve_optimize_solve() -- were five instances of one rule, and the rule is
// IpmOptions::phases now. Their sequences, for the record and for the migration
// table:
//
//   optimize()             {kOptimize}                    (the default)
//   solve()                {kSolve}
//   solve_optimize()       {kSolve, kOptimize}
//   optimize_solve()       {kOptimize, kSolve}
//   solve_optimize_solve() {kSolve, kOptimize, kSolve}
//
// The conditional trailing solve those last two carried is not a property of
// the entry any more: phase_steps() derives it from the sequence, so any
// sequence a caller writes gets the same rule.
hven::IpmResult hven::detail::IpmSolverImpl::solve(NonLinearProgram &model,
                                                   const Eigen::VectorXd &x0, SolveBudget budget) {
    // ARGUMENT VALIDATION AT THE PUBLIC BOUNDARY. It used to
    // sit inside run_phase_sequence, after the transcription, and read this
    // solver's cached full_primal_vars_; here it reads the PROGRAM's own
    // declared count, which is the same number and is the one an argument
    // check should be stated against -- it is a fact about the call, not about
    // what this solver last transcribed.
    if (x0.size() != static_cast<Eigen::Index>(model.primal_vars_)) {
        throw std::invalid_argument(fmt::format("hven interior-point solver: initial guess has {} "
                                                "elements, expected {} primal variables",
                                                x0.size(), model.primal_vars_));
    }
    // THE ABSENT-BOUND THRESHOLD: a program reads its bounds once, under
    // its own threshold, so one laid under another threshold than this solve's is
    // refused by name. A Problem re-lays its own program first (ProblemAccess).
    if (model.infinite_bound_ != this->opts_.common.infinite_bound) {
        throw std::invalid_argument(fmt::format(
            "hven interior-point solver: the program was laid under infinite_bound = {}, and "
            "this solve's common.infinite_bound is {}; lay the program under the solve's "
            "threshold or solve it under its own",
            model.infinite_bound_, this->opts_.common.infinite_bound));
    }

    // THE COMMON WALL CLOCK, started HERE -- at the public
    // entry, immediately after the argument check above -- and stopped at the
    // return, so it covers the transcription, every phase, the final reporting
    // and the export snapshot. It once started inside run_phase_sequence,
    // after that function's own result setup and BEFORE any validation;
    // this boundary is wanted on every public overload of
    // both engines and this is the interior-point engine's only one.
    //
    // NOT IpmResult::total_time, which is this engine's older measurement and
    // stops before the reporting; both survive, under their own names.
    hven::detail::Timer wall;
    wall.start();
    // THE SAME BOUNDARY, for IterationEvent::elapsed_seconds --
    // and a SECOND clock read rather than
    // the same instant: `wall` above owns its own start and hands out no
    // time_point, so the two differ by the cost of one steady_clock read. Both
    // are informational and neither is ever asserted (CLAUDE.md section 7), so
    // the difference is stated rather than engineered away.
    this->entry_time_ = std::chrono::steady_clock::now();
    this->event_count_ = 0;
    // The factor's lifetime factorization count BEFORE this call, so the ledger
    // record can report this call's own; read whether or not a ledger is
    // attached, because it is one integer load and a conditional read would
    // make the record depend on when the ledger was attached.
    const Index factorizations_at_entry = this->lifetime_factorize_count();
    this->factorizations_at_entry_ = factorizations_at_entry;
    this->dense_factorizations_at_entry_ = this->lifetime_dense_factorize_count();
    IpmResult result = this->run_phase_sequence(model, x0, this->phase_steps(), budget, nullptr);
    wall.stop();
    result.wall_seconds = double(wall.count<std::chrono::microseconds>()) / 1000000.0;
    result.work.factorizations = this->lifetime_factorize_count() - factorizations_at_entry;
    result.counters.factorizations = result.work.factorizations;
    result.counters.dense_factorizations =
        this->lifetime_dense_factorize_count() - this->dense_factorizations_at_entry_;
    this->record_solve(result, factorizations_at_entry);
    return result;
}

// THE PAYLOAD OVERLOAD. The same body as the cold entry above,
// with the payload handed down as a pointer rather than read off a member --
// which is the whole of what replaced stage_warm_start(). The HAND-OVER checks
// (finiteness, the extension's own readability and internal widths) run here,
// in the caller's frame, because they are the refusals a caller can act on
// without knowing which problem the value will meet; the AGAINST-THE-PROBLEM
// checks (block lengths, then the declaration stamp) run inside
// run_phase_sequence, where a program is bound.
hven::IpmResult hven::detail::IpmSolverImpl::solve(NonLinearProgram &model,
                                                   const Eigen::VectorXd &x0, const WarmStart &warm,
                                                   SolveBudget budget) {
    if (x0.size() != static_cast<Eigen::Index>(model.primal_vars_)) {
        throw std::invalid_argument(fmt::format("hven interior-point solver: initial guess has {} "
                                                "elements, expected {} primal variables",
                                                x0.size(), model.primal_vars_));
    }
    // THE ABSENT-BOUND THRESHOLD: a program reads its bounds once, under
    // its own threshold, so one laid under another threshold than this solve's is
    // refused by name. A Problem re-lays its own program first (ProblemAccess).
    if (model.infinite_bound_ != this->opts_.common.infinite_bound) {
        throw std::invalid_argument(fmt::format(
            "hven interior-point solver: the program was laid under infinite_bound = {}, and "
            "this solve's common.infinite_bound is {}; lay the program under the solve's "
            "threshold or solve it under its own",
            model.infinite_bound_, this->opts_.common.infinite_bound));
    }

    // THE HAND-OVER, in the order stage_warm_start ran it and with the same
    // messages, less the entry name (which is now "solve").
    //
    // THE CORE'S OWN CONSISTENCY comes first and is NEW here: the
    // multipliers-only seed is the form whose `primal_` is EMPTY, and the one
    // shape that is never a form of anything is an empty `primal_` beside a
    // non-empty `bound_lmults_` -- bound prices at a point the payload does not
    // name. Refused where the caller is still standing, before any of it
    // reaches a solve.
    if (detail::WarmStartAccess::primal(warm).size() !=
        detail::WarmStartAccess::bound(warm).size()) {
        throw std::invalid_argument(fmt::format(
            "IpmSolver::solve: warm-start block primal_ holds {0} entries but "
            "bound_lmults_ holds {1}; both are stated over the DECLARED variables and must be "
            "EITHER BOTH EMPTY (the multipliers-only seed, whose start is this call's own x0) OR "
            "ONE LENGTH -- one bound price per variable",
            detail::WarmStartAccess::primal(warm).size(),
            detail::WarmStartAccess::bound(warm).size()));
    }
    this->validate_warm_start_finiteness(warm, "solve");
    this->validate_staged_polish(warm, "solve");

    hven::detail::Timer wall;
    wall.start();
    // The same stamp as the cold entry above, for the same reason.
    this->entry_time_ = std::chrono::steady_clock::now();
    this->event_count_ = 0;
    // See the cold overload above.
    const Index factorizations_at_entry = this->lifetime_factorize_count();
    this->factorizations_at_entry_ = factorizations_at_entry;
    this->dense_factorizations_at_entry_ = this->lifetime_dense_factorize_count();
    IpmResult result = this->run_phase_sequence(model, x0, this->phase_steps(), budget, &warm);
    wall.stop();
    result.wall_seconds = double(wall.count<std::chrono::microseconds>()) / 1000000.0;
    result.work.factorizations = this->lifetime_factorize_count() - factorizations_at_entry;
    result.counters.factorizations = result.work.factorizations;
    result.counters.dense_factorizations =
        this->lifetime_dense_factorize_count() - this->dense_factorizations_at_entry_;
    this->record_solve(result, factorizations_at_entry);
    return result;
}

// THE DECLARED-SPACE SEAM, a function so that the
// result of a solve an exception interrupted is finished by the same code as a
// returned one. Called with the engine bound, after the objective-scale and
// reinsertion seams.
void hven::detail::IpmSolverImpl::finish_declared_result(Index analyses_before) {
    const Index n = this->full_primal_vars_;
    const Index user_eq = this->nlp_->user_equal_cons_;
    const Index fixing_rows = hven::detail::engine_rows(this->result_).lambda_e.size() - user_eq;

    // (0) THE PROVENANCE GATE, FIRST because every step
    //     below reads the two constraint blocks it decides about.
    //
    //     CLAUSE (c): the evaluation that produced the captured right-hand
    //     side ran while feasibility restoration was active, or the exit
    //     itself was taken with restoration still active. Under
    //     l1_nested the constraint rows of that right-hand side are the
    //     CONDENSED residuals r-tilde of the restoration subproblem, not
    //     the declared residuals -- `infeas2_stationary`'s declared
    //     equality is x0^2 + x1^2 + 1, which is >= 1 everywhere, while the
    //     copied row is a tiny condensed number. So the blocks are
    //     EMPTIED, not copied: solver/solve_result.h states an empty
    //     block as "unmeasured" and a zero-length vector cannot be read as
    //     a feasible point the way a copied one can.
    const ExitEvalProvenance &prov = this->exit_eval_prov_;
    // THE RESTORATION-ENTRY STASH IS A POINT OUTSIDE RESTORATION:
    // its evaluation was taken in optimality mode and its right-hand side is the
    // declared one, so the exit-flag half of the gate does not apply to it.
    const bool restoration_contaminated =
        prov.restoration_active ||
        (this->solve_exit_restoration_active_ && !this->solve_exit_stash_point_);
    if (restoration_contaminated) {
        hven::detail::engine_rows(this->result_).ce = Eigen::VectorXd();
        hven::detail::engine_rows(this->result_).ci = Eigen::VectorXd();
    }

    // (1) The internal fixing rows come OFF the declared equality block.
    //     They are the treatment's rows, not the declaration's, and they
    //     occupy the block's tail -- so this is a truncation at one end and
    //     nothing is renumbered. Reported separately rather than dropped:
    //     under MakeConstraint they are how a caller sees what holding a
    //     variable fixed cost.
    Eigen::VectorXd fixed_lambda;
    if (fixing_rows > 0) {
        fixed_lambda = hven::detail::engine_rows(this->result_).lambda_e.tail(fixing_rows);
        this->result_.internal_fixed_lambda_e = fixed_lambda;
        // Guarded on the block still being there: (0) above may have
        // emptied it, and a tail() of a shorter vector is an out-of-range
        // read Eigen only catches in a Debug build (CLAUDE.md section 4).
        // An emptied block reports no fixing residual either -- the
        // restoration-space number is not one.
        if (hven::detail::engine_rows(this->result_).ce.size() ==
            hven::detail::engine_rows(this->result_).lambda_e.size()) {
            this->result_.internal_fixed_ce =
                hven::detail::engine_rows(this->result_).ce.tail(fixing_rows);
            hven::detail::engine_rows(this->result_).ce =
                Eigen::VectorXd(hven::detail::engine_rows(this->result_).ce.head(user_eq));
        }
        hven::detail::engine_rows(this->result_).lambda_e =
            Eigen::VectorXd(hven::detail::engine_rows(this->result_).lambda_e.head(user_eq));
    }

    // (2) z, scattered to DECLARED width. The reduced block has no entry
    //     for an eliminated coordinate; the declared one has a 0 there,
    //     which is the correct price of a bound the reduced problem does
    //     not carry. Under MakeConstraint the fixed variable is NOT
    //     eliminated and has no barrier bound either -- its price is the
    //     fixing row's multiplier, with the sign the stationarity
    //     convention grad f + J'lambda - z = 0 forces: z = -lambda_fix.
    Eigen::VectorXd z_declared = Eigen::VectorXd::Zero(n);
    if (this->result_.z.size() > 0) {
        if (this->nlp_->is_reduced()) {
            const auto &r2f = this->nlp_->reduced_to_full();
            const Index reduced = this->nlp_->reduced_primal_vars();
            if (this->result_.z.size() == reduced && r2f.size() == reduced) {
                for (Index k = 0; k < reduced; ++k) {
                    z_declared[r2f[k]] = this->result_.z[k];
                }
            }
        } else if (this->result_.z.size() == n) {
            z_declared = this->result_.z;
        }
    }
    const auto &fixed_idx = this->nlp_->fixed_variable_indices();
    if (fixing_rows > 0 && fixed_idx.size() == fixing_rows) {
        for (Index k = 0; k < fixing_rows; ++k) {
            z_declared[fixed_idx[k]] = -fixed_lambda[k];
        }
    }
    this->result_.z = std::move(z_declared);

    //     AND THE EXPORT SNAPSHOT TAKES THE SAME PRICE.
    //     capture_completed_warm_start ran ABOVE this seam -- it has to,
    //     because it reads result_.z at the SOLVER's reduced width and
    //     does its own scatter -- so its bound block carries the reduced
    //     block's 0 on a MakeConstraint coordinate, where the result now
    //     carries -lambda_fix. Two answers to one question, from one
    //     solve. Patched here, at the one place the declared price is
    //     known, rather than by moving the capture: the capture's
    //     placement is load-bearing for the width it reads.
    if (fixing_rows > 0 && fixed_idx.size() == fixing_rows && this->solve_completed_ &&
        detail::WarmStartAccess::bound(this->completed_warm_).size() == n) {
        for (Index k = 0; k < fixing_rows; ++k) {
            detail::WarmStartAccess::bound(this->completed_warm_)[fixed_idx[k]] = -fixed_lambda[k];
        }
    }

    // (3) THE FOUR SHARED DIAGNOSTICS, from the Lagrangian gradient the
    //     last phase captured at the returned iterate -- no evaluation, so
    //     the evaluation bill of every existing path is untouched.
    //
    //     UNMEASURED, and therefore NaN, in exactly two cases: no phase
    //     produced a right-hand side at all, and an exit taken with
    //     feasibility restoration still active -- where the gradient, and
    //     under l1_nested the constraint rows too, describe the restoration
    //     subproblem rather than the declared one. Absent is never
    //     zero-filled.
    //     UNMEASURED, and therefore NaN, is decided by the PROVENANCE of
    //     the captured right-hand side and not by its size (an earlier guard read the size and
    //     the exit's restoration flag, which between them miss every case below):
    //
    //       * no phase produced a right-hand side at all -> all four NaN;
    //       * clause (c), restoration -> all four NaN, and the two blocks
    //         emptied at (0) above;
    //       * clause (b), a right-hand side from before a restoration's
    //         entry on a call the loop then exhausted -> all four NaN (a
    //         restoration that RETURNED there has its point measured after
    //         the loop, and is not this case);
    //       * clause (a), a right-hand side from a feasibility phase (SOE)
    //         or from an evaluation the restoration seam was
    //         substituting into -> STATIONARITY ALONE is NaN. The other
    //         three read ce, ci, x, the box, lambda_i and z, every one of
    //         which such a phase does evaluate, so they are measured and
    //         are kept.
    //
    //     Absent is never zero-filled: a committed baseline once printed
    //     a declared stationarity of exactly 0 for `infeas2_spike`, a
    //     problem with objective f = x[1], gradient (0, 1) and no
    //     multipliers, whose honest declared stationarity is 1 and whose
    //     honest REPORT -- no objective gradient having been evaluated at
    //     the returned point -- is NaN.
    const bool measured = this->exit_grad_lag_.size() == this->primal_vars_ && prov.has_eval &&
                          prov.at_returned_point && !restoration_contaminated;
    if (measured) {
        // THE ONE CONVERSION, CALLED: into
        // declared width, dividing out the objective scale the solver ran
        // at (exit_grad_lag_ is obj_scale * (grad f + J'lambda) in the
        // reduced space, and the caller's problem is the unscaled one),
        // excluding the eliminated coordinates, folding the fixing rows out
        // of the gradient, and applying clause (a)'s stationarity gate.
        // Every one of those statements used to live here AND in
        // fire_iteration_event; they live in
        // declared_diagnostics_from_reduced_grad_lag now and both call it,
        // so the event a caller is handed mid-solve and the result it gets
        // at the end cannot drift apart. The numbers are unchanged.
        const detail::DeclaredDiagnostics d = this->declared_diagnostics_from_reduced_grad_lag(
            this->result_.x, hven::detail::engine_rows(this->result_).lambda_i, this->result_.z,
            this->exit_grad_lag_, fixed_lambda, hven::detail::engine_rows(this->result_).ce,
            hven::detail::engine_rows(this->result_).ci, this->solve_obj_scale_,
            prov.objective_bearing);
        this->result_.stationarity = d.stationarity;
        hven::detail::engine_rows(this->result_).feasibility_e = d.feasibility_e;
        hven::detail::engine_rows(this->result_).feasibility_i = d.feasibility_i;
        this->result_.feasibility =
            hven::detail::combine_feasibility(d.feasibility_e, d.feasibility_i);
        this->result_.complementarity = d.complementarity;
    }

    // (4) The snapshots. Each answers, on the value being returned, a
    //     question that used to be asked of a solver that had gone on
    //     living.
    if (this->solve_completed_) {
        this->result_.warm_start = this->completed_warm_;
    }
    sum_phase_restoration(this->result_);
    this->result_.kkt_analyses_total = this->kkt_analysis_count_;
    this->result_.counters.symbolic_analyses = this->kkt_analysis_count_ - analyses_before;
    this->result_.kkt_factor_counters = this->kkt_sol_.counters();
    this->result_.evaluation_errors = EvaluationErrors{
        static_cast<Index>(this->eval_error_log_.count_), this->eval_error_log_.last_message_};
}

// THE TOP-OF-LOOP SCREEN: the objective value, its gradient, the KKT
// matrix values (constraint Jacobian and Lagrangian Hessian) and the
// right-hand side (constraint values, J'lambda) one evaluation wrote. About one
// instruction per value; the first non-finite block is named.
const char *hven::detail::IpmSolverImpl::nonfinite_quantity(double f, const Eigen::VectorXd &grad,
                                                            const Eigen::VectorXd &rhs) const {
    const auto &kkt = this->kkt_sol_.matrix();
    const bool f_ok = detail::is_finite(f);
    const bool grad_ok = detail::all_finite(grad);
    const bool kkt_ok =
        detail::all_finite(kkt.valuePtr(), static_cast<std::size_t>(kkt.nonZeros()));
    const bool rhs_ok = detail::all_finite(rhs);
    if (f_ok && grad_ok && kkt_ok && rhs_ok) [[likely]]
        return nullptr;
    if (!f_ok)
        return "objective value";
    if (!grad_ok)
        return "objective gradient";
    if (!kkt_ok)
        return "constraint Jacobian or Lagrangian Hessian entry";
    return "constraint value";
}

bool hven::detail::IpmSolverImpl::solver_diagonals_finite() const {
    if (this->restoration_ && this->restoration_->is_active() && this->restoration_->is_nested())
        return detail::all_finite(this->resto_pdiag_scratch_) &&
               detail::all_finite(this->resto_epiv_scratch_) &&
               detail::all_finite(this->resto_ipiv_scratch_);
    return !this->bounds_ || detail::all_finite(this->bound_sigma_scratch_);
}

// Called from alg_impl's recorder while an exception unwinds the phase: the
// committed iterate and its multipliers in the engine's shapes, exactly where
// alg_impl's own tail writes them, with the evaluation-derived blocks left
// unmeasured -- the exception may have arrived mid-evaluation, so no evaluation
// at this point is trusted. noexcept by construction: a failure here leaves the
// handle's fallback (the start point, no iterations) in place.
void hven::detail::IpmSolverImpl::record_interrupted_point(const Eigen::VectorXd &xsl,
                                                           Index rows) noexcept {
    try {
        const int pv = this->primal_vars_;
        const int sv = this->slack_vars_;
        const int ec = this->equal_cons_;
        const int ic = this->inequal_cons_;
        if (xsl.size() != this->kkt_dim_)
            return;
        this->result_.x = xsl.head(pv);
        auto &rows_out = hven::detail::engine_rows(this->result_);
        rows_out.lambda_e = ec > 0 ? Eigen::VectorXd(xsl.segment(pv + sv, ec)) : Eigen::VectorXd();
        rows_out.lambda_i = ic > 0 ? Eigen::VectorXd(xsl.tail(ic)) : Eigen::VectorXd();
        rows_out.ce.resize(0);
        rows_out.ci.resize(0);
        this->result_.z.resize(0);
        if (this->bounds_) {
            this->result_.z = Eigen::VectorXd::Zero(pv);
            const int nl = static_cast<int>(this->bounds_->lower_idx_.size());
            const int nu = static_cast<int>(this->bounds_->upper_idx_.size());
            for (int k = 0; k < nl; k++)
                this->result_.z[this->bounds_->lower_idx_[k]] += this->bound_duals_.z_lower_[k];
            for (int k = 0; k < nu; k++)
                this->result_.z[this->bounds_->upper_idx_[k]] -= this->bound_duals_.z_upper_[k];
        }
        this->result_.f = std::numeric_limits<double>::quiet_NaN();
        this->result_.iterations += rows;
        // The interrupted phase's own report, so what it did is not lost with it: the restoration
        // counters of the result are the sum over the phases' reports.
        if (this->trace_phase_ >= 0 &&
            static_cast<std::size_t>(this->trace_phase_) < this->result_.phases.size()) {
            IpmPhaseReport &report =
                this->result_.phases[static_cast<std::size_t>(this->trace_phase_)];
            report.status = SolveStatus::kInterrupted;
            report.stop_reason = StopReason::kException;
            report.iterations = rows;
            report.ran = true;
            this->acceptance_->append_diagnostics(report);
            this->governor_->append_diagnostics(report);
            if (this->restoration_)
                this->restoration_->append_diagnostics(report);
        }
        this->exit_grad_lag_.resize(0);
        this->exit_eval_prov_ = ExitEvalProvenance{};
        this->interrupted_point_recorded_ = true;
    } catch (...) {
        this->interrupted_point_recorded_ = false;
    }
}

// Called from run_phase_sequence's finisher while an exception unwinds the
// call, with the program still bound. noexcept by construction, as above.
void hven::detail::IpmSolverImpl::finish_interrupted_result() noexcept {
    try {
        const bool have_point =
            this->interrupted_point_recorded_ ||
            this->result_.x.size() == static_cast<Eigen::Index>(this->primal_vars_);
        if (!have_point)
            return;
        if (!this->interrupted_point_recorded_) {
            // An earlier phase's tail wrote the point; its evaluation-derived
            // blocks are trusted no more than the interrupted phase's.
            this->exit_grad_lag_.resize(0);
            this->exit_eval_prov_ = ExitEvalProvenance{};
            hven::detail::engine_rows(this->result_).ce.resize(0);
            hven::detail::engine_rows(this->result_).ci.resize(0);
        }
        this->unscale_reported_outputs();
        if (this->nlp_ != nullptr && this->nlp_->is_reduced()) {
            Eigen::VectorXd primals_full(this->full_primal_vars_);
            this->nlp_->scatter_full_x(this->result_.x, primals_full);
            this->result_.x = primals_full;
        }
        this->finish_declared_result(this->analyses_at_entry_);
        this->result_.status = SolveStatus::kInterrupted;
        this->result_.returned_best_iterate = false;
        this->result_.returned_pre_restoration_point = false;
        this->last_stop_reason_ = IpmPhaseStop::kException;
        this->interrupted_result_ready_ = true;
    } catch (...) {
        this->interrupted_result_ready_ = false;
    }
}
void hven::detail::IpmSolverImpl::emit_solve_end(const IpmResult &r) {
    TraceSink *const sink = this->trace_;
    if (sink == nullptr) {
        return;
    }
    SolveEndTraceEvent e;
    e.engine = TraceEngine::kIpm;
    e.status = r.status;
    e.stop_reason = r.stop_reason;
    e.message = std::string_view(r.message);
    e.iterations = r.iterations;
    e.returned_best_iterate = r.returned_best_iterate;
    e.infeasibility_certified = r.infeasibility_certified;
    e.f = r.f;
    e.diagnostics = DeclaredDiagnosticsTrace{r.stationarity, r.feasibility, r.complementarity};
    e.work = r.work;
    e.wall_seconds = r.wall_seconds;
    IpmSolveEndInfo i;
    i.convergence = r.convergence;
    i.counters = &r.counters;
    i.total_seconds = r.timing.total_seconds;
    i.preprocessing_seconds = r.timing.preprocessing_seconds;
    i.evaluation_seconds = r.timing.evaluation_seconds;
    i.kkt_seconds = r.timing.kkt_seconds;
    i.print_seconds = r.timing.print_seconds;
    i.solver_initialization_seconds = r.timing.solver_initialization_seconds;
    i.other_seconds = r.timing.other_seconds();
    for (const IpmPhaseReport &phase : r.phases) {
        i.phases_ran += phase.ran ? 1 : 0;
    }
    i.kkt_analyses_total = r.kkt_analyses_total;
    if (r.kkt_analyses_total > 0) {
        i.factor_memory = r.factor_memory;
        i.factor_flops = r.factor_flops;
    }
    e.ipm = i;
    sink->on_solve_end(e);
    this->trace_solve_open_ = false;
}

void hven::detail::IpmSolverImpl::abort_trace_solve() noexcept {
    if (this->trace_solve_open_) {
        this->trace_solve_open_ = false;
        if (this->trace_ != nullptr) {
            this->trace_->on_solve_abort();
        }
    }
}

hven::IpmResult hven::detail::IpmSolverImpl::take_interrupted_result() {
    IpmResult out;
    if (this->interrupted_result_ready_) {
        this->interrupted_result_ready_ = false;
        out = std::move(this->result_);
    }
    out.work.factorizations = this->lifetime_factorize_count() - this->factorizations_at_entry_;
    out.counters.factorizations = out.work.factorizations;
    sum_phase_restoration(out);
    out.counters.dense_factorizations =
        this->lifetime_dense_factorize_count() - this->dense_factorizations_at_entry_;
    return out;
}
