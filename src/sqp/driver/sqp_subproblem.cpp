// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// sqp_subproblem.cpp -- builds the QP subproblem: equality rows, quasi-Newton data, step limit. It
// also builds and solves the second-order correction, solves a QP on the active-set or the kernel
// engine, and handles a subproblem that was asked before.
// Not here: the choice of the engine (`dispatch_subproblem` in sqp_major.cpp), the other engines
// (sqp_qp_engines.cpp), the elastic form (sqp_elastic_ladder.cpp), the checks of the data
// (sqp_evaluation.cpp), the quasi-Newton matrix (sqp/quasi_newton/).

#include "sqp_subproblem.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <utility>

#include <Eigen/SparseCore>

#include <hven/core/errors.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/solver/result_message.h>
#include <hven/detail/solver/return_best.h>
#include <hven/detail/sqp/asked_subproblems.h>
#include <hven/detail/sqp/curvature_excess.h>
#include <hven/detail/sqp/equality_basis.h>
#include <hven/detail/sqp/inner_boundary.h>
#include <hven/detail/sqp/kernel_qp_adapter.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>
#include <hven/detail/sqp/qp_row_limit.h>
#include <hven/detail/sqp/sqp_engine_selection.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/detail/warmstart/sqp_warm_state.h>

#include "sqp_evaluation.h"
#include "sqp_qp_engines.h"
#include "sqp_record.h"
#include "sqp_solver_internal.h"

