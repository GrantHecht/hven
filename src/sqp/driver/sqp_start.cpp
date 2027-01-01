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

// ---------------------------------------------------------------------------
// THE PRE-LOOP SETUP, lifted OUT of `solve_impl_body` whole.
//
// It initialises the caller`s `SolveState` IN PLACE -- every write below lands
// in `st`, through the reference names this function knows the members by, and
// no copy of the state exists at any point. The order of the computation is
// unchanged from when it was inline, and it is load-bearing: the scaling is
// installed after every argument refusal and before every evaluation, the warm
// probe runs before the ingest it gates, the ingest runs before the first
// `eval_full`, and the seeded degrade-to-cold undoes the ingest by re-running
// that evaluation.
//
// The members it does NOT touch carry their initial values as default member
// initialisers on `SolveState` itself, where a reader can see them all at once
// rather than hunting them out of 650 lines of setup.
// ---------------------------------------------------------------------------
void SqpSolverImpl::prepare_solve(SolveState &st, AssemblyEvalSeam &seam, const Vec &x0,
                                  const detail::SqpWarmState &warm,
                                  std::unique_ptr<GlobalizationStrategy> strategy) {
    // POINTER IDENTITY, taken first: `full_step_funnel` will aim at this object.
    st.globalization.strategy = std::move(strategy);

    // The names this function knows the state by. ALIASES, not copies -- there
    // is one instance and it is `st`.
    SqpResult &out = st.record.out;
    // The experimental counters this solve's configuration owns (restoration's sub-driver solves
    // through the same body, so its store is activated by its own configuration).
    detail::activate_experimental_counters(out.counters.diagnostics.experimental, experimental_);
    // The kernel's labels and basis layer go from major to major and not from solve to solve: a
    // second solve on this driver does what the first one did.
    for (const auto &kernel : {kernel_engine_, kernel_rung_engine_}) {
        if (kernel != nullptr) {
            kernel->forget();
        }
    }
#ifdef HVEN_TESTING
    // The SQP-layer probe counter (docs/testing.md, "the registry probe"): one count per solve
    // body under its owner `test.probe`, so a test sees an SQP-only counter a solve writes, and
    // the activation above is the only thing that marks it written.
    if (experimental_.probe) {
        ++detail::exp_slot(out.counters.diagnostics.experimental,
                           detail::experimental_counter_slot(4294967271u));
    }
#endif
    NlpEval &ev = st.iterate.ev;

    const Index n = seam.n();
    st.n = n;

    // Read once, here, rather than at each of the three sites below
    // that branch on it -- the mode cannot change during a solve, and
    // one named bool keeps "is this an SSN solve" from being three
    // independently maintained expressions.
    st.ssn_mode = opts_.qp_mode == QpMode::kSsn;
    // ... and the same read for the interior-point tier. TWO NAMED BOOLS, not one mode
    // variable: `ssn_mode` also gates the adaptive-mu schedule below, and the dispatch itself
    // is an exhaustive `switch` over `opts_.qp_mode` rather than a chain of these.
    const bool ipm_mode = opts_.qp_mode == QpMode::kIpqp;
    // The cross-major carry is scoped to ONE SQP solve,
    // while the engine outlives the solve; dropped here so a second solve on
    // this driver never restarts from the first one's last iterate.
    if (ipm_mode && ipqp_engine_ != nullptr) {
        ipqp_engine_->reset_warm_carry();
    }
    // The proximal EXPORT accumulator, cleared per solve so nothing leaks
    // from a previous solve() call on this same driver. See the members.
    ssn_prox_sigma_out_ = 0.0;
    ssn_prox_center_sigma_out_ = 0.0;
    ssn_prox_center_x_out_ = Vec();
    ssn_prox_center_lambda_out_ = Vec();

    Vec warm_point;
    resolve_start_level(st, seam, x0, warm, warm_point);
    bool warm_ingest = ingest_warm_point(st, seam, x0, warm, warm_point);
    evaluate_start(st, seam, x0, warm_ingest);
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

void SqpSolverImpl::resolve_start_level(SolveState &st, AssemblyEvalSeam &seam, const Vec &x0,
                                        const detail::SqpWarmState &warm, Vec &warm_point) {
    SqpResult &out = st.record.out;
    detail::ProblemScaling &solve_scaling = st.solve_scaling;
    StartLevel &resolved_level = st.resolved_level;

    // WARM-START INGEST.
    //
    // Resolves the level `warm` actually earns and, on a kSeeded-or-above
    // resolution, computes the ingested x/duals/seed this solve starts
    // from. THE RULE:
    //
    //   warm.valid == false                -> kCold (nothing trusted).
    //   valid, DIMENSIONS INCOMPATIBLE      -> kCold. x against n,
    //                                         lambda_e/lambda_i against
    //                                         me()/mi(), and
    //                                         qp_working_set's own (n, mi)
    //                                         shape. Nothing in the object
    //                                         can be read at all, so there
    //                                         is nothing to seed with.
    //   valid, sized, NON-FINITE            -> kCold. Any NaN/Inf in the
    //                                         three ingested vectors. This
    //                                         is the caller-input rule x0
    //                                         itself is held to at the top
    //                                         of this function, applied to
    //                                         the other route the same
    //                                         values can arrive by -- with
    //                                         a DEGRADATION rather than a
    //                                         throw, because a `warm`
    //                                         object is documented as safe
    //                                         to feed back even when stale
    //                                         (start_level.h).
    //   valid, sized, finite, HASH USELESS  -> kSeeded
    //     (0 sentinel, or a mismatch)         ("trusts values,
    //                                         not provenance") --
    //                                         start_level.h's StartLevel
    //                                         note has the exact take/
    //                                         refuse list, and THE SEEDED
    //                                         LEVEL below has this
    //                                         function's half of it. The
    //                                         0 sentinel reaches here from
    //                                         mesh_transfer.h and
    //                                         from_interior_point, which
    //                                         have no model of THIS
    //                                         solve's to hash and say so
    //                                         by contract; no VALID exit
    //                                         of THIS driver emits one
    //                                         (make_warm_start hashes the
    //                                         laid structure when no
    //                                         subproblem was built), and the
    //                                         driver's one
    //                                         remaining 0, the unevaluable
    //                                         start point, is caught by
    //                                         the `warm.valid` line above
    //                                         and never gets here. Either
    //                                         way a stale or foreign `warm`
    //                                         still never throws, and still
    //                                         never authorizes reuse of a
    //                                         factorization built on
    //                                         another matrix -- it now
    //                                         contributes its values
    //                                         instead of nothing.
    //   valid, hash match, warm.hot == null  -> kWarm.
    //   valid, hash match, warm.hot != null  -> kHot, TENTATIVELY (see the
    //                                         note below this block).
    //   SqpOptions::common.start_level then CAPS the result (CommonOptions'
    //   note) -- it can only push the level DOWN, never up.
    //
    // THE SEEDED LEVEL, in this function's own terms. `warm_ingest`
    // (x/duals/activity hint) is true from kSeeded up; `warm_state_ingest`
    // (the trust-region radius, the funnel-width re-base, the
    // Kungurtsev-Diehl full-step window) is true only from kWarm up; the
    // hot handle is offered only at kHot. Those three predicates are the
    // whole of the level's behavioural difference, and each refusal has
    // the same one-line justification: a seeded object cannot justify a
    // quantity measured in another problem's units, or a factorization of
    // another problem's matrix, because it cannot say which problem it
    // came from. Its VALUES, by contrast, are exactly as good as whoever
    // produced them -- and the two producers this level exists for
    // (mesh_transfer.h, crossover.h's from_interior_point) produce good
    // ones.
    //
    // THE HASH IS CHECKED AGAINST THE LAID STRUCTURE, WITHOUT A MODEL CALL.
    // detail::structural_hash (walk_engine.h) hashes the SPARSITY PATTERNS of
    // H/Ae/Ai and never a value, and every subproblem publishes its blocks on
    // the patterns the seam laid from the model's declared structures (under
    // kLbfgsDamped H is instead the UNLIFTED diagonal those subproblems carry).
    //
    // ONE CASE NEEDS VALUES. Under the equality basis a solve's subproblems may
    // carry fewer equality rows than were declared, and which rows are retained
    // is read off the Jacobian's values. So where the declared structure does not
    // match and there are equality rows to split, the split is formed at the
    // point this warm solve stands on (warm.x, projected as below) and the
    // reduced structure is compared. That is the point the solve evaluates first
    // in any case: x0, which a warm solve ignores, is not evaluated here.
    //
    // THE PROBE IS SKIPPED ENTIRELY (no comparison and no model call)
    // unless warm.valid, structure_hash != 0, AND every warm field this
    // ingest would use is already dimensionally consistent with `model`
    // -- x against n, lambda_e/lambda_i against me()/mi(), and
    // qp_working_set's own (n, mi) shape. A dimension mismatch (e.g. a
    // stale object carrying a different me()/mi() entirely) is
    // therefore resolved at ZERO extra cost, and this check is
    // additionally the belt-and-braces net against a hash COLLISION on
    // a same-shape-different-structure pair, which the probe's own
    // comparison cannot rule out on dimensions alone.
    //
    // kHot IS TENTATIVE HERE, and corrected after the FIRST subproblem
    // actually runs. This function does not re-derive walk_engine.h's own
    // reuse-eligibility conditions (a)-(e) -- the engine remains the SOLE
    // gate on whether an offered `warm.hot` is actually usable
    // (structural/values hashes, the effective (primal_delta, dual_mu)
    // pair, the seed working set, and the shared object's own generation
    // counter). resolved_level is set to kHot here purely on the same
    // evidence kWarm already uses PLUS `warm.hot != nullptr`; the FIRST
    // major's own engine_->solve() call (below) is what actually offers
    // the handle, and out.counters.start_level_used is corrected down to
    // kWarm right there if that call's own `qs.counters.k0_reused` reads
    // false -- i.e. this field always ends up recording what was OBSERVED
    // to happen, never merely what was offered.
    // THE CEILING SHORT-CIRCUIT: a conjunct duplicating the ceiling block's
    // condition inline, placed first (cheapest -- a pure read, no model method
    // touched) so the probe never runs when the ceiling was always going
    // to discard its answer: opts_.common.start_level == kCold means
    // resolved_level is capped straight back to kCold a few lines below
    // NO MATTER WHAT the probe would have found -- SqpOptions::
    // start_level's own note says as much ("force EVERY solve on this
    // driver ... to behave exactly as the 2-arg one does"). Without this
    // conjunct that solve can pay the probe's model evaluation for a
    // resolved_level the very next statement is going to discard.
    //
    // The condition is split in two across `warm_ingest_allowed` and
    // `probe_is_worth_running` below. `warm_ingest_allowed` carries
    // `valid`, the five size checks and the three finiteness tests; the two
    // conjuncts that are about the PROBE rather than about the object
    // (`structure_hash != 0`, and the ceiling short-circuit) live in
    // `probe_is_worth_running`, because the dimension answer is also needed by
    // the SEEDED gate and the seeded gate cares about neither. The ceiling
    // conjunct is "the ceiling is below kWarm", so a driver capped at kSeeded
    // skips the probe for exactly the reason a kCold-capped one does -- the
    // probe's only possible product is a level the ceiling is about to
    // discard.
    const bool ingest_allowed = warm_ingest_allowed(warm, seam);
    // THE SEEDED GATE: dimensions plus FINITENESS, and nothing else --
    // no hash, no probe, no model evaluation.
    if (ingest_allowed) {
        resolved_level = StartLevel::kSeeded;
    }
    const bool probe_is_worth_running =
        ingest_allowed && warm.structure_hash != 0 &&
        static_cast<int>(opts_.common.start_level) >= static_cast<int>(StartLevel::kWarm);
    // THE WARM POINT'S BOX (v0.2.2): under `project_start_point` the warm x is projected onto the
    // box exactly as x0 is (min(max(x, l), u), componentwise), before the first evaluation, so a
    // warm solve too evaluates nothing outside the bounds. Not counted in start_point_clamps,
    // which is stated against the x0 argument. A point inside its box is untouched.
    if (ingest_allowed) {
        warm_point = warm.x;
        if (opts_.project_start_point && warm_point.size() == seam.lower().size() &&
            warm_point.size() == seam.upper().size() &&
            ((warm_point - seam.lower()).minCoeff() < 0.0 ||
             (seam.upper() - warm_point).minCoeff() < 0.0)) {
            warm_point = warm_point.cwiseMax(seam.lower()).cwiseMin(seam.upper());
        }
    }
    // THE SCALING FACTORS, decided here: after every argument refusal this
    // function makes (so the layer never changes which message a bad call gets)
    // and before any evaluation the loop makes (so no moment is ever served at
    // a different scale from another). They are read at the point the solve
    // stands on -- the warm point of an ingested object, else x0 -- so a warm
    // solve does not evaluate the x0 it ignores. The one extra derivative
    // evaluation it may spend is charged like any other. Inert and free at the
    // shipped default, where it neither evaluates nor installs anything.
    out.counters.evals_full += this->install_solve_scaling(seam, ingest_allowed ? warm_point : x0);
    // A COPY, and NOT a reference into the seam: `finish` puts the seam back to
    // the identity for the length of one evaluation, and a reference would alias
    // the member being overwritten. Empty and free when the solve is unscaled --
    // both factor blocks are then empty vectors.
    solve_scaling = seam.scaling();
    if (probe_is_worth_running) {
        const bool matches = warm_structure_matches(st, seam, warm, warm_point);
        if (matches) {
            resolved_level = warm.hot != nullptr ? StartLevel::kHot : StartLevel::kWarm;
        }
    }
    // A CEILING, never a floor (SqpOptions::common.start_level's own note).
    if (static_cast<int>(opts_.common.start_level) < static_cast<int>(resolved_level)) {
        resolved_level = opts_.common.start_level;
    }
    out.counters.start_level_used = resolved_level;
    // IGNORED AND COUNTED, as the interior-point engine's kCold rung.
    out.counters.payload_ignored =
        (warm.valid && opts_.common.start_level == StartLevel::kCold) ? 1 : 0;
}

// The warm-start ingest gate, shared by resolve_start_level and solve_column_scaled.
bool SqpSolverImpl::warm_ingest_allowed(const detail::SqpWarmState &warm,
                                        const AssemblyEvalSeam &seam) const {
    // FINITENESS GATES EVERY INGEST ROUTE, not just the seeded one. SqpWarmState
    // is an aggregate with public fields: a hand-assembled or
    // foreign-solver object can carry warm.x(0) = NaN and a structure_hash
    // that matches, resolve kWarm, and be ingested -- which would contradict
    // solver_counters.h's documented contract that a non-finite ingested
    // vector resolves kCold unconditionally. The three conjuncts sit in
    // `warm_ingest_allowed` so the seeded gate and the probe gate share one
    // answer, which is what that contract says. The three vectors tested are
    // exactly the three that are ingested; `z` is not (this ingest never
    // reads it), and `tr_radius`/`funnel_width` are guarded by their own
    // `>= 0.0` tests, which a NaN fails.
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

    // THE CURVATURE BLOCK'S PATTERN: the laid Hessian's, or under kLbfgsDamped the
    // diagonal on the structural variables that the solve's subproblems carry.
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
        // THE VALUES AND THE JACOBIANS, and nothing else: the split reads Je and the
        // projection be, so no gradient and no Hessian is asked for.
        NlpEval probe_ev = seam.eval_nlp_values(warm_point);
        ++out.counters.diagnostics.evals_values;
        // The Jacobians-alone moment: the two Jacobian calls this block needs,
        // in one request that names exactly them (see the seam's
        // jacobians_only).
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
            // A refused split (kLift) or a refused projection leaves the probe
            // unreduced; its hash then degrades the level. Counted, never silent
            // (SqpEqualityBasisReport::warm_probe_refusals).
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
                    probe = probe_unreduced; // reduce()'s own failure contract: qp untouched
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

    // THE TWO INGEST PREDICATES. `warm_ingest` means "the values were taken"
    // and is true from kSeeded up. `warm_state_ingest` carries what a seeded
    // object may not claim: the globalization/regularization state gated at
    // kWarm and above. NOT const: THE SEEDED DUAL CLAMP below can degrade a
    // kSeeded resolution to kCold after the fact, and this predicate must
    // follow.
    bool warm_ingest = resolved_level != StartLevel::kCold;
    // THE STATE CARRY IS REFUSED ON A SCALED SOLVE. None of the four
    // things this predicate gates -- the funnel width, the two regularization
    // parameters, the hot factorization -- has a defined image under the layer's
    // map: a funnel width bounds max_j |s_j c_j|, which no scalar recovers from
    // max_j |c_j|, and a hot factorization is a factorization of a DIFFERENT KKT
    // matrix. A scaled solve therefore takes the values and declines the state.
    const bool warm_state_ingest =
        static_cast<int>(resolved_level) >= static_cast<int>(StartLevel::kWarm) &&
        !solve_scaling.active;
    st.warm_state_ingest = warm_state_ingest;
    out.counters.diagnostics.n_seeded = resolved_level == StartLevel::kSeeded ? 1 : 0;

    // The warm point is projected above; `warm_ingest` implies `ingest_allowed`.
    x = warm_ingest ? warm_point : x0;
    lambda_e = warm_ingest ? warm.lambda_e : Vec::Zero(seam.me());
    lambda_i = warm_ingest ? warm.lambda_i : Vec::Zero(seam.mi());
    // THE SCALING LAYER'S INGEST BOUNDARY, and it is exactly these two vectors. Every
    // SqpWarmState this driver emits carries CALLER-scale multipliers (see
    // `finish`), so a scaled solve must map them into its own units before
    // adopting them -- lambda~_j = sf * lambda_j / s_j, the CALLER->ENGINE
    // direction of problem_scaling.h's multiplier map. `x` is untouched because
    // no variable was scaled, and `warm.z` is not ingested on this path at all.
    //
    // NOTHING ABOVE THIS LINE NEEDED THE MAP: the dimension conjuncts, the
    // finiteness gates and the structural-hash probe are all scale-invariant --
    // the probe hashes a SPARSITY PATTERN, which a positive diagonal scaling
    // cannot change.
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

    // AN INGEST SEEDS THE ENGINE'S WORKING SET from warm.qp_working_set,
    // through the SAME seed path every other major uses
    // (engine_->solve(qp, seed, overrides), below) -- never a bespoke
    // ingestion. seed.x is ZEROED for exactly the reason the WARM
    // SEEDING note gives for every other seed: the trust region
    // centers on p = 0, not on a remembered primal point. A seeded
    // bound/row that no longer fits the FIRST subproblem's own window
    // is silently dropped by walk_engine.h's WINDOW-CONSISTENCY RULE --
    // this ingest leans on that rule rather than duplicating it.
    //
    // AT kSeeded AN EMPTY HINT IS NO HINT, BY RULE. sqp_warm_state.h's own field notes
    // say an ALL-ZERO ineq_active/bound_active means "no activity was
    // attributed", NOT "nothing is active" -- a solve that built no
    // subproblem has no QpSolution to read activity off, and a mesh
    // transfer of such an object propagates the same emptiness. At kWarm
    // and kHot that distinction has never mattered, because the object's
    // provenance is confirmed and an empty working set is still THAT
    // solve's answer; at kSeeded it does, because the seeded level is
    // precisely where objects with nothing to say about activity arrive.
    // So: a kSeeded object whose working set pins no row and no bound is
    // treated as carrying NO activity hint at all, and the first subproblem
    // is left unseeded -- which in turn re-arms SqpOptions::crash_basis
    // below, since a cold-quality activity guess derived from the real
    // first linearization is strictly better information than an empty
    // one. A kSeeded object that DOES carry a hint suppresses the crash
    // basis exactly as a kWarm one does. At every other resolution
    // `!have_seed` below equals `!warm_ingest`: at kWarm/kHot `have_seed`
    // is unconditionally true, at kCold unconditionally false.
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
            // The hint's own size, counted at kSeeded only
            // (SqpCounters::diagnostics.ip_activity_inferred says why, and why the
            // bound half is not folded in). Write-only: nothing below
            // reads it, so this line cannot move a trajectory.
            if (resolved_level == StartLevel::kSeeded) {
                out.counters.diagnostics.ip_activity_inferred =
                    static_cast<Index>(warm.qp_working_set.active_ineq().size());
            }
        }
    }

    // THE CRASH BASIS (SqpOptions::crash_basis). Armed here and consumed at
    // the FIRST subproblem below, where `qp` exists and the seed can be
    // read off it without a model evaluation (see crash_basis_seed's own
    // note). Armed ONLY when no working-set seed was ingested --
    // `!have_seed` is exactly that condition. It can never displace,
    // reorder or interact with an ingested working set (the two are
    // mutually exclusive by construction), nor with the B-1 clear or the
    // zero-major hand-off.
    crash_pending = opts_.advanced.crash_basis && !have_seed;

    // THE RADIUS, and the two pieces of loop state that go with it: the
    // consecutive-rejection count at the CURRENT iterate (the funnel's
    // kRestore gate reads it -- funnel.h conjunct (e)) and the
    // subproblem itself, which is rebuilt only when the iterate MOVES.
    // kWarm INGEST: warm.tr_radius clamped to [opts_.trust_region_min, opts_.trust_region_initial]
    // -- warm.tr_radius < 0 is sqp_warm_state.h's own "never populated"
    // sentinel and is treated as absent (opts_.trust_region_initial stands, exactly as
    // on a cold solve). `warm_state_ingest`, NOT `warm_ingest`: a radius is
    // a step scale on a SPECIFIC problem's variables, so a seeded object --
    // which cannot say which problem it came from -- may not set it. Note
    // mesh_transfer.h DOES carry a radius and argues correctly that a
    // radius is mesh-invariant; that argument is about the transfer, and
    // the refusal here is about provenance, so the two do not conflict.
    delta = opts_.trust_region_initial;
    if (warm_state_ingest && warm.tr_radius >= 0.0) {
        delta = std::clamp(warm.tr_radius, opts_.trust_region_min, opts_.trust_region_initial);
    }
    // THE PROXIMAL CARRY, INGESTED. `warm_state_ingest`, NOT `warm_ingest`,
    // and for exactly the reason the radius immediately above uses it: a
    // proximal level is a statement about how hard ONE model's subproblems
    // were, so an object that cannot say which model it came from may not
    // set it. That puts this behind the same hash gate as every other state
    // field -- sqp_warm_state.h's `prox_sigma` note states the rule from the
    // other side.
    //
    // SPENT ONCE, at the first SSN subproblem (see its consumption site).
    // It is read even at `qp_mode == QpMode::kWalk` -- reading a double
    // costs nothing and nothing at kWalk ever consumes it -- so this line
    // needs no mode gate to be inert there.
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

    // ONE model evaluation per ITERATE, shared by the convergence test and
    // the subproblem (see NlpEval). After the first, every iterate's
    // evaluation is the TRIAL evaluation of the step that reached it.
    //
    // FULL, NOT VALUES-ONLY: this `ev` feeds the B-1 gate's
    // stationarity computation below (which needs Je/Ji), the first
    // convergence test (same), and the first subproblem (H/Je/Ji).
    try {
        ev = seam.eval_full(x, lambda_e, lambda_i);
    } catch (const EvaluationError &e) {
        // THE START POINT OF A CALLER'S SOLVE propagates it (core/errors.h). A restoration
        // sub-solve's start is the engine's own choice: the sub-solve ends there as at a
        // non-finite value (kNonFiniteStart), and the solve that asked for it reads that exit.
        if (!is_restoration_sub_driver_) {
            throw;
        }
        st.iterate.derivative_failure =
            std::string("EvaluationError in the model evaluation: ") + e.what();
        ev = unevaluable_bundle(seam);
    }
    ++out.counters.evals_full;

    // B-1 REPAIR. Clear every ingested lambda_i whose row is not
    // GEOMETRICALLY ACTIVE at the ingested x, so that the convergence
    // test below -- which runs before this solve has any subproblem of
    // its own -- reads a set of multipliers that is complementary by
    // construction. See this header's THE INGESTED MULTIPLIERS ARE MADE
    // COMPLEMENTARY note for the defect, the choice among the repair
    // menu's four options, and the exact blast radius.
    //
    // The activity test is `cI_j(x) >= -feas_tol`, the same distance test
    // (and the same tolerance) evaluate_kkt already applies to bounds. A
    // NaN row compares false and is therefore NOT cleared, which leaves it
    // to the non-finite exit at the top of the loop rather than quietly
    // dropping it -- the same discipline constraint_violation_l1 states
    // for its own max().
    if (warm_ingest) {
        for (Index j = 0; j < seam.mi(); ++j) {
            if (ev.ci(j) < -opts_.common.feasibility_tol) {
                lambda_i(j) = 0.0;
            }
        }
    }

    // THE SEEDED DUAL CLAMP -- SECOND, BY CONTRACT. See this header's THE
    // SEEDED DUAL CLAMP note above for the value's derivation and for why
    // this order (B-1 clear FIRST, sign enforcement SECOND) is normative
    // rather than incidental. Scoped to kSeeded: every route to kWarm/kHot
    // is hash-gated and its producers are non-negative or bounded by 1e-9
    // relative, so extending it there would move pinned trajectories with
    // no reachable defect to show for it.
    //
    // A NaN lambda_i(j) cannot reach here -- the seeded gate above rejects
    // a non-finite lambda_i outright -- so the two comparisons below
    // partition every value this loop can see.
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
            // THE DEGRADATION UNWINDS THE INGEST COMPLETELY, so that what
            // runs from here is a genuine cold solve of `x0` and not a
            // half-ingested hybrid. It costs ONE EXTRA FULL MODEL
            // EVALUATION (the `ev` computed above was taken at `warm.x`,
            // which this solve is no longer standing on) -- that is the
            // price of the contractual ordering, since the B-1 clear that
            // must run first needs cI at the ingested point, and it is paid
            // only on an object already established to be malformed.
            //
            // `delta` needs no unwinding: a seeded ingest never set it
            // (`warm_state_ingest` was false), so it is still opts_.trust_region_initial.
            // Nor do the funnel/full-step blocks, which have not run yet and
            // read `warm_state_ingest` rather than `warm_ingest`.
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
            // The row and objective factors were read at the object's point, which this
            // solve has left: they are read again at x0, from the unscaled seam.
            seam.install_scaling(detail::ProblemScaling{});
            out.counters.evals_full += this->install_solve_scaling(seam, x);
            solve_scaling = seam.scaling();
            ev = seam.eval_full(x, lambda_e, lambda_i);
            ++out.counters.evals_full;
        }
    }
}

