// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// sqp_start.cpp -- the start of a solve: whether the caller's warm start fits this problem and how
// much of it is used, the start point and its move into the bounds, the scaling of objective and
// rows, the evaluation there.
// Not here: scaled variables (sqp_scaled_solve.cpp), the loop (sqp_solver.cpp), the warm start
// handed back to the caller (sqp_termination.cpp).

#include "sqp_start.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include <Eigen/SparseCore>
#include <fmt/format.h>

#include <hven/core/errors.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/solver/result_message.h>
#include <hven/detail/sqp/equality_basis.h>
#include <hven/detail/sqp/equality_basis_testing.h>
#include <hven/detail/sqp/inner_boundary.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>
#include <hven/detail/sqp/qp_row_limit.h>
#include <hven/detail/sqp/sqp_engine_selection.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/detail/warmstart/crossover.h>
#include <hven/detail/warmstart/sqp_warm_state.h>
#include <hven/detail/warmstart/warm_start_access.h>

#include "sqp_evaluation.h"
#include "sqp_qp_engines.h"
#include "sqp_solver_state.h"
#include "sqp_subproblem.h"

namespace hven::detail {

// IPOPT's constr_mult_init_max: the largest initial multiplier estimate it accepts. The estimate
// is read in the caller's problem and IPOPT's scaling, with the objective and each row scaled to
// a largest gradient entry of at most 100 (see estimate_initial_multipliers below).
inline constexpr double kColdMultiplierEstimateMax = 1000.0;

// --- the start of a solve ---

// Fills `st` in place; members not written here keep what they hold. The order matters:
// `resolve_start_level` installs the factors of objective and rows, and `evaluate_start` then
// measures the first iterate in those units.
void SqpSolverImpl::prepare_solve(SolveState &st, AssemblyEvalSeam &seam, const Vec &x0,
                                  const detail::SqpWarmState &warm,
                                  std::unique_ptr<GlobalizationStrategy> strategy) {
    st.globalization.strategy = std::move(strategy);

    SqpResult &out = st.record.out;
    // The solver of a restoration phase comes through here too, and switches on the experimental
    // counters of its own configuration.
    detail::activate_experimental_counters(out.counters.diagnostics.experimental, experimental_);
    // The kernel engine keeps labels and a basis from one QP to the next; this solve starts without
    // those of the last solve on this object.
    for (const auto &kernel : {kernel_engine_, kernel_rung_engine_}) {
        if (kernel != nullptr) {
            kernel->forget();
        }
    }
#ifdef HVEN_TESTING
    // For the test of the counter registry (docs/testing.md, "the registry probe").
    if (experimental_.probe) {
        ++detail::exp_slot(out.counters.diagnostics.experimental,
                           detail::experimental_counter_slot(4294967271u));
    }
#endif
    NlpEval &ev = st.iterate.ev;

    const Index n = seam.n();
    st.n = n;

    st.ssn_mode = opts_.qp_mode == QpMode::kSsn;
    const bool ipm_mode = opts_.qp_mode == QpMode::kIpqp;
    // The engine outlives the solve, the point it starts warm from must not.
    if (ipm_mode && ipqp_engine_ != nullptr) {
        ipqp_engine_->reset_warm_carry();
    }
    // What the last solve on this object left for the export.
    ssn_prox_sigma_out_ = 0.0;
    ssn_prox_center_sigma_out_ = 0.0;
    ssn_prox_center_x_out_ = Vec();
    ssn_prox_center_lambda_out_ = Vec();

    Vec warm_point;
    resolve_start_level(st, seam, x0, warm, warm_point);
    bool warm_ingest = ingest_warm_point(st, seam, x0, warm, warm_point);
    evaluate_start(st, seam, x0, warm_ingest);
    estimate_initial_multipliers(st, seam);
    st.subproblem.eqb.basis.reset(seam.me());
    st.subproblem.eqb.on = opts_.advanced.equality_basis && seam.me() > 0;
    st.subproblem.eqb.failures = &inner_failures_;
    st.subproblem.eqb.row_units = detail::caller_row_units(st.solve_scaling, nullptr).eq;
    if (st.subproblem.eqb.on && ev.all_finite && jacobian_values_finite(ev)) {
        recompute_equality_basis(st.subproblem.eqb, out.equality_basis, ev.Je, seam.lower(),
                                 seam.upper(), 0);
        if (st.subproblem.eqb.basis.reduces() && ipqp_staged_seed_.has_value() &&
            ipqp_staged_seed_->lambda_e.size() == seam.me()) {
            ipqp_staged_seed_->lambda_e = st.subproblem.eqb.basis.fold(ipqp_staged_seed_->lambda_e);
            ipqp_staged_seed_->lambda_est_e = Vec::Zero(ipqp_staged_seed_->lambda_e.size());
        }
    }
}

void SqpSolverImpl::estimate_initial_multipliers(SolveState &st, AssemblyEvalSeam &seam) {
    if (!experimental_.estimate_initial_multipliers || is_restoration_sub_driver_ ||
        st.resolved_level != StartLevel::kCold || opts_.hessian_mode != SqpHessianMode::kExact ||
        st.subproblem.have_seed) {
        return;
    }
    const Vec &x = st.iterate.x;
    const NlpEval &ev = st.iterate.ev;
    if (!ev.all_finite || !jacobian_values_finite(ev) || (ev.ce.size() == 0 && ev.ci.size() == 0)) {
        return;
    }
    if (!st.iterate.lambda_e.isZero(0.0) || !st.iterate.lambda_i.isZero(0.0)) {
        return;
    }
    if (opts_.common.max_factorizations &&
        st.record.out.counters.factorizations >= *opts_.common.max_factorizations) {
        return;
    }
    if (st.limits.interrupted || st.limits.stop_token.stop_requested()) {
        return;
    }

    SqpResult &out = st.record.out;
    const double objf = st.solve_scaling.active ? st.solve_scaling.obj : 1.0;
    Vec ones;
    const Vec &d = column_factors_or_ones(column_units_, st.n, ones);
    Index factorizations = 0;
    const auto measure = [&](const Vec &le, const Vec &li) {
        return measure_kkt(seam, ev, x, le, li);
    };
    const double before = measure(st.iterate.lambda_e, st.iterate.lambda_i).stationarity;
    const auto cand = detail::hessian_free_multipliers(
        ev, x, seam.lower(), seam.upper(), opts_.common.feasibility_tol, phase_.bound_tol, objf, d,
        opts_.common.feasibility_tol, opts_.common.threads, opts_.linear.dense_policy, measure,
        &factorizations);
    out.counters.factorizations += factorizations;
    if (!cand) {
        return;
    }
    if (!cand->first.allFinite() || !cand->second.allFinite()) {
        return;
    }

    // Read the estimate as IPOPT reads its initial multipliers, in the caller's problem: undo
    // the solve's objective, row and column scaling, then scale the caller's objective gradient
    // and each row's gradient to a largest entry of at most 100, and compare the largest scaled
    // multiplier with constr_mult_init_max.
    const detail::ProblemScaling &sc = st.solve_scaling;
    const double obj_scale = sc.active ? sc.obj : 1.0;
    Vec caller_e = cand->first;
    Vec caller_i = cand->second;
    if (sc.active) {
        sc.to_caller_multipliers(caller_e, caller_i);
    }
    const auto factor = [](double largest) { return largest > 100.0 ? 100.0 / largest : 1.0; };
    double grad_largest = 0.0;
    for (Index j = 0; j < ev.grad.size(); ++j) {
        grad_largest = std::max(grad_largest, std::abs(ev.grad(j)) / (obj_scale * d(j)));
    }
    const double obj_factor = factor(grad_largest);
    double scaled = 0.0;
    const auto read = [&](const SpMatRM &J, const Vec &row_factors, const Vec &lambda) {
        for (Index i = 0; i < lambda.size(); ++i) {
            const double r = sc.active ? row_factors(i) : 1.0;
            double largest = 0.0;
            for (SpMatRM::InnerIterator it(J, i); it; ++it) {
                largest = std::max(largest, std::abs(it.value()) / (r * d(it.col())));
            }
            scaled = std::max(scaled, std::abs(lambda(i)) * obj_factor / factor(largest));
        }
    };
    read(ev.Je, sc.eq_rows, caller_e);
    read(ev.Ji, sc.ineq_rows, caller_i);
    if (!std::isfinite(scaled) || !(scaled <= kColdMultiplierEstimateMax)) {
        return;
    }

    const double after = measure(cand->first, cand->second).stationarity;
    if (!(after < before)) {
        return;
    }
    st.iterate.lambda_e = cand->first;
    st.iterate.lambda_i = cand->second;
}

void SqpSolverImpl::resolve_start_level(SolveState &st, AssemblyEvalSeam &seam, const Vec &x0,
                                        const detail::SqpWarmState &warm, Vec &warm_point) {
    SqpResult &out = st.record.out;
    detail::ProblemScaling &solve_scaling = st.solve_scaling;
    StartLevel &resolved_level = st.resolved_level;

    // The levels: `StartLevel`. `warm_ingest_allowed` gives kSeeded. A structure hash equal to that
    // of this problem gives kWarm, or kHot if the warm start holds a factorization; a hash of 0
    // means that none is known. `common.start_level` can only lower the result, and
    // `evaluate_start` may still lower kSeeded to kCold.
    //
    // kHot is an offer to the active-set engine at the first iteration. After that QP
    // `start_level_used` says what the engine reports; a solve that ends before it keeps kHot.
    //
    // The level is not read for `ipqp_staged_seed_`, the start of the interior-point engine that
    // `consume_payload` makes: it can be used at kCold too.
    //
    // The structure is not compared where the caller's limit discards the answer: the comparison
    // can cost an evaluation (`warm_structure_matches`).
    const bool ingest_allowed = warm_ingest_allowed(warm, seam);
    if (ingest_allowed) {
        resolved_level = StartLevel::kSeeded;
    }
    const bool probe_is_worth_running =
        ingest_allowed && warm.structure_hash != 0 &&
        static_cast<int>(opts_.common.start_level) >= static_cast<int>(StartLevel::kWarm);
    // `project_start_point` holds for the warm point as for x0. Not counted in
    // `start_point_clamps`, which speaks of the argument x0.
    if (ingest_allowed) {
        warm_point = warm.x;
        if (opts_.project_start_point && warm_point.size() == seam.lower().size() &&
            warm_point.size() == seam.upper().size() &&
            ((warm_point - seam.lower()).minCoeff() < 0.0 ||
             (seam.upper() - warm_point).minCoeff() < 0.0)) {
            warm_point = warm_point.cwiseMax(seam.lower()).cwiseMin(seam.upper());
        }
    }
    // Before anything below is evaluated, so that all of it is in the same units. The factors are
    // read at the point the solve is about to start from.
    out.counters.evals_full += this->install_solve_scaling(seam, ingest_allowed ? warm_point : x0);
    // A copy, because `finish` may take the scaling off the seam for one evaluation.
    solve_scaling = seam.scaling();
    if (probe_is_worth_running) {
        const bool matches = warm_structure_matches(st, seam, warm, warm_point);
        if (matches) {
            resolved_level = warm.hot != nullptr ? StartLevel::kHot : StartLevel::kWarm;
        }
    }
    if (static_cast<int>(opts_.common.start_level) < static_cast<int>(resolved_level)) {
        resolved_level = opts_.common.start_level;
    }
    out.counters.start_level_used = resolved_level;
    out.counters.payload_ignored =
        (warm.valid && opts_.common.start_level == StartLevel::kCold) ? 1 : 0;
}

bool SqpSolverImpl::warm_ingest_allowed(const detail::SqpWarmState &warm,
                                        const AssemblyEvalSeam &seam) const {
    // Finite, because SqpWarmState has public fields: one put together by hand can hold a NaN
    // beside a structure hash that matches. Not tested are `z`, from which no multiplier is taken
    // over, and the radius and the funnel width, which are read behind a test `>= 0` that a NaN
    // fails.
    return opts_.common.start_level != StartLevel::kCold && warm.valid &&
           warm.x.size() == seam.n() && warm.lambda_e.size() == seam.me() &&
           warm.lambda_i.size() == seam.mi() && warm.qp_working_set.n() == seam.n() &&
           warm.qp_working_set.mi() == seam.mi() && warm.x.allFinite() &&
           warm.lambda_e.allFinite() && warm.lambda_i.allFinite();
}

bool SqpSolverImpl::warm_structure_matches(SolveState &st, AssemblyEvalSeam &seam,
                                           const detail::SqpWarmState &warm,
                                           const Vec &warm_point) {
    SqpResult &out = st.record.out;
    detail::ProblemScaling &solve_scaling = st.solve_scaling;
    const Index n = seam.n();

    // First the declared patterns, which needs no evaluation. Under kLbfgsDamped the subproblems
    // carry a diagonal on the structural variables in the place of the Hessian.
    SpMatRM probe_hessian;
    if (opts_.hessian_mode == SqpHessianMode::kLbfgsDamped) {
        const Index n_struct = qn_probe_struct(n);
        std::vector<Eigen::Triplet<double>> diagonal;
        diagonal.reserve(static_cast<std::size_t>(n_struct));
        for (Index i = 0; i < n_struct; ++i) {
            diagonal.emplace_back(i, i, 1.0);
        }
        probe_hessian = SpMatRM(n, n);
        probe_hessian.setFromTriplets(diagonal.begin(), diagonal.end());
        probe_hessian.makeCompressed();
    } else {
        probe_hessian = seam.hessian_pattern();
    }
    bool matches = combined_pattern_hash(probe_hessian, seam.equality_pattern(),
                                         seam.inequality_pattern()) == warm.structure_hash;
    if (!matches && opts_.advanced.equality_basis && seam.me() > 0) {
        // With an equality basis the subproblems may carry fewer equality rows than were declared,
        // and which ones depends on the values of the Jacobian. So the split is made again at the
        // warm point and the structure that results is compared. This costs the values and the
        // Jacobians, no gradient and no Hessian.
        NlpEval probe_ev = seam.eval_nlp_values(warm_point);
        ++out.counters.diagnostics.evals_values;
        seam.jacobians_only(probe_ev, warm_point);
        if (probe_ev.all_finite && jacobian_values_finite(probe_ev)) {
            QpProblem probe = seam.build_subproblem_without_hessian(probe_ev, warm_point, 1.0,
                                                                    /*n_struct=*/0, 1.0);
            probe.H = probe_hessian;
            detail::EqualityBasis probe_basis;
            probe_basis.set_row_units(detail::caller_row_units(solve_scaling, nullptr).eq);
            detail::inner_basis(detail::InnerPlace::kBasisWarmProbe, &inner_failures_, probe_basis,
                                probe_ev.Je, seam.lower(), seam.upper());
            record_computation(out.equality_basis, probe_basis);
            // Where the split or the projection is refused, the structure compared is the full one;
            // the level then stays kSeeded unless that one matches.
            bool probe_reduced = probe_basis.refusal() != detail::EqualityBasisRefusal::kLift;
            if (probe_reduced) {
#ifdef HVEN_TESTING
                const QpProblem probe_unreduced = probe;
#endif
                double probe_bound = 0.0;
                probe_reduced =
                    detail::inner_reduce(detail::InnerPlace::kProjectionWarmProbe, &inner_failures_,
                                         probe_basis, probe, &probe_bound);
#ifdef HVEN_TESTING
                const double seam_tol = detail::testing::EqualityBasisSeam::warm_probe_forward_tol;
                if (probe_reduced && probe_basis.reduces() && seam_tol > 0.0 &&
                    !(probe_bound <= seam_tol)) {
                    probe_reduced = false;
                    probe = probe_unreduced; // as reduce() leaves it when it fails
                }
#endif
            }
            if (!probe_reduced) {
                ++out.equality_basis.warm_probe_refusals;
                ++out.equality_basis.lift_refusals;
            }
            matches = detail::structural_hash(probe) == warm.structure_hash;
        }
    }
    return matches;
}

bool SqpSolverImpl::ingest_warm_point(SolveState &st, AssemblyEvalSeam &seam, const Vec &x0,
                                      const detail::SqpWarmState &warm, const Vec &warm_point) {
    SqpResult &out = st.record.out;
    detail::ProblemScaling &solve_scaling = st.solve_scaling;
    StartLevel &resolved_level = st.resolved_level;
    Vec &x = st.iterate.x;
    Vec &lambda_e = st.iterate.lambda_e;
    Vec &lambda_i = st.iterate.lambda_i;
    QpSolution &seed = st.subproblem.seed;
    bool &have_seed = st.subproblem.have_seed;
    bool &crash_pending = st.subproblem.crash_pending;
    double &delta = st.iterate.delta;
    double &last_dual_mu = st.record.last_dual_mu;
    double &ssn_prox_ingested = st.subproblem.ssn_prox_ingested;
    const Index n = seam.n();

    // `warm_ingest`: the point, the multipliers and, if it says anything, the working set are taken
    // over, from kSeeded up. `warm_state_ingest`: also what was measured on the problem of the
    // earlier solve (the radius, the proximal weight, the funnel width, the full steps), from kWarm
    // up.
    bool warm_ingest = resolved_level != StartLevel::kCold;
    // Not with scaled rows or objective: a funnel width bounds a sum of row violations weighted by
    // the row factors of its solve, and no single factor turns that into the sum for other weights.
    // The factorization of a kHot start is not held back here: the active-set engine compares the
    // values of the matrices before it uses one.
    const bool warm_state_ingest =
        static_cast<int>(resolved_level) >= static_cast<int>(StartLevel::kWarm) &&
        !solve_scaling.active;
    st.warm_state_ingest = warm_state_ingest;
    out.counters.diagnostics.n_seeded = resolved_level == StartLevel::kSeeded ? 1 : 0;

    x = warm_ingest ? warm_point : x0;
    lambda_e = warm_ingest ? warm.lambda_e : Vec::Zero(seam.me());
    lambda_i = warm_ingest ? warm.lambda_i : Vec::Zero(seam.mi());
    // A warm start has its multipliers in the caller's units (see `finish`). Into those of the
    // solve: lambda~_j = sf * lambda_j / s_j, the map of problem_scaling.h. This layer scales rows
    // and objective, no variables, so x stays.
    if (warm_ingest && solve_scaling.active) {
        if (lambda_e.size() == solve_scaling.eq_rows.size()) {
            lambda_e =
                (lambda_e.array() * solve_scaling.obj / solve_scaling.eq_rows.array()).matrix();
        }
        if (lambda_i.size() == solve_scaling.ineq_rows.size()) {
            lambda_i =
                (lambda_i.array() * solve_scaling.obj / solve_scaling.ineq_rows.array()).matrix();
        }
    }

    // The working set of the warm start is the seed offered to the first subproblem. seed.x is 0,
    // the centre of the trust region.
    //
    // At kSeeded an empty working set means that nothing is known, not that nothing is active
    // (`StartLevel::kSeeded`): it is not taken over as a seed. From kWarm up an empty set is
    // offered as it is.
    if (warm_ingest) {
        const bool hint_is_empty = resolved_level == StartLevel::kSeeded &&
                                   warm.qp_working_set.active_ineq().empty() &&
                                   warm.qp_working_set.num_free() == n;
        if (!hint_is_empty) {
            seed.x = Vec::Zero(n);
            seed.bound_state = warm.qp_working_set.bound_state();
            seed.ineq_active.assign(static_cast<std::size_t>(seam.mi()), false);
            for (Index row : warm.qp_working_set.active_ineq()) {
                seed.ineq_active[static_cast<std::size_t>(row)] = true;
            }
            have_seed = true;
            if (resolved_level == StartLevel::kSeeded) {
                out.counters.diagnostics.ip_activity_inferred =
                    static_cast<Index>(warm.qp_working_set.active_ineq().size());
            }
        }
    }

    // Only marked here: the crash basis is read off the data of a subproblem. None beside a working
    // set that was taken over.
    crash_pending = opts_.advanced.crash_basis && !have_seed;

    // Not from a seeded start: a radius is a length in the variables of one problem. A negative one
    // means that none was stored.
    delta = opts_.trust_region_initial;
    if (warm_state_ingest && warm.tr_radius >= 0.0) {
        delta = std::clamp(warm.tr_radius, opts_.trust_region_min, opts_.trust_region_initial);
    }
    // The same holds for the proximal weight, which was found on the subproblems of one model. It
    // is consumed by the first subproblem that reaches the semismooth-Newton engine, if one does.
    ssn_prox_ingested =
        (opts_.advanced.ssn_proximal_carry && warm_state_ingest && warm.has_prox_center)
            ? warm.prox_sigma
            : 0.0;

    last_dual_mu = opts_.qp.dual_regularization;
    return warm_ingest;
}

void SqpSolverImpl::evaluate_start(SolveState &st, AssemblyEvalSeam &seam, const Vec &x0,
                                   bool warm_ingest) {
    SqpResult &out = st.record.out;
    detail::ProblemScaling &solve_scaling = st.solve_scaling;
    StartLevel &resolved_level = st.resolved_level;
    Vec &x = st.iterate.x;
    Vec &lambda_e = st.iterate.lambda_e;
    Vec &lambda_i = st.iterate.lambda_i;
    NlpEval &ev = st.iterate.ev;
    bool &have_seed = st.subproblem.have_seed;
    bool &crash_pending = st.subproblem.crash_pending;

    // The first convergence test reads the gradient and both Jacobians, so the values alone would
    // not do.
    try {
        ev = seam.eval_full(x, lambda_e, lambda_i);
    } catch (const EvaluationError &e) {
        // A start point that the model cannot evaluate is reported to the caller as the exception
        // (core/errors.h), also where it came with a warm start. The start of a restoration phase
        // is chosen by the solver: the phase ends as at a value that is not finite
        // (kNonFiniteStart), and the solve that asked for it reads that.
        if (!is_restoration_sub_driver_) {
            throw;
        }
        st.iterate.derivative_failure =
            std::string("EvaluationError in the model evaluation: ") + e.what();
        ev = unevaluable_bundle(seam);
    }
    ++out.counters.evals_full;

    // After a warm start the convergence test runs before this solve has solved a subproblem of its
    // own. The multiplier of an inequality that was active in the earlier solve and is satisfied
    // with room to spare here could still cancel the gradient, and the point would look stationary
    // by a multiplier that does not belong to it. So it is set to 0. In the units of the solve, a
    // row with a finite cI_j <= feasibility_tol then has |lambda_i(j) * cI_j| <= feasibility_tol *
    // |lambda_i(j)|. A NaN in cI compares false and stays, for the test of finite values to find.
    if (warm_ingest) {
        for (Index j = 0; j < seam.mi(); ++j) {
            if (ev.ci(j) < -opts_.common.feasibility_tol) {
                lambda_i(j) = 0.0;
            }
        }
    }

    // After the loop above, because a wrong sign in a row that is satisfied with room to spare must
    // not throw the start away. Only at kSeeded: from kWarm up the sign is a demand on the warm
    // start (sqp_warm_state.h), not tested here. No multiplier is a NaN (`warm_ingest_allowed`).
    if (resolved_level == StartLevel::kSeeded) {
        bool degrade_to_cold = false;
        for (Index j = 0; j < seam.mi(); ++j) {
            if (lambda_i(j) >= 0.0) {
                continue;
            }
            if (lambda_i(j) >= -kSeededDualClampTol) {
                lambda_i(j) = 0.0;
                ++out.counters.diagnostics.seeded_clamped;
            } else {
                degrade_to_cold = true;
                break;
            }
        }
        if (degrade_to_cold) {
            // The point, the multipliers, the seed and the counts are put back, and the solve goes
            // on from x0. The radius, the funnel width, the full steps and the proximal weight need
            // nothing: a seeded start brings none. Not undone is `ipqp_staged_seed_`. It costs one
            // more full evaluation, as the signs could only be judged after the one at the warm
            // point, and where rows are scaled a second one for the factors.
            resolved_level = StartLevel::kCold;
            out.counters.start_level_used = StartLevel::kCold;
            out.counters.diagnostics.n_seeded = 0;
            out.counters.diagnostics.seeded_clamped = 0;
            out.counters.diagnostics.ip_activity_inferred = 0;
            warm_ingest = false;
            x = x0;
            lambda_e = Vec::Zero(seam.me());
            lambda_i = Vec::Zero(seam.mi());
            have_seed = false;
            crash_pending = opts_.advanced.crash_basis;
            // Factors that were read at the warm point are read again at x0, from the unscaled
            // seam.
            seam.install_scaling(detail::ProblemScaling{});
            out.counters.evals_full += this->install_solve_scaling(seam, x);
            solve_scaling = seam.scaling();
            ev = seam.eval_full(x, lambda_e, lambda_i);
            ++out.counters.evals_full;
        }
    }
}

// --- the checks of a warm start that need no problem ---

// Called for a `WarmStart` by `solve_from_entry`. Lengths and key are checked against the problem
// in `consume_payload`. A `SqpWarmState` does not pass here: its test is `warm_ingest_allowed`,
// which refuses nothing and lets the solve start cold.

// The point and the bound multipliers are both stated over the declared variables. Both may be
// empty: then only multipliers of the rows are handed in, and the x0 of the call is the point.
// Bound multipliers without a point are refused, for they belong to a point that is not named.
void require_consistent_core(const WarmStart &data) {
    if (detail::WarmStartAccess::primal(data).size() !=
        detail::WarmStartAccess::bound(data).size()) {
        throw std::invalid_argument(fmt::format(
            "SqpSolver::solve: warm-start block primal_ holds {0} entries but "
            "bound_lmults_ holds {1}; both are stated over the DECLARED variables and must be "
            "EITHER BOTH EMPTY (the multipliers-only seed, whose start is this call's own x0) OR "
            "ONE LENGTH -- one bound price per variable",
            detail::WarmStartAccess::primal(data).size(),
            detail::WarmStartAccess::bound(data).size()));
    }
}

// Refused with a message: in `warm_ingest_allowed` a bad point or row multiplier would only make
// the start cold, and a bad bound multiplier would not be seen.
void require_finite_core(const WarmStart &data) {
    const auto check = [](const char *block, const Vec &v) {
        if (!v.allFinite()) {
            throw std::invalid_argument(
                fmt::format("SqpSolver::solve: warm-start block {0} holds a non-finite "
                            "value; a warm start must name a point and multipliers the next solve "
                            "can start from",
                            block));
        }
    };
    check("primal_", detail::WarmStartAccess::primal(data));
    check("eq_lmults_", detail::WarmStartAccess::eq(data));
    check("iq_lmults_", detail::WarmStartAccess::iq(data));
    check("bound_lmults_", detail::WarmStartAccess::bound(data));
}

// The extension of the interior-point engine, if there is one, must be readable and fit the blocks
// beside it. A warm start without one, or with extensions of other tags only, passes. Whether it
// fits the problem is the question of the declaration key (`consume_payload`). `to_sqp_warm_state`
// checks the lengths again; here the message names the call.
void validate_staged_polish(const WarmStart &data) {
    const WarmExtension *extension = nullptr;
    try {
        extension = find_ipm_polish(data);
    } catch (const std::invalid_argument &error) {
        throw std::invalid_argument(
            fmt::format("SqpSolver::solve: the warm-start payload's extension list "
                        "could not be read -- {0}",
                        error.what()));
    }
    if (extension == nullptr) {
        return;
    }

    IpmPolishData polish;
    try {
        polish = deserialize_ipm_polish(extension->payload);
    } catch (const std::invalid_argument &error) {
        throw std::invalid_argument(
            fmt::format("SqpSolver::solve: the warm-start payload carries a \"{0}\" "
                        "extension whose payload could not be read -- {1}",
                        kIpmPolishTag, error.what()));
    }

    const auto check_size = [](const char *block, Index held, Index core) {
        if (held != core) {
            throw std::invalid_argument(fmt::format(
                "SqpSolver::solve: the warm-start payload's \"{0}\" extension holds {1} "
                "entries in {2} but the core block beside it holds {3} -- the extension is stated "
                "over the same DECLARED problem, at exactly its dimensions",
                kIpmPolishTag, held, block, core));
        }
    };
    // Without a point there is no block of this length to compare with. The extension is not used
    // then (`consume_payload`), but the tests of its values below run all the same.
    if (detail::WarmStartAccess::primal(data).size() != 0) {
        check_size("the lower-bound multiplier block", polish.z_lower.size(),
                   detail::WarmStartAccess::primal(data).size());
        check_size("the upper-bound multiplier block", polish.z_upper.size(),
                   detail::WarmStartAccess::primal(data).size());
    }
    check_size("the inequality-value block", polish.iq_values.size(),
               detail::WarmStartAccess::iq(data).size());

    const auto check_finite = [](const char *block, const Vec &v) {
        if (!v.allFinite()) {
            throw std::invalid_argument(fmt::format(
                "SqpSolver::solve: the warm-start payload's \"{0}\" extension holds a "
                "non-finite value in {1}; the crossover's activity rule compares these against "
                "each other and would certify nothing at all",
                kIpmPolishTag, block));
        }
    };
    check_finite("the lower-bound multiplier block", polish.z_lower);
    check_finite("the upper-bound multiplier block", polish.z_upper);
    check_finite("the inequality-value block", polish.iq_values);

    // Both blocks are multipliers in size, never negative. The inequality values have a sign (cI(x)
    // <= 0 at a feasible point). A negative entry would not be found later: the crossover takes
    // that side of the bound for not active (`from_interior_point`). After the test for finite
    // values, because a NaN compares false here. `polish.mu` is not tested:
    // `build_ipqp_staged_seed` makes no seed from one that is not finite.
    const auto check_nonnegative = [](const char *block, const Vec &v) {
        for (Index i = 0; i < v.size(); i++) {
            if (v[i] < 0.0) {
                throw std::invalid_argument(fmt::format(
                    "SqpSolver::solve: the warm-start payload's \"{0}\" extension holds "
                    "a NEGATIVE value in {1} at index {2} ({3}); both bound-dual blocks are "
                    "prices, stated non-negative at every coordinate -- a negative entry is a "
                    "corrupt value, not a hand-off the crossover can infer activity from",
                    kIpmPolishTag, block, i, v[i]));
            }
        }
    };
    check_nonnegative("the lower-bound multiplier block", polish.z_lower);
    check_nonnegative("the upper-bound multiplier block", polish.z_upper);
}

// --- the checks of a warm start that need the problem, and its translation ---

detail::SqpWarmState SqpSolverImpl::consume_payload(const AssemblyEvalSeam &seam,
                                                    const NlpModelAssembly &nlp_assembly,
                                                    const Vec &x0, const WarmStart &data) {
    // Nothing may stay from the solve before.
    ipqp_staged_seed_.reset();
    payload_polish_ignored_ = 0;

    // Whether only multipliers of the rows are handed in; the bound multipliers are empty then too
    // (`require_consistent_core`).
    const bool multipliers_only = detail::WarmStartAccess::primal(data).size() == 0;

    const AssemblyDeclaration &declaration = nlp_assembly.declaration();

    // Without the rows that a treatment of fixed variables adds: they are not declared, and the key
    // leaves them out too (`declaration_identity_digest`).
    const Index declared_eq = declaration.equality_rows - declaration.fixing_rows;

    const auto check_size = [](const char *block, Index held, Index declared) {
        if (held != declared) {
            throw std::invalid_argument(fmt::format(
                "SqpSolver::solve: warm-start payload block {0} holds {1} entries but the "
                "problem this solve binds declares {2} -- every block of the currency is stated "
                "over the DECLARED problem, at exactly its dimensions",
                block, held, declared));
        }
    };
    check_size("eq_lmults_", detail::WarmStartAccess::eq(data).size(), declared_eq);
    check_size("iq_lmults_", detail::WarmStartAccess::iq(data).size(), seam.mi());
    if (!multipliers_only) {
        check_size("primal_", detail::WarmStartAccess::primal(data).size(), seam.n());
        check_size("bound_lmults_", detail::WarmStartAccess::bound(data).size(), seam.n());
    }

    // After the lengths, because the message about a length says more. The key of the declaration
    // and not that of the layout (`ModelStructureKey`), which also covers the partition count and
    // the order of the claims: those can differ between two engines on the same problem.
    const DeclarationKey live = declaration_key(declaration);
    if (!(detail::WarmStartAccess::key(data) == live)) {
        // The dimensions first: with another number of variables the digest of the bounds usually
        // differs as well, and says nothing about the bounds.
        const char *moved =
            detail::WarmStartAccess::key(data).declaration_digest != live.declaration_digest
                ? "the declared dimensions differ (variables, equality rows with any "
                  "fixed-variable treatment's own rows subtracted, or inequality rows)"
                : "the declared bound structure differs (which variable bounds are finite, or "
                  "which variables are fixed); the declared dimensions are the same";
        throw std::invalid_argument(fmt::format(
            "SqpSolver::solve: the warm-start payload was taken under declaration key {0:#x} but "
            "the problem this solve binds keys {1:#x} -- the value describes a different declared "
            "problem: {2}. The payload is refused rather than silently dropped -- in EVERY qp_mode "
            "-- so re-export against the current declaration.",
            detail::WarmStartAccess::key(data).digest(), live.digest(), moved));
    }

    // Built from `data` itself: `to_sqp_warm_state` keeps only the difference of the two bound
    // multipliers, from which the pair cannot be got back. Without a point no seed is made.
    if (opts_.qp_mode == QpMode::kIpqp && !multipliers_only) {
        ipqp_staged_seed_ = build_ipqp_staged_seed(data, seam.n(), seam.me(), seam.mi());
    }

    // The crossover finds the active set from the multipliers, the inequality values and the bounds
    // of this problem. Without a point the extension is not used, only counted: its values belong
    // to the point it was exported at, and this solve starts at x0.
    if (find_ipm_polish(data) != nullptr) {
        if (!multipliers_only) {
            return detail::to_sqp_warm_state(data, seam.lower(), seam.upper(), live);
        }
        ++payload_polish_ignored_;
    }

    // The blocks as they are, with x0 for a point that is missing. No working set is guessed: the
    // data say nothing about one. The arrays of the activity have their full length and are 0,
    // which is read as "nothing known" (sqp_warm_state.h). The hash stays 0, since these data know
    // no matrices: that limits the level to kSeeded.
    detail::SqpWarmState warm;
    warm.x = multipliers_only ? x0 : detail::WarmStartAccess::primal(data);
    warm.lambda_e = detail::WarmStartAccess::eq(data);
    warm.lambda_i = detail::WarmStartAccess::iq(data);
    // Filled so that `warm` is complete; no multiplier is taken over from it.
    warm.z = multipliers_only ? Vec(Vec::Zero(seam.n())) : detail::WarmStartAccess::bound(data);
    warm.ineq_active.assign(static_cast<std::size_t>(seam.mi()), 0);
    warm.bound_active.assign(static_cast<std::size_t>(seam.n()), 0);
    warm.qp_working_set = WorkingSet(seam.n(), seam.mi());
    warm.structure_hash = 0;
    warm.valid = true;
    return warm;
}

// --- the scaling of the solve ---

// The map and the rule: detail/model/problem_scaling.h. The seam applies the factors. The
// restoration phase chooses none of its own (`set_phase_options`).

Index SqpSolverImpl::install_solve_scaling(AssemblyEvalSeam &seam, const Vec &x0) const {
    // `force_row_scaling_`: the automatic column scaling is in force, which scales rows and
    // objective too.
    if (!opts_.row_scaling && !force_row_scaling_) {
        // The seam keeps the scaling it was made with: none.
        return 0;
    }
    // The rule needs the gradient and both Jacobians as they are without factors: the seam is
    // unscaled here.
    const NlpEval at_x0 = seam.eval_full(x0, Vec(), Vec());
    detail::ScalingRule rule;
    rule.max_gradient = opts_.scaling_max_gradient;
    rule.factor_limit = opts_.scaling_factor_max;
    // Scaling that the caller did not ask for may shrink the objective but not enlarge it: that
    // would tighten the tolerance the caller has set (problem_scaling.h).
    rule.amplify_objective = opts_.row_scaling;
    seam.install_scaling(detail::compute_problem_scaling(at_x0.grad, at_x0.Je, at_x0.Ji, rule));
    return 1;
}

// Moves x0 into the bounds, min(max(x, l), u) for each component, and returns how many lay outside.
// Called by `solve_impl` where `project_start_point` is set; x0 was found finite before. Where no
// component is outside `projected` is not written, and the solve uses x0 itself.
Index move_start_into_bounds(const AssemblyEvalSeam &seam, const Vec &x0, Vec &projected) {
    const Index n = seam.n();
    const Vec &lo = seam.lower();
    const Vec &up = seam.upper();
    if (lo.size() != n || up.size() != n) {
        throw std::logic_error(fmt::format(
            "SqpSolver::solve: the seam's materialized box is {} / {} rows against n = {}; the "
            "start-point projection reads the box the seam laid, and it is n-sized by "
            "construction",
            lo.size(), up.size(), n));
    }
    // Counted on the point, not on what the projection changes (`start_point_clamps`).
    Index outside = 0;
    for (Index i = 0; i < n; ++i) {
        if (x0[i] < lo[i] || x0[i] > up[i]) {
            ++outside;
        }
    }
    if (outside > 0) {
        projected = x0.cwiseMax(lo).cwiseMin(up);
    }
    return outside;
}

} // namespace hven::detail