namespace hven::detail {

std::optional<SqpSolverImpl::MajorOutcome> SqpSolverImpl::refresh_subproblem(SolveState &st,
                                                                             MajorState &mj,
                                                                             AssemblyEvalSeam &seam,
                                                                             Index iter) {
    if (st.subproblem.subproblem_is_stale && st.subproblem.eqb.on &&
        st.subproblem.eqb.refuse_pending) {
        refuse_equality_basis(st.subproblem.eqb, st.record.out.equality_basis, seam.me());
        drop_row_coordinate_carries(st);
    }
    if (st.subproblem.subproblem_is_stale && st.subproblem.eqb.on) {
        const EqualityRefresh refresh = refresh_equality_basis(
            st.subproblem.eqb, st.record.out.equality_basis, st.iterate.ev, st.iterate.x,
            seam.lower(), seam.upper(), opts_.common.feasibility_tol, iter);
        if (refresh.split_changed) {
            drop_row_coordinate_carries(st);
        }
        if (refresh.hand_off) {
            // Two-iterate evidence is not a certificate: every row goes
            // back to the QPs from this major on, and the ladder and the restoration
            // certificate decide. The notice is emitted on named evidence only.
            if (refresh.affine_evidence && !is_restoration_sub_driver_) {
                emit_note(MessageKind::kInconsistentEqualities, iter);
            }
            hand_off_equality_basis(st.subproblem.eqb, st.record.out.equality_basis, seam.me());
            drop_row_coordinate_carries(st);
        }
    }
    if (st.subproblem.subproblem_is_stale) {
        build_major_subproblem(st, mj, seam, detail::InnerPlace::kProjection);
    }
    // x HAS PASSED THE TEST: a Hessian that is not finite, or that raised an EvaluationError, ends
    // the solve there, and neither another point nor other multipliers are looked for. It rejects
    // no trial, so it is not in evaluation_errors, here and at an end.
    if (mj.passed_before_asking &&
        !subproblem_admissible(
            st.subproblem.qp,
            st.subproblem.quasi_newton.bridge ? &*st.subproblem.quasi_newton.bridge : nullptr,
            detail::InnerPlace::kQuasiNewton, &inner_failures_, kernel_alone())) {
        push_history(st, mj, mj.row);
        return MajorOutcome::kFinishCurrent;
    }

    // AT AN END the Hessian that is not finite, or that raised an EvaluationError, ends the check
    // and not the solve: neither another point nor other multipliers are looked for.
    if (mj.is_end_check &&
        !subproblem_admissible(st.subproblem.qp, nullptr, detail::InnerPlace::kQuasiNewton,
                               &inner_failures_, false)) {
        return end_major_at_optimal_end(st, mj,
                                        stored_values_finite(st.subproblem.qp.H)
                                            ? detail::EndWord::kNotVerified
                                            : detail::EndWord::kNotEvaluated);
    }
    return std::nullopt;
}

// A lift or projection solve failed mid-solve (counted in lift_refusals where it
// failed): the QPs carry every row from here on.
void refuse_equality_basis(EqualityBasisState &eb, SqpEqualityBasisReport &rep, Index me) {
    eb.on = false;
    eb.refuse_pending = false;
    eb.basis.reset(me);
    eb.evidence.clear();
    rep.dropped_rows.clear();
}

// The QPs' equality rows changed (a new split, a refusal, a hand-off): every
// warm state held in the previous rows' coordinates is dropped.
void SqpSolverImpl::drop_row_coordinate_carries(SolveState &state) {
    state.subproblem.have_seed = false;
    if (ipqp_engine_ != nullptr) {
        ipqp_engine_->reset_warm_carry();
    }
    ipqp_staged_seed_.reset();
    ++state.record.out.equality_basis.split_changes;
}

using EqualitySplit = detail::RowSplit;

static EqualitySplit snapshot_split(const detail::EqualityBasis &b) {
    return {b.dropped(), b.coefficients()};
}

// Three consecutive majors with a recompute: the QPs carry every row thereafter.
static void maybe_switch_off_equality_basis(EqualityBasisState &eb, SqpEqualityBasisReport &rep,
                                            Index me) {
    if (eb.streak < 3) {
        return;
    }
    eb.on = false;
    eb.basis.reset(me);
    eb.evidence.clear();
    rep.switched_off = true;
    rep.dropped_rows.clear();
}

static bool same_split(const EqualitySplit &a, const detail::EqualityBasis &b) {
    const Eigen::SparseMatrix<double> &cb = b.coefficients();
    if (a.dropped != b.dropped() || a.C.rows() != cb.rows() || a.C.cols() != cb.cols() ||
        a.C.nonZeros() != cb.nonZeros()) {
        return false;
    }
    const auto nnz = static_cast<std::size_t>(cb.nonZeros());
    const auto cols = static_cast<std::size_t>(cb.cols()) + 1;
    return std::equal(a.C.outerIndexPtr(), a.C.outerIndexPtr() + cols, cb.outerIndexPtr()) &&
           std::equal(a.C.innerIndexPtr(), a.C.innerIndexPtr() + nnz, cb.innerIndexPtr()) &&
           std::equal(a.C.valuePtr(), a.C.valuePtr() + nnz, cb.valuePtr());
}

// Whether two iterates differ (bytewise) on a column of `cols`.
static bool differ_on(const Vec &a, const Vec &b, const std::vector<Index> &cols) {
    if (a.size() != b.size()) {
        return true;
    }
    for (Index c : cols) {
        if (std::memcmp(&a(c), &b(c), sizeof(double)) != 0) {
            return true;
        }
    }
    return false;
}

// The per-major check at a new iterate: re-verify a reducing split when Je's
// values moved, recompute when the check fails, then read the gaps and look for
// two-iterate evidence of an inconsistent redundant row: the kInconsistent band at
// two iterates that differ on a free column of the row's group, with the group's
// Jacobian values byte-identical at both. THE TRIGGER NEVER ENDS THE SOLVE:
// it hands every row back to the QPs, and the elastic ladder and the
// restoration certificate -- the solver's one infeasibility verdict -- decide. On a
// non-negligible row the report names the evidence; on a negligible row it does not.
EqualityRefresh refresh_equality_basis(EqualityBasisState &eb, SqpEqualityBasisReport &rep,
                                       const NlpEval &ev, const Vec &x, const Vec &lower,
                                       const Vec &upper, double feas_tol, Index major) {
    EqualityRefresh out;
    eb.suspect = false;
    if (!eb.on || !eb.basis.reduces() || !ev.all_finite || !jacobian_values_finite(ev)) {
        return out;
    }
    if (eb.last_recompute_major != major &&
        detail::EqualityBasis::hash_jacobian(ev.Je) != eb.basis.jacobian_hash() &&
        !eb.basis.verify(ev.Je)) {
        const EqualitySplit before = snapshot_split(eb.basis);
        recompute_equality_basis(eb, rep, ev.Je, lower, upper, major);
        maybe_switch_off_equality_basis(eb, rep, ev.Je.rows());
        out.split_changed = !same_split(before, eb.basis);
        if (!eb.basis.reduces()) {
            return out;
        }
    }
    eb.basis.read_gaps(ev.ce, ev.Je, x, feas_tol, eb.gap, eb.band, &eb.row_units);
    const std::vector<Index> &dropped = eb.basis.dropped();
    for (std::size_t j = 0; j < dropped.size(); ++j) {
        const double g = eb.gap(static_cast<Index>(j));
        rep.max_gap = std::max(rep.max_gap, std::abs(g));
        EqualityBasisState::Evidence &e = eb.evidence[j];
        if (eb.band[j] != detail::EqualityGapBand::kInconsistent) {
            e.valid = false;
            continue;
        }
        const std::uint64_t gh = eb.basis.group_hash(ev.Je, static_cast<Index>(j));
        eb.suspect = true;
        const bool same_group = e.valid && e.group == gh &&
                                e.bytes == eb.basis.group_bytes(ev.Je, static_cast<Index>(j));
        const std::vector<Index> free_cols =
            same_group ? eb.basis.group_free_columns(ev.Je, static_cast<Index>(j))
                       : std::vector<Index>();
        if (same_group && differ_on(e.x, x, free_cols)) {
            out.hand_off = true;
            if (detail::equality_row_is_negligible(ev.Je, ev.ce, dropped[j], x, e.x, free_cols)) {
                rep.negligible_row = dropped[j];
                return out;
            }
            out.affine_evidence = true;
            rep.inconsistent_row = dropped[j];
            rep.inconsistent_gap = g;
            rep.inconsistent_support.clear();
            const Eigen::SparseMatrix<double> &C = eb.basis.coefficients();
            for (Eigen::SparseMatrix<double>::InnerIterator it(C, static_cast<Index>(j)); it;
                 ++it) {
                rep.inconsistent_support.push_back(
                    eb.basis.retained()[static_cast<std::size_t>(it.row())]);
            }
            rep.evidence_major_first = e.major;
            rep.evidence_major_second = major;
            return out;
        }
        if (!same_group) {
            e = {true, gh, eb.basis.group_bytes(ev.Je, static_cast<Index>(j)), x, major};
        }
    }
    return out;
}

// A fresh split at `Je`; the first one of a solve is not a recompute.
void recompute_equality_basis(EqualityBasisState &eb, SqpEqualityBasisReport &rep,
                              const SpMatRM &Je, const Vec &lower, const Vec &upper, Index major) {
    detail::EqualityBasis next;
    next.set_row_units(eb.row_units);
    detail::inner_basis(detail::InnerPlace::kBasis, eb.failures, next, Je, lower, upper);
    record_computation(rep, next);
    if (next.refusal() == detail::EqualityBasisRefusal::kNonFinite) {
        ++rep.nonfinite_refusals;
    } else if (next.refusal() == detail::EqualityBasisRefusal::kLift) {
        ++rep.lift_refusals;
        ++rep.lift_refusal_sites.compute;
    }
    if (!rep.computed) {
        rep.computed = true;
        rep.undecidable = next.verdict() == detail::EqualityBasisVerdict::kUndecidable;
    } else {
        ++rep.recomputes;
        eb.streak = eb.last_recompute_major == major - 1 ? eb.streak + 1 : 1;
        eb.last_recompute_major = major;
    }
    eb.basis = std::move(next);
    eb.evidence.assign(eb.basis.dropped().size(), EqualityBasisState::Evidence{});
    rep.dropped_rows = eb.basis.dropped();
    rep.dropped_peak = std::max(rep.dropped_peak, static_cast<Index>(rep.dropped_rows.size()));
    rep.split_dropped_count = static_cast<Index>(rep.dropped_rows.size());
    rep.split_dropped_rows.assign(
        rep.dropped_rows.begin(),
        rep.dropped_rows.begin() +
            std::min(rep.split_dropped_count, SqpEqualityBasisReport::kSplitDroppedRowsCap));
}

// The certificate telemetry every computation feeds, the warm probe's included.
void record_computation(SqpEqualityBasisReport &rep, const detail::EqualityBasis &b) {
    rep.gram_factorizations += b.gram_factorizations();
    rep.gram_perturbed_pivots += b.gram_perturbed_pivots();
    rep.gram_perturbation_unobserved += b.gram_perturbation_unobserved();
    if (b.verdict() == detail::EqualityBasisVerdict::kUndecidable) {
        ++rep.undecidable_count;
        rep.last_refusal = b.refusal();
    }
}

// A zero step at a suspected inconsistency cannot reach a second, distinct
// iterate: every row returns to the QPs and the existing ladder decides.
void hand_off_equality_basis(EqualityBasisState &eb, SqpEqualityBasisReport &rep, Index me) {
    eb.on = false;
    eb.suspect = false;
    eb.basis.reset(me);
    eb.evidence.clear();
    rep.handed_off = true;
    rep.dropped_rows.clear();
}

// The subproblem of a major at the current iterate, reduced with the retained equality basis and
// built anew (`subproblem_is_stale` false, `qp_built` true). `place` names this build for the inner
// boundary.
void SqpSolverImpl::build_major_subproblem(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                           detail::InnerPlace place) {
    // THE CURVATURE SOURCE: every subproblem build below is the model's
    // eval_hess under kExact and build_qn_subproblem under kLbfgsDamped.
    if (opts_.hessian_mode == SqpHessianMode::kLbfgsDamped) {
        st.subproblem.qp = build_qn_subproblem(st, mj.kkt, seam);
    } else {
        st.subproblem.qp =
            build_exact_subproblem(st, seam, mj.is_end_check || mj.passed_before_asking);
        ++st.record.out.counters.diagnostics.eval_hess_calls;
    }
    limit_subproblem_step(st);
    if (!detail::inner_reduce(place, &inner_failures_, st.subproblem.eqb.basis, st.subproblem.qp)) {
        ++st.record.out.equality_basis.lift_refusals;
        ++st.record.out.equality_basis.lift_refusal_sites.qp_projection;
        refuse_equality_basis(st.subproblem.eqb, st.record.out.equality_basis, seam.me());
        drop_row_coordinate_carries(st);
    }
    st.subproblem.subproblem_is_stale = false;
    st.subproblem.qp_built = true;
}

QpProblem SqpSolverImpl::build_qn_subproblem(SolveState &st, const SqpKkt &kkt,
                                             AssemblyEvalSeam &seam) {
    if (!st.subproblem.quasi_newton.model) {
        const Index ns = phase_.qn_vars >= 0 ? std::min(phase_.qn_vars, st.n) : st.n;
        // sigma_0 in the space the solve runs in (design section 3): the gradient scale over
        // the first radius, never below 1. A +inf radius gives 1.
        const double g_inf = kkt.grad_lag.head(ns).lpNorm<Eigen::Infinity>();
        // Kept finite: the quotient overflows under a very large gradient and a radius below 1.
        const double sigma0 =
            std::isfinite(st.iterate.delta) && st.iterate.delta > 0.0 && std::isfinite(g_inf)
                ? std::clamp(g_inf / st.iterate.delta, 1.0, std::numeric_limits<double>::max())
                : 1.0;
        detail::LbfgsDampedOptions qo;
        qo.memory = static_cast<int>(opts_.lbfgs_memory);
        qo.zero_step_scale = kZeroStepScale;
        // The two curvature limits of an update are measured from the start value: as absolute
        // limits they refuse nearly every pair of a problem whose curvature is above them
        // everywhere. Both are kept finite; the constructors require it of sigma_max.
        qo.sigma_max = std::min(qo.sigma_max * sigma0, std::numeric_limits<double>::max());
        qo.conditioning_cap =
            std::min(qo.conditioning_cap * sigma0, std::numeric_limits<double>::max());
        // THE MODEL. The variables B acts on: every structural one, or under
        // lbfgs_nonlinear_only those the laid Hessian pattern touches (the rest carry zero
        // curvature, as in every Lagrangian Hessian). The carrier: a full-memory damped BFGS
        // with self-scaling when that dimension is at most max_lbfgs_full_memory_dimension, else
        // the L-BFGS window through the mixed lift.
        std::vector<Eigen::Index> vars;
        if (opts_.advanced.lbfgs_nonlinear_only) {
            const std::vector<char> nl = seam.nonlinear_variables();
            for (Index i = 0; i < ns; ++i) {
                if (nl[static_cast<std::size_t>(i)] != 0) {
                    vars.push_back(i);
                }
            }
            if (static_cast<Index>(vars.size()) == ns) {
                vars.clear(); // every variable is nonlinear: no restriction
            }
        }
        const Index d = vars.empty() ? ns : static_cast<Index>(vars.size());
        std::unique_ptr<detail::QnModel> inner;
        if (d <= opts_.advanced.max_lbfgs_full_memory_dimension) {
            qo.self_scaling = true;
            inner = std::make_unique<detail::DenseDampedBfgs>(static_cast<int>(d), sigma0, qo);
        } else {
            inner = std::make_unique<detail::LbfgsDamped>(static_cast<int>(d), sigma0, qo);
        }
        if (vars.empty()) {
            st.subproblem.quasi_newton.model = std::move(inner);
        } else {
            st.subproblem.quasi_newton.model = std::make_unique<detail::MaskedQnModel>(
                static_cast<int>(ns), std::move(vars), std::move(inner));
        }
        st.subproblem.quasi_newton.bridge.emplace(*st.subproblem.quasi_newton.model, ns);
    }
    return seam.build_subproblem_without_hessian(st.iterate.ev, st.iterate.x, 1.0,
                                                 st.subproblem.quasi_newton.bridge->n_struct(),
                                                 st.subproblem.quasi_newton.model->sigma());
}

QpProblem SqpSolverImpl::build_exact_subproblem(SolveState &st, AssemblyEvalSeam &seam,
                                                bool at_an_end) {
    try {
        return seam.build_subproblem(st.iterate.ev, st.iterate.x, st.iterate.lambda_e,
                                     st.iterate.lambda_i, 1.0);
    } catch (const EvaluationError &e) {
        // THE START POINT OF A CALLER'S SOLVE propagates it (core/errors.h); a
        // restoration sub-solve's start is the caller's own iterate, not a start. Nor does it leave
        // the solve AT AN END: x has passed the test, and the Hessian is for one more question.
        if (!at_an_end && !is_restoration_sub_driver_ && at_start_point(st)) {
            throw;
        }
        st.iterate.derivative_failure =
            std::string("EvaluationError in the Lagrangian Hessian: ") + e.what();
        return seam.build_subproblem_without_hessian(st.iterate.ev, st.iterate.x, 1.0, st.n,
                                                     std::numeric_limits<double>::quiet_NaN());
    }
}

// SqpOptions::caller_step_limit, folded into the subproblem's variable box (a step p, so the box
// is centred on 0): |p_j| <= r * (1 + |x_j|) in caller units, i.e. divided by the column factor
// d_j in the engine's, for the first `block` variables (all when negative). Where the limit and
// the declared box do not intersect, both of that variable's bounds are left as declared.
// `sides` records which bounds the limit set (bit 1 lower, bit 2 upper).
static void apply_caller_step_limit(QpProblem &qp, const Vec &x, const Vec *d, double r,
                                    Index block, std::vector<std::uint8_t> &sides) {
    const Index n = qp.n();
    const Index nb = block < 0 ? n : std::min(block, n);
    sides.assign(static_cast<std::size_t>(n), 0);
    for (Index j = 0; j < nb; ++j) {
        const double dj = d != nullptr ? (*d)(j) : 1.0;
        const double lim = r * (1.0 + std::abs(x(j) * dj)) / dj;
        const double lo = std::max(qp.lower(j), -lim);
        const double hi = std::min(qp.upper(j), lim);
        if (lo <= hi) {
            const auto sj = static_cast<std::size_t>(j);
            sides[sj] = static_cast<std::uint8_t>((-lim > qp.lower(j) ? 1 : 0) |
                                                  (lim < qp.upper(j) ? 2 : 0));
            qp.lower(j) = lo;
            qp.upper(j) = hi;
        }
    }
}

// The caller step limit on this driver's subproblem: the primary driver's whole x in its own
// column units; a restoration sub-driver's x-block in the parent's.
void SqpSolverImpl::limit_subproblem_step(SolveState &st) const {
    if (opts_.caller_step_limit <= 0.0) {
        st.subproblem.step_limit_sides.clear();
        return;
    }
    if (is_restoration_sub_driver_) {
        apply_caller_step_limit(
            st.subproblem.qp, st.iterate.x, phase_.step_limit_factors, opts_.caller_step_limit,
            std::max<Index>(phase_.step_limit_block, 0), st.subproblem.step_limit_sides);
    } else {
        apply_caller_step_limit(st.subproblem.qp, st.iterate.x, column_units_,
                                opts_.caller_step_limit, -1, st.subproblem.step_limit_sides);
    }
}

bool SqpSolverImpl::set_qp_overrides(SolveState &st, MajorState &mj, Index iter,
                                     QpSolveOverrides &overrides) {

    overrides.trust_region_radius = st.iterate.delta;
    // THE ROW-ACCURACY CAP (sqp_solver_impl.h): main, retry, the tier's walk and the fallback's
    // cold walk read it from here.
    set_row_accuracy(st, overrides);
    // R4: one re-solve at a raised primal regularization.
    if (st.subproblem.pending_rung == RetryRung::kRegularization) {
        overrides.primal_regularization =
            detail::retry_regularization(opts_.qp.primal_regularization);
    }
    // ADAPTIVE DUAL REGULARIZATION (see the header note above).
    // `kkt` is this loop pass's measurement of the CURRENT iterate,
    // taken before this subproblem is built -- exactly "the previous
    // major's" residual by the time this trial is solved.
    //
    // The second conjunct is a MODE gate: at `qp_mode == QpMode::kWalk`
    // -- the shipped default -- neither tier bool is set and this
    // expression is exactly `opts_.adaptive_mu`. Under kSsn the schedule
    // is off for the whole solve; see this header's WHY THE ADAPTIVE-mu
    // SCHEDULE IS OFF UNDER kSsn note for the derivation and for why the
    // scope is the solve rather than the SSN call alone.
    //
    // kIpqp DOES NOT INHERIT kSsn's SCOPE.
    // The kSsn note's ARGUMENT applies to the
    // tier itself -- `(rho, delta)` perturb the Newton system only, the
    // residual test is on the UNREGULARIZED problem, and
    // `QpSolveOverrides::dual_regularization` is a field the tier validates and
    // deliberately does not read, so the schedule would cost iterations
    // and buy nothing there. It does NOT apply to the walk, and under
    // kIpqp the walk can be the WHOLE SOLVE: every major can decline (a
    // model with a pinned variable), or the tier can retire at major 3.
    // Those walk subproblems carry exactly the `dual_mu * |lambda|`
    // footprint the schedule exists for, and `adaptive_mu` defaults ON --
    // silently disabling a lever the caller never touched is not
    // something a mode selection may do. So the schedule is off for the
    // subproblems the TIER solves (and for the SSN warm grade that
    // follows a tier exit, which leaves the pair at its sentinels exactly
    // as the kSsn arm does), and every walk subproblem under kIpqp runs
    // with the caller's own levers.
    const bool adaptive_mu_active = opts_.advanced.adaptive_dual_regularization && !st.ssn_mode;
    if (adaptive_mu_active) {
        const double mu_raw =
            (iter == 0)
                ? opts_.advanced.adaptive_dual_regularization_max
                : std::clamp(kAdaptiveMuKappa * std::pow(mj.kkt.residual(), 1.5), kAdaptiveMuMin,
                             opts_.advanced.adaptive_dual_regularization_max);
        overrides.dual_regularization = std::pow(10.0, std::round(std::log10(mu_raw)));
    }
    mj.asked_overrides = overrides;
    mj.asked_feasibility_limit = detail::qp_row_limit(
        {st.subproblem.qp, st.iterate.x, std::min(st.iterate.delta, opts_.qp.trust_region_radius),
         st.solve_scaling, opts_.common.feasibility_tol, opts_.qp.feasibility_tol});
    mj.asked_optimality_limit = opts_.qp.optimality_tol;
    // Copied only where the split has changed since it was last held.
    if (st.subproblem.eqb.basis.reduces()) {
        st.subproblem.eqb.asked_split = detail::hold_row_split(
            std::move(st.subproblem.eqb.asked_split), st.subproblem.eqb.basis.dropped(),
            st.subproblem.eqb.basis.coefficients());
        mj.asked_split = st.subproblem.eqb.asked_split;
    } else {
        mj.asked_split = nullptr;
    }
    mj.asked_rung = static_cast<int>(st.subproblem.pending_rung);
    return adaptive_mu_active;
}

void SqpSolverImpl::set_row_accuracy(const SolveState &st, QpSolveOverrides &o) const {
    // Off the exact-step path, and inside a restoration sub-solve, the pair stays at "no cap": the
    // overrides -- and the QP dump -- are exactly what they were before the cap existed.
    if (!experimental_.qp.converged_refinement || is_restoration_sub_driver_) {
        return;
    }
    o.row_accuracy_cap = detail::row_accuracy_cap_of(constraint_violation_l1(st.iterate.ev));
    o.row_accuracy_eq_rows = st.subproblem.qp.me();
}

double retry_regularization(double primal_regularization) {
    return std::min(kRetryRegularizationCap, kRetryRegularizationFactor * primal_regularization);
}

std::optional<SqpSolverImpl::MajorOutcome>
SqpSolverImpl::handle_repeated_subproblem(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam) {
    // Before the solve ends here: the prices, once, if this x has not been tried.
    if (fit_standing_prices(st, mj, seam)) {
        if (end_is_checked()) { // the next major finds the end, and asks at it
            push_history(st, mj, mj.row);
            return MajorOutcome::kContinue;
        }
        measure_iterate(st, mj, seam);
        mj.converged = true;
        push_history(st, mj, mj.row);
        return MajorOutcome::kFinishCurrent;
    }
    if (!st.subproblem.asked.ask_afresh()) {
        // A phase that has converged here and only the relative end test kept going can get no
        // further: it ends as converged, and the parent asks its checks.
        if (phase_.wrapper != nullptr && st.as_restoration.end_refusals > 0 &&
            convergence_conjuncts(mj.kkt, mj.feasibility_gates())) {
            mj.converged = true;
            push_history(st, mj, mj.row);
            return MajorOutcome::kFinishCurrent;
        }
        mj.repeated_qp = true;
        st.limits.exit_detail =
            "the same QP subproblem came up again with no step judged since, also "
            "after one was solved with nothing kept from earlier subproblems";
        // The restoration's own problem has other variables, rows and units than the caller's.
        const std::string fails =
            is_restoration_sub_driver_ ? std::string() : describe_failing_test(st, mj, seam);
        if (!fails.empty()) {
            st.limits.exit_detail += ": " + fails;
        }
        st.limits.limit_exit = SolveStatus::kStalled;
        ++counter_on_use(st.record.out.counters.diagnostics.experimental,
                         detail::kExpSlotSqpRepeatedQpEnds);
        push_history(st, mj, mj.row);
        return st.record.best.snap_valid &&
                       detail::return_best_applies(opts_.common.return_best, st.limits.limit_exit)
                   ? MajorOutcome::kFinishBudgetBest
                   : MajorOutcome::kFinishCurrent;
    }
    // ONCE MORE WITH NOTHING KEPT: at a point like this the answer can turn on the
    // factorizations, which the comparison does not hold, and on the kernel's labels. The walk
    // drops its factorizations; the kernel drops both and starts from the seed's activity.
    engine_->invalidate_hot_state();
    if (cap_retry_engine_ != nullptr) {
        cap_retry_engine_->invalidate_hot_state();
    }
    if (algebra_retry_engine_ != nullptr) {
        algebra_retry_engine_->invalidate_hot_state();
    }
    if (kernel_engine_ != nullptr) {
        kernel_engine_->forget();
    }
    if (kernel_rung_engine_ != nullptr) {
        kernel_rung_engine_->forget();
    }
    return std::nullopt;
}

bool SqpSolverImpl::end_is_checked() const noexcept {
    return kernel_alone() && !is_restoration_sub_driver_ &&
           opts_.hessian_mode == SqpHessianMode::kExact;
}

void SqpSolverImpl::solve_with_walk(SolveState &st, MajorState &mj,
                                    const detail::SqpWarmState &warm,
                                    const QpSolveOverrides &overrides, bool offer_hot,
                                    bool use_crash) {
    // The names this successor knows the state by. ALIASES, not copies.
    QpProblem &qp = st.subproblem.qp;
    QpSolution &seed = st.subproblem.seed;
    bool &have_seed = st.subproblem.have_seed;
    QpSolution &crash_seed = st.subproblem.crash_seed;
    QpSolution &qs = mj.qs;
    mj.row_qp_mode = QpTraceMode::kWalk;
    detail::QnLiftBridge *const qn =
        st.subproblem.quasi_newton.bridge ? &*st.subproblem.quasi_newton.bridge : nullptr;
    // R2's condition: did this solve start from a non-empty working set?
    const QpSolution *start = (offer_hot || have_seed) ? &seed : use_crash ? &crash_seed : nullptr;
    st.subproblem.last_solve_warm_nonempty =
        start != nullptr && (std::any_of(start->bound_state.begin(), start->bound_state.end(),
                                         [](BoundState b) { return b != BoundState::kFree; }) ||
                             std::any_of(start->ineq_active.begin(), start->ineq_active.end(),
                                         [](bool b) { return b; }));
    // A phase on the kernel always has a start (use_active_set_kernel): without a seed the activity
    // of the iterate, within the tolerance of the subproblem's rows, so that a held side hardly
    // moves the start off them. There the cold rung after it would be the same solve again. So has
    // the first subproblem from a warm start that names no activity: also where none is found, the
    // equality rows are held from the start, which the kernel would else add one at a time.
    const bool unhinted = mj.row.trial == 0 && st.resolved_level != StartLevel::kCold;
    if ((is_restoration_sub_driver_ || unhinted) && kernel_alone() && !offer_hot && !have_seed) {
        if (start == nullptr) {
            Index rows = 0;
            Index bounds = 0;
            (void)detail::crash_basis_seed(qp, opts_.qp.feasibility_tol, crash_seed, rows, bounds);
            start = &crash_seed;
        }
        st.subproblem.last_solve_warm_nonempty = !is_restoration_sub_driver_;
    }
    // A hot handle is not used, and the retry rungs of the walk are never taken (next_rung).
    if (kernel_alone()) {
        solve_with_kernel(st, mj, start);
        return;
    }
    // R3: a retry that takes the algebra rung runs on the other algebra.
    QpEngine &eng =
        st.subproblem.pending_rung == RetryRung::kAlgebra ? algebra_retry_engine() : *engine_;
    if (&eng != engine_.get()) {
        tag_qp_dump(eng, is_restoration_sub_driver_, mj.row.trial, "rung_algebra");
    }
#ifdef HVEN_TESTING
    mj.walk_engine = &eng;
#endif
    HVEN_SQP_SEAM_ROUTE(kWalk);
    qs = detail::inner_walk(detail::InnerPlace::kWalk, &inner_failures_, eng, qn, qp, [&] {
        return qn != nullptr ? (offer_hot   ? qn->solve(eng, qp, seed, overrides, warm.hot)
                                : have_seed ? qn->solve(eng, qp, seed, overrides)
                                : use_crash ? qn->solve(eng, qp, crash_seed, overrides)
                                            : qn->solve(eng, qp, overrides))
               : offer_hot   ? eng.solve(qp, seed, overrides, warm.hot)
               : have_seed   ? eng.solve(qp, seed, overrides)
               : use_crash   ? eng.solve(qp, crash_seed, overrides)
                             : eng.solve(qp, overrides);
    });
    HVEN_SQP_SEAM_SOURCE(qs);
    // THE ANSWER GUARD AT THE SOURCE (qp_inexact_acceptance.h): before the inexact rule, the trace
    // line and every consumer below read it.
    (void)admit_qp_answer(eng, qp, qs);
    // An inexact answer is decided HERE, before any consumer reads the status
    // (qp_inexact_acceptance.h): accepted, it is the major's ordinary step; refused, it is the
    // failed subproblem it was before the contract.
    detail::resolve_qp_inexact(qs, inexact_bounds(), detail::QpInexactSite::kMain,
                               st.record.out.counters);
    // THE WALK'S OWN LINE, at the invocation and not at the `kWalk`
    // dispatch arm: this is where the kernel has actually run, so the
    // status and the minor count are the ones it produced.
    emit_qp_mode_line(ipqp_trace_, QpTraceMode::kWalk, trace_outcome_of(qs.status),
                      QpTraceModeSite::kDispatch, qs.counters.minor_iters);
}

bool crash_basis_seed(const QpProblem &qp, double feas_tol, QpSolution &seed, Index &rows,
                      Index &bounds) {
    const Index n = qp.n();
    const Index mi = qp.mi();
    rows = 0;
    bounds = 0;

    seed.x = Vec::Zero(n);
    seed.bound_state.assign(static_cast<std::size_t>(n), BoundState::kFree);
    seed.ineq_active.assign(static_cast<std::size_t>(mi), false);

    for (Index j = 0; j < mi; ++j) {
        if (qp.bi(j) <= feas_tol) { // cI_j(x0) >= -feas_tol
            seed.ineq_active[static_cast<std::size_t>(j)] = true;
            ++rows;
        }
    }
    for (Index i = 0; i < n; ++i) {
        // kAtLower wins a variable that satisfies both tests -- see
        // SqpOptions::crash_basis for why that choice is arbitrary and
        // recorded rather than derived.
        if (qp.lower(i) >= -feas_tol) { // x0(i) - l(i) <= feas_tol
            seed.bound_state[static_cast<std::size_t>(i)] = BoundState::kAtLower;
            ++bounds;
        } else if (qp.upper(i) <= feas_tol) { // u(i) - x0(i) <= feas_tol
            seed.bound_state[static_cast<std::size_t>(i)] = BoundState::kAtUpper;
            ++bounds;
        }
    }
    return rows > 0 || bounds > 0;
}

void SqpSolverImpl::solve_with_kernel(SolveState &st, MajorState &mj, const QpSolution *start) {
    detail::KernelQpAdapter &kernel = main_kernel();
    const detail::QpInexactBounds bounds = main_kernel_bounds();
    detail::QnLiftBridge *const qn =
        st.subproblem.quasi_newton.bridge ? &*st.subproblem.quasi_newton.bridge : nullptr;
    mj.kernel_asked = true;
    const bool search = st.iterate.looks_for_descent();
    kernel_counts_.descents_withheld += search ? 0 : 1;
    detail::KernelQpAnswer a =
        detail::inner_kernel(detail::InnerPlace::kKernel, &inner_failures_, kernel, [&] {
            return solve_and_dump(
                kernel, *engine_,
                {.qp = with_hessian(st.subproblem.qp, qn),
                 .seed = start,
                 // as the walk resolves it
                 .radius = std::min(st.iterate.delta, opts_.qp.trust_region_radius),
                 .stop = qp_stop_,
                 .deadline = st.limits.kernel_deadline,
                 .inexact = &bounds,
                 .nlp_feasibility_tol = opts_.common.feasibility_tol,
                 .give_last_point = true,
                 .leave_points = search,
                 .use_declaration = qn == nullptr || qn->declares_convex_hessian(),
                 .row_limit = mj.asked_feasibility_limit,
                 .cap_prices = true,
                 .low_rank = low_rank_of(qn)});
        });
    count_kernel_call(kernel_counts_, a);
    if (qn != nullptr) {
        a.solution.second_order.diagnostics.formulation = QpFormulation::kQuasiNewtonMixedLift;
    }
    mj.fall_since_left = a.fall_since_left;
    mj.left_end = mj.fall_since_left ? std::move(a.left_end) : std::nullopt;
    mj.infeasible_end = std::move(a.infeasible_end);
    if (!a.usable()) {
        // A failed subproblem. Without a last point (an exception, a call that did not begin) the
        // zero step stands in, as for a walk that threw.
        if (a.last_point) {
            mj.qs = std::move(*a.last_point);
        } else {
            detail::refuse_broken_qp_answer(mj.qs, st.subproblem.qp.n(), st.subproblem.qp.me(),
                                            st.subproblem.qp.mi());
            mj.qs.x = Vec::Zero(st.subproblem.qp.n());
            mj.qs.x_stands_in = true;
        }
        mj.qs.status = a.solution.status; // kIterationLimit or kNumericalError
        kernel_counts_.last_points += mj.qs.x_stands_in ? 0 : 1;
        mj.qs.counters.minor_iters = a.iterations; // the caller adds them to the solve's
        mj.qs.counters.factorizations = a.factorizations;
        mj.kernel_failed = true;
        mj.row.kernel_step = true;
        mj.row.mu = 0.0;
        engine_->invalidate_hot_state();
        return;
    }
    mj.qs = std::move(a.solution);
    mj.row.kernel_step = true;
    mj.row.mu = 0.0; // the kernel regularizes nothing; st.record.last_dual_mu stays the walk's
    // The state kept in the walk's engine is of an earlier subproblem.
    engine_->invalidate_hot_state();
    (void)admit_qp_answer(*engine_, st.subproblem.qp, mj.qs);
    // The adapter has asked the same rule; here it is counted and the answer marked as accepted.
    detail::resolve_qp_inexact(mj.qs, bounds, detail::QpInexactSite::kMain, st.record.out.counters);
}

detail::KernelQpAdapter &SqpSolverImpl::main_kernel() {
    if (kernel_engine_ == nullptr) {
        kernel_engine_ = make_kernel_adapter();
    }
    return *kernel_engine_;
}

QpSolution SqpSolverImpl::solve_correction_on_kernel(SolveState &st, const QpProblem &qp,
                                                     const QpSolution &seed, const Vec &start_x) {
    const detail::QpInexactBounds bounds = main_kernel_bounds();
    detail::QnLiftBridge *const qn =
        st.subproblem.quasi_newton.bridge ? &*st.subproblem.quasi_newton.bridge : nullptr;
    // The value of the model at 0 is no reference: the correction has other sides than the
    // subproblem whose step it corrects, and 0 misses them. No stop flag, as for the walk's.
    // Only the main subproblem looks for a way down where its second order is not verified
    // (IterateState::looks_for_descent), so a correction does not.
    if (engine_->dump_enabled()) [[unlikely]] {
        engine_->set_dump_site("soc"); // beside the main subproblem of this major
    }
    SideAnswer a = solve_side_on_kernel(
        detail::InnerPlace::kCorrectionKernel, main_kernel(), *engine_, qp,
        correction_kernel_counts_,
        /*infeasible_is_failure=*/false, &inner_failures_, qn, [&] {
            return detail::KernelQpRequest{
                .qp = with_hessian(qp, qn),
                .seed = &seed,
                .start_x = &start_x,
                // as the walk resolves it
                .radius = std::min(st.iterate.delta, opts_.qp.trust_region_radius),
                .deadline = st.limits.kernel_deadline,
                .inexact = &bounds,
                .compare_with_zero = false,
                .nlp_feasibility_tol = opts_.common.feasibility_tol,
                .leave_points = false,
                .use_declaration = qn == nullptr || qn->declares_convex_hessian(),
                .row_limit = detail::qp_row_limit(
                    {qp, st.iterate.x, std::min(st.iterate.delta, opts_.qp.trust_region_radius),
                     st.solve_scaling, opts_.common.feasibility_tol, opts_.qp.feasibility_tol}),
                .low_rank = low_rank_of(qn)};
        });
    (void)admit_qp_answer(*engine_, qp, a.solution);
    // Decided here, by the bounds that the adapter has asked, as for a main subproblem.
    detail::resolve_qp_inexact(a.solution, bounds, detail::QpInexactSite::kSoc,
                               st.record.out.counters);
    return std::move(a.solution);
}

QpProblem build_subproblem(const NlpModel &model, const NlpEval &ev, const Vec &x,
                           const Vec &lambda_e, const Vec &lambda_i, double obj_scale,
                           double infinite_bound) {
    require_infinite_bound(infinite_bound, "build_subproblem");
    QpProblem qp;
    // H is taken from the provider-laid arena here; the arena is ONE source of the engine's
    // current Hessian (a standing constraint: nothing assumes H's sparsity is fixed by the model;
    // heuristics read the handle, never the arena). A CONSTRAINT STATED, NOT A HANDLE BUILT:
    // no seam is reserved for it.
    model.eval_hess_in_place(x, obj_scale, lambda_e, lambda_i, qp.H);
    qp.H.makeCompressed();
    qp.g = obj_scale * ev.grad;

    qp.Ae = ev.Je;
    qp.Ae.makeCompressed();
    qp.be = -ev.ce;

    qp.Ai = ev.Ji;
    qp.Ai.makeCompressed();
    qp.bi = -ev.ci;

    qp.lower = model.lower();
    qp.upper = model.upper();
    detail::normalize_bounds(qp.lower, infinite_bound);
    detail::normalize_bounds(qp.upper, infinite_bound);
    qp.lower -= x;
    qp.upper -= x;
    detail::clamp_shifted_box(qp.lower, qp.upper);
    qp.infinite_bound = std::numeric_limits<double>::infinity();
    return qp;
}

QpProblem build_subproblem(const NlpModel &model, const Vec &x, const Vec &lambda_e,
                           const Vec &lambda_i, double obj_scale, double infinite_bound) {
    require_infinite_bound(infinite_bound, "build_subproblem");
    return build_subproblem(model, eval_nlp(model, x), x, lambda_e, lambda_i, obj_scale,
                            infinite_bound);
}

// After a retryable QP failure at an iterate whose Je moved since the split was
// taken: one fresh split. True when the QP's equality block changes.
bool recompute_after_qp_failure(EqualityBasisState &eb, SqpEqualityBasisReport &rep,
                                const NlpEval &ev, const Vec &lower, const Vec &upper,
                                Index major) {
    if (!eb.on || eb.last_recompute_major == major || !ev.all_finite ||
        !jacobian_values_finite(ev) ||
        detail::EqualityBasis::hash_jacobian(ev.Je) == eb.basis.jacobian_hash()) {
        return false;
    }
    const EqualitySplit before = snapshot_split(eb.basis);
    recompute_equality_basis(eb, rep, ev.Je, lower, upper, major);
    maybe_switch_off_equality_basis(eb, rep, ev.Je.rows());
    return !same_split(before, eb.basis);
}

// The SOC subproblem over the retained rows: build_soc_subproblem's formula on
// the full rows, then the same projection reduce() applies.
// `ok` is false when the rhs projection failed its solve check or threw; the rhs is then
// the retained rows' own (no projection).
QpProblem build_reduced_soc_subproblem(const detail::EqualityBasis &basis, const QpProblem &qp,
                                       const NlpEval &ev, const NlpEval &ev_trial, const Vec &p,
                                       const std::vector<bool> &ineq_active, bool &ok,
                                       detail::InnerFailures *failures) {
    NlpEval ev_b;
    NlpEval trial_b;
    ev_b.ce = Vec::Zero(qp.me());
    trial_b.ce = Vec::Zero(qp.me());
    ev_b.ci = ev.ci;
    trial_b.ci = ev_trial.ci;
    QpProblem soc = build_soc_subproblem(qp, ev_b, trial_b, p, ineq_active);
    const Vec residual_e = ev_trial.ce - ev.ce - ev.Je * p;
    const Vec be_full = -ev.ce - residual_e;
    ok = detail::inner_reduce_rhs(detail::InnerPlace::kProjectionCorrection, failures, basis,
                                  be_full, ev.Je, qp.lower, soc.be);
    if (!ok) {
        const std::vector<Index> &rows = basis.retained();
        soc.be.resize(static_cast<Index>(rows.size()));
        for (std::size_t k = 0; k < rows.size(); ++k) {
            soc.be(static_cast<Index>(k)) = be_full(rows[k]);
        }
    }
    return soc;
}

// ---- SqpOptions::hessian_mode == kLbfgsDamped ---------------

// The instance's own counters moved by one call, folded into the solve's.
static void fold_qn_delta(const detail::LbfgsDampedCounters &before,
                          const detail::LbfgsDampedCounters &after, SqpCounters &c) {
    using detail::ResetReason;
    using detail::SkipReason;
    const auto skip = [&](SkipReason r) {
        const auto k = static_cast<std::size_t>(r);
        return after.skipped[k] - before.skipped[k];
    };
    const auto reset = [&](ResetReason r) {
        const auto k = static_cast<std::size_t>(r);
        return after.resets[k] - before.resets[k];
    };
    c.qn_updates += after.updates - before.updates;
    c.diagnostics.qn_damped += after.damped - before.damped;
    c.diagnostics.qn_skipped_nonfinite += skip(SkipReason::kNonFinite);
    c.diagnostics.qn_skipped_zero_step += skip(SkipReason::kZeroStep);
    c.diagnostics.qn_skipped_curvature += skip(SkipReason::kCurvature);
    c.diagnostics.qn_skipped_conditioning += skip(SkipReason::kConditioning);
    c.diagnostics.qn_rank_dropped += after.rank_dropped - before.rank_dropped;
    c.diagnostics.qn_resets_consecutive_skips += reset(ResetReason::kConsecutiveSkips);
    c.diagnostics.qn_resets_radius_floor += reset(ResetReason::kRadiusFloor);
    c.diagnostics.qn_resets_restoration_resume += reset(ResetReason::kRestorationResume);
}

// Clears the window (counted by reason) and drops the cached lifts.
void qn_reset(QuasiNewtonState &quasi_newton, detail::ResetReason reason, SqpCounters &c) {
    const detail::LbfgsDampedCounters before = quasi_newton.model->counters();
    quasi_newton.model->reset(reason);
    quasi_newton.skip_streak = 0;
    quasi_newton.bridge->invalidate();
    fold_qn_delta(before, quasi_newton.model->counters(), c);
}

// grad_x L(x, lambda) = grad f + Je^T lambda_e + Ji^T lambda_i, evaluate_kkt's convention.
Vec lagrangian_gradient(const NlpEval &ev, const Vec &lambda_e, const Vec &lambda_i) {
    Vec g = ev.grad;
    if (lambda_e.size() > 0) {
        g += ev.Je.transpose() * lambda_e;
    }
    if (lambda_i.size() > 0) {
        g += ev.Ji.transpose() * lambda_i;
    }
    return g;
}

// Offers the pair (s, y) on the structural block, applies the consecutive-skip reset and folds
// the bill. B moves (or may), so the cached lifts are dropped.
void qn_offer_pair(QuasiNewtonState &quasi_newton, const Vec &s, const Vec &y, double x_inf,
                   SqpCounters &c) {
    const detail::LbfgsDampedCounters before = quasi_newton.model->counters();
    (void)detail::offer_pair_with_skip_reset(*quasi_newton.model, quasi_newton.skip_streak, s, y,
                                             x_inf);
    quasi_newton.bridge->invalidate();
    fold_qn_delta(before, quasi_newton.model->counters(), c);
    c.diagnostics.qn_pairs_peak =
        std::max(c.diagnostics.qn_pairs_peak, static_cast<Index>(quasi_newton.model->pairs()));
}

// The lifted solves' tally, folded (peak with max).
void fold_qn_tally(detail::QnLiftBridge &bridge, SqpCounters &c) {
    const detail::QnLiftBridge::Tally t = bridge.take_tally();
    c.diagnostics.qn_lift_rank_peak = std::max(c.diagnostics.qn_lift_rank_peak, t.lift_rank_peak);
    c.diagnostics.qn_kwrong_seen += t.kwrong_seen;
    c.diagnostics.qn_nonpd_seen += t.nonpd_seen;
    c.diagnostics.qn_dimension = std::max(c.diagnostics.qn_dimension, t.dimension);
}

// A restoration sub-solve's curvature-source group, folded into its parent's: sums summed,
// peaks max-folded.
void fold_restoration_qn_counters(SqpCounters &into, const SqpCounters &from) {
    into.diagnostics.eval_hess_calls += from.diagnostics.eval_hess_calls;
    into.qn_updates += from.qn_updates;
    into.diagnostics.qn_damped += from.diagnostics.qn_damped;
    into.diagnostics.qn_skipped_nonfinite += from.diagnostics.qn_skipped_nonfinite;
    into.diagnostics.qn_skipped_zero_step += from.diagnostics.qn_skipped_zero_step;
    into.diagnostics.qn_skipped_curvature += from.diagnostics.qn_skipped_curvature;
    into.diagnostics.qn_skipped_conditioning += from.diagnostics.qn_skipped_conditioning;
    into.diagnostics.qn_rank_dropped += from.diagnostics.qn_rank_dropped;
    into.diagnostics.qn_resets_consecutive_skips += from.diagnostics.qn_resets_consecutive_skips;
    into.diagnostics.qn_resets_radius_floor += from.diagnostics.qn_resets_radius_floor;
    into.diagnostics.qn_resets_restoration_resume += from.diagnostics.qn_resets_restoration_resume;
    into.diagnostics.qn_pairs_peak =
        std::max(into.diagnostics.qn_pairs_peak, from.diagnostics.qn_pairs_peak);
    into.diagnostics.qn_lift_rank_peak =
        std::max(into.diagnostics.qn_lift_rank_peak, from.diagnostics.qn_lift_rank_peak);
    into.diagnostics.qn_kwrong_seen += from.diagnostics.qn_kwrong_seen;
    into.diagnostics.qn_nonpd_seen += from.diagnostics.qn_nonpd_seen;
    into.diagnostics.qn_dimension =
        std::max(into.diagnostics.qn_dimension, from.diagnostics.qn_dimension);
}

// ---------------------------------------------------------------------------
// THE WALK INVOCATION -- the ONE shared successor of the
// dispatch, lifted OUT of `solve_impl_body`.
//
// FOUR ROUTES REACH IT and it serves them identically: the kWalk arm's bare
// `break`, the kIpqp tier's retirement, the kIpqp domain decline, and the kSsn
// hand-off (directly, or through the IPQP chain's warm grade). Its caller is the
// single `if (mj.walk_owns_this_qp)` that follows the switch; a major routed
// here by a retirement or a decline shows only this line, which is today's
// behaviour and the reason those two arms emit nothing of their own.
//
// It is NOT the elastic ladder's walk: that one runs inside the kIpqp arm, on the
// same engine, with `walk_owns_this_qp` false, and is deliberately left there
// (ownership doc section 6.2).
// ---------------------------------------------------------------------------

// The inputs of this major's main QP that are not its own data. All but those kept in `mj` are
// still as dispatched wherever this is called.
detail::SubproblemKey SqpSolverImpl::subproblem_key(const SolveState &st,
                                                    const MajorState &mj) const {
    detail::SubproblemKey key;
    key.x = st.iterate.x;
    key.lambda_e = st.iterate.lambda_e;
    key.lambda_i = st.iterate.lambda_i;
    key.overrides = mj.asked_overrides;
    key.feasibility_limit = mj.asked_feasibility_limit;
    key.optimality_limit = mj.asked_optimality_limit;
    key.split = mj.asked_split;
    key.rung = mj.asked_rung;
    key.leave_points = st.iterate.looks_for_descent();
    key.seeded = st.subproblem.have_seed;
    if (st.subproblem.have_seed) {
        key.seed_x = st.subproblem.seed.x;
        key.seed_bounds = st.subproblem.seed.bound_state;
        key.seed_rows = st.subproblem.seed.ineq_active;
        // Once the kernel was asked, its labels as that call found them.
        if (const auto *labels = kernel_engine_ == nullptr ? nullptr
                                 : mj.kernel_asked
                                     ? kernel_engine_->offered_labels(st.subproblem.seed)
                                     : kernel_engine_->warm_labels(st.subproblem.seed)) {
            for (const auto s : labels->state) {
                key.labels.push_back(static_cast<std::uint8_t>(s));
            }
            for (const auto s : labels->side) {
                key.labels.push_back(static_cast<std::uint8_t>(s));
            }
        }
    }
    if (st.subproblem.quasi_newton.model) {
        key.lift = st.subproblem.asked.hold(st.subproblem.quasi_newton.model->mixed_lift());
    }
    return key;
}

// The QP this major is about to dispatch, against those left unjudged since the last judged step.
bool SqpSolverImpl::repeats_asked_subproblem(SolveState &st, const MajorState &mj, bool compare) {
    if (st.subproblem.asked.size() == 0) {
        return false;
    }
    // A retry after a failed subproblem asks the same QP from another start on purpose.
    if (compare && st.subproblem.retry_rungs_used == 0 && st.subproblem.qp_failures_in_a_row == 0) {
        const detail::SubproblemKey key = subproblem_key(st, mj);
        if (st.subproblem.asked.holds(detail::subproblem_checksum(st.subproblem.qp, key), key)) {
            return true;
        }
    }
    Index &peak = counter_on_use(st.record.out.counters.diagnostics.experimental,
                                 detail::kExpSlotSqpUnjudgedQpListPeak);
    peak = std::max(peak, st.subproblem.asked.size() + 1); // this one included
    return false;
}

// Only under QpMode::kWalk: the other tiers carry centres and escape state between majors that the
// key does not hold.
void SqpSolverImpl::remember_unjudged_subproblem(SolveState &st, const MajorState &mj) {
    // A check at the end (ask_at_end) never comes here unjudged: it goes on only with an answer
    // that is usable and a step that is not zero, and such a step is judged.
    if (mj.judged || opts_.qp_mode != QpMode::kWalk) {
        return;
    }
    detail::SubproblemKey key = subproblem_key(st, mj);
    const std::uint64_t checksum = detail::subproblem_checksum(st.subproblem.qp, key);
    st.subproblem.asked.remember(checksum, std::move(key));
}

// x STAYS, AND THE MULTIPLIERS CHANGE. The kernel's step went along negative curvature of the
// Lagrangian and is not taken. That curvature can come from the multipliers alone: a row that is
// not active at x, or not as strongly, still has the price of an earlier subproblem. Then the same
// Hessian asks for the same way down in every smaller region. The kernel had a first-order point
// before it went down, whose multipliers it tested. They replace those in hand, unless these
// already pass the first-order test at x; the Hessian is formed again, and the next subproblem
// starts from that point's labels. They are exact at x if that point is the zero step, and an
// estimate if it is not.
//
// THEY PROVE NOTHING HERE: the next major measures x with them before it reads any test. Where they
// pass it, a way down can still be there that comes from the objective or from the prices that x
// does need. So that major asks before the solve ends, and from there on the multipliers stay: each
// rejection only halves the region, until a step is accepted, the subproblem has none, or the
// region can shrink no further.
//
// IT ENDS BY THE REGION ALONE. New multipliers make a new subproblem, so neither the list of those
// asked nor the test for a repeated one ends such a run, and the multipliers need not settle at a
// fixed x. Hence only together with a region that shrinks: at a rejected step and at a rung after a
// failed subproblem. Each taking halves it at least, and none goes below trust_region_min: at one x
// and between two restorations that is at most log2(D / trust_region_min) times, D the radius of
// the first, and as often again from trust_region_initial once an optimal end is checked there; one
// more from an infinite radius. A rejection halves the region too. A zero step, or a cold start
// after a failed subproblem, keeps it, and nothing here bounds their number: an answer allows the
// next cold start, and a judged step, also a failed subproblem's own that is refused, empties the
// list of those asked. Then only a limit of the solve is sure to end the run.
bool SqpSolverImpl::take_left_end(SolveState &st, MajorState &mj) {
    if (!mj.left_end || mj.row.elastic_applied) { // the ladder's step is its own
        return false;
    }
    st.iterate.way_down_here = true;
    if (mj.passed_before_asking) { // those in hand pass the test at x
        return false;
    }
    Vec lambda_e;
    if (!detail::inner_lift(detail::InnerPlace::kLiftStep, &inner_failures_,
                            st.subproblem.eqb.basis, mj.left_end->lambda_e, lambda_e)) {
        ++st.record.out.equality_basis.lift_refusals;
        ++st.record.out.equality_basis.lift_refusal_sites.commit_lift;
        st.subproblem.eqb.refuse_pending = true;
        return false;
    }
    st.iterate.lambda_e = std::move(lambda_e);
    st.iterate.lambda_i = std::move(mj.left_end->lambda_i);
    st.subproblem.seed = std::move(*mj.left_end);
    st.subproblem.seed.x.setZero(); // never re-center the radius; see WARM SEEDING
    st.subproblem.have_seed = true;
    st.subproblem.subproblem_is_stale = true;
    return true;
}

bool SqpSolverAccess::rung_kernel_keeps_labels(const SqpSolver &solver) {
    const auto &engine = solver.impl().kernel_rung_engine_;
    return engine != nullptr && engine->keeps_labels();
}

detail::EndWord SqpSolverImpl::ask_at_end(SolveState &st, MajorState &mj,
                                          const AssemblyEvalSeam &seam) {
    using detail::EndWord;
    using detail::kernel::DescentSearch;
    detail::EndCheckCounts &count = kernel_counts_.end;
    // Without a negative d'Hd the excess below is never positive, and there is nothing to ask. This
    // is read from the entries of H, by the test that the walk decides with; the caller's
    // declaration does not count. H is finite: the major has refused any other subproblem. With a
    // negative inequality multiplier this is not taken for an answer: finish() sets it to zero, and
    // the Hessian for the multipliers that are returned would be another one.
    if ((st.iterate.lambda_i.array() >= 0.0).all() &&
        detail::hessian_is_nonneg_diagonal(st.subproblem.qp.H)) {
        ++count.convex;
        return EndWord::kDiagonalNotAsked;
    }
    detail::KernelQpAdapter &kernel = main_kernel();
    const detail::QpInexactBounds bounds = main_kernel_bounds(); // the kernel alone, here
    const double radius = st.end_check.open ? st.iterate.delta : opts_.trust_region_initial;
    // The activity of the last answer can hide the way down, so the start names no inequality row,
    // and it has no list of bounds, with which it could be taken for that answer's own. The kernel
    // holds the equality rows from any seed; without one it adds them one at a time. And without
    // the caller's declaration that H is convex, which would answer the question unasked.
    QpSolution no_side;
    no_side.x = Vec::Zero(st.n);
    no_side.ineq_active.assign(static_cast<std::size_t>(st.subproblem.qp.mi()), false);
    tag_qp_dump(*engine_, is_restoration_sub_driver_, mj.row.trial, "end");
    detail::KernelQpAnswer a =
        detail::inner_kernel(detail::InnerPlace::kKernel, &inner_failures_, kernel, [&] {
            return solve_and_dump(
                kernel, *engine_,
                {.qp = st.subproblem.qp,
                 .seed = &no_side,
                 .radius = std::min(radius, opts_.qp.trust_region_radius),
                 .stop = qp_stop_,
                 .deadline = st.limits.kernel_deadline,
                 .inexact = &bounds,
                 .nlp_feasibility_tol = opts_.common.feasibility_tol,
                 .use_declaration = false,
                 .row_limit = detail::qp_row_limit({st.subproblem.qp, st.iterate.x,
                                                    std::min(radius, opts_.qp.trust_region_radius),
                                                    st.solve_scaling, opts_.common.feasibility_tol,
                                                    opts_.qp.feasibility_tol}),
                 .cap_prices = true});
        });
    ++count.asked;
    count.iterations += a.iterations;
    count.factorizations += a.factorizations;
    const auto ends = [&](EndWord word) { // the step is not used, and its work is counted here
        st.record.out.counters.qp_minor_iters += a.iterations;
        st.record.out.counters.factorizations += a.factorizations;
        return word;
    };
    const EndWord unverified =
        a.search == DescentSearch::kSeenNotMade || a.search == DescentSearch::kGivenBack
            ? EndWord::kWayDownLeft
            : EndWord::kNotVerified;
    QpSolution &qs = a.solution;
    if (!a.usable() || admit_qp_answer(*engine_, st.subproblem.qp, qs) ||
        (qs.status != QpStatus::kOptimal && qs.status != QpStatus::kInexact)) {
        return ends(unverified);
    }
    // The step that would be tried: inside the bounds. A zero step by the driver's test is none.
    Vec d = qs.x;
    Vec x_trial;
    (void)detail::project_step_onto_box(st.iterate.x, seam.lower(), seam.upper(), d, x_trial);
    const double length = d.size() > 0 ? d.lpNorm<Eigen::Infinity>() : 0.0;
    const bool zero = !region_limited_after_pins(qs, st.subproblem.step_limit_sides) &&
                      length <= qp_no_motion_tol(opts_.qp.feasibility_tol, length);
    // All in the units of the solve; the model's Hessian was refused if it had an entry below the
    // diagonal.
    const double excess =
        zero ? 0.0
             : detail::curvature_excess({st.iterate.ev, st.subproblem.qp.H, st.iterate.x,
                                         st.iterate.lambda_e, st.iterate.lambda_i, mj.kkt.z,
                                         seam.lower(), seam.upper(), d});
    if (!detail::falls_by_curvature(excess, st.iterate.ev.f)) {
        // Along a variable that the subproblem does not see, nothing is known: -x^4 is in no term
        // of it at its maximum.
        if (qs.status != QpStatus::kOptimal || std::isnan(excess) || a.columns_aside > 0) {
            return ends(unverified);
        }
        ++count.passed;
        count.passed_with_step += length > 0.0 ? 1 : 0;
        count.unproved =
            a.report == detail::cert::SecondOrder::kIndicated && !opts_.qp.hessian_known_convex;
        return ends(EndWord::kQpPassed);
    }
    if (!st.end_check.open && st.end_check.left &&
        !detail::may_leave_again(st.iterate.ev.f, *st.end_check.left)) {
        ++count.withheld;
        return ends(EndWord::kWayDownLeft);
    }
    // From here on the answer is an ordinary one, and its work is counted with it.
    detail::resolve_qp_inexact(qs, bounds, detail::QpInexactSite::kMain, st.record.out.counters);
    ++count.trials;
    mj.qs = std::move(qs);
    mj.fall_since_left = a.fall_since_left;
    mj.row.kernel_step = true;
    mj.converged = false;
    engine_->invalidate_hot_state();
    if (!st.end_check.open) {
        st.end_check.kept = std::move(st.end_check.here);
        st.end_check.open = true;
        st.end_check.at_floor = false;
        st.end_check.since = {};
    }
    st.end_check.here.reset();
    st.iterate.delta = radius;
    mj.row.tr_radius = radius;
    if (st.globalization.full_step_funnel != nullptr) {
        // That mode takes every step unseen. It ends here as the watchdog ends it.
        st.globalization.strategy->resume_from_restoration(
            std::min(mj.row.violation_l1, st.globalization.full_step_funnel->width()));
        st.globalization.full_step_funnel = nullptr;
    }
    return EndWord::kGoesOn;
}

// Whether side `s` of bound state `b` is a caller step limit side.
static bool bound_is_step_limit(BoundState b, std::uint8_t s) {
    return (b == BoundState::kAtLower && (s & 1)) || (b == BoundState::kAtUpper && (s & 2));
}

// The merged region flag release_step_limit_pins leaves on `qs` (any tr_active after the fold),
// read without changing `qs`: `row.region_limited` before the fold has run.
bool region_limited_after_pins(const QpSolution &qs, const std::vector<std::uint8_t> &sides) {
    const bool any_tr =
        std::any_of(qs.tr_active.begin(), qs.tr_active.end(), [](bool b) { return b; });
    const std::size_t n = sides.size();
    if (n == 0 || qs.bound_state.size() != n || static_cast<std::size_t>(qs.z.size()) != n) {
        return any_tr;
    }
    if (qs.tr_active.size() == n && any_tr) {
        return true;
    }
    for (std::size_t j = 0; j < n; ++j) {
        if (bound_is_step_limit(qs.bound_state[j], sides[j])) {
            return true;
        }
    }
    return false;
}

// A side the caller step limit set is not a bound of the problem: a variable pinned there is
// exported as the trust region's pins are -- kFree, z == 0, tr_active set -- so the warm seed,
// the activity census and the next major never read it as bound activity, and `tr_binding`
// tells the strategy the step was region-limited.
//
// Returns whether any pin was released (I19-1: the row's report-only `cap_binding`); the fold into
// `tr_active` is unchanged and still what every decision reads.
bool release_step_limit_pins(QpSolution &qs, const std::vector<std::uint8_t> &sides) {
    const std::size_t n = sides.size();
    if (n == 0 || qs.bound_state.size() != n || static_cast<std::size_t>(qs.z.size()) != n) {
        return false;
    }
    if (qs.tr_active.size() != n) {
        qs.tr_active.assign(n, false);
    }
    bool released = false;
    for (std::size_t j = 0; j < n; ++j) {
        if (bound_is_step_limit(qs.bound_state[j], sides[j])) {
            qs.bound_state[j] = BoundState::kFree;
            qs.z(static_cast<Index>(j)) = 0.0;
            qs.tr_active[j] = true;
            released = true;
        }
    }
    return released;
}

// THE PROJECTED ZERO STEP (v0.2.2). True when the step of `qs` is NOT a zero step by the driver's
// test (KLV's ||d|| = 0 short-circuit in run_major: not region-limited, inf-norm within
// qp_no_motion_tol) and its projection onto the box around x IS one. Such a step's outward
// components sit at coordinates already on their bounds; what is left of it is not a stationary
// point of the subproblem with exact bounds, so it must not take the unjudged zero-step commit.
bool projection_zeroes_step(const Vec &x, const Vec &lo, const Vec &up, const QpSolution &qs,
                            bool region_limited, double qp_feasibility_tol) {
    if (region_limited || qs.x.size() != x.size() || !qs.x.allFinite()) {
        return false;
    }
    const double raw = qs.x.size() > 0 ? qs.x.lpNorm<Eigen::Infinity>() : 0.0;
    if (raw <= qp_no_motion_tol(qp_feasibility_tol, raw)) {
        return false;
    }
    Vec p = qs.x;
    Vec x_trial;
    if (!detail::project_step_onto_box(x, lo, up, p, x_trial).step_changed) {
        return false;
    }
    const double projected = p.lpNorm<Eigen::Infinity>();
    return projected <= qp_no_motion_tol(qp_feasibility_tol, projected);
}

void SqpSolverImpl::qn_offer_committed_pair(SolveState &st, const Vec &x_old,
                                            const NlpEval &ev_old) {
    if (!st.subproblem.quasi_newton.model) {
        return;
    }
    const Index ns = st.subproblem.quasi_newton.bridge->n_struct();
    const Vec s = st.iterate.x - x_old;
    const Vec y = lagrangian_gradient(st.iterate.ev, st.iterate.lambda_e, st.iterate.lambda_i) -
                  lagrangian_gradient(ev_old, st.iterate.lambda_e, st.iterate.lambda_i);
    qn_offer_pair(st.subproblem.quasi_newton, s, y, x_old.head(ns).lpNorm<Eigen::Infinity>(),
                  st.record.out.counters);
}

} // namespace hven::detail