// --- WARM-START CURRENCY: THE STAGING-TIME CHECKS ---
// THE HAND-OVER CHECKS: the three questions a PAYLOAD can be asked BEFORE a
// problem exists to ask them against, run in the public entry's own frame
// (they once ran at a staging call, which is the same place in the caller's
// story). The block lengths and the stamp need a problem, so they
// are asked at solve entry, in consume_payload.

// The only structural question answerable without a problem: `primal_` and
// `bound_lmults_` are two readings of ONE space, the declared variables, so
// they are EITHER BOTH EMPTY OR ONE LENGTH. The row blocks have no such
// partner -- me and mi are independent of each other and of n -- so they wait
// for a problem.
//
// THE EMPTY CASE IS THE MULTIPLIERS-ONLY SEED: a payload that
// carries prices and no point, whose start is the call's own `x0`. It is
// admitted by the same equality the one-length rule is stated as (0 == 0), so
// this predicate did not have to widen to accept it -- what the multipliers-only seed adds is the
// NAME for that case and the guarantee that everything downstream honours it.
//
// AND THE HALF-EMPTY CASE IS STILL REFUSED, which is the point: an empty
// `primal_` beside a non-empty `bound_lmults_` claims bound prices at a point
// the payload does not name, and this is the one place that can be said before
// a problem exists to say it against.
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

// FINITENESS, on every core block. A payload names the point and the
// prices this solve starts from; a NaN in any of them is not a start state,
// and the ingest gate would silently degrade it to a cold solve rather than say
// so. Refused here, where the caller is still standing.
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

// THE KNOWN EXTENSION, if the value carries it. An unreadable payload is
// refused here for the same reason the finiteness above is. A value with no
// polish extension, or one carrying only tags this engine does not know,
// passes through untouched -- a capability downgrade, not an error.
//
// THE WIDTHS ARE CHECKED AGAINST THE CORE, not against a problem: the extension
// and the core describe one declared structure, so a disagreement BETWEEN them
// is internal to the value. Whether that structure is the one the next solve
// lays is the STAMP's question. to_sqp_warm_start re-checks both from its own
// side; this pass exists so the refusal names the staging call.
void validate_staged_polish(const WarmStart &data) {
    const WarmExtension *extension = nullptr;
    try {
        extension = find_ipm_polish(data);
    } catch (const std::invalid_argument &error) {
        // The inner message already names the tag and what it refused; the
        // entry the caller stood at is the only thing this wrapper adds.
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
    // THE NAMED BYPASS FOR THE MULTIPLIERS-ONLY SEED. An empty
    // `primal_` is the seed form: the payload names prices and no point. The
    // two bound-dual blocks are stated over the DECLARED VARIABLES, so on a
    // seed there is no core block of that width to compare them against -- the
    // check below would refuse every real extension for the core's own
    // emptiness, which is not a defect in either. The extension is instead
    // IGNORED at ingest and COUNTED (`SqpCounters::polish_ignored`), because
    // its bound duals and inequality values are stated at the EXPORTER's point
    // and this solve stands at `x0`. Everything else about the payload is
    // still checked here: it is decoded, its values must be finite, and its two
    // price blocks must be non-negative -- a corrupt extension stays loud even
    // when it is about to be dropped.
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

    // COMPONENT-WISE NON-NEGATIVITY, on the two price blocks only, and in the
    // same terms the IPM's own staging check states them: the extension states
    // both blocks as prices (>= 0 at every coordinate), so a negative entry is
    // a CORRUPT SIGN and is refused here, naming the coordinate. The
    // inequality VALUES are signed by construction (cI(x) <= 0 at a feasible
    // point) and are not checked.
    //
    // WHY IT MATTERS ON THIS SIDE: to_sqp_warm_start hands both blocks to
    // from_interior_point, whose activity rule leaves a wrong-sign price FREE
    // rather than certifying it (detail/warmstart/crossover.h), and whose
    // z = z_lower - z_upper then carries the corruption into an object the
    // kSeeded clamp defends only within kSeededDualClampTol of zero. Refusing
    // at staging keeps the corruption class loud on both engines instead of
    // half-absorbed on each.
    //
    // AFTER the finiteness pass above, deliberately: a NaN is refused by its
    // own message rather than slipping past a comparison that answers false.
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

// --- WARM-START CURRENCY: THE TWO PUBLIC ENTRIES AND THEIR TWO HOOKS ---

detail::SqpWarmState SqpSolverImpl::consume_payload(const AssemblyEvalSeam &seam,
                                                    const NlpModelAssembly &nlp_assembly,
                                                    const Vec &x0, const WarmStart &data) {
    // The tier's seed is per solve and spent once; nothing may leak from the
    // previous one. Same for the polish-ignored count this call may raise.
    ipqp_staged_seed_.reset();
    payload_polish_ignored_ = 0;

    // THE MULTIPLIERS-ONLY SEED, decided once and read below.
    // An EMPTY `primal_` is the seed form: the payload carries prices
    // and no point, and this call's own `x0` is the start. `require_consistent
    // _core` has already refused the half-empty shapes at the hand-over, so an
    // empty `primal_` here implies an empty `bound_lmults_` beside it.
    const bool multipliers_only = detail::WarmStartAccess::primal(data).size() == 0;

    // THE DECLARATION THIS CALL BINDS, read ONCE and used by both checks below
    // -- the sizes and the stamp have to be answered against the same reading,
    // and on a provider whose declaration() does real work one reading is also
    // the cheaper shape.
    const AssemblyDeclaration &declaration = nlp_assembly.declaration();

    // THE SIZES, against that problem -- the check that had nowhere to stand at
    // staging time.
    //
    // THE EQUALITY COUNT IS FIXING-ADJUSTED, matching what the stamp hashes. A
    // fixed-variable treatment's internal rows are the TREATMENT's, not the
    // declaration's, and the currency does not carry them. The subtraction is
    // inert today -- NlpModelAssembly's fixing_rows_ is 0 by construction, so
    // seam.me() would give the same number -- and is written anyway because a
    // provider that did append fixing rows would pass the stamp check, which
    // subtracts them, and then be refused on eq_lmults_ size: two refusals
    // disagreeing about one declaration. The other three widths have no
    // treatment that moves them.
    const Index declared_eq = declaration.equality_rows - declaration.fixing_rows;

    // THE MODE-LOCAL COLD DEGRADE UNDER kIpqp IS GONE.
    // It stood here, and it returned a cold SqpWarmState
    // where kWalk and kSsn threw, so the SAME payload against the SAME problem
    // was refused or silently discarded depending on which QP kernel the
    // driver happened to be configured for -- an identity check whose answer
    // depended on something identity has nothing to do with. The mode-local
    // cold grade is RETIRED for this case: the block lengths and the stamp below now refuse
    // in EVERY mode. Two earlier tests pinned the old behaviour and were rewritten
    // as declared flips (test_sqp_warm_currency.cpp,
    // KIpmRefusesAWrongSizedPayloadLikeKWalk /
    // KIpmRefusesAStampMismatchLikeKWalk).

    const auto check_size = [](const char *block, Index held, Index declared) {
        if (held != declared) {
            throw std::invalid_argument(fmt::format(
                "SqpSolver::solve: warm-start payload block {0} holds {1} entries but the "
                "problem this solve binds declares {2} -- every block of the currency is stated "
                "over the DECLARED problem, at exactly its dimensions",
                block, held, declared));
        }
    };
    // THE ROW BLOCKS ARE CHECKED ON BOTH FORMS: they are what a seed carries,
    // so an omitted or mis-sized one is exactly the defect that matters there.
    check_size("eq_lmults_", detail::WarmStartAccess::eq(data).size(), declared_eq);
    check_size("iq_lmults_", detail::WarmStartAccess::iq(data).size(), seam.mi());
    // THE TWO PRIMAL-SPACE BLOCKS ARE SKIPPED ON THE SEED FORM, because their
    // emptiness IS the form -- checking them would refuse a multipliers-only
    // payload for being one. The half-empty shape they would otherwise catch
    // was already refused at the hand-over, by require_consistent_core.
    if (!multipliers_only) {
        check_size("primal_", detail::WarmStartAccess::primal(data).size(), seam.n());
        check_size("bound_lmults_", detail::WarmStartAccess::bound(data).size(), seam.n());
    }

    // AND THE STAMP, after the sizes and against the same problem. Sizes first,
    // deliberately: every size mismatch implies a stamp mismatch, and "block
    // eq_lmults_ holds 3, this problem declares 5" is the more actionable of the
    // two diagnostics when both are true.
    //
    // THE DECLARATION KEY, not the layout key: what this value claims is the
    // PROBLEM it was taken on, while the layout key would additionally claim an
    // engine's own claim order and partition count -- which would refuse every
    // cross-engine hand-off.
    const DeclarationKey live = declaration_key(declaration);
    if (!(detail::WarmStartAccess::key(data) == live)) {
        // The dimensions are tested first: with other dimensions the bound digests
        // differ too, and say nothing about the bounds.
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

    // --- THE PRESERVED-SEED INGEST -----------------------------------------
    // Built HERE and never through `to_sqp_warm_start`, which collapses `zL`/`zU` into
    // `SqpWarmState`'s single SIGNED `z` -- lossy at a two-sided bound. Flow (a) is untouched in
    // every mode; this is flow (b)'s own input.
    //
    // THE SEED FORM YIELDS AN EMPTY STAGED SEED: every field
    // build_ipqp_staged_seed reads is either the primal block or the polish
    // extension's (zL, zU, mu), and a multipliers-only payload has neither a
    // point for those prices nor -- once the extension is ignored, below -- a
    // pair to read. The tier then starts from the multipliers alone, which is
    // what the payload actually carried.
    if (opts_.qp_mode == QpMode::kIpqp && !multipliers_only) {
        ipqp_staged_seed_ = build_ipqp_staged_seed(data, seam.n(), seam.me(), seam.mi());
    }

    // --- THE MULTIPLIERS-ONLY SEED ----------------------------
    //
    // TESTED BEFORE THE CROSSOVER BRANCH BELOW, and that order is the whole
    // point. `to_sqp_warm_start` installs bound duals inferred from the polish
    // extension's (z_lower, z_upper) pair AND from the inequality values --
    // every one of them a statement about the EXPORTER's point. This solve
    // stands at `x0`. Running that branch on a seed would attribute activity
    // nothing measured here, so the extension is DROPPED and COUNTED instead
    // (`SqpCounters::polish_ignored`, written through record_solve).
    //
    // `warm.x = x0` is what makes the level resolve at all: prepare_solve's
    // `warm_ingest_allowed` requires `warm.x.size() == n`, so the earlier
    // shape -- which copied an EMPTY `primal_` into `warm.x` -- failed that
    // gate and resolved kCold with the multipliers silently DROPPED. This line is
    // the behaviour change that fixed it.
    //
    // The three vectors the ingest reads (`x`, `lambda_e`, `lambda_i`) are all
    // populated and finite -- the hand-over checked the two row blocks and the
    // caller's own `x0` is validated by solve_impl -- so the object resolves
    // kSeeded through the ORDINARY seeded gate. Nothing here special-cases the
    // level.

    // THE CROSSOVER, when the value carries the interior-point engine's own
    // hand-off. to_sqp_warm_start is THE bridge and nothing here duplicates it:
    // it re-derives the activity hint from the (z_lower, z_upper) pair and the
    // inequality values against THIS problem's box -- which is what this call
    // adds and the hand-over could not, the box. Its find and decode cannot
    // fail here; a duplicated tag and a malformed payload were refused at the
    // hand-over.
    if (find_ipm_polish(data) != nullptr) {
        if (!multipliers_only) {
            return detail::to_sqp_warm_state(data, seam.lower(), seam.upper(), live);
        }
        ++payload_polish_ignored_;
    }

    // CORE-ONLY -- the shape every producer that is not this project's
    // interior-point engine emits, and THE MULTIPLIERS-ONLY SEED, whose point is
    // x0. All that the payload carries goes across verbatim; NO
    // ACTIVITY IS ATTRIBUTED, because the currency's core carries none and
    // inventing one would hand the first subproblem a working set nothing
    // measured.
    //
    // The activity vectors are SIZED AND ZERO-FILLED rather than left empty --
    // a caller reads all-zero, never size 0, as "no activity" -- and the
    // working set is an all-free WorkingSet(n, mi), which the ingest's own
    // dimension gate requires and kSeeded reads as an empty hint.
    //
    // structure_hash STAYS 0: it fingerprints assembled matrices this value
    // never saw and could not carry, which is what caps the level at kSeeded.
    detail::SqpWarmState warm;
    warm.x = multipliers_only ? x0 : detail::WarmStartAccess::primal(data);
    warm.lambda_e = detail::WarmStartAccess::eq(data);
    warm.lambda_i = detail::WarmStartAccess::iq(data);
    // SIZED AND ZERO for a seed of multipliers, not the payload's empty block: `z` is never
    // ingested by this engine on any route, and a sized zero vector is what every other producer
    // here hands over for "no bound prices to offer".
    warm.z = multipliers_only ? Vec(Vec::Zero(seam.n())) : detail::WarmStartAccess::bound(data);
    warm.ineq_active.assign(static_cast<std::size_t>(seam.mi()), 0);
    warm.bound_active.assign(static_cast<std::size_t>(seam.n()), 0);
    warm.qp_working_set = WorkingSet(seam.n(), seam.mi());
    warm.structure_hash = 0;
    warm.valid = true;
    return warm;
}

// ===========================================================================
// THE PROBLEM-SCALING LAYER'S DRIVER-SIDE HALF.
//
// detail/model/problem_scaling.h carries the transformation and its inverse;
// sqp/assembly_eval_seam.cpp applies it. What is here is the three things
// only the driver can do: decide the factors once per solve, keep the
// restoration phase out of the scaled space, and map everything back at the one
// export boundary this driver has.
// ===========================================================================

Index SqpSolverImpl::install_solve_scaling(AssemblyEvalSeam &seam, const Vec &x0) const {
    // `force_row_scaling_` is the column layer's kAuto engagement: a solve
    // its gate called badly scaled runs the row/objective layer too.
    if (!opts_.row_scaling && !force_row_scaling_) {
        // Not merely "install the identity": nothing is installed at all, so the
        // seam keeps the inactive value it was born with and every apply site in
        // it stays behind a false predicate. This is the shipped default.
        return 0;
    }
    // ONE evaluation, at the start point, and the factors it yields are FIXED
    // for the solve -- adaptive rescaling is a declared non-goal of this layer, not an
    // omission. eval_full is used rather than a narrower moment because the rule
    // reads the gradient AND both Jacobians, which is exactly that moment's
    // bill; the seam is still unscaled here, so what comes back is in the
    // caller's units, which is what the rule is defined over.
    const NlpEval at_x0 = seam.eval_full(x0, Vec(), Vec());
    detail::ScalingRule rule;
    rule.max_gradient = opts_.scaling_max_gradient;
    rule.factor_limit = opts_.scaling_factor_max;
    // kAuto's engagement alone (the caller did not ask for the row layer) takes the
    // one-sided objective rule: problem_scaling.h, `amplify_objective`.
    rule.amplify_objective = opts_.row_scaling;
    seam.install_scaling(detail::compute_problem_scaling(at_x0.grad, at_x0.Je, at_x0.Ji, rule));
    return 1;
}

// THE OUT-OF-BOX START POINT, under
// `SqpOptions::project_start_point` and nowhere else.
//
// WHEN. `solve_impl` calls it after the two argument refusals -- so a NaN `x0` is still
// refused rather than projected, which it could not be anyway -- and before it reports the
// begin of the solve, so the whole solve, its trace and its counters describe ONE point: the
// one the loop actually stands on.
//
// THE RULE is `min(max(x, l), u)` componentwise, which is the rule
// `NlpProblemModel::start_point()` already applies to the origin
// (src/model/nlp_problem_model.cpp) -- the same operation on a different
// input, not a second notion of "inside the box". It is spelled here rather
// than called there because that member projects a FIXED value (the origin),
// takes no point and belongs to one model class, while the box this needs is
// the seam's materialized `lower()`/`upper()` pair. A fixed variable
// (l == u) lands exactly on its value by construction; an infinite bound is
// a no-op, because max(x, -inf) and min(x, +inf) are x.
//
// OFF IS BYTE-IDENTICAL BY CONSTRUCTION: at false this is not called. At
// true with every component already inside its box the count is 0, `projected`
// is left alone and the ORIGINAL vector is what the solve receives, so
// an in-box solve cannot differ from the same solve with the toggle off,
// not even by an allocation.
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
    // THE COUNT IS A PROPERTY OF THE POINT, spelled as its own definition
    // rather than read off the repair: `SqpCounters::diagnostics.start_point_clamps` is
    // "components STRICTLY OUTSIDE the declared box", so that the IPM's
    // interior push -- which moves in-box coordinates too -- can carry a
    // twin that means the same thing. On THIS engine's clamp the two
    // readings coincide, because min(max(x, l), u) moves exactly the
    // outside components; `x0` is finite here, so neither comparison can be
    // a NaN ordering.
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
