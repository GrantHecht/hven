// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// walk_engine.cpp — QpEngine's primal active-set walk, and everything the walk
// orchestrates.
//
// This TU holds the DEFINITIONS of every QpEngine member function except the
// constructor; the class, its data members, its nested types, its
// documentation and its constructor stay in
// include/hven/detail/qp/walk/walk_engine.h, and the file's loop contract stays there
// too. The engine is a plain (non-template) class, so CLAUDE.md §5's
// header/templated exception does not apply to any of it: what is here is
// orchestration -- the walk, its classification, the border-mode linear
// algebra bookkeeping, options resolution and instrumentation.
//
// EVERY member travels together, into ONE TU, deliberately. The walk's
// per-element helpers -- in_working, row_tolerance, has_border,
// dropped_directional, mark_{ineq,bound}_seen -- are called from inside the
// ratio test's and sync_borders' own loops, so the inliner must still see
// across those sites exactly what it saw when they were siblings in the
// header. Same TU, same visibility, same inlining. The only boundary this
// carve introduces is engine-to-CALLER, which is crossed once per QP solve.
//
// The `detail::` free functions above QpEngine (the iteration cap, the inertia
// verdict, the ride constants, the hot-start fingerprints) stay inline in the
// header: tests, bench and src/sqp/sqp_solver.cpp call them directly, and
// this TU inlines them exactly as before.
//
// FP arithmetic crosses this TU boundary under ONE uniform flag regime on both
// sides; every asserted counter must be bit-identical across the boundary, so
// a counter delta here is a FAILED CARVE, to be reverted or redrawn, never a
// re-derivation.

#include <algorithm>
#include <bit>
#include <exception>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

#include <hven/detail/core/inf_norm.h>
#include <hven/detail/qp/walk/degeneracy_band.h>
#include <hven/detail/qp/walk/dense_independence.h>
#include <hven/detail/qp/walk/dense_independence_seam.h>
#include <hven/detail/qp/walk/exact_sum.h>
#include <hven/detail/qp/walk/stationarity_witness.h>
#include <hven/detail/qp/walk/terminal_certificate.h>
#include <hven/detail/qp/walk/walk_engine.h>

using namespace hven::detail;

namespace hven {

void QpEngine::attach_ledger(Ledger *ledger, std::string label_prefix) {
    ledger_ = ledger;
    label_prefix_ = std::move(label_prefix);
    solve_counter_ = 0;
}

namespace {

// QpCounters::symbolic_analysis_reuses: every retained-analysis hit of one QP
// solve, on any of its factors (detail::AnalysisReuseTally).
template <class Run> QpSolution tally_reuses(Run &&run_solve) {
    const detail::AnalysisReuseTally reuses;
    QpSolution s = run_solve();
    s.counters.symbolic_analysis_reuses = reuses.reuses();
    return s;
}

// Design rev 2 (s1i) R1: the level below which a multiplier-sign drop is MARGINAL --
// kDenseMarginalDropEta * mu * max(1, |lambda|inf, |z|inf), mu the dual regularization (0 when the
// solve is unregularized: no drop is marginal).
double marginal_drop_level(const Vec &lambda_e, const Vec &lambda_i, const Vec &z,
                           const QpOptions &opts) {
    double scale = 1.0;
    for (const Vec *v : {&lambda_e, &lambda_i, &z}) {
        if (v->size() > 0) {
            scale = std::max(scale, v->lpNorm<Eigen::Infinity>());
        }
    }
    return detail::kDenseMarginalDropEta * opts.dual_regularization * scale;
}

} // namespace

// THE NULL-SPACE EQP ON A CERTIFIED PASS (design rev 5, step N1; metric-free option only,
// EXPERIMENTAL). The pass's regularized solve has run (its factor still feeds the inertia
// verdict and every other consumer: steps N2/N3 change that, not this one); when the dense test
// certifies the working set -- the factor NORMAL and every change since its last sync a drop or
// growth approved at tau (DenseIndependence::certifies) -- the test is brought to the set by its
// own sync (the one the pass top below performs anyway; on a certified set it is drops and
// approved admissions only, no reading) and the EQP answer (x and multipliers together) is
// replaced by the null-space solve on that factor (DenseIndependence::solve_nullspace_eqp; the
// method and its prior art are stated at NullspaceEqp). A factor that would need a rebuild, does
// not hold the set NORMAL after the sync, exceeds the order cap, or yields a singular or
// non-finite reduced Hessian or answer leaves the regularized answer standing, counted by reason.
// No decision rule reads anything new: the walk's own checks then judge whichever answer stands.
// (Declared in walk_engine.h for its unit tests.)
void detail::nullspace_eqp_pass(const QpProblem &qp, const WorkingSet &ws, const Vec &x_k,
                                DenseIndependence &dense, bool dense_was_capped, EqpResult &eqp,
                                QpCounters &counters, const QpOptions &opts) {
    if (!dense.certifies(ws)) {
        ++counters.eqp_nullspace_uncertified;
        return;
    }
    if (dense_was_capped) {
        ++counters.eqp_nullspace_not_current; // the factor needs a rebuild: not this step's
        return;
    }
    dense.sync(qp, ws, counters);
    const detail::NullspaceEqp ns = dense.solve_nullspace_eqp(
        qp, ws, x_k, opts.primal_regularization, detail::kNullspaceOrderCap);
    switch (ns.outcome) {
    case detail::NullspaceEqp::Outcome::kNotCurrent:
        ++counters.eqp_nullspace_not_current;
        return;
    case detail::NullspaceEqp::Outcome::kOrderCap:
        ++counters.eqp_nullspace_order_cap;
        return;
    case detail::NullspaceEqp::Outcome::kSingular:
        ++counters.eqp_nullspace_singular;
        return;
    case detail::NullspaceEqp::Outcome::kNonFinite:
        ++counters.eqp_nullspace_nonfinite;
        return;
    case detail::NullspaceEqp::Outcome::kSolved:
        break;
    }
    eqp.x = ns.x;
    eqp.lambda_e = ns.lambda_e;
    eqp.lambda_w = ns.lambda_w;
    ++counters.eqp_nullspace_passes;
    counters.eqp_nullspace_order_max = std::max(counters.eqp_nullspace_order_max, ns.order);
    counters.eqp_nullspace_order_sum += ns.order;
    counters.eqp_nullspace_indefinite += ns.indefinite ? 1 : 0;
}

QpSolution QpEngine::solve(const QpProblem &qp) const {
    return tally_reuses([&] { return run_with_fallback(qp, nullptr, false, QpSolveOverrides{}); });
}

QpSolution QpEngine::solve(const QpProblem &qp, const QpSolution &seed) const {
    return tally_reuses([&] { return run_with_fallback(qp, &seed, true, QpSolveOverrides{}); });
}

QpSolution QpEngine::solve(const QpProblem &qp, const QpSolveOverrides &overrides) const {
    return tally_reuses([&] { return run_with_fallback(qp, nullptr, false, overrides); });
}

QpSolution QpEngine::solve(const QpProblem &qp, const QpSolution &seed,
                           const QpSolveOverrides &overrides) const {
    return tally_reuses([&] { return run_with_fallback(qp, &seed, true, overrides); });
}

QpSolution QpEngine::solve(const QpProblem &qp, const QpSolution &seed,
                           const QpSolveOverrides &overrides,
                           const std::shared_ptr<const HotState> &hot) const {
    return tally_reuses([&] { return run_with_fallback(qp, &seed, true, overrides, hot); });
}

QpSolution QpEngine::run_with_fallback(const QpProblem &qp, const QpSolution *seed, bool warm,
                                       const QpSolveOverrides &overrides,
                                       const std::shared_ptr<const HotState> &hot) const {
    QpSolution s = run(qp, seed, warm, overrides, hot);
    // Off the exact-step path (QpOptions::converged_refinement false, the default) there is no
    // fallback: the solve is run() exactly, nothing below is evaluated.
    if (!opts_.converged_refinement) {
        return s;
    }
    // THE ONE-STEP FALLBACK (walk_engine.h, Degeneracy; walk-degen). Under EXACT FACE
    // STEPS the walk has no motion toward a min-violation point: an iterate off rows it cannot
    // meet stays where the exact steps block -- a dead end there may carry no certificate, a
    // crawl there runs to the minor cap -- and the inexact step's own rounding-sized residual,
    // which used to arm THE DECLINED RIDE and to perturb degenerate vertices, is gone.
    // The one-step refinement's regularized compromise IS such a motion (an implicit
    // least-squares phase 1), and it is what reached the infeasibility verdicts of the walk
    // before walk-degen (and solved the infeasible-start QPs exact steps leave at a crawl). So
    // such a solve is redone once from the same seed on that walk, and its answer is ADOPTED
    // ONLY IF IT IS A VERDICT -- kInfeasible (a verified Farkas certificate) or kOptimal (the
    // same terminal certificate, the strict row certificate included) -- else the first answer
    // stands. Both solves' work is charged. Bounded: the fallback walk never falls back.
    // THE TRIGGER: every kNumericalError (the walk's own refusals and dead ends: under exact
    // steps the mechanisms the one-step residual used to answer -- the declined ride, the
    // perturbed degenerate vertex, the compromise point -- end here), and a kIterationLimit whose
    // final iterate is OFF ITS ROWS -- some equality or inequality row violated beyond the
    // infeasibility margin (kInfeasibilityMarginFactor x feasibility_tol) at the walk's own row
    // scale: the crawl of an infeasible start -- or that THE STAGNATION READING ended (the walk's
    // own stop, not the cap). A kIterationLimit at the minor cap on its rows is the caller's
    // budget spent, which a second walk would only overrun.
    const auto off_rows = [&](const Vec &x) {
        if (x.size() != qp.n() || !x.allFinite()) {
            return false;
        }
        const double xmag = x.lpNorm<Eigen::Infinity>();
        const double tol = detail::kInfeasibilityMarginFactor * opts_.feasibility_tol;
        const auto beyond = [&](double viol, double b, double a1) {
            return viol > tol * std::max({1.0, std::abs(b), a1 * xmag});
        };
        if (qp.me() > 0) {
            const Vec r = qp.Ae * x - qp.be;
            for (Index j = 0; j < qp.me(); ++j) {
                if (beyond(std::abs(r(j)), qp.be(j), qp.Ae.row(j).cwiseAbs().sum())) {
                    return true;
                }
            }
        }
        if (qp.mi() > 0) {
            const Vec r = qp.Ai * x - qp.bi;
            for (Index j = 0; j < qp.mi(); ++j) {
                if (beyond(std::max(0.0, r(j)), qp.bi(j), qp.Ai.row(j).cwiseAbs().sum())) {
                    return true;
                }
            }
        }
        return false;
    };
    // A kInexact answer triggers it as the stage-B refusal it replaces did (qp-cert-contract): a
    // certified verdict of the fallback walk is adopted, else the inexact answer stands.
    const bool trigger = s.status == QpStatus::kNumericalError || s.status == QpStatus::kInexact ||
                         (s.status == QpStatus::kIterationLimit &&
                          (s.counters.stagnation_stops > 0 || off_rows(s.x)));
    // A STOP REQUEST (the SQP driver's stop poll) is never answered with a second walk.
    const bool stopping = stop_flag_ != nullptr && stop_flag_->load(std::memory_order_relaxed);
    if (!trigger || stopping) {
        return s;
    }
    QpOptions fo = opts_;
    fo.converged_refinement = false;
    // The fallback walk polls the same stop flag. The ledger record and the QP dump are the
    // first walk's (run() writes them); the fallback solve writes neither.
    QpEngine fallback(fo, threads_, dense_policy_);
    fallback.set_stop_flag(stop_flag_);
    fallback.fallback_walk_ = true;
    QpSolution f = fallback.run(qp, seed, warm, overrides, nullptr);
    // Every kOptimal of run() passed the terminal certificate (stage B).
    assert(f.status != QpStatus::kOptimal || f.certificate.holds);
    assert(s.status != QpStatus::kOptimal || s.certificate.holds);
    // Only a VERDICT is adopted; an inexact fallback answer is not one (qp-cert-contract).
    const bool adopt = f.status == QpStatus::kInfeasible || f.status == QpStatus::kOptimal;
    QpSolution &kept = adopt ? f : s;
    const QpCounters &spent = adopt ? s.counters : f.counters;
    kept.counters.minor_iters += spent.minor_iters;
    kept.counters.factorizations += spent.factorizations;
    kept.counters.dense_factorizations += spent.dense_factorizations;
    kept.counters.schur_updates += spent.schur_updates;
    kept.counters.symbolic_analyses += spent.symbolic_analyses;
    kept.counters.eqp_refine_steps += spent.eqp_refine_steps;
    kept.counters.border_refine_steps += spent.border_refine_steps;
    // EVERY terminal-certificate field of the walk not kept (qp-cert-contract review): its
    // readings, verdicts and repairs were spent on this subproblem too, so the kept answer reports
    // the sum of both walks (QpCounters' own field list, the one SqpCounters::terminal_cert folds).
#define HVEN_TERMINAL_CERT_SUM(f, absent) kept.counters.f += spent.f;
    HVEN_TERMINAL_CERT_COUNTERS_FIELDS(HVEN_TERMINAL_CERT_SUM)
#undef HVEN_TERMINAL_CERT_SUM
    // And EVERY QPD field (qp-degen review): the walk not kept may have taken cycle events, a cycle
    // stop, point-memory holds and QPD-P activations on this subproblem (QpCounters' own field
    // list, the one SqpCounters::qpd folds).
#define HVEN_QPD_SUM(f, absent) kept.counters.f += spent.f;
    HVEN_QPD_COUNTERS_FIELDS(HVEN_QPD_SUM)
#undef HVEN_QPD_SUM
    ++kept.counters.one_step_fallbacks;
    if (adopt) {
        ++kept.counters.one_step_fallback_verdicts;
        kept.counters.dead_end_uncertified_violations += s.counters.dead_end_uncertified_violations;
        kept.counters.ascent_refusals += s.counters.ascent_refusals;
    }
    return std::move(kept);
}

std::uint64_t options_fingerprint(const QpOptions &opts, int threads) {
    // splitmix64's finalizer as the mixer: a FIELD-WISE fold, never a byte hash
    // over the struct, so padding bytes cannot make two equal values disagree.
    const auto mix = [](std::uint64_t x) {
        x += 0x9e3779b97f4a7c15ULL;
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
        return x ^ (x >> 31);
    };
    std::uint64_t h = 0xcbf29ce484222325ULL;
    const auto fold = [&](std::uint64_t v) { h = mix(h ^ mix(v)); };
    const auto fold_double = [&](double d) { fold(std::bit_cast<std::uint64_t>(d)); };

    // EVERY field of QpOptions, in declaration order. A field added there and
    // not folded here is a hole in the hot-handle reuse gate -- see the contract
    // in qp_types.h, and the field-coverage pin in tests/solver/test_options.cpp
    // that flips each one alone and requires the hash to move.
    fold_double(opts.primal_regularization);
    fold_double(opts.dual_regularization);
    fold_double(opts.feasibility_tol);
    fold_double(opts.optimality_tol);
    fold(static_cast<std::uint64_t>(opts.max_iterations.value_or(0)));
    fold(static_cast<std::uint64_t>(opts.max_schur_border_dimension));
    fold_double(opts.schur_condition_max);
    fold(static_cast<std::uint64_t>(opts.working_set_algebra));
    fold_double(opts.trust_region_radius);
    fold(static_cast<std::uint64_t>(opts.independent_working_set));
    // Folded ONLY when set, so every default-constructed options value hashes exactly as it did
    // before the field existed.
    if (opts.hessian_known_convex) {
        fold(1);
    }
    if (opts.degeneracy_repair_key) {
        fold(2);
    }
    if (opts.degeneracy_drop_band) {
        fold(3);
    }
    if (opts.degeneracy_ratio_band) {
        fold(4);
    }
    if (opts.degeneracy_exchange_band) {
        fold(5);
    }
    if (opts.degeneracy_perturbation) {
        fold(6);
    }
    // Likewise (M8 QPC-S): a reading-only option, folded only when set. Its tag is 7, after
    // the QPD options' 2..6, so no two options share a tag.
    if (opts.stationarity_witness_reading) {
        fold(7);
    }
    // walk-degen: the two experimental switches (default false), folded only when SET (tags 8, 9),
    // so the default options hash as they did before the fields existed.
    if (opts.converged_refinement) {
        fold(8);
    }
    if (opts.strict_row_certificate) {
        fold(9);
    }
    // qp-indep S1: the experimental metric-free independence test (tag 10) and its threshold
    // (tag 11, only when set away from its default), folded only when set.
    if (opts.metric_free_independence) {
        fold(10);
    }
    if (opts.independence_sigma_tol != QpOptions{}.independence_sigma_tol) {
        fold(11);
        fold(std::bit_cast<std::uint64_t>(opts.independence_sigma_tol));
    }
    // And the thread count in force, which is not a QpOptions field but IS part
    // of what a factorization was built under.
    fold(static_cast<std::uint64_t>(static_cast<std::int64_t>(threads)));
    return h;
}

std::shared_ptr<const HotState> QpEngine::hot_state() const {
    if (!border_valid_) {
        return nullptr;
    }
    return std::make_shared<const HotState>(
        HotState{border_, border_structural_hash_, border_values_hash_, border_effective_delta_,
                 border_effective_mu_, border_exit_bound_state_, border_exit_active_ineq_,
                 border_kkt_session_id_, border_kkt_epoch_, options_hash_});
}

QpStatus QpEngine::refine_on_face(const QpProblem &qp_in, const QpSolution &face,
                                  const QpSolveOverrides &overrides, QpSolution &out) const {
    out = face;
    out.counters = QpCounters{};
    out.certificate = detail::TerminalCertificate{};

    qp_in.validate();
    const Index n = qp_in.n();
    const Index me = qp_in.me();
    const Index mi = qp_in.mi();

    // A face this function cannot read is a face it must not guess at.
    if (face.x.size() != n || static_cast<Index>(face.bound_state.size()) != n ||
        static_cast<Index>(face.ineq_active.size()) != mi || !face.x.allFinite()) {
        return QpStatus::kNumericalError;
    }

    const QpOptions eff_opts = resolve_effective_options(opts_, overrides);

    // --- The face, transcribed into a WorkingSet ----------------------
    //
    // TRUST-REGION PINS ARE PART OF THE FACE HERE, unlike in
    // `ingest_seed_working_set`, which deliberately IGNORES `tr_active`.
    // This function is re-solving THE SAME subproblem the caller just
    // solved, whose box really does include the radius, so a variable the
    // caller reports TR-pinned is a pinned variable OF THIS FACE -- at
    // the value the caller stopped at, via a local copy of the problem
    // with that variable fixed.
    WorkingSet ws(n, mi);
    const bool tr_enabled = std::isfinite(eff_opts.trust_region_radius);
    // A `tr_active` flag means nothing without a radius in force -- with
    // the +inf sentinel there is no trust region for a pin to belong to --
    // so the flags are read only when this solve HAS one.
    const bool have_tr = tr_enabled && static_cast<Index>(face.tr_active.size()) == n;
    bool any_tr_pin = false;
    for (Index i = 0; i < n; ++i) {
        const auto si = static_cast<std::size_t>(i);
        if (qp_in.lower(i) == qp_in.upper(i)) {
            ws.bound_state()[si] = BoundState::kFixed;
            continue;
        }
        if (have_tr && face.tr_active[si]) {
            any_tr_pin = true;
            continue; // pinned below, against the local copy
        }
        const BoundState st = face.bound_state[si];
        if (st == BoundState::kAtLower && qp_in.lower(i) > -qp_in.infinite_bound) {
            ws.bound_state()[si] = BoundState::kAtLower;
        } else if (st == BoundState::kAtUpper && qp_in.upper(i) < qp_in.infinite_bound) {
            ws.bound_state()[si] = BoundState::kAtUpper;
        }
    }
    QpProblem tr_problem;
    if (any_tr_pin) {
        tr_problem = qp_in;
        for (Index i = 0; i < n; ++i) {
            const auto si = static_cast<std::size_t>(i);
            if (face.tr_active[si]) {
                tr_problem.lower(i) = face.x(i);
                tr_problem.upper(i) = face.x(i);
                ws.bound_state()[si] = BoundState::kFixed;
            }
        }
    }
    const QpProblem &qp = any_tr_pin ? tr_problem : qp_in;
    for (Index r = 0; r < mi; ++r) {
        if (face.ineq_active[static_cast<std::size_t>(r)]) {
            ws.add_ineq(r);
        }
    }

    const Index n_working = static_cast<Index>(ws.active_ineq().size());
    if (ws.num_free() == 0 && me == 0 && n_working == 0) {
        // Every variable pinned and nothing to solve: the face already
        // DETERMINES x and there is no refinement to make (the same
        // empty-system case `eliminated_candidate` short-circuits, and it
        // costs no factorization there either).
        return QpStatus::kNumericalError;
    }
    if (me + n_working > ws.num_free()) {
        return QpStatus::kNumericalError; // THE RANK PRE-SCREEN -- see refine_on_face's header note
    }

    // --- One exact solve on that face ---------------------------------
    // THE EQP-REFINE TEMPORARY, at this engine's thread count (M6 W5 T8.8).
    // It dies inside this call, so no boundary observation can read its count;
    // what covers it is the CONSTRUCTION RULE (kkt_factor.h) plus this line.
    detail::KktFactor kkt(threads_, dense_policy_);
    ++out.counters.factorizations;
    // THE PROXIMAL CENTRE for a re-solve OF THE CALLER'S OWN FACE is the point
    // the caller stopped at: this function re-solves the same subproblem from
    // there (eqp_solve.h states the system).
    // WHAT THIS CALL PROMISES IS THE FACE'S EXACT ANSWER, and since M7 W2 E4 fix
    // round 1 solve_eqp delivers it: its UNREGULARIZED POLISH (ruling E4-11,
    // eqp_solve.h's polish_eqp_core) takes the regularization back out of the
    // answer wherever the face's own exact system has one, which is why this
    // function needs nothing of its own for it. `out.counters.eqp_polish_steps`
    // reports how many steps that took -- 0 on a flat face, where the proximal
    // answer is the only answer there is.
    const EqpResult eqp = [&] {
        const detail::DenseTallyScope tally(
            kkt, out.counters.dense_factorizations, out.counters.dense_flagged_factorizations,
            out.counters.dense_singular_refactors, out.counters.dense_platform_retakes);
        const detail::RetakeTallyScope retakes(kkt, out.counters.sparse_scaled_retakes,
                                               out.counters.sparse_matched_retakes);
        return solve_eqp(qp, ws, face.x, kkt, eff_opts);
    }();
    out.counters.eqp_refine_steps += eqp.refine_steps; // identically 0; see eqp_solve.h
    out.counters.eqp_refine_iters += eqp.residual_refine_iters;
    out.counters.eqp_polish_steps += eqp.polish_steps;
    if (eqp.residual_refused) {
        // THE EQP-SITE RESIDUAL CHECK (E4-4): the face's own solve does not solve
        // its own system, so there is no refined point to offer the caller.
        ++out.counters.eqp_residual_refusals;
        if (eqp.retake_refused) {
            ++out.counters.sparse_retake_refusals;
        }
        if (eqp.shifted_refused) {
            ++out.counters.dense_shifted_solve_refusals;
        }
        return QpStatus::kNumericalError;
    }
    if (detail::inertia_verdict(detail::kkt_inertia(kkt), ws.num_free(), me + n_working) !=
        detail::InertiaVerdict::kOk) {
        return QpStatus::kNumericalError;
    }
    if (eqp.x.size() != n || !eqp.x.allFinite()) {
        return QpStatus::kNumericalError;
    }

    // --- The gate: is this a legal answer to the SUBPROBLEM? ----------
    //
    // The window is the one `run()` would have built for this same
    // subproblem: centred on the clamped origin and intersected with the
    // real box. Compared to `feas_tol`, so no new tolerance is
    // introduced.
    for (Index i = 0; i < n; ++i) {
        const double lo = qp_in.lower(i);
        const double up = qp_in.upper(i);
        double lo_eff = lo;
        double up_eff = up;
        if (tr_enabled) {
            const double c = std::min(std::max(0.0, lo), up);
            lo_eff = std::max(lo, c - eff_opts.trust_region_radius);
            up_eff = std::min(up, c + eff_opts.trust_region_radius);
        }
        if (eqp.x(i) < lo_eff - eff_opts.feasibility_tol ||
            eqp.x(i) > up_eff + eff_opts.feasibility_tol) {
            return QpStatus::kNumericalError;
        }
    }
    if (mi > 0) {
        const Vec Aix = qp.Ai * eqp.x;
        for (Index r = 0; r < mi; ++r) {
            if (face.ineq_active[static_cast<std::size_t>(r)]) {
                continue; // on the face: driven to equality by the solve itself
            }
            const double row_scale = std::max(1.0, qp.Ai.row(r).cwiseAbs().sum());
            if (Aix(r) - qp.bi(r) > eff_opts.feasibility_tol * row_scale) {
                return QpStatus::kNumericalError;
            }
        }
    }

    // --- Accepted. Price it and report it in the caller's own shape ---
    Vec lambda_e = Vec::Zero(me);
    Vec lambda_i = Vec::Zero(mi);
    Vec z = Vec::Zero(n);
    price(qp, ws, eqp, lambda_e, lambda_i, z);
    // THE TERMINAL CERTIFICATE, ENFORCED (stage B; terminal_certificate.h): this face's answer is
    // returned as an optimal one, so it passes the walk's certificate or is not returned -- read
    // on the face's QP (TR pins fixed in place), z before the trust-region clearing, under the
    // trusted kOk verdict checked above. The face solve above IS the unregularized re-solve
    // (solve_eqp's polish), so no repair is taken: a failed reading returns kInexact or
    // kNumericalError (below) and the caller decides.
    Vec z_cert;
    {
        const double cap = (opts_.converged_refinement || fallback_walk_)
                               ? overrides.row_accuracy_cap
                               : std::numeric_limits<double>::infinity();
        out.certificate = detail::terminal_certificate(
            qp, ws, eqp.x, lambda_e, lambda_i, z, eff_opts, cap,
            overrides.row_accuracy_eq_rows < 0 ? me : overrides.row_accuracy_eq_rows, true,
            &z_cert);
        detail::count_terminal_certificate(out.counters, out.certificate);
    }
    // qp-cert-contract: a failed reading on a reason that leaves a usable answer (a gray row, a
    // sign, stationarity, complementarity) returns that answer kInexact, filled in below exactly as
    // a certified one, the reading attached; the caller decides whether to take it. A structural
    // row, a bound or the cap returns kNumericalError and the caller keeps its own answer.
    QpStatus outcome = QpStatus::kOptimal;
    if (!out.certificate.holds) {
        if (!detail::certificate_reason_is_inexact(out.certificate.reason)) {
            ++out.counters.terminal_cert_refusals;
            return QpStatus::kNumericalError;
        }
        ++out.counters.terminal_cert_inexact;
        outcome = QpStatus::kInexact;
    }
    // Ruling 4: the exported multipliers are the ones the certificate read. Ruling 5: a column the
    // face leaves free that sits exactly on a bound with a non-negligible multiplier of the
    // admissible sign is reported at that bound (the caller's other exports are carried verbatim).
    z = std::move(z_cert);
    std::vector<BoundState> refined_bound_state = face.bound_state;
    {
        // The local face's states (TR pins fixed) decide which columns are free; the caller's
        // view is updated only where the helper reported a column at its bound.
        std::vector<BoundState> local = ws.bound_state();
        out.counters.terminal_cert_bound_exports +=
            detail::certified_bound_export(qp, eqp.x, z, local);
        for (Index i = 0; i < n; ++i) {
            const auto si = static_cast<std::size_t>(i);
            if (ws.bound_state()[si] == BoundState::kFree && local[si] != BoundState::kFree) {
                refined_bound_state[si] = local[si];
            }
        }
    }
    if (have_tr) {
        // Section 6's reporting exclusion, applied here for the same
        // reason `run()` applies it: a trust-region pin is not a bound of
        // the caller's problem, so it may not leave a price behind.
        for (Index i = 0; i < n; ++i) {
            if (face.tr_active[static_cast<std::size_t>(i)]) {
                z(i) = 0.0;
            }
        }
    }
    out.x = eqp.x;
    out.lambda_e = std::move(lambda_e);
    out.lambda_i = std::move(lambda_i);
    out.z = std::move(z);
    out.bound_state = std::move(refined_bound_state);
    // ineq_active/tr_active are the caller's OWN exports, carried verbatim, and so is
    // bound_state outside ruling 5's columns: this solve did not change the face, it solved it.
    if (outcome == QpStatus::kInexact) {
        out.status = QpStatus::kInexact;
    }
    return outcome;
}

QpOptions QpEngine::resolve_effective_options(const QpOptions &opts,
                                              const QpSolveOverrides &overrides) {
    if (std::isnan(overrides.trust_region_radius) || overrides.trust_region_radius < 0.0) {
        throw std::invalid_argument(
            fmt::format("QpEngine::solve: SolveOverrides.trust_region_radius must be >= 0, or the "
                        "+inf sentinel "
                        "for \"use opts_.trust_region_radius\" (qp_types.h) -- got {}",
                        overrides.trust_region_radius));
    }
    if (!std::isfinite(overrides.trust_region_radius) &&
        (std::isnan(opts.trust_region_radius) || opts.trust_region_radius < 0.0)) {
        throw std::invalid_argument(fmt::format(
            "QpEngine::solve: QpOptions.trust_region_radius must be >= 0, or the +inf value that "
            "disables the trust region (qp_types.h) -- got {}",
            opts.trust_region_radius));
    }
    if (std::isnan(overrides.primal_regularization)) {
        throw std::invalid_argument(
            "QpEngine::solve: SolveOverrides.primal_regularization must not be NaN (negative is "
            "the "
            "documented sentinel for \"use opts_.primal_regularization\" -- see qp_types.h)");
    }
    if (std::isnan(overrides.dual_regularization)) {
        throw std::invalid_argument(
            "QpEngine::solve: SolveOverrides.dual_regularization must not be NaN (negative is the "
            "documented sentinel for \"use opts_.dual_regularization\" -- see qp_types.h)");
    }
    // The guard on each of these two is the EXACT NEGATION of the
    // corresponding resolution ternary's condition below, so "checked" and
    // "selected" cannot drift apart if a ternary is ever rewritten. (NaN
    // overrides are already rejected above, so `!(x >= 0.0)` is here just
    // the sentinel test `x < 0.0` spelled in the ternary's own terms.)
    if (!(overrides.primal_regularization >= 0.0) &&
        (std::isnan(opts.primal_regularization) || opts.primal_regularization < 0.0)) {
        throw std::invalid_argument(fmt::format(
            "QpEngine::solve: QpOptions.primal_regularization must be >= 0 (0 means no primal "
            "regularization; negative is SolveOverrides' sentinel, never a stored value "
            "-- qp_types.h) -- got {}",
            opts.primal_regularization));
    }
    if (opts.max_iterations && *opts.max_iterations < 1) {
        throw std::invalid_argument(
            fmt::format("QpEngine::solve: QpOptions.max_iterations must be empty or >= 1 -- got {}",
                        *opts.max_iterations));
    }
    if (!(overrides.dual_regularization >= 0.0) &&
        (std::isnan(opts.dual_regularization) || opts.dual_regularization < 0.0)) {
        throw std::invalid_argument(fmt::format(
            "QpEngine::solve: QpOptions.dual_regularization must be >= 0 (0 means no dual "
            "regularization; negative is SolveOverrides' sentinel, never a stored value "
            "-- qp_types.h) -- got {}",
            opts.dual_regularization));
    }
    // THE ROW-ACCURACY CAP is per-solve DRIVER INPUT too: +inf (no cap) or >= 0, never NaN;
    // its row count -1 (every equality row) or >= 0 (checked against me() in run()). Validated
    // only where it is read (run(): QpOptions::converged_refinement, or the fallback walk, which
    // is only ever built from a solve that already passed this check): inert fields are not
    // refused with the option off.
    if (opts.converged_refinement && !(overrides.row_accuracy_cap >= 0.0)) {
        throw std::invalid_argument(fmt::format(
            "QpEngine::solve: SolveOverrides.row_accuracy_cap must be >= 0, or the +inf sentinel "
            "for \"no cap\" (qp_types.h) -- got {}",
            overrides.row_accuracy_cap));
    }
    if (opts.converged_refinement && overrides.row_accuracy_eq_rows < -1) {
        throw std::invalid_argument(fmt::format(
            "QpEngine::solve: SolveOverrides.row_accuracy_eq_rows must be -1 (every equality row) "
            "or >= 0 (qp_types.h) -- got {}",
            overrides.row_accuracy_eq_rows));
    }
    QpOptions eff = opts;
    eff.trust_region_radius = std::isfinite(overrides.trust_region_radius)
                                  ? overrides.trust_region_radius
                                  : opts.trust_region_radius;
    eff.primal_regularization = overrides.primal_regularization >= 0.0
                                    ? overrides.primal_regularization
                                    : opts.primal_regularization;
    eff.dual_regularization = overrides.dual_regularization >= 0.0 ? overrides.dual_regularization
                                                                   : opts.dual_regularization;
    return eff;
}

QpSolution QpEngine::run(const QpProblem &qp_in, const QpSolution *seed, bool warm,
                         const QpSolveOverrides &overrides,
                         const std::shared_ptr<const HotState> &hot) const {
    // THE RELEASE RE-ADMISSION's refinement (walk_engine.h, Degeneracy) is per solve: kModel
    // from here, and back to kModel on every way out of this call, a throw included. EXACT FACE
    // STEPS (QpOptions::converged_refinement; walk_engine.h, Degeneracy) converge it from the
    // first pass instead.
    eqp_refinement_ =
        opts_.converged_refinement ? EqpRefinement::kConverged : EqpRefinement::kModel;
    struct RefinementReset {
        EqpRefinement &mode;
        ~RefinementReset() { mode = EqpRefinement::kModel; }
    } const refinement_reset{eqp_refinement_};
    // ADOPT AN EXTERNAL HOT HANDLE. `hot` (SqpWarmState::hot, opaque) is a
    // snapshot possibly produced by a DIFFERENT QpEngine instance's
    // hot_state(). Adopted ONLY when this engine's OWN instance-level
    // cache is not already trustworthy (border_valid_ false). Adoption
    // makes this engine's border_/hash/exit-state members look exactly
    // like the handle's snapshot; the reuse-eligibility check below
    // (conditions (a)-(e)) is the only thing that decides whether
    // adopting it actually skips a factorization. ws_algebra ==
    // kRefactorize never adopts.
    //
    // The identity pair is copied in alongside the four problem-shaped
    // fields: it is what lets condition (e) tell whether the OBJECT
    // `border_` now points at still carries the numerics this identity
    // describes, not merely whether the PROBLEM still looks the same.
    //
    // THE OPTIONS FINGERPRINT IS A FOURTH ADOPTION CONJUNCT (M6 W5 T8.3).
    // Conditions (a)-(e) below fingerprint the PROBLEM and the FACTOR OBJECT and
    // never the ENGINE OPTIONS the K0 was built under, so an engine with a
    // different schur_cap, ws_algebra or regularization would otherwise adopt a
    // matching handle and reuse a factorization built for other settings.
    // Equality is required BEFORE prev_border_valid is snapshotted below, so a
    // refused handle leaves prev_border_valid false, reuse_eligible false,
    // k0_reused 0, and the DETACH branch unreached because nothing was adopted.
    // "kWarm by construction" is exact: the values and the working set still
    // come from `seed`, which is independent of `hot`.
    if (!border_valid_ && hot != nullptr && hot->border != nullptr &&
        hot->engine_options_hash == options_hash_ &&
        opts_.working_set_algebra == QpWorkingSetAlgebra::kSchurBorder) {
        border_ = hot->border;
        border_structural_hash_ = hot->structural_hash;
        border_values_hash_ = hot->values_hash;
        border_effective_delta_ = hot->effective_delta;
        border_effective_mu_ = hot->effective_mu;
        border_exit_bound_state_ = hot->exit_bound_state;
        border_exit_active_ineq_ = hot->exit_active_ineq;
        border_kkt_session_id_ = hot->kkt_session_id;
        border_kkt_epoch_ = hot->kkt_epoch;
        border_valid_ = true;
    }

    // HOT-START REUSE bookkeeping (border mode only). Snapshot whatever
    // the previous solve() call left behind, then pessimistically
    // invalidate the persisted cache for the ENTIRE duration of this
    // call, so a failed or thrown solve can never leave a poisoned cache
    // a later solve() mistakes for reusable state. Re-armed only at the
    // very bottom of this function, on a clean kOptimal exit.
    const bool prev_border_valid = border_valid_;
    const std::uint64_t prev_border_structural_hash = border_structural_hash_;
    const std::uint64_t prev_border_values_hash = border_values_hash_;
    const double prev_border_effective_delta = border_effective_delta_;
    const double prev_border_effective_mu = border_effective_mu_;
    // This engine's own last-trusted (session_id, epoch) pair for whatever
    // object `border_` currently names (possibly just adopted above).
    // Compared at the reuse gate below against that object's OWN live
    // identity, so a mutation any OTHER holder made to the shared object
    // is detected even though every problem-shaped fingerprint matches.
    const std::uint64_t prev_border_kkt_session_id = border_kkt_session_id_;
    const std::uint64_t prev_border_kkt_epoch = border_kkt_epoch_;
    border_valid_ = false;

    // THE PLATFORM-SOLVE RESPONSE'S LIFETIME ON K0 (detail/kkt/kkt_factor.h, THE
    // BORDER PATH). A retake request never crosses a QP solve: one a previous
    // solve -- or the producer of an adopted handle -- left pending is dropped
    // here, before the reuse gate below can read it, and one this solve leaves
    // pending is dropped at its exit, where the retake sessions K0's numerics do
    // not live in are freed (the bounded memory policy). Neither touches K0's
    // numerics, so both are safe on a shared `border_`.
    if (border_ != nullptr) {
        detail::clear_platform_retake_request(border_->kkt);
    }
    struct BorderRetakeExit {
        std::shared_ptr<BorderState> &border;
        explicit BorderRetakeExit(std::shared_ptr<BorderState> &b) : border(b) {}
        BorderRetakeExit(const BorderRetakeExit &) = delete;
        BorderRetakeExit &operator=(const BorderRetakeExit &) = delete;
        ~BorderRetakeExit() {
            if (border != nullptr) {
                detail::clear_platform_retake_request(border->kkt);
                detail::release_idle_retake_sessions(border->kkt);
                // THE RETAINED ANALYSES (kkt_factor.h) never outlive the QP solve.
                detail::release_retained_analyses(border->kkt);
            }
        }
    } border_retake_exit(border_);

    // Resolve this solve's QpSolveOverrides against opts_ ONCE, into the
    // effective values every tr_radius/primal_delta/dual_mu read site
    // below consults from here on. `eff_opts` is opts_ verbatim except
    // for these three fields.
    //
    // VALIDATE FIRST. tr_radius must be the +inf sentinel or >= 0: a
    // negative, non-sentinel Delta silently crosses lo_eff/up_eff, and
    // the assert guarding section 6's CROSSED EFFECTIVE BOUNDS CANNOT
    // HAPPEN proof is compiled OUT under NDEBUG. primal_delta/dual_mu
    // keep their negative-means-sentinel convention (qp_types.h); only
    // NaN is rejected for them. The SAME domain is enforced on
    // opts_.trust_region_radius whenever the +inf sentinel selects it.
    QpOptions eff_opts = resolve_effective_options(opts_, overrides);

    qp_in.validate();
    const Index n = qp_in.n();
    const Index me = qp_in.me();
    const Index mi = qp_in.mi();
    if ((opts_.converged_refinement || fallback_walk_) && overrides.row_accuracy_eq_rows > me) {
        throw std::invalid_argument(fmt::format(
            "QpEngine::solve: SolveOverrides.row_accuracy_eq_rows is {}, the QP has {} equality "
            "rows (qp_types.h: -1 or 0..me)",
            overrides.row_accuracy_eq_rows, me));
    }
    // THE ROW-ACCURACY CAP (walk_engine.h, Degeneracy): armed on the exact-step path only (the
    // option, or its fallback walk); +inf everywhere else, which no reading exceeds.
    const double row_accuracy_cap = (opts_.converged_refinement || fallback_walk_)
                                        ? overrides.row_accuracy_cap
                                        : std::numeric_limits<double>::infinity();
    const Index row_accuracy_eq_rows =
        overrides.row_accuracy_eq_rows < 0 ? me : overrides.row_accuracy_eq_rows;

    // Step 0: an empty box (lower(i) > upper(i) beyond feas_tol), checked
    // before the working set / start point are even built;
    // `crossed_bounds` gates the main loop below and the shared
    // finalization tail handles the rest. Always against the caller's
    // REAL bounds: a trust region cannot manufacture a crossed bound, and
    // start_center()'s clamp needs a real box regardless of tr_radius.
    bool crossed_bounds = false;
    for (Index i = 0; i < n; ++i) {
        if (qp_in.lower(i) > qp_in.upper(i) + eff_opts.feasibility_tol) {
            crossed_bounds = true;
            break;
        }
    }

    WorkingSet ws(n, mi);
    // Step 1a ONLY: the clamped seed primal. The seed's WORKING SET is
    // ingested further down, after section 6 has computed the window --
    // see start_center/ingest_seed_working_set and section 6's
    // WINDOW-CONSISTENCY RULE.
    Vec x = start_center(qp_in, seed, ws);

    // --- Section 6: trust-region effective bounds (see header contract) ---
    //
    // tr_active is materialized unconditionally (QpSolution's contract:
    // size n, always) but everything ELSE here -- the two Vecs and the
    // QpProblem copy -- is skipped entirely when tr_radius is +inf, which
    // is what makes that path bit-identical to a trust-region-free solve.
    std::vector<bool> tr_active(static_cast<std::size_t>(n), false);
    QpProblem tr_problem;
    const bool tr_enabled = std::isfinite(eff_opts.trust_region_radius) && !crossed_bounds;
    // THE TERMINAL CERTIFICATE READING (terminal_certificate.h): taken at the kOptimal site below
    // and exported on QpSolution::certificate. A reading: nothing in this function reads it back.
    detail::TerminalCertificate terminal_cert;
    if (tr_enabled) {
        // TODO(perf): this deep-copies H/Ae/Ai/g/be/bi every solve purely
        // to get a place to put lo_eff/up_eff, none of which ever differ
        // from qp_in's. Cheaper directions if it ever shows up in a
        // profile: thread lo_eff/up_eff as separate parameters into the
        // functions that read bounds, or give the engine a persistent
        // scratch QpProblem refilled in place.
        tr_problem = qp_in;
        Vec lo_eff(n);
        Vec up_eff(n);
        for (Index i = 0; i < n; ++i) {
            lo_eff(i) = std::max(qp_in.lower(i), x(i) - eff_opts.trust_region_radius);
            up_eff(i) = std::min(qp_in.upper(i), x(i) + eff_opts.trust_region_radius);
            // start_center() clamped x(i) into [qp_in.lower(i),
            // qp_in.upper(i)] just above, so lo_eff(i) <= x(i) <=
            // up_eff(i) always -- crossed effective bounds cannot happen
            // by construction (see section 6).
            assert(lo_eff(i) <= up_eff(i));
            if (lo_eff(i) == up_eff(i) &&
                ws.bound_state()[static_cast<std::size_t>(i)] != BoundState::kFixed) {
                // Delta == 0 (or a start point already pinned exactly
                // Delta from one side with the other just as tight):
                // pins x(i) here as a temporary vertex of one, exactly
                // as a genuinely fixed real bound would, and TR-caused,
                // so tr_active is set. A variable already kFixed from a
                // real lower(i) == upper(i) is left untouched above.
                ws.bound_state()[static_cast<std::size_t>(i)] = BoundState::kFixed;
                x(i) = lo_eff(i);
                tr_active[static_cast<std::size_t>(i)] = true;
            }
        }
        tr_problem.lower = std::move(lo_eff);
        tr_problem.upper = std::move(up_eff);
    }
    // Shadows qp_in for the rest of this function: every qp.lower(i)/
    // qp.upper(i) read below -- here or through eqp_candidate into
    // kkt_assembly.h/eqp_solve.h/bordered_eqp.h -- sees the effective
    // bounds. That is the entire implementation of section 6's "TR bounds
    // participate exactly like real bounds".
    // QPD-P perturbs the effective problem in place (restored exactly before any terminal verdict),
    // so the walk reads a problem it owns: the trust-region copy, or else a copy of the caller's
    // whenever QPD-P may run -- the option, or THE CYCLE-PROOF MEMORY's first cycle event (section
    // 4), which arms it mid-solve on the independent walk.
    const bool perturbation_armable =
        eff_opts.degeneracy_perturbation ||
        (eff_opts.independent_working_set && !eff_opts.degeneracy_ratio_band);
    QpProblem qp_work;
    if (!tr_enabled && perturbation_armable) {
        qp_work = qp_in;
    }
    QpProblem *const qp_mut =
        tr_enabled ? &tr_problem : (perturbation_armable ? &qp_work : nullptr);
    const QpProblem &qp = qp_mut != nullptr ? *qp_mut : qp_in;

    // Step 1b: NOW ingest the seed's working set, against the effective
    // bounds just computed -- deliberately after section 6, so a seeded
    // pin can never move the center the window was built around; a pin
    // outside that window is dropped (WINDOW-CONSISTENCY RULE). With
    // tr_enabled == false this is bit-identical to ingesting in step 1.
    ingest_seed_working_set(qp_in, qp, seed, ws, x);

    // Row magnitudes of Ai/Ae, used to scale the feasibility tolerances.
    Vec ai_row_norm1 = Vec::Zero(mi);
    for (Index j = 0; j < mi; ++j) {
        ai_row_norm1(j) = qp.Ai.row(j).cwiseAbs().sum();
    }
    Vec ae_row_norm1 = Vec::Zero(me);
    for (Index j = 0; j < me; ++j) {
        ae_row_norm1(j) = qp.Ae.row(j).cwiseAbs().sum();
    }

    Vec lambda_e = Vec::Zero(me);
    Vec lambda_i = Vec::Zero(mi);
    Vec z = Vec::Zero(n);

    Vec shift = Vec::Zero(mi);
    Vec Aix = Vec::Zero(mi);

    // `counters` is declared BEFORE the seeding refresh_shifts() below
    // because that call is itself a source of counters.shift_adds, which
    // QpCounters documents as included. Nothing else reads it this early.
    detail::KktFactor kkt(threads_, dense_policy_);
    // The face `kkt` holds, for the verdict-site refinement's reuse guard.
    EliminatedFace face;
    QpCounters counters;
    WalkSeen seen{std::vector<std::uint8_t>(static_cast<std::size_t>(mi), 0),
                  std::vector<std::uint8_t>(static_cast<std::size_t>(n), 0),
                  std::vector<std::uint8_t>(
                      eff_opts.independent_working_set ? static_cast<std::size_t>(mi) : 0, 0),
                  std::vector<std::uint8_t>(
                      eff_opts.independent_working_set ? static_cast<std::size_t>(mi) : 0, 0),
                  std::vector<std::uint8_t>(
                      eff_opts.independent_working_set ? static_cast<std::size_t>(n) : 0, 0),
                  {},
                  0};
    if (eff_opts.degeneracy_ratio_band || eff_opts.degeneracy_exchange_band ||
        eff_opts.degeneracy_perturbation) {
        // QPD R1a/R1c: the lifetime budget and the closing flag are shared; the ratio test's
        // inputs (the band widths) are built when its second pass runs or QPD-P reads its near-tie
        // set.
        seen.band.enabled = true;
        seen.band.budget = detail::band_budget(n, mi);
        seen.band.ai_row_norm1 = &ai_row_norm1;
        seen.band.ftol = eff_opts.feasibility_tol;
        if (eff_opts.degeneracy_ratio_band || eff_opts.degeneracy_perturbation) {
            seen.band.colcap = detail::band_column_caps(qp);
        }
        seen.band.pick_ratio = eff_opts.degeneracy_ratio_band;
    }
    if (eff_opts.degeneracy_perturbation) {
        detail::perturb_init(seen.perturb, *qp_mut, *qp_mut, x, seen.band.colcap,
                             eff_opts.feasibility_tol);
    }
    // QPD R1c's parameters (null: production's exchange).
    const detail::ExchangeBand exch_band{detail::kBandDeltaM * eff_opts.optimality_tol};
    const detail::ExchangeBand *exch_band_ptr =
        eff_opts.degeneracy_exchange_band ? &exch_band : nullptr;
    // The certificate behind the add site's rule: exact (residual within the
    // rounding floor) behind a kInfeasible, toleranced behind a kNumericalError.
    QpFarkasCertificate farkas;

    refresh_shifts(qp, x, ai_row_norm1, lambda_i, ws, Aix, shift, counters, seen, eff_opts);

    // Decide whether border_ may be trusted for THIS solve, per the header
    // contract's HOT-START REUSE conditions (a)-(e). `ws` here is exactly
    // the seed working set condition (b) is stated over: start_center()
    // plus ingest_seed_working_set() plus the refresh_shifts() above. On
    // any failed condition border_ is DETACHED onto a brand-new
    // BorderState -- see the detach comment below.
    //
    // current_structural_hash/current_values_hash are computed at most
    // ONCE per solve() call and reused verbatim by the exit-commit block
    // near the end of this function; each hash walks all of H/Ae/Ai.
    std::uint64_t current_structural_hash = 0;
    std::uint64_t current_values_hash = 0;
    if (opts_.working_set_algebra == QpWorkingSetAlgebra::kSchurBorder) {
        current_structural_hash = detail::structural_hash(qp);
        current_values_hash = detail::values_hash(qp);
        // Condition (d): the EFFECTIVE (primal_delta, dual_mu) pair this
        // solve resolved to must match the previous trustworthy solve's.
        //
        // Condition (e), the factor-identity conjunct: `border_`'s
        // factor's own live (session_id, epoch) must equal what THIS
        // engine last saw as trustworthy for whatever object `border_`
        // currently names. Conditions (a)-(d) describe the PROBLEM, never
        // WHICH OBJECT `border_` names, and only a live read on every
        // solve() call catches a different engine having mutated a shared
        // object since.
        //
        // The USABLE-NUMERICS conjunct: an epoch does not advance on a
        // FAILED factorize, so a stale pair can still MATCH an object
        // whose numerics are invalidated. `inertia().state == kObserved`
        // closes that gap.
        const bool reuse_eligible =
            prev_border_valid && current_structural_hash == prev_border_structural_hash &&
            current_values_hash == prev_border_values_hash &&
            eff_opts.primal_regularization == prev_border_effective_delta &&
            eff_opts.dual_regularization == prev_border_effective_mu &&
            ws.bound_state() == border_exit_bound_state_ &&
            ws.active_ineq() == border_exit_active_ineq_ &&
            border_->kkt.factor.session_id() == prev_border_kkt_session_id &&
            border_->kkt.factor.epoch() == prev_border_kkt_epoch &&
            detail::kkt_inertia(border_->kkt).state ==
                hven::linear::InertiaEvidence::State::kObserved;
        // The direct "did the gate pass" signal -- see
        // QpCounters::k0_reused's own note for why a caller must read THIS
        // rather than infer reuse from `factorizations == 0`.
        counters.k0_reused = reuse_eligible;
        if (!reuse_eligible) {
            // DETACH rather than wipe in place: `border_` may be the
            // SAME shared object another engine still holds, and the next
            // rebuild_k0() would refactorize THAT SHARED OBJECT for THIS
            // engine's problem, silently destroying what the other holder
            // relies on. DETACH ONLY WHEN ACTUALLY SHARED, since a fresh
            // BorderState pays a full symbolic re-analysis on every
            // value-changing major.
            //
            // `border_.use_count()` is exactly the discriminator the
            // correctness argument needs (HotState's OWNERSHIP note): a
            // shared object may only ever be safely mutated by an engine
            // whose OWN gate just passed for it (never true in this
            // branch). Reliable here only under the header contract's
            // THREAD SAFETY note (sequential use).
            if (border_.use_count() > 1) {
                border_ = std::make_shared<BorderState>(0, dense_policy_);
            } else {
                border_->schur.reset();
                border_->latched = false;
                border_->k0_rows.clear();
                border_->ledger.clear();
                detail::clear_platform_retake_request(border_->kkt);
            }
        }
    }

    // Section 4c: the curvature threshold, computed once (hessian_scale
    // walks H's stored nonzeros) and the record of what the previous
    // iteration's drop rule released, which arms the check.
    const double curvature_tol = detail::kCurvatureTolFactor * detail::hessian_scale(qp);
    DropRecord last_drop;
    // THE EQUALITY DRIFT's invariant (section 4c): whether the walk has met its
    // equality rows yet -- a start point need not.
    bool eq_rows_met = false;
    // THE SADDLE EXIT's mu-free factor of the dead end's face (section 4c), created
    // at the first dead end only; the add site decides a dependent blocker on it.
    std::unique_ptr<detail::KktFactor> saddle_kkt;
    EliminatedFace saddle_face;

    // Section 4b's zero-multiplier probe: working-set addition order, and
    // the per-solve exemption set that bounds it. Both are per-SOLVE, not
    // per-engine -- a warm re-solve starts with a clean exemption set.
    ProbeState probe(n, mi);

    // Section 4b's POST-PROBE RESTART, whose whole content is these two
    // bits: `probe_drop_made` ARMS it (only a probe-driven drop can leave
    // the loop in the dead end it answers) and `post_probe_restart_spent`
    // CONSUMES it, once per solve. Per-solve for the same reason the
    // exemption set is: a warm re-solve is a new caller decision and gets
    // its own budget.
    bool probe_drop_made = false;
    bool post_probe_restart_spent = false;

    // Observation only (see QpCounters::degenerate_run_max): the length of
    // the degenerate-step run in progress. A run is broken by any minor on
    // which THE ITERATE MOVED -- reset in exactly three places, and the
    // omissions are deliberate: an ordinary non-degenerate step, a taken
    // RIDE, and a START REPAIR (all of which move x). NOT reset by a drop
    // iteration or a zero-multiplier probe: both snap x onto an EQP point
    // already within step_tol of where it was.
    Index degenerate_run = 0;

    // The cap this solve runs at (detail::effective_qp_max_iter). Resolved
    // off `qp_in` (the caller's problem, real bounds) rather than `qp`
    // (the trust-region-narrowed one), deliberately.
    const Index eff_max_iter = detail::effective_qp_max_iter(qp_in, opts_.max_iterations);

    // Working-set independence: the entry detector runs on the first
    // factorization, and again after each removal it makes; `start_pass`
    // stays true until the start repair has had its pass.
    bool entry_check_pending = eff_opts.independent_working_set;
    bool start_pass = true;
    bool recheck_pending = false;
    // The member the last deferred add admitted (kind kEq = none): a re-check
    // that removes it marks it known-dependent at that point (E2 fix1, D3(b)).
    detail::WsMember deferred_member;
    Index shift_adds_checked = 0;
    // THE BORDER RETREAT: set when the add site's no-admissible rule would
    // end the solve on a pass whose factor is the border stack; the rest of
    // the solve runs on the bound-eliminated path (and commits no hot state).
    bool eliminated_only = false;
    // THE STANDSTILL RETREAT's run of qualifying full steps; every pass that does not
    // extend it, by whatever exit, leaves it at zero.
    Index standstill_steps = 0;
    // THE DEAD-END RANK REPAIR's remaining analyses this solve (walk_engine.h, Degeneracy).
    Index rank_repairs_left = detail::kRankRepairBudget;
    // THE STAGNATION READING's run (walk_engine.h): idle full steps since the run's last progress,
    // -1 when no full-step run is open; the run's best objective and working-row residual (and
    // whether that residual sits above the rows' floor); the reading taken, for the next pass's
    // drop rule; the drops it may still make this solve; and whether its one resume from a mu-free
    // point has been spent.
    Index stagnation_idle = -1;
    double stagnation_f = 0.0;
    double stagnation_r = 0.0;
    bool stagnation_r_over_floor = false;
    bool stagnation_read = false;
    // The previous pass held a gray-zone terminal for the ordinary step (KOPT-1X).
    bool gray_hold_next = false;
    // KOPT-1X R2: a return from the certifying site (kGrayReturnBudget) forces the next KKT point's
    // hold, and the returns left.
    bool gray_return_pending = false;
    Index gray_returns_left = detail::kGrayReturnBudget;
    // A return is taken only if the previous one's ordinary step made structural progress (it added
    // a working-set member): a return whose step changes nothing cannot change the next read.
    bool gray_return_progress = true;
    Index stagnation_drops_left = detail::kStagnationDropBudget;
    bool stagnation_resume_spent = false;
    // THE CYCLE-PROOF MEMORY (walk_engine.h, section 4; independent_working_set only).
    const bool cycle_proof = eff_opts.independent_working_set;
    // The objective at `xv` and its rounding floor phi.
    const auto objective_level = [&](const Vec &xv, double &phi) {
        const Vec Hx = qp.H.selfadjointView<Eigen::Upper>() * xv;
        const double gx = qp.g.dot(xv);
        const double xhx = xv.dot(Hx);
        phi = detail::kCycleObjectiveTol * std::max(1.0, std::abs(gx) + 0.5 * std::abs(xhx));
        return gx + 0.5 * xhx;
    };
    // The ROW LEVEL at `xv`: the largest equality-row residual, working-row residual of `ws`, or
    // violation of any other inequality row (a homotopy-shifted row the walk is still driving to
    // feasibility), each in units of its row_tolerance (this pass's multipliers; +inf for a
    // non-finite residual). At most kInfeasibilityMarginFactor is ON ITS ROWS (no violation
    // violation_is_structural calls evidence: THE EQUALITY DRIFT's test). Read off Ae and Ai
    // directly (a moving step's Aix is refreshed later in the pass).
    std::vector<std::uint8_t> row_level_working(static_cast<std::size_t>(mi), 0);
    const auto row_level = [&](const Vec &xv) {
        const double xmag = xv.lpNorm<Eigen::Infinity>();
        double level = 0.0;
        const auto read = [&](double r, double b, double norm1, double lam) {
            const double row_scale = std::max({1.0, std::abs(b), norm1 * xmag});
            const double ratio = r / row_tolerance(row_scale, lam, eff_opts);
            level =
                std::max(level, ratio == ratio ? ratio : std::numeric_limits<double>::infinity());
        };
        for (Index j = 0; j < me; ++j) {
            read(std::abs(qp.Ae.row(j).dot(xv) - qp.be(j)), qp.be(j), ae_row_norm1(j), lambda_e(j));
        }
        if (mi > 0) {
            for (const Index j : ws.active_ineq()) {
                row_level_working[static_cast<std::size_t>(j)] = 1;
            }
            const Vec aix = qp.Ai * xv;
            for (Index j = 0; j < mi; ++j) {
                const double r = aix(j) - qp.bi(j);
                const bool working = row_level_working[static_cast<std::size_t>(j)] != 0;
                read(working ? std::abs(r) : std::max(0.0, r), qp.bi(j), ai_row_norm1(j),
                     working ? lambda_i(j) : 0.0);
            }
            for (const Index j : ws.active_ineq()) {
                row_level_working[static_cast<std::size_t>(j)] = 0;
            }
        }
        return level;
    };
    // PROGRESS of a level over a reference: walk_engine.h's cycle_level_progress (section 4).
    const auto progress = [](double rho, double f, double phi, double rho_ref, double f_ref) {
        return detail::cycle_level_progress(rho, f, phi, rho_ref, f_ref);
    };
    // A moving step to `xv` (rule 1): the point memory clears only on progress over the level it
    // was last cleared at; otherwise it is kept.
    const auto pt_moved = [&](const Vec &xv) {
        ++seen.pt_moves;
        if (!cycle_proof) {
            pt_clear(seen);
            return;
        }
        double phi = 0.0;
        const double f = objective_level(xv, phi);
        const double rho = row_level(xv);
        if (progress(rho, f, phi, seen.pt_anchor_rows, seen.pt_anchor)) {
            pt_clear(seen);
            seen.pt_anchor = f;
            seen.pt_anchor_rows = rho;
        } else {
            // No progress: the releases and re-entries made so far stay on THE ZERO-MOTION CAP's
            // count; the per-point marks (exemptions, the exchange restriction, the
            // known-dependent mark) are the new point's to make (measured: kept across such
            // steps they end correct solves at the exhaustion test and the add-site dead end).
            const Index events = seen.pt_events;
            const Index rereleases = seen.pt_repair_rereleases;
            pt_clear(seen);
            seen.pt_events = events;
            seen.pt_repair_rereleases = rereleases;
            ++counters.point_memory_holds;
        }
    };
    // Rule 2's state: the working-set history (walk_engine.h's CycleHistory), and the best iterate
    // any pass started from (its working set and multipliers).
    detail::CycleHistory cycle_history(qp, ae_row_norm1, ai_row_norm1, eff_opts);
    // Cycle events this solve, and since the best level last progressed: the budget counts the
    // latter (a walk whose best point keeps improving between events is not going round).
    Index cycle_events_seen = 0;
    Index cycle_events_since_best = 0;
    double cycle_best_rho = std::numeric_limits<double>::infinity();
    double cycle_best_f = std::numeric_limits<double>::infinity();
    Vec cycle_best_x;
    WorkingSet cycle_best_ws(0, 0);
    Vec cycle_best_lambda_e;
    Vec cycle_best_lambda_i;
    Vec cycle_best_z;
    bool cycle_best_valid = false;
    // An exit re-seated QPD-P pins on the exact data (THE EXIT RE-PRICE below the loop).
    bool exit_pins_reseated = false;
    // A bounded restart (start repair, post-probe restart, gray return, QPD-P restore): the point
    // memory and the history start afresh.
    const auto cycle_restart = [&] {
        pt_clear(seen);
        seen.pt_anchor = std::numeric_limits<double>::infinity();
        seen.pt_anchor_rows = std::numeric_limits<double>::infinity();
        cycle_history.restart();
    };
    // THE TERMINAL CERTIFICATE's repair budgets (stage B), per solve.
    detail::TerminalCertBudget cert_budget;
    // Design rev 2 (s1i) R1: the point a marginal drop's certificate was last read at, and how many
    // reads it has had (at most kDenseMarginalCertReads per point).
    Vec r1_point;
    Index r1_reads = 0;

    QpStatus status = crossed_bounds ? QpStatus::kInfeasible : QpStatus::kIterationLimit;
#ifdef HVEN_TESTING
    // M7 W2 M5's DEGENERACY ARMS (degeneracy_arm.h). Clears the published
    // stationarity scale so this solve's first drop can never be judged
    // against the PREVIOUS solve's scale, re-arms an arm a previous solve
    // disarmed, and stamps the solve so no cached decomposition can be reused
    // across two problems; it arms nothing and starts nothing.
    detail::testing::QpDegeneracyArmState::begin_solve();
    // ARM B1's ENTRY REPAIR (amendment A3), AND IT RUNS BEFORE THE OBSERVER
    // OPENS THIS SOLVE, deliberately. `ws` at this point is the set the walk
    // would start from -- the seed ingest and the seeding `refresh_shifts` are
    // both above -- and the repair is the last thing that can change it. Taking
    // the observer's seed snapshot AFTER the repair is what makes the trace's
    // starting working set the set the walk actually starts from; a snapshot
    // taken before it would describe a set no pass ever runs on. Unarmed this
    // does nothing at all, so the ORDER of the three seam calls below is the
    // only thing that changes for an unarmed run, and none of them reads the
    // others' state. Armed, it establishes the INVARIANT every later verdict
    // is conditional on -- and when it cannot (the mandatory rows are
    // themselves dependent) it disarms, so the solve below runs production's
    // statements from here on.
    if (detail::testing::QpDegeneracyArmState::independent_add_on()) {
        detail::testing::b1_entry_repair(qp, ws);
    }
    // THE WALK'S READ-ONLY TEST SEAM (docs/testing.md; declarations in
    // walk_trace.h, which compiles to nothing without HVEN_TESTING).
    // `ws` here is the set the first pass starts from: the seed ingest, the
    // seeding refresh_shifts and arm B1's entry repair are all above.
    detail::testing::QpWalkObserver::begin_solve(warm, n, me, mi, eff_max_iter, ws);
    // M7 W2 M4's ANTI-CYCLING ARMS (anti_cycling_arm.h). With no arm armed
    // this starts nothing and every hook below runs production's statements.
    // Armed, it begins EXPAND's first expanding sequence (§4.2) for this solve.
    detail::testing::QpAntiCycleArmState::begin_solve();
    // M7 W2 M5's POST-DROP INERTIA DIAGNOSTIC owns its OWN factor and its OWN
    // face, and never the engine's. That is the whole of why it is bit-neutral
    // on every algebra path rather than only on the eliminated one: the
    // measurement is taken by calling `eliminated_candidate` directly on a
    // LOCAL `KktFactor` and a LOCAL `EliminatedFace`, so `kkt`, `face` and the
    // live border stack are untouched, and the pass's counters are saved and
    // restored around the call. Created LAZILY, so a run that never arms the
    // diagnostic constructs no backend factor at all -- and `make_unique` here
    // rather than a member or a new `#include`, because `walk_engine.h` already
    // brings in <memory> (`border_` is a shared_ptr) and an include added at
    // the top of THIS file would move the `__LINE__` immediate of the
    // `assert()` above, which is exactly the instruction-stream move the seam's
    // placement rules exist to avoid.
    std::unique_ptr<detail::KktFactor> diag_kkt;
    EliminatedFace diag_face;
#endif
    // A dual_mu rung's companion: the factor state is discarded so the next pass factorizes at
    // the new dual_mu (THE RELEASE RE-ADMISSION; section 4c's REGULARIZATION FOOTPRINT).
    const auto discard_factor_state = [&] {
        if (border_.use_count() > 1) {
            border_ = std::make_shared<BorderState>(0, dense_policy_);
        } else {
            border_->schur.reset();
            border_->latched = false;
            border_->k0_rows.clear();
            border_->ledger.clear();
            detail::clear_platform_retake_request(border_->kkt);
        }
        face.factorized = false;
    };
    // THE REGULARIZATION FOOTPRINT's rung (section 4c) is kept only when the face it re-solves
    // factors trusted: the dual_mu it replaced, while one is pending. A reverted rung has spent
    // the solve's kMaxFootprintRungs, so it ends footprint rungs.
    double footprint_rung_from = 0.0;
    static_assert(detail::kMaxFootprintRungs == 1,
                  "a reverted footprint rung ends rungs by the cap");
    // Set when the footprint ride's add site passed its blocker over to a landing point outside
    // the row budget: the next pass (the same pass solved again) does not ride.
    bool footprint_ride_refused = false;
    // THE STOP POLL (M8 AP-5 G4), hoisted: null unless the SQP driver armed it.
    const std::atomic<bool> *const stop = stop_flag_;
    detail::poll_stop_begin_solve(stop, detail::StopPollSite::kWalk);
    // THE FACE EACH PASS'S EQP WAS SOLVED ON, kept beside the answer: its lambda_w is indexed by
    // this set's active_ineq() order and its x by these bound states, so the terminal polish's
    // stage 1 may price it only on a working set equal to this one (polish_terminal_point).
    // Re-assigned per pass into the same storage.
    WorkingSet eqp_ws = ws;
    // THE METRIC-FREE INDEPENDENCE TEST (QpOptions::metric_free_independence, EXPERIMENTAL;
    // walk_engine.h). Held across passes; a pass uses it when its free-column count is within
    // detail::kDenseIndependenceCap and no reading has handed the solve back to the default test.
    std::optional<detail::DenseIndependence> dense_ind;
    if (eff_opts.independent_working_set && eff_opts.metric_free_independence) {
        dense_ind.emplace(eff_opts.independence_sigma_tol);
    }
    bool dense_fallback = false;
    bool dense_was_capped = false;
    const auto dense_for_pass = [&]() -> detail::DenseIndependence * {
        if (!dense_ind.has_value() || dense_fallback) {
            return nullptr;
        }
        if (ws.num_free() > detail::kDenseIndependenceCap) {
            dense_was_capped = true;
            return nullptr;
        }
        return &*dense_ind;
    };
    for (Index iter = 0; !crossed_bounds && iter < eff_max_iter; ++iter) {
        if (detail::poll_stop(stop, detail::StopPollSite::kWalk)) [[unlikely]] {
            break; // status is still kIterationLimit: the cap's exit
        }
        ++counters.minor_iters;
        detail::DenseIndependence *dense_pass = dense_for_pass();
        if (dense_ind.has_value() && !dense_fallback && dense_pass == nullptr) {
            ++counters.indep_cap_passes;
        }
        const Index standstill_steps_in = standstill_steps;
        standstill_steps = 0;
        const Index stagnation_idle_in = stagnation_idle;
        stagnation_idle = -1;
        const bool stagnation_read_in = stagnation_read;
        stagnation_read = false;
        const bool gray_hold_prev = gray_hold_next;
        gray_hold_next = false;
        const bool gray_return_pending_in = gray_return_pending;
        const bool footprint_ride_refused_in = footprint_ride_refused;
        footprint_ride_refused = false;
        // A pass that is solved again without moving (a footprint rung, its revert, a refused
        // footprint ride) hands the next pass the run state it was handed.
        const auto resolve_pass_again = [&] {
            standstill_steps = standstill_steps_in;
            stagnation_idle = stagnation_idle_in;
            stagnation_read = stagnation_read_in;
            gray_hold_next = gray_hold_prev;
            gray_return_pending = gray_return_pending_in;
        };
        // This pass issued the hold (set below); it is SPENT only by an ordinary step that runs.
        bool gray_hold_issued = false;
        bool gray_hold_forced = false; // issued by a return from the certifying site
#ifdef HVEN_TESTING
        detail::testing::qp_repair_seam_note_prev(gray_hold_prev);
#endif
#ifdef HVEN_TESTING
        // One declaration covers every exit this loop body has: the record is
        // emitted by this object's DESTRUCTOR, so a `continue`, a `break` and
        // the fall-through all record, and a path added later cannot silently
        // stop recording.
        detail::testing::QpWalkMinorScope walk_obs(ws, x, counters, iter);
#ifdef HVEN_TESTING
        // THE OBJECTIVE AT THIS PASS'S INCOMING ITERATE (walk_trace.h's obj_in),
        // so the ordinary step's DESCENT INVARIANT is decidable from the trace. One
        // mat-vec into storage the loop never reads; nothing here is a decision.
        walk_obs.record().obj_in =
            qp.g.dot(x) + 0.5 * x.dot(qp.H.selfadjointView<Eigen::Upper>() * x);
        // How far the iterate sits off the constraints the EQP holds at
        // EQUALITY: the equality rows, the WORKING inequality rows (read off
        // the maintained Aix rather than recomputed), and the pinned bounds.
        const auto obs_active_res = [&] {
            double res =
                working_row_residual(qp, ws, x, Aix, ai_row_norm1, ae_row_norm1, eff_opts).largest;
            for (Index i = 0; i < qp.n(); ++i) {
                const BoundState st = ws.bound_state()[static_cast<std::size_t>(i)];
                if (st == BoundState::kAtUpper) {
                    res = std::max(res, std::abs(x(i) - qp.upper(i)));
                } else if (st == BoundState::kAtLower || st == BoundState::kFixed) {
                    res = std::max(res, std::abs(x(i) - qp.lower(i)));
                }
            }
            return res;
        };
#endif

        // ARM E, EXPAND §4.2: `delta_k <- delta_{k-1} + tau` ((4.2)) at the
        // START of every minor, and §4.3's RESET once the expanding sequence
        // has RUN its K iterations -- so the K-th minor runs at delta_K and the
        // reset falls at the (K+1)-th, which is §4.3's own order and was the
        // review's Important 1. `begin_minor()` returns false for every arm but
        // E, and for E it returns true only after a sequence has completed.
        if (detail::testing::QpAntiCycleArmState::begin_minor()) {
            using Ac = detail::testing::QpAntiCycleArmState;
            // §4.3 step (1): "every nonbasic variable that lies within delta_f
            // of a bound is moved exactly onto the bound", counting the
            // adjustments larger than eps^(2/3) as "nontrivial". A variable
            // PINNED in this walk's working set is the active-set analogue of
            // a nonbasic variable; the free ones are what the EQP solves for.
            for (Index i = 0; i < n; ++i) {
                const BoundState st = ws.bound_state()[static_cast<std::size_t>(i)];
                double b = 0.0;
                if (st == BoundState::kAtUpper) {
                    b = qp.upper(i);
                } else if (st == BoundState::kAtLower || st == BoundState::kFixed) {
                    b = qp.lower(i);
                } else {
                    continue;
                }
                const double moved = std::abs(x(i) - b);
                if (moved <= Ac::params.delta_master) {
                    if (moved > Ac::params.reset_nontrivial) {
                        ++Ac::reset_nontrivial_moves;
                    }
                    x(i) = b;
                }
            }
            // §4.3 step (2) -- "the basic variables are recomputed in terms of
            // the newly adjusted nonbasic variables" -- is exactly what the
            // EQP solve a few lines below does from the re-projected iterate,
            // so no separate recomputation is needed. The shifts are refreshed
            // because x moved, the same way every other x-moving branch of
            // this loop refreshes them.
            refresh_shifts(qp, x, ai_row_norm1, lambda_i, ws, Aix, shift, counters, seen, eff_opts);
            Ac::note_reset(); // §4.3 step (3): delta <- delta_0, new sequence
        }
#endif

        // QPD R1a: a flagged pass after the first spends a lifetime unit; a flag whose tracked
        // members have all left W clears.
        detail::band_pass_top(seen.band, counters, ws);

        // THE ZERO-MOTION CAP (design amendment QPD-A2, section 2.5): a walk's releases and
        // re-entries at one iterate number at most 2 (n + mi + pt_repair_rereleases), the dead-end
        // repair's re-releases being counted and budgeted; only a repeat release by a mechanism
        // with no budget (the zero-multiplier probe's drop, the dependency check's removal) reaches
        // it. HVEN_QPD_ZERO_MOTION_CAP_SIZE is the identity in production and, under HVEN_TESTING,
        // the cap-size seam (walk_trace.h, docs/testing.md).
        if (eff_opts.independent_working_set &&
            seen.pt_events >
                HVEN_QPD_ZERO_MOTION_CAP_SIZE(2 * (n + mi + seen.pt_repair_rereleases))) {
            ++counters.zero_motion_cap_hits;
            status = QpStatus::kNumericalError;
#ifdef HVEN_TESTING
            walk_obs.record().action = detail::testing::QpWalkAction::kTerminal;
#endif
            break;
        }

        // Stamp addition numbers on whatever joined the working set since
        // the last iteration, BEFORE anything this iteration changes it,
        // so the record reflects the order the loop actually built the
        // working set in (section 4b's zero-multiplier probe reads it).
        probe.refresh(ws);

        detail::InertiaVerdict verdict = detail::InertiaVerdict::kOk;
#ifdef HVEN_TESTING
        // Cleared BEFORE the call, so a pass that reaches no verdict site
        // records ABSENCE rather than the previous pass's evidence.
        detail::testing::qp_walk_reset_eqp();
#endif
        EqpResult eqp =
            eliminated_only
                ? eliminated_candidate(qp, ws, x, kkt, face, counters, verdict, eff_opts)
                : eqp_candidate(qp, ws, x, kkt, face, *border_, counters, verdict, eff_opts);
        if (dense_pass != nullptr) {
            nullspace_eqp_pass(qp, ws, x, *dense_pass, dense_was_capped, eqp, counters, eff_opts);
        }
        eqp_ws = ws;
        if (verdict == detail::InertiaVerdict::kSuspect) {
            ++counters.inertia_suspect_verdicts;
        } else if (verdict == detail::InertiaVerdict::kWrong) {
            ++counters.inertia_wrong_verdicts;
        }
#ifdef HVEN_TESTING
        // Snapshotted IMMEDIATELY: section 4b's zero-multiplier probe re-enters
        // the same verdict site for HYPOTHETICAL working sets later in this very
        // pass, and what it writes must not be read as this pass's main verdict.
        walk_obs.snapshot_eqp();
        walk_obs.record().inertia_verdict = static_cast<int>(verdict);
        walk_obs.record().primal_delta = eff_opts.primal_regularization;
        walk_obs.record().dual_mu = eff_opts.dual_regularization;
        walk_obs.record().eqp_row_residual = eqp.row_residual;
        walk_obs.record().eqp_residual_ratio = eqp.residual_ratio;
        walk_obs.record().eqp_residual_iters = eqp.residual_refine_iters;
        walk_obs.record().eqp_residual_refused = eqp.residual_refused ? 1 : 0;
#endif
        if (footprint_rung_from > 0.0) {
            // A footprint rung's face below the backend's static-pivot floor: reverted, and no
            // further footprint rung this solve (the pass is solved again at the restored mu).
            const double restored = footprint_rung_from;
            footprint_rung_from = 0.0;
            if (verdict == detail::InertiaVerdict::kSuspect) {
                eff_opts.dual_regularization = restored;
                ++counters.ascent_footprint_rung_reverts;
                discard_factor_state();
                resolve_pass_again();
#ifdef HVEN_TESTING
                walk_obs.record().ascent_footprint =
                    detail::testing::QpWalkFootprint::kRungReverted;
                walk_obs.record().action = detail::testing::QpWalkAction::kFootprintRung;
                walk_obs.record().dx_inf = 0.0;
                walk_obs.record().active_res_inf = obs_active_res();
                walk_obs.record().post_drop = last_drop.active;
#endif
                continue;
            }
        }

        // THE EQP-SITE RESIDUAL CHECK's REFUSAL (section 5; eqp_solve.h states the
        // check), and a NON-FINITE answer, which is the same statement at its limit.
        // The answer this pass was handed does not solve the system it came out of;
        // the border path's own retreat to the bound-eliminated form has already been
        // spent inside the call.
        //
        // THE RETREAT IS THE ENGINE'S OWN LADDER, not a new exit: an untrustworthy
        // factorization is exactly what section 4b's SUSPECT-STALL escalation
        // answers, and it answers it by CHANGING THE SYSTEM -- one decade of
        // primal_delta per rung, at most kMaxSuspectEscalations rungs, the border
        // state discarded so the new delta reaches K0. That is the right response
        // here for the reason the check itself gives: the residual is large because
        // the free block along a flat face IS delta*I, and a decade more delta is a
        // decade less of that. Measured: without the ladder the same refusal ends
        // five A0_YORKNET cells and two certified Cs_STEENBRB cells at their first
        // refused pass. NO STEP IS TAKEN TOWARD A REFUSED ANSWER WHILE THE LADDER
        // HAS RUNGS; what an EXHAUSTED ladder does is below, and section 5 states
        // the rule (E4-4 as amended). `counters.eqp_residual_refusals` carries the
        // reason.
        //
        // THE STEP'S ROW-DRIFT CHECK (fix round 2) rides the SAME refusal, for
        // the same reason and into the same ladder: lambda -- the size of the
        // drift -- scales as 1/primal_delta on the flat face that produces it. See
        // eqp_answer_drifts_off_met_rows for the measurement.
        const bool eqp_not_finite = !eqp.x.allFinite();
        const bool eqp_drifted =
            !eqp_not_finite && eqp_answer_drifts_off_met_rows(qp, ws, x, eqp, Aix, ai_row_norm1,
                                                              ae_row_norm1, eff_opts);
        const bool drift_only = eqp_drifted && !eqp.residual_refused && !eqp_not_finite;
        if (eqp.residual_refused || eqp_not_finite || eqp_drifted) {
            if (drift_only) {
                ++counters.eqp_row_drift_refusals;
            }
            if (counters.suspect_escalations < detail::kMaxSuspectEscalations) {
                ++counters.suspect_escalations;
#ifdef HVEN_TESTING
                walk_obs.record().action = detail::testing::QpWalkAction::kSuspectEscalation;
#endif
                eff_opts.primal_regularization *= detail::kSuspectDeltaFactor;
                if (border_.use_count() > 1) {
                    border_ = std::make_shared<BorderState>(0, dense_policy_);
                } else {
                    border_->schur.reset();
                    border_->latched = false;
                    border_->k0_rows.clear();
                    border_->ledger.clear();
                    detail::clear_platform_retake_request(border_->kkt);
                }
                continue;
            }
            // THE EXHAUSTED LADDER IS ADVISORY FOR BOTH REFUSALS, and TERMINAL ONLY
            // FOR A NON-FINITE ANSWER OR A REFUSED SHIFTED ONE (E4-4 as amended,
            // ruling E4-27; section 5 states the rule).
            //
            // The exhaustion is itself evidence: three decades of primal_delta have
            // not brought the row residual down, so the residual is IRREDUCIBLE --
            // which is what an INCONSISTENT row set looks like (the canonical pair
            // e_0 = 0 beside e_0 = 1 at dual_mu = 0), not what an untrustworthy
            // factor looks like -- and the walk's own terminal site already
            // classifies an iterate it cannot leave, kInfeasible on such a set.
            // Classifying HERE instead makes a claim about an iterate the walk has
            // not finished with, and on an ELASTIC RELAXATION (feasible by
            // construction) a mid-walk iterate violates rows it has not reached
            // yet: both alternatives were measured, one costing a certified status
            // and the other producing false census certificates, so the step is
            // taken, the refusals are counted, and the terminal site decides with
            // the evidence it has always used. The cells and the numbers are in
            // docs/notes/data/2026-09-m7-w2-e4-proximal-eqp/REPORT-fix2.md.
            //
            // A NON-FINITE ANSWER STAYS TERMINAL. There the complaint is not about
            // accuracy at all: there is no step to take, and kNumericalError at the
            // finite iterate the walk stands on is the honest exit (E4-4's two NaN
            // cells).
            //
            // SO DOES A REFUSED SHIFTED ANSWER. The exhaustion argument above reads
            // an irreducible residual as evidence about the ROWS; a shifted answer's
            // refusal is evidence about the ANSWER -- it was computed through a
            // shifted factor and does not solve the unshifted system -- so there is
            // no verified step to take, exactly as for a non-finite one. The same
            // exit, at the same finite iterate.
            if (eqp_not_finite || eqp.shifted_refused) {
                if (eqp.shifted_refused) {
                    ++counters.dense_shifted_terminations;
                }
                status = QpStatus::kNumericalError;
#ifdef HVEN_TESTING
                walk_obs.record().action = detail::testing::QpWalkAction::kTerminal;
#endif
                break;
            }
        }

        // INERTIA GATE / TEMPORARY-VERTEX START REPAIR (section 4b). Only
        // at the start: a trustworthy wrong inertia here means the seed
        // working set is second-order inconsistent and the EQP result
        // just computed is a saddle/maximizer, so it is discarded and the
        // iteration retried from the repaired vertex. kSuspect is
        // deliberately NOT a repair trigger, and a wrong inertia LATER is
        // section 4c's ride to handle.
        // WORKING-SET INDEPENDENCE: the entry detector, and its re-check after
        // any growth no pass factor could test (shift adds, repair pins) or an
        // over-count me + |W| > n.
        if (dense_pass != nullptr) {
            // THE METRIC-FREE READING (walk_engine.h): the factor is brought to `ws`; a set the
            // rule has not certified (the entry set, growth no site tested that did not read
            // independent, a return under the cap) is read in full, and its members on the null
            // directions below tau_sigma are released by rank_repair's release rule.
            if (dense_was_capped) {
                dense_pass->rebuild(qp, ws, counters);
                dense_was_capped = false;
            }
            dense_pass->sync(qp, ws, counters);
            if (dense_pass->unread()) {
                const detail::IndepSetReading rd =
                    dense_pass->read_set(qp, ws, shift, eff_opts, counters);
                if (rd.outcome == detail::IndepSetReading::Outcome::kRelease) {
                    for (std::size_t q = 0; q < rd.release.release.size(); ++q) {
                        const detail::WsMember &m = rd.release.release[q];
                        const bool row = m.kind == detail::WsMember::Kind::kRow;
                        if (row) {
                            ws.drop_ineq(m.idx);
                            lambda_i(m.idx) = 0.0;
                        } else {
                            ws.bound_state()[static_cast<std::size_t>(m.idx)] = BoundState::kFree;
                            z(m.idx) = 0.0;
                            ++counters.ws_drops_bound;
                        }
                        ++counters.ws_drops; // a release is a drop for the net identity
                        pt_release(seen, row, m.idx);
                        if (rd.release.release_consistent[q] != 0) {
                            pt_mark(seen, row, m.idx, kPtKnownDependent);
                        }
                    }
                    entry_check_pending = false;
                    recheck_pending = false;
                    shift_adds_checked = counters.shift_adds;
                    deferred_member = detail::WsMember{};
                    farkas = QpFarkasCertificate{};
                    continue;
                }
                if (rd.outcome != detail::IndepSetReading::Outcome::kFullRank &&
                    rd.outcome != detail::IndepSetReading::Outcome::kDegraded) {
                    // kStuck (an inconsistent dependency no member can release), a deficiency
                    // the equality rows alone carry (stage S2's), or a refused reading: the
                    // default test decides the rest of this solve.
                    dense_fallback = true;
                    ++counters.indep_reading_fallbacks;
                    dense_pass = nullptr;
                }
            }
            if (dense_pass != nullptr) {
                counters.indep_degraded_passes += dense_pass->degraded() ? 1 : 0;
#ifdef HVEN_TESTING
                if (detail::testing::QpIndepSeam::on_pass) {
                    detail::testing::QpIndepSeam::on_pass(
                        dense_pass->explicit_rows(), counters.minor_iters, dense_pass->degraded());
                }
#endif
                // The reading replaces the entry detector and its re-check.
                entry_check_pending = false;
                recheck_pending = false;
                shift_adds_checked = counters.shift_adds;
                deferred_member = detail::WsMember{};
            }
        }
        if (eff_opts.independent_working_set && dense_pass == nullptr) {
            // THE INTEGER SCREEN, before any solve: me + |W| > n proves the
            // set dependent.
            const Index ws_count =
                me + static_cast<Index>(ws.active_ineq().size()) + (n - ws.num_free());
            const bool over = ws_count > n;
            if (over) {
                ++counters.ws_count_violations;
            }
            // The add site exchanges rather than admits a dependent blocker,
            // so an over-count comes only from untested growth, which the
            // detector is asked to find.
            const bool untested =
                entry_check_pending || recheck_pending || counters.shift_adds != shift_adds_checked;
            if (untested || over) {
                shift_adds_checked = counters.shift_adds;
                recheck_pending = false;
                const detail::DepFactorView view = dep_factor_view(ws, kkt, face, *border_);
                const detail::EntryDetection det =
                    detail::detect_dependency(qp, ws, view, eff_opts);
                counters.dep_test_solves += det.solves;
                counters.dep_uncertified_trims += det.uncertified_dropped ? 1 : 0;
                counters.dep_uncertified_fallbacks += det.uncertified_fallback ? 1 : 0;
                // A screen-positive set the detector did not resolve is never
                // "independent": counted, and trimmed by count (R6).
                // A miss here (the detector stalls on an over-counted set) is a
                // legitimate, COUNTED outcome, not an invariant: it is counted
                // dep_untested_growth and trimmed by count (R6). It was
                // Debug-asserted until E2 fix3 (settler S27): E2-D4 showed the
                // assert firing on the ACOPR57 dumps at the pre-rule walk, i.e.
                // it asserted a property that is not one; the count is the
                // observation.
                detail::EntryDetection trim;
                if (over && !det.found) {
                    ++counters.dep_untested_growth;
                    trim.found = true;
                    for (Index r = 0; r < me; ++r) {
                        trim.support.push_back({detail::WsMember::Kind::kEq, r});
                    }
                    for (const Index r : ws.active_ineq()) {
                        trim.support.push_back({detail::WsMember::Kind::kRow, r});
                    }
                    for (Index i = 0; i < n; ++i) {
                        if (ws.bound_state()[static_cast<std::size_t>(i)] != BoundState::kFree) {
                            trim.support.push_back({detail::WsMember::Kind::kPin, i});
                        }
                    }
                }
                detail::WsMember removed;
                if ((det.found || trim.found) &&
                    remove_entry_dependency(ws, shift, det.found ? det : trim,
                                            entry_check_pending ? nullptr : &probe,
                                            seen.shift_refused, &removed)) {
                    ++(entry_check_pending ? counters.entry_dependency_removals
                                           : counters.dep_recheck_removals);
                    const bool removed_row = removed.kind == detail::WsMember::Kind::kRow;
                    pt_release(seen, removed_row, removed.idx);
                    if (!entry_check_pending && deferred_member.kind == removed.kind &&
                        deferred_member.idx == removed.idx) {
                        pt_mark(seen, removed_row, removed.idx, kPtKnownDependent);
                    }
                    deferred_member = detail::WsMember{};
#ifdef HVEN_TESTING
                    walk_obs.record().action = detail::testing::QpWalkAction::kDependencyRemoval;
#endif
                    continue;
                }
                deferred_member = detail::WsMember{};
                if (det.found && entry_check_pending) {
                    ++counters.mandatory_dependent_entries;
                }
                entry_check_pending = false;
            }
        }
        const bool first_pass = start_pass;
        start_pass = false;
        // R-C': a kWrong start verdict is re-read before it may repair.
        if (first_pass && verdict == detail::InertiaVerdict::kWrong &&
            !reread_wrong_inertia(qp, ws, x, counters, eff_opts, verdict)) {
            // Whether this pass holds a factor for `ws` BEFORE the repair probes (E2 fix8,
            // F7-1 below); read only by the independent-working-set walk.
            const bool view_before_repair = eff_opts.independent_working_set &&
                                            dep_factor_view(ws, kkt, face, *border_).usable();
            if (repair_temporary_vertex(qp, ws, x, kkt, face, *border_, counters, eff_opts,
                                        dense_for_pass())) {
#ifdef HVEN_TESTING
                walk_obs.record().action = detail::testing::QpWalkAction::kStartRepair;
#endif
                degenerate_run = 0; // observation only -- x moved onto bounds
                recheck_pending = eff_opts.independent_working_set;
                cycle_restart();
                // Pinning moved x onto bounds, which can violate general
                // rows; the homotopy picks them up exactly as at a start
                // point.
                refresh_shifts(qp, x, ai_row_norm1, lambda_i, ws, Aix, shift, counters, seen,
                               eff_opts);
                continue;
            }
            // E2 FIX8, F7-1: THE REPAIR UNDID ITSELF, AND THE PASS MAY NOT RUN ON WHAT IT
            // LEFT BEHIND. `ws` and `x` are restored, but when the repair PROBED, `face` and
            // the border stack describe the last set it probed -- so this pass would run
            // every dependency test at its add site with no factor that holds its working
            // set (which is how E2 fix7's un-run test was reached in the first place). Such
            // a pass is SPENT instead: the next one re-establishes the factor by the
            // ordinary route -- a fresh factorization on the eliminated path, sync_borders
            // on the border path -- and `first_pass` is already false, so the repair cannot
            // be re-attempted and this cannot loop. Nothing is lost: the repair moved
            // neither `ws` nor `x`, so the pass had made no progress to keep.
            //
            // ONLY WHEN THE REPAIR TOOK THE PASS'S FACTOR AWAY. The test is the one the add
            // site itself reads (dep_factor_view), before and after: a repair that failed
            // WITHOUT probing (every candidate certified dependent or unpinnable) left the
            // factor alone, and a pass that held no testable factor before the repair (the
            // border path with no Schur complement yet) loses nothing to it -- spending
            // either would buy a pass, and on the eliminated path a factorization, for
            // nothing. Its dependency tests then run on what they would have run on anyway,
            // and a test with no factor is fix7's un-run verdict, not a stale one.
            //
            // GATED ON independent_working_set, and the gate is the point. What a stale
            // `face` costs is a DEPENDENCY TEST with nothing to test against, and only the
            // independent-working-set walk takes one: with the option off the only reader is
            // the next pass's own `face.holds` reuse check, which would fail on that state
            // anyway, so the option-off walk loses nothing by falling through and its every
            // counter stays byte-identical. That matters beyond tidiness -- the
            // `independent-working-set-off` label is the declared CONTROL arm of every E2
            // re-take, and a fix that moves the control is a fix that cannot be read.
            if (view_before_repair && !dep_factor_view(ws, kkt, face, *border_).usable()) {
                ++counters.dep_repair_restarts;
#ifdef HVEN_TESTING
                walk_obs.record().action = detail::testing::QpWalkAction::kStartRepairRefused;
#endif
                continue;
            }
        }

        price(qp, ws, eqp, lambda_e, lambda_i, z);

        // THE EQUALITY DRIFT (section 4c): once the iterate has met its equality
        // rows it keeps meeting them -- a CHECKED invariant, counted. "Met" is
        // the terminal classifier's own test, row by row, on this pass's
        // multipliers: a residual section 5 would not call a violation is not a
        // drift either, and an invariant stated any tighter fires on the accuracy
        // the regularized walk legitimately holds (ACOPR57_def qp0's own optimal
        // iterate sits 6.1e-7 off its rows). Nothing re-projects the iterate.
        bool eq_rows_violated = false;
        if (eff_opts.independent_working_set && me > 0) {
            const Vec eq_resid = qp.Ae * x - qp.be;
            const double xmag = x.lpNorm<Eigen::Infinity>();
            bool eq_structural = false;
            for (Index j = 0; j < me && !eq_structural; ++j) {
                const double v = std::abs(eq_resid(j));
                const double row_scale =
                    std::max({1.0, std::abs(qp.be(j)), ae_row_norm1(j) * xmag});
                eq_structural = violation_is_structural(v, row_scale, lambda_e(j), eff_opts);
            }
            eq_rows_violated = eq_structural;
            if (!eq_structural) {
                eq_rows_met = true;
            } else if (eq_rows_met) {
                ++counters.eq_drift_violations;
            }
        }
        // THE CYCLE-PROOF MEMORY's working-set history (rule 2, walk_engine.h section 4), read at
        // the iterate the pass starts from; the best iterate on this pass's multipliers.
        if (cycle_proof) {
            std::uint64_t sig1 = 0x9e3779b97f4a7c15ULL;
            std::uint64_t sig2 = 0xc2b2ae3d27d4eb4fULL;
            const auto fold = [&](std::uint64_t key) {
                // Two independent splitmix64 finalizers, summed: order-independent.
                std::uint64_t a = key * 0x9e3779b97f4a7c15ULL;
                a = (a ^ (a >> 30)) * 0xbf58476d1ce4e5b9ULL;
                a = (a ^ (a >> 27)) * 0x94d049bb133111ebULL;
                sig1 += a ^ (a >> 31);
                std::uint64_t b = (key + 0x632be59bd9b4e019ULL) * 0xff51afd7ed558ccdULL;
                b = (b ^ (b >> 33)) * 0xc4ceb9fe1a85ec53ULL;
                b = (b ^ (b >> 29)) * 0x165667b19e3779f9ULL;
                sig2 += b ^ (b >> 32);
            };
            for (const Index j : ws.active_ineq()) {
                fold(static_cast<std::uint64_t>(j) * 4U);
            }
            for (Index i = 0; i < n; ++i) {
                const BoundState st = ws.bound_state()[static_cast<std::size_t>(i)];
                if (st != BoundState::kFree) {
                    fold(static_cast<std::uint64_t>(mi + i) * 4U + static_cast<std::uint64_t>(st));
                }
            }
            // The best iterate is read at every pass (a pass that changes the working set and is
            // undone before the next price -- the dependency re-check's removal -- would otherwise
            // hide the point it started from: NET3's optimum).
            double phi = 0.0;
            const double f = objective_level(x, phi);
            const double rho = row_level(x);
            if (progress(rho, f, phi, cycle_best_rho, cycle_best_f)) {
                cycle_events_since_best = 0;
                cycle_best_rho = rho;
                cycle_best_f = f;
                cycle_best_x = x;
                cycle_best_ws = ws;
                cycle_best_lambda_e = lambda_e;
                cycle_best_lambda_i = lambda_i;
                cycle_best_z = z;
                cycle_best_valid = true;
            }
            // THE WORKING-SET HISTORY (CycleHistory): the previous working set recorded as left
            // when this pass runs on another, and the cycle-event test at a re-entry; its levels
            // are read under the working set they belong to.
            const bool cycle_event =
                cycle_history.on_pass(sig1, sig2, ws.active_ineq(), x, f, phi, seen.pt_moves);
            if (cycle_event) {
                ++counters.cycle_events;
                ++cycle_events_seen;
                ++cycle_events_since_best;
                if (cycle_events_since_best >= detail::kCycleEventBudget) {
                    // The budget is spent: the walk ends at its best point with the cap's
                    // status (rule 2), reached early.
                    if (cycle_best_valid && progress(cycle_best_rho, cycle_best_f, phi, rho, f)) {
                        x = cycle_best_x;
                        ws = cycle_best_ws;
                        lambda_e = cycle_best_lambda_e;
                        lambda_i = cycle_best_lambda_i;
                        z = cycle_best_z;
                        // THE SWAPPED-IN BEST MAY CARRY QPD-P SHIFTS a later restore cleared
                        // (the restore sites at a perturbed KKT point or certificate resume
                        // with `active` = 0 and do not reset the best): when the perturbation
                        // was ever armed its pins are re-seated on the exact bounds here, and
                        // the post-loop restore has nothing left to do. `Aix` and the shifts
                        // are not refreshed: nothing after the loop reads them.
                        if (seen.perturb.enabled && seen.perturb.work != nullptr) {
                            const bool shifted = seen.perturb.active > 0;
                            detail::perturb_restore(seen.perturb, ws, x);
                            exit_pins_reseated = true;
                            if (shifted) {
                                ++counters.perturb_resets;
                            }
                        }
                    }
                    ++counters.cycle_stops;
#ifdef HVEN_TESTING
                    walk_obs.record().action = detail::testing::QpWalkAction::kCycleStop;
#endif
                    break; // status is still kIterationLimit
                }
                // The solve's first event arms the least-index drop and the QPD-P
                // perturbation (unless QPD R1a owns the ratio test) and restarts the history:
                // the armed walk is stopped only by a cycle of its own.
                if (cycle_events_seen == 1) {
                    cycle_history.clear_history();
                }
                seen.cycle_least_index = true;
                if (cycle_events_seen == 1 && !seen.perturb.enabled && perturbation_armable &&
                    qp_mut != nullptr) {
                    if (!seen.band.enabled) {
                        seen.band.enabled = true;
                        seen.band.budget = detail::band_budget(n, mi);
                        seen.band.ai_row_norm1 = &ai_row_norm1;
                        seen.band.ftol = eff_opts.feasibility_tol;
                        seen.band.pick_ratio = false;
                    }
                    if (seen.band.colcap.empty()) {
                        seen.band.colcap = detail::band_column_caps(qp);
                    }
                    detail::perturb_init(seen.perturb, *qp_mut, *qp_mut, x, seen.band.colcap,
                                         eff_opts.feasibility_tol);
                }
            }
        }
        // The factor this pass holds for `ws`; valid until `ws` changes. THE SADDLE
        // EXIT replaces it with its own mu-free factor of the dead end's face.
        detail::DepFactorView pass_view = eff_opts.independent_working_set
                                              ? dep_factor_view(ws, kkt, face, *border_)
                                              : detail::DepFactorView{};
        pass_view.dense = dense_pass != nullptr ? dense_for_pass() : nullptr;

        const Vec p = eqp.x - x;

        // Whatever the previous iteration's drop rule released. Consumed
        // here whether or not the ride below fires, so it can never arm an
        // iteration that did not follow a drop.
        const DropRecord dropped = last_drop;
        last_drop = DropRecord{};

        const double x_inf = x.lpNorm<Eigen::Infinity>();
        const double step_tol = detail::qp_no_motion_tol(eff_opts.feasibility_tol, x_inf);
        const double p_inf = p.lpNorm<Eigen::Infinity>();

        // THE FREE-BLOCK STATIONARITY RESIDUAL at the iterate this pass started
        // from, with the multipliers `price` just produced, and the largest term
        // that went into it. PRODUCTION since M7 W2 E4: this is the walk's KKT-point
        // test (section 5), not a diagnostic -- the seam below reports these two
        // values rather than recomputing them, so the trace and the branch cannot
        // disagree.
        double stat_scale = 1.0;
        const double stat_free_inf =
            detail::free_block_stationarity(qp, x, ws, lambda_e, lambda_i, stat_scale);
#ifdef HVEN_TESTING
        walk_obs.record().step_tol = step_tol;
        walk_obs.record().p_inf = p.lpNorm<Eigen::Infinity>();
        {
            // THE SEAM'S DISCRIMINATING READ-OUT (FIX-ROUND 1). Everything in
            // this block is computed into the observer's own record from state
            // the loop already holds, by mat-vecs at worst. It performs NO
            // factorization and NO linear solve, touches no engine state and no
            // counter, and nothing below reads any of it.
            detail::testing::QpWalkMinorRecord &r = walk_obs.record();
            r.p_sq = p.squaredNorm();
            {
                const Vec hp = qp.H.selfadjointView<Eigen::Upper>() * p;
                r.step_php = p.dot(hp);
                r.step_slope = (qp.H.selfadjointView<Eigen::Upper>() * x + qp.g).dot(p);
                r.step_in_face = ride_stays_in_working_set(qp, ws, p) ? 1 : 0;
            }

            // The UNREGULARIZED first-order residual over the free block and its
            // scale, as computed ABOVE, in production, for the KKT-point test.
            // Reported, not recomputed (M7 W2 E4).
            r.stat_free_inf = stat_free_inf;
            r.stat_scale = stat_scale;
            // M7 W2 M5, ARM A: the SAME scale, published for the drop rule.
            // `drop_worst` multiplies `opt_tol` by this rather than deriving a
            // second scale of its own -- the internal-consistency argument the
            // arm rests on is that its threshold IS the quantity
            // `free_block_stationarity` computes, so it has to be that value
            // and not a recomputation of it. The one approximation (this is
            // the scale at the pass's STARTING iterate, while `drop_worst`
            // runs after the KKT-point branch snaps `x = eqp.x`) is bounded
            // and declared in degeneracy_arm.h.
            detail::testing::QpDegeneracyArmState::publish_scale(stat_scale);

            r.active_res_inf = obs_active_res();

            // THE CONSTRAINT THE PREVIOUS PASS RELEASED, on every post-drop
            // pass whether or not section 4c's ride is reached below: without
            // it "the direction points back through the bound just released"
            // has to be inferred from the add that follows.
            r.post_drop = dropped.active;
            if (dropped.active) {
                r.released_block = dropped.is_ineq ? detail::testing::QpWalkBlock::kIneq
                                                   : detail::testing::QpWalkBlock::kBound;
                r.released_index = dropped.idx;
                r.released_side = dropped.from;
                r.p_released = dropped.is_ineq ? qp.Ai.row(dropped.idx).dot(p) : p(dropped.idx);
                r.released_directional = dropped_directional(qp, dropped, p);
                // g^T p with g = Hx + g: the SLOPE section 4c's ride_sign reads.
                // Recorded here rather than only inside the ride, so a pass whose
                // curvature gate never fired still reports it.
                r.ride_slope = (qp.H.selfadjointView<Eigen::Upper>() * x + qp.g).dot(p);
            }
        }
#endif
        // ==================================================================
        // THE KKT-POINT TEST (section 5, M7 W2 E4 ruling E4-2). Two disjuncts,
        // and the SECOND is the test:
        //
        //   ZERO MOTION: ||p||inf <= step_tol. Kept exactly as it was, and kept
        //     for exactly what it always was -- the observation that the EQP
        //     answer IS this iterate, so snapping onto it is free. It is no
        //     longer asked to certify convergence on its own, because under the
        //     proximal centring it cannot: on a flat face p = -(1/delta) P_Z g,
        //     so a reduced gradient of 1e-17 produces a step of 2.8e-09 against
        //     a step_tol of 1e-09, and 300 consecutive full steps were measured
        //     around a point whose rows were met to 5e-14 (E3 §3e). delta*||p||
        //     is the reduced gradient's size; ||p|| is not.
        //
        //   STATIONARY ON THE WORKING SET: the free-block stationarity residual
        //     is within opt_tol of its own scale AND no row or bound carries a
        //     STRUCTURAL violation -- the engine's two existing tests, the same
        //     two the terminal classification below decides kOptimal on, asked
        //     here so the loop can RECOGNISE the point it is standing on. Both
        //     halves are needed: the residual alone says the multipliers price
        //     the gradient, and the rows say the iterate is actually ON the face
        //     it priced them over (under the proximal centring a row residual r
        //     contributes a step of order r/delta, so a point off its rows is
        //     exactly the case ||p|| would have caught and no longer does).
        //
        // NOTHING MOVES ON THE SECOND DISJUNCT. The snap `x = eqp.x` is taken
        // only for zero motion, where it moves the iterate by at most step_tol;
        // a stationary point is already the answer, and stepping to the proximal
        // minimiser from it would move x by up to opt_tol*scale/delta with no
        // ratio test having been run. `Aix` and the shifts are therefore still
        // exactly as the previous pass's refresh_shifts left them for this x,
        // which is why no refresh is needed (or taken) on that path.
        // ==================================================================
        const bool zero_motion = p_inf <= step_tol;
        // THE STANDSTILL RETREAT (walk_engine.h): a border-stack pass whose inertia reads kWrong
        // while the iterate carries a structural equality violation qualifies; zero motion on
        // it, or a second consecutive full step (end of pass), retreats.
        const bool standstill_face =
            eq_rows_violated && !eliminated_only &&
            opts_.working_set_algebra == QpWorkingSetAlgebra::kSchurBorder &&
            verdict == detail::InertiaVerdict::kWrong;
        if (zero_motion && standstill_face) {
            eliminated_only = true;
            ++counters.standstill_retreats;
            recheck_pending = true;
#ifdef HVEN_TESTING
            walk_obs.record().action = detail::testing::QpWalkAction::kEliminatedRetreat;
#endif
            continue;
        }
        const bool stationary_proper =
            !zero_motion && detail::free_block_is_stationary(stat_free_inf, stat_scale, eff_opts) &&
            worst_structural_violation(qp, x, Aix, ai_row_norm1, lambda_i, ae_row_norm1, lambda_e,
                                       eff_opts) == 0.0;
        // THE STAGNATION READING (walk_engine.h): this pass is a KKT point of the working set for
        // the drop rule alone, never for the classification.
        const bool stagnation_only = stagnation_read_in && !zero_motion && !stationary_proper;
        const bool stationary_on_ws = stationary_proper || stagnation_only;
        // `ride_blocked`: a ride's first blocker tested dependent, and the add site
        // below decides it along `ride.dir` (THE DECLINED RIDE, section 4c; or THE
        // SADDLE EXIT's ride, `saddle_blocked`, which re-arms nothing).
        bool ride_blocked = false;
        bool saddle_blocked = false;
        bool ascent_blocked = false; // THE ASCENT GUARD's (4c), a subset of saddle_blocked
        RideBlocker ride;
        if (zero_motion || stationary_on_ws) {
            // A KKT point of the current working set: snap onto it (zero motion
            // only -- see above), then let the multipliers decide.
            if (zero_motion) {
                x = eqp.x;
                refresh_shifts(qp, x, ai_row_norm1, lambda_i, ws, Aix, shift, counters, seen,
                               eff_opts);
            }
#ifdef HVEN_TESTING
            // Claimed here and overridden below by whichever branch of the
            // classification actually runs: reaching this line means the pass
            // was a KKT point of the current working set.
            walk_obs.record().action = detail::testing::QpWalkAction::kDropDantzig;
#endif
            double exempt_worst = 0.0;
            // R1 (design rev 2): the set with the drop's member still held, kept only where R1 can
            // read it (the metric-free test on, a KKT point reached by zero motion or with no
            // step).
            const bool r1_armed = eff_opts.independent_working_set &&
                                  eff_opts.metric_free_independence && !stagnation_only;
            std::optional<WorkingSet> r1_held;
            if (r1_armed) {
                r1_held.emplace(ws);
            }
            const DropRecord r1_prev_drop = last_drop;
            bool dropped_one = eff_opts.independent_working_set
                                   ? drop_worst(qp, shift, lambda_i, z, ws, last_drop, counters,
                                                &seen, &exempt_worst)
                                   : drop_worst(qp, shift, lambda_i, z, ws, last_drop, counters);
            if (dropped_one && eff_opts.independent_working_set &&
                eff_opts.metric_free_independence &&
                last_drop.violation < marginal_drop_level(lambda_e, lambda_i, z, eff_opts)) {
                ++counters.indep_marginal_drops; // R1's condition (design rev 2 step 0)
                if (r1_armed) {
                    // THE CERTIFICATE BEFORE A MARGINAL RELEASE (design rev 2 R1): the terminal
                    // certificate read at this point with the member held. It holds: no release,
                    // and the terminal classification below takes the point through the ordinary
                    // (enforced) certificate path; it fails: the release stands, as before. No new
                    // acceptance criterion -- the same certificate, read before the release.
                    if (r1_point.size() != x.size() || r1_point != x) {
                        r1_point = x;
                        r1_reads = 0;
                    }
                    if (r1_reads < detail::kDenseMarginalCertReads) {
                        ++r1_reads;
                        ++counters.indep_marginal_cert_reads;
                        const detail::TerminalCertificate held = detail::terminal_certificate(
                            qp, *r1_held, x, lambda_e, lambda_i, z, eff_opts, row_accuracy_cap,
                            row_accuracy_eq_rows, verdict == detail::InertiaVerdict::kOk);
                        // The ordinary path's walk-side gate too (bound half, RDV-5 sign half):
                        // the hold exits only where that path would certify. The certificate alone
                        // is not that path -- its sign test is 10x wider and on the data scale
                        // (BRITGAS d0_m27 omf: 8.8e-9 held by it, refused by the sign half).
                        const bool gate_holds =
                            held.holds &&
                            terminal_certificate_gate(qp, *r1_held, x, lambda_e, lambda_i, z,
                                                      ai_row_norm1, ae_row_norm1, false, eff_opts)
                                .holds;
                        if (gate_holds) {
                            ++counters.indep_marginal_cert_holds;
                            ws = std::move(*r1_held);
                            --counters.ws_drops;
                            counters.ws_drops_bound -= last_drop.is_ineq ? 0 : 1;
                            last_drop = r1_prev_drop;
                            dropped_one = false;
                        }
                    }
                }
            }
            if (dropped_one && eff_opts.independent_working_set) {
                pt_release(seen, last_drop.is_ineq, last_drop.idx);
            }
            if (stagnation_only && dropped_one) {
                ++counters.stagnation_drops;
                --stagnation_drops_left;
            }
            if (stagnation_only && !dropped_one) {
                // THE STAGNATION READING with nothing to drop (walk_engine.h). A residual the
                // dual_mu footprint explains is re-solved mu-free first, as at the terminal
                // classification below; the refined multipliers may release a member, and an
                // adopted point with nothing to release is, once per solve, the next pass's
                // iterate (that pass's KKT-point test reads it).
                const Vec x_before_refine = x;
                if (eff_opts.dual_regularization > 0.0 &&
                    mu_footprint_open(qp, ws, x, ai_row_norm1, lambda_i, ae_row_norm1, lambda_e,
                                      eff_opts) &&
                    refine_terminal_mu_free(qp, ws, x, lambda_e, lambda_i, z, counters, eff_opts)) {
                    // x is now the adopted point: the pass never reaches the guard or the ordinary
                    // step from it (that step runs along the old pass's direction, from a point
                    // its eqp never saw). It drops, resumes once, or ends the walk here.
                    // QPD R1a: the closing flag is never held here. stagnation_only needs
                    // stagnation_read, which only a full-step pass with no add and no ride sets (or
                    // a solved-again pass carries over), and that pass's band_pass_end clears every
                    // member it entered with and adds none.
                    assert(!seen.band.active);
                    if (const Vec moved = x - x_before_refine;
                        moved.lpNorm<Eigen::Infinity>() > step_tol) {
                        pt_moved(x); // the iterate moved
                    }
                    refresh_shifts(qp, x, ai_row_norm1, lambda_i, ws, Aix, shift, counters, seen,
                                   eff_opts);
                    exempt_worst = 0.0;
                    if (drop_worst(qp, shift, lambda_i, z, ws, last_drop, counters, &seen,
                                   &exempt_worst)) {
                        pt_release(seen, last_drop.is_ineq, last_drop.idx);
                        ++counters.stagnation_drops;
                        --stagnation_drops_left;
                        continue;
                    }
                    if (!stagnation_resume_spent) {
                        stagnation_resume_spent = true;
#ifdef HVEN_TESTING
                        walk_obs.record().action = detail::testing::QpWalkAction::kStagnationRefine;
#endif
                        continue;
                    }
                    ++counters.stagnation_stops;
#ifdef HVEN_TESTING
                    walk_obs.record().action = detail::testing::QpWalkAction::kStagnationStop;
#endif
                    break;
                }
                // The walk ends at a point that meets its working rows, or off them when the
                // idle run's best residual has not been beaten by this one, or, extrapolated over
                // the run, could not bring them to their floor within the minors left -- this
                // pass's step included (the cap's status either way). A run that could, still
                // converging, takes the pass's ordinary step. The `!(largest < best)` clause alone
                // stops a residual that GREW over the idle run: the log clause below only reads
                // when the ratio is above one.
                const WorkingRowResidual r_cur =
                    working_row_residual(qp, ws, x, Aix, ai_row_norm1, ae_row_norm1, eff_opts);
                bool stagnation_stop =
                    r_cur.in_floor_units <= 1.0 || !(r_cur.largest < stagnation_r);
                if (!stagnation_stop) {
                    const double passes_to_floor = static_cast<double>(detail::kStagnationSteps) *
                                                   std::log(r_cur.in_floor_units) /
                                                   std::log(stagnation_r / r_cur.largest);
                    stagnation_stop =
                        !(passes_to_floor <= static_cast<double>(eff_max_iter - iter));
                }
                if (stagnation_stop) {
                    ++counters.stagnation_stops;
#ifdef HVEN_TESTING
                    walk_obs.record().action = detail::testing::QpWalkAction::kStagnationStop;
#endif
                    break;
                }
            }
            // KOPT-1X: kOptimal's row contract is 1x of row_tolerance (the 10x margin is the
            // infeasibility classifier's alone). A KKT point with nothing to drop whose equality
            // or working row is past 1x takes the pass's ordinary step instead of certifying; one
            // consecutive hold at most, so a step that cannot repair the row ends in the
            // certificate, where the terminal polish repairs it.
            const bool gray_hold =
                !dropped_one && !stagnation_only && stationary_proper &&
                (gray_return_pending ||
                 (!gray_hold_prev && worst_row_ratio(qp, ws, x, ai_row_norm1, lambda_i,
                                                     ae_row_norm1, lambda_e, eff_opts) > 1.0));
            gray_hold_forced = gray_hold && gray_return_pending;
            if (!dropped_one && !stagnation_only) {
                gray_return_pending = false;
            }
            gray_hold_issued = gray_hold;
            if (!dropped_one && !stagnation_only && !gray_hold) {
                // QPD-P: a KKT point reached on perturbed data is never classified there: the exact
                // data and exact pins come back and the walk resumes, activation off.
                if (seen.perturb.active > 0) {
                    detail::perturb_restore(seen.perturb, ws, x);
                    ++counters.perturb_resets;
                    ++counters.perturb_resumes;
                    refresh_shifts(qp, x, ai_row_norm1, lambda_i, ws, Aix, shift, counters, seen,
                                   eff_opts);
                    cycle_restart();
                    continue;
                }
#ifdef HVEN_TESTING
                walk_obs.record().action = detail::testing::QpWalkAction::kTerminal;
#endif
                // Nothing left to leave the working set, so this point is
                // final. Classify it: a STRUCTURAL violation in either
                // block, else a runaway free component, else a TRUSTED
                // wrong inertia (a saddle or maximizer, not an optimum).
                //
                // ORDERING CAVEAT ON `verdict`: it was computed by
                // eqp_candidate at the TOP of this iteration, against the
                // working set BEFORE the refresh_shifts above, which can
                // ADD rows. Conservative in the direction that matters
                // (adding rows only shrinks the null space, so a kOk read
                // cannot become kWrong), but a kWrong read can be one
                // iteration stale.
                double worst = worst_structural_violation(qp, x, Aix, ai_row_norm1, lambda_i,
                                                          ae_row_norm1, lambda_e, eff_opts);
                // THE VERDICT-SITE FACE REFINEMENT, at a would-be kInfeasible
                // only, and on whichever twin the CANDIDATE'S PROVENANCE picks
                // -- section 5, and the two refine_*_for_verdict declarations.
                const bool refined =
                    worst > 0.0 && (eqp.refine_steps > 0
                                        ? refine_face_for_verdict(qp, ws, x, Aix, ai_row_norm1,
                                                                  lambda_i, ae_row_norm1, lambda_e,
                                                                  *border_, counters, eff_opts)
                                        : refine_eliminated_face_for_verdict(
                                              qp, ws, x, Aix, ai_row_norm1, lambda_i, ae_row_norm1,
                                              lambda_e, kkt, face, counters, eff_opts));
                if (refined) {
                    // x moved: restore this loop's invariants, then re-read
                    // the verdict off the refined point -- which is also what
                    // a kInfeasible exit now returns.
                    refresh_shifts(qp, x, ai_row_norm1, lambda_i, ws, Aix, shift, counters, seen,
                                   eff_opts);
                    worst = worst_structural_violation(qp, x, Aix, ai_row_norm1, lambda_i,
                                                       ae_row_norm1, lambda_e, eff_opts);
                }
                // THE TERMINAL MU-FREE REFINEMENT (E2 fix4): before any
                // kInfeasible-by-violation verdict, a residual the dual_mu
                // footprint can explain is re-solved mu-free on the face; an
                // adopted point satisfies every row and bound, carries its
                // refined multipliers, and meets the drop test and every gate
                // below again. See refine_terminal_mu_free.
                if (worst > 0.0 && eff_opts.independent_working_set &&
                    eff_opts.dual_regularization > 0.0 &&
                    mu_footprint_open(qp, ws, x, ai_row_norm1, lambda_i, ae_row_norm1, lambda_e,
                                      eff_opts) &&
                    refine_terminal_mu_free(qp, ws, x, lambda_e, lambda_i, z, counters, eff_opts)) {
                    refresh_shifts(qp, x, ai_row_norm1, lambda_i, ws, Aix, shift, counters, seen,
                                   eff_opts);
                    exempt_worst = 0.0;
                    if (drop_worst(qp, shift, lambda_i, z, ws, last_drop, counters, &seen,
                                   &exempt_worst)) {
                        // The mu-free multipliers release a member the
                        // regularized ones held: the walk goes on from the
                        // refined (feasible) point.
                        pt_release(seen, last_drop.is_ineq, last_drop.idx);
#ifdef HVEN_TESTING
                        walk_obs.record().action = detail::testing::QpWalkAction::kDropDantzig;
#endif
                        continue;
                    }
                    worst = worst_structural_violation(qp, x, Aix, ai_row_norm1, lambda_i,
                                                       ae_row_norm1, lambda_e, eff_opts);
                }
                // THE CONVEX CERTIFICATE (section 4c): set iff the trusted kWrong
                // below was overruled by a structurally convex H; the point then
                // takes the would-be-kOptimal branch, without the probe.
                bool convex_overruled = false;
                bool would_certify = false;
                if (worst > 0.0) {
                    // THE ROW HALF (SDL-6): a structural violation is the walk's evidence,
                    // not a proof -- kInfeasible only on a VERIFIED Farkas certificate.
                    if (verify_terminal_farkas(qp, ws, x, ai_row_norm1, ae_row_norm1,
                                               dep_factor_view(ws, kkt, face, *border_), counters,
                                               eff_opts)) {
                        ++counters.terminal_farkas_certificates;
                        status = QpStatus::kInfeasible;
                    } else {
                        ++counters.certificate_row_refusals;
                        status = QpStatus::kNumericalError;
                    }
                } else if (is_runaway(qp, x, ws, eff_opts)) {
                    status = QpStatus::kNumericalError;
                } else if (verdict == detail::InertiaVerdict::kWrong &&
                           // R-C': re-read; an overturned kWrong goes on to
                           // the suspect-stall gate below.
                           !reread_wrong_inertia(qp, ws, x, counters, eff_opts, verdict)) {
                    // THE POST-PROBE RESTART (section 4b). Reaching here
                    // after a probe-driven drop means the drop exposed
                    // real negative curvature but its multiplier was zero,
                    // so 4c's arming direction p is identically zero and
                    // the ride is never offered anything. The
                    // temporary-vertex repair (normally gated on
                    // iter == 0) is spent ONE time here instead, after
                    // every cheaper way out has been exhausted; if it
                    // fails, or the budget is gone, the original verdict
                    // stands.
                    //
                    // `probe_drop_made` is STICKY PER SOLVE rather than
                    // per drop, so a later dead end from a drop_worst drop
                    // whose ride declined can also spend the restart --
                    // wider than the narrowest intent, sound either way.
                    if (probe_drop_made && !post_probe_restart_spent &&
                        repair_temporary_vertex(qp, ws, x, kkt, face, *border_, counters, eff_opts,
                                                dense_for_pass())) {
                        post_probe_restart_spent = true;
                        recheck_pending = eff_opts.independent_working_set;
                        cycle_restart();
#ifdef HVEN_TESTING
                        walk_obs.record().action = detail::testing::QpWalkAction::kPostProbeRestart;
#endif
                        // Pinning moved x onto bounds, exactly as at the
                        // start-of-solve repair: general rows may now be
                        // violated and the homotopy picks them up.
                        refresh_shifts(qp, x, ai_row_norm1, lambda_i, ws, Aix, shift, counters,
                                       seen, eff_opts);
                        continue;
                    }
                    // THE CONVEX CERTIFICATE (section 4c), after the restart and
                    // in place of the saddle search, which cannot find negative
                    // curvature on such an H.
                    convex_overruled = convex_overrules_wrong_inertia(qp, ws, x, lambda_e, lambda_i,
                                                                      counters, eff_opts, verdict);
                    // THE SADDLE EXIT (section 4c): a VERIFIED negative-curvature
                    // direction of this face, ridden off the dead end; none
                    // found, the exit stands.
                    Vec saddle_d;
                    if (eff_opts.independent_working_set && !convex_overruled) {
                        if (!saddle_kkt) {
                            saddle_kkt =
                                std::make_unique<detail::KktFactor>(threads_, dense_policy_);
                        }
                        saddle_d = saddle_direction(qp, ws, x, *saddle_kkt, saddle_face, counters,
                                                    eff_opts, curvature_tol, pass_view);
                        if (saddle_d.size() > 0) {
                            saddle_d = orient_saddle_direction(qp, ws, x, Aix, std::move(saddle_d),
                                                               dropped.active ? &dropped : nullptr,
                                                               probe, seen, step_tol);
                        }
#ifdef HVEN_TESTING
                        walk_obs.record().saddle_exit = true;
#endif
                    }
                    if (convex_overruled) {
                        // The would-be-kOptimal branch below classifies the point.
                    } else if (saddle_d.size() == 0) {
                        if (eff_opts.independent_working_set) {
                            ++counters.saddle_exit_misses;
                        }
                        status = QpStatus::kNumericalError;
                    } else {
                        ++counters.saddle_exits;
#ifdef HVEN_TESTING
                        {
                            detail::testing::QpWalkMinorRecord &r = walk_obs.record();
                            const Vec gx = qp.H.selfadjointView<Eigen::Upper>() * x + qp.g;
                            r.saddle_curvature =
                                saddle_d.dot(qp.H.selfadjointView<Eigen::Upper>() * saddle_d);
                            r.saddle_slope = gx.dot(saddle_d);
                            r.saddle_slope_tol =
                                detail::kEngineDenomTol * gx.norm() * saddle_d.norm();
                        }
#endif
                        const RideOutcome so = ride_direction(counters, seen, qp, saddle_d, Aix, ws,
                                                              x, &pass_view, eff_opts, ride);
                        if (so == RideOutcome::kStepped) {
                            // As 4c's ride: a ride that did not move is a
                            // zero-motion event (FINITENESS).
                            degenerate_run = 0;
                            if (ride.dx_inf > step_tol) {
                                pt_moved(x);
                            }
                            (void)pt_admit(seen, counters, ride.kind == BlockKind::kIneq, ride.idx);
                            refresh_shifts(qp, x, ai_row_norm1, lambda_i, ws, Aix, shift, counters,
                                           seen, eff_opts);
#ifdef HVEN_TESTING
                            walk_obs.record().action = detail::testing::QpWalkAction::kRideStepped;
                            walk_obs.record().ride = true;
                            walk_obs.record().ride_outcome =
                                detail::testing::QpWalkRideOutcome::kStepped;
#endif
                            continue;
                        }
                        if (so == RideOutcome::kDependentBlocker) {
                            // The add site below decides it along the ride, on
                            // the exit's own factor (pass_view).
                            ride_blocked = true;
                            saddle_blocked = true;
                            ++counters.dep_ride_blockers;
#ifdef HVEN_TESTING
                            walk_obs.record().ride_outcome =
                                detail::testing::QpWalkRideOutcome::kDependentBlocker;
#endif
                        } else {
                            // Nothing blocks along d (or a testing arm declined).
                            status = QpStatus::kNumericalError;
#ifdef HVEN_TESTING
                            if (so == RideOutcome::kUnbounded) {
                                walk_obs.record().action =
                                    detail::testing::QpWalkAction::kRideUnbounded;
                                walk_obs.record().ride_outcome =
                                    detail::testing::QpWalkRideOutcome::kUnbounded;
                            }
#endif
                        }
                    }
                } else {
                    would_certify = true;
                }
                if (would_certify || convex_overruled) {
                    // Everything above passed, so this is a would-be
                    // kOptimal exit -- the last place a WEAKLY ACTIVE
                    // constraint can still be hiding the critical cone
                    // from the gate. refresh_shifts above may have just
                    // added rows, so the addition record is brought up to
                    // date before probing (section 4b's ZERO-MULTIPLIER
                    // PROBE).
                    // THE ZERO-MOTION EXHAUSTION TEST: every remaining drop
                    // candidate is a constraint released and re-entered at
                    // this point. A multiplier above opt_tol * stat_scale is
                    // real, and its release direction re-enters: kNumericalError.
                    if (exempt_worst > 0.0) {
                        double ex_scale = 1.0;
                        (void)detail::free_block_stationarity(qp, x, ws, lambda_e, lambda_i,
                                                              ex_scale);
                        if (exempt_worst > eff_opts.optimality_tol * ex_scale) {
                            ++counters.zero_motion_exhausted;
                            status = QpStatus::kNumericalError;
                            break;
                        }
                    }
                    probe.refresh(ws);
                    // THE VERIFIED PROBE (walk-degen; section 4b): under EXACT FACE STEPS a
                    // probe drop is made real only on a VERIFIED direction of negative curvature
                    // of the reduced face (the saddle exit's own search).
                    // VERIFIED means USABLE: the saddle exit's direction, oriented as the exit
                    // orients it (orient_saddle_direction: empty when the ride would only
                    // re-enter the probed member at zero length, which undoes the drop).
                    const std::function<bool(const WorkingSet &, const DropRecord &)> probe_verify =
                        [&](const WorkingSet &reduced, const DropRecord &probed) {
                            if (!saddle_kkt) {
                                saddle_kkt =
                                    std::make_unique<detail::KktFactor>(threads_, dense_policy_);
                            }
                            detail::DepFactorView probe_view;
                            Vec d = saddle_direction(qp, reduced, x, *saddle_kkt, saddle_face,
                                                     counters, eff_opts, curvature_tol, probe_view);
                            if (d.size() > 0) {
                                d = orient_saddle_direction(qp, reduced, x, Aix, std::move(d),
                                                            &probed, probe, seen, step_tol);
                            }
                            return d.size() > 0;
                        };
                    if (!convex_overruled &&
                        probe_zero_multiplier_drops(qp, x, shift, lambda_i, z, ws, kkt, face,
                                                    *border_, counters, probe, last_drop, eff_opts,
                                                    eff_opts.converged_refinement &&
                                                            eff_opts.independent_working_set
                                                        ? &probe_verify
                                                        : nullptr)) {
                        if (eff_opts.independent_working_set) {
                            pt_release(seen, last_drop.is_ineq, last_drop.idx);
                        }
                        // Negative curvature the full labeling hid: the
                        // drop is real. It arms the POST-PROBE RESTART
                        // above, which is what actually answers this case
                        // -- 4c's ride is vacuous for a zero-multiplier
                        // drop.
                        probe_drop_made = true;
                        std::fill(seen.shift_refused.begin(), seen.shift_refused.end(), 0);
#ifdef HVEN_TESTING
                        walk_obs.record().action = detail::testing::QpWalkAction::kDropZeroProbe;
#endif
                        continue;
                    }
                    // SECTION 4b's SUSPECT-STALL GATE. `verdict` describes
                    // the system this iterate was actually solved from, so
                    // a kSuspect here means the numbers that produced this
                    // point came out of a factorization with a fabricated
                    // or dropped pivot. Certify only after checking the QP
                    // model's own first-order condition on the free block.
                    double stat_scale = 1.0;
                    const double free_stat = verdict == detail::InertiaVerdict::kSuspect
                                                 ? detail::free_block_stationarity(
                                                       qp, x, ws, lambda_e, lambda_i, stat_scale)
                                                 : 0.0;
                    // Asks "is it stationary" and NEGATES, rather than
                    // asking "is it a violation": see
                    // free_block_is_stationary for why the two are not
                    // interchangeable when the residual is NaN.
                    if (!detail::free_block_is_stationary(free_stat, stat_scale, eff_opts)) {
                        if (counters.suspect_escalations < detail::kMaxSuspectEscalations) {
                            // Half (i): change the system rather than
                            // re-solve it. Discarding the border state is
                            // what makes the new primal_delta reach K0 --
                            // the same use_count()-guarded DETACH-or-wipe
                            // the hot-start ineligibility branch above
                            // uses. Needed because kSuspect has sources
                            // border_candidate does not already rebuild on
                            // (counts that do not sum to n, a border stack
                            // past needs_refactorization); without it the
                            // escalated delta would never reach K0 there.
                            ++counters.suspect_escalations;
#ifdef HVEN_TESTING
                            walk_obs.record().action =
                                detail::testing::QpWalkAction::kSuspectEscalation;
#endif
                            eff_opts.primal_regularization *= detail::kSuspectDeltaFactor;
                            if (border_.use_count() > 1) {
                                border_ = std::make_shared<BorderState>(0, dense_policy_);
                            } else {
                                border_->schur.reset();
                                border_->latched = false;
                                border_->k0_rows.clear();
                                border_->ledger.clear();
                                detail::clear_platform_retake_request(border_->kkt);
                            }
                            continue;
                        }
                        // Ladder exhausted. Same verdict and semantics as
                        // the runaway/saddle exits: report the iterate,
                        // clear the multipliers, and let
                        // counters.suspect_escalations carry the reason.
                        status = QpStatus::kNumericalError;
                    } else {
                        // THE TERMINAL POLISH (M7 W2 E4 fix1, ruling E4-11). This
                        // is the walk's ONE certified exit -- the 4b ladder's
                        // certified rung reaches it too, by falling through the
                        // stationarity gate above -- and it is where the final
                        // point gets the regularization taken back OUT of it.
                        //
                        // WHY IT IS NEEDED AND WHY IT IS HERE. The KKT-point test
                        // of section 5 stops as soon as the free-block
                        // stationarity residual is within opt_tol of its scale;
                        // the walk it replaced kept stepping until ||p|| fell
                        // under step_tol, which on these faces meant grinding
                        // several decades past that tolerance. Stopping at the
                        // tolerance is correct and it leaves the regularization's
                        // O(primal_delta) and O(dual_mu*|lambda|) footprint in the
                        // terminal point -- and dual_mu*|lambda| left in a working
                        // row's slack is dual_mu*lambda^2 in the complementarity a
                        // consumer measures, which is the B-1 term. So the point
                        // is re-solved on THIS face with the regularization backed
                        // out, and the answer is adopted only if it is better by
                        // every one of the three KKT residuals and feasible
                        // (polish_terminal_point states the rule).
                        //
                        // PLACED BEFORE THE CERTIFICATE, so the bound half below
                        // and the certificate seam read the point that is actually
                        // exported. It cannot manufacture a certificate: the
                        // acceptance test refuses any candidate whose rows or
                        // bounds are worse than the incumbent's, or outside
                        // feas_tol where the incumbent met it. It does not read
                        // signs: the sign half below does (RDV-5).
                        //
                        // NOTHING ABOVE IS RE-DECIDED. The polish moves x by at
                        // most the bias it removes, does not touch the working set,
                        // and runs after every drop, probe and gate has had its
                        // say, so no branch of the walk can be reached differently
                        // because of it -- which is also why it moves no minor
                        // count.
                        // The incumbent is kept: an adopted polish that fails either half
                        // below is undone (terminal_polish_sign_reverts / _bound_reverts).
                        Vec x_inc, lambda_e_inc, lambda_i_inc, z_inc;
                        bool polish_adopted = false;
                        if (eff_opts.dual_regularization > 0.0 ||
                            eff_opts.primal_regularization > 0.0) {
                            bool row_triggered = false;
                            bool polish_open = polish_footprint_open(qp, ws, x, lambda_e, lambda_i,
                                                                     z, ai_row_norm1, ae_row_norm1,
                                                                     eff_opts, row_triggered);
                            // THE ROW-ACCURACY CAP (walk_engine.h, Degeneracy): mandatory rows
                            // whose l1 residual exceeds the caller's cap open the polish as a
                            // row-triggered entry. Unread at +inf (the option off, or no cap).
                            if (std::isfinite(row_accuracy_cap) &&
                                detail::row_accuracy_reading(qp, ws, x, row_accuracy_eq_rows)
                                    .exceeds(row_accuracy_cap)) {
                                ++counters.row_accuracy_polish_opens;
                                row_triggered = true;
                                polish_open = true;
                            }
                            if (polish_open) {
                                x_inc = x;
                                lambda_e_inc = lambda_e;
                                lambda_i_inc = lambda_i;
                                z_inc = z;
                                polish_adopted = polish_terminal_point(
                                    qp, ws, eqp, eqp_ws, row_triggered, x, lambda_e, lambda_i, z,
                                    counters, eff_opts);
                            }
                        }
                        // THE TERMINAL CERTIFICATE GATE (terminal_certificate_gate): the bound
                        // half, the sign half (RDV-5) and the row contract (KOPT-1X R2), in that
                        // order, judged on the exported point; no data half is read. This site
                        // keeps the walk-side actions: the polish revert, the gray return, the
                        // counters and the status. The seam hook presents (x, z) before every
                        // judgement, the revert's re-read included.
                        const auto gate_certificate = [&]() {
#ifdef HVEN_TESTING
                            // Certificate seam: an armed fixture presents (x, z).
                            detail::testing::qp_certificate_present(x, z, lambda_e, lambda_i,
                                                                    eff_opts);
#endif
                            return terminal_certificate_gate(
                                qp, ws, x, lambda_e, lambda_i, z, ai_row_norm1, ae_row_norm1,
                                gray_returns_left > 0 && gray_return_progress &&
                                    iter + 1 < eff_max_iter,
                                eff_opts);
                        };
                        auto gate = gate_certificate();
                        if (polish_adopted && (gate.kind == detail::CertificateRefusal::kBound ||
                                               gate.kind == detail::CertificateRefusal::kSign)) {
                            // The polish re-priced a non-unique multiplier set onto a wrong
                            // sign, or traded a bound for a row (its acceptance reads the
                            // worst of rows and bounds together): neither says anything about
                            // the QP. Certify the incumbent or nothing.
                            if (gate.kind == detail::CertificateRefusal::kBound) {
                                ++counters.terminal_polish_bound_reverts;
                            } else {
                                ++counters.terminal_polish_sign_reverts;
                            }
                            x = x_inc;
                            lambda_e = lambda_e_inc;
                            lambda_i = lambda_i_inc;
                            z = z_inc;
                            gate = gate_certificate();
                        }
                        if (gate.kind == detail::CertificateRefusal::kBound) {
                            ++counters.certificate_bound_refusals;
                            status = QpStatus::kNumericalError;
                        } else if (gate.kind == detail::CertificateRefusal::kSign) {
                            ++counters.certificate_sign_refusals;
                            status = QpStatus::kNumericalError;
                        } else if (gate.kind == detail::CertificateRefusal::kRowGrayDefer) {
                            // Past 1x, the walk goes back for an ordinary step, a bounded
                            // number of times; the exit that remains is counted.
                            --gray_returns_left;
                            gray_return_pending = true;
                            gray_return_progress = false;
                            refresh_shifts(qp, x, ai_row_norm1, lambda_i, ws, Aix, shift, counters,
                                           seen, eff_opts);
                            cycle_restart();
                            continue;
                        } else if (gate.row_gray && eff_opts.strict_row_certificate) {
                            // THE STRICT ROW CERTIFICATE: the gray returns are spent and a row is
                            // still past 1x of its tolerance -- no certificate (walk_engine.h,
                            // Degeneracy). Counted as the gray exit it is, NOT as a row-half
                            // refusal: certificate_row_refusals routes the SQP to elastic mode
                            // (a structural violation), which a gray row is not.
                            ++counters.optimal_row_gray_exits;
                            status = QpStatus::kNumericalError;
                        } else {
                            if (gate.row_gray) {
                                ++counters.optimal_row_gray_exits;
                            }
                            // M8 QPC-S: the stationarity-witness reading, NON-ENFORCING, at every
                            // kOptimal exit (kind == kNone). Read before the status and before the
                            // testing exit seam can force a refusal, so a forced refusal is still
                            // read; written only to counters.witness. With the option off nothing
                            // below runs: no reading, no allocation, no witness counter.
                            // witness_reads is counted here, apart from the tiers it audits.
                            if (eff_opts.stationarity_witness_reading) {
                                ++counters.witness.witness_reads;
#ifdef HVEN_TESTING
                                detail::testing::qp_certificate_note_witness_read();
#endif
                                const detail::StationarityWitnessReading reading =
                                    detail::stationarity_witness_reading(qp, ws, x, lambda_e,
                                                                         lambda_i, z, eff_opts);
                                detail::fold_witness_reading(counters.witness, reading);
                            }
                            // THE TERMINAL CERTIFICATE, ENFORCED (stage B; terminal_certificate.h,
                            // enforce_terminal_certificate): the gate above held, and that alone no
                            // longer certifies -- neither the zero-motion disjunct nor the gray
                            // allowance does. Every kOptimal passes the complete certificate on the
                            // point exported (the effective QP, z before the trust-region
                            // clearing), after its bounded repairs; a failure that survives them
                            // returns to the walk (gray row; sign or complementarity naming a
                            // member) or refuses (kNumericalError, the reason on
                            // QpSolution::certificate).
                            const detail::TerminalCertOutcome cert_out =
                                enforce_terminal_certificate(
                                    qp, ws, x, lambda_e, lambda_i, z, eff_opts, row_accuracy_cap,
                                    row_accuracy_eq_rows,
                                    verdict == detail::InertiaVerdict::kOk || convex_overruled,
                                    gray_returns_left > 0 && gray_return_progress &&
                                        iter + 1 < eff_max_iter,
                                    iter + 1 < eff_max_iter, cert_budget, counters);
                            terminal_cert = cert_out.cert;
                            detail::count_terminal_certificate(counters, terminal_cert);
                            if (cert_out.action == detail::TerminalCertAction::kReturnGray) {
                                // As the row contract's own gray return (shared budget).
                                ++counters.terminal_cert_gray_returns;
                                --gray_returns_left;
                                gray_return_pending = true;
                                gray_return_progress = false;
                                refresh_shifts(qp, x, ai_row_norm1, lambda_i, ws, Aix, shift,
                                               counters, seen, eff_opts);
                                pt_clear(seen);
                                continue;
                            }
                            if (cert_out.action == detail::TerminalCertAction::kRelease) {
                                // The member the failing condition names leaves the working set,
                                // as a drop: the walk resumes from this point without it.
                                ++counters.terminal_cert_releases;
                                ++counters.ws_drops;
                                const Index k = cert_out.release_idx;
                                last_drop = DropRecord{};
                                if (cert_out.cert.reason == detail::QpCertificateRefusal::kSign) {
                                    last_drop.active = true;
                                    last_drop.is_ineq = cert_out.release_is_ineq;
                                    last_drop.idx = k;
                                    last_drop.violation = cert_out.release_violation;
                                }
                                if (cert_out.release_is_ineq) {
                                    ws.drop_ineq(k);
                                    lambda_i(k) = 0.0;
                                } else {
                                    ++counters.ws_drops_bound;
                                    last_drop.from = ws.bound_state()[static_cast<std::size_t>(k)];
                                    ws.bound_state()[static_cast<std::size_t>(k)] =
                                        BoundState::kFree;
                                    z(k) = 0.0;
                                }
                                if (eff_opts.independent_working_set) {
                                    pt_release(seen, cert_out.release_is_ineq, k);
                                }
                                refresh_shifts(qp, x, ai_row_norm1, lambda_i, ws, Aix, shift,
                                               counters, seen, eff_opts);
                                continue;
                            }
                            if (cert_out.action == detail::TerminalCertAction::kInexact) {
                                // The walk's own answer, uncertified (qp-cert-contract): kept with
                                // its multipliers, the reason on QpSolution::certificate.
                                ++counters.terminal_cert_inexact;
                                status = QpStatus::kInexact;
                                break;
                            }
                            if (cert_out.action == detail::TerminalCertAction::kRefuse) {
                                // The reasons the SQP already routes on keep their counters:
                                // a structural row (elastic) and a bound; the cap takes the plain
                                // kNumericalError path (the retry ladder). Every other reason
                                // exits kInexact above.
                                ++counters.terminal_cert_refusals;
                                switch (terminal_cert.reason) {
                                case detail::QpCertificateRefusal::kRowStructural:
                                    ++counters.certificate_row_refusals;
                                    break;
                                case detail::QpCertificateRefusal::kBound:
                                    ++counters.certificate_bound_refusals;
                                    break;
                                case detail::QpCertificateRefusal::kSign:
                                    ++counters.certificate_sign_refusals;
                                    break;
                                default:
                                    break;
                                }
                                status = QpStatus::kNumericalError;
                                break;
                            }
                            status = QpStatus::kOptimal;
#ifdef HVEN_TESTING
                            // Exit seam (certificate_seam.h): stamps the witness counters when
                            // armed, counts every certified-exit verdict, and an armed fixture
                            // forces a refusal. The forced refusal writes no counter.
                            detail::testing::qp_certificate_stamp_witness(counters.witness);
                            if (!detail::testing::qp_certificate_gate_verdict(true)) {
                                status = QpStatus::kNumericalError;
                            }
#endif
                        }
                    }
                }
                if (!saddle_blocked) {
                    break;
                }
            }
#ifdef HVEN_TESTING
            // =================================================================
            // M7 W2 M5's DIAGNOSTIC HALF, post-drop. The working set here has
            // the drop APPLIED -- it is exactly the set the next pass solves
            // over -- so both readings below describe the subspace the drop
            // just opened, which is the object M4c §6 items 1 and 2 say the
            // existing columns cannot reach.
            // =================================================================
            if (dropped_one) {
                using Adeg = detail::testing::QpDegeneracyArmState;
                // (1) THE INTEGER DEPENDENCY SCREEN (§B.1), free. Equality
                // rows are always in the KKT and each pinned bound removes one
                // degree of freedom exactly as a row does, so `me + |W|` rows
                // in R^n with `me + |W| > n` is an integer PROOF of linear
                // dependence -- sufficient, never necessary, so a 0 verdict is
                // "not proved dependent" and never "independent".
                const Index dep_rows = qp.me() + detail::testing::qp_walk_ws_size(ws);
                detail::testing::qp_walk_note([&](detail::testing::QpWalkMinorRecord &r) {
                    r.dep_rows_after_drop = dep_rows;
                    r.dep_n = qp.n();
                    r.dep_screen_after_drop = dep_rows > qp.n() ? 1 : 0;
                });

                // (2) THE POST-DROP INERTIA AND RANK EVIDENCE, gated, and the
                // ONE thing in this round that is not free: one extra
                // ASSEMBLE+FACTORIZE per drop pass, on a traced run only.
                //
                // WHY IT IS BIT-NEUTRAL. `eliminated_candidate` is called
                // DIRECTLY rather than through `eqp_candidate`, because
                // `eqp_candidate` branches on `opts_.ws_algebra` -- the ENGINE
                // MEMBER, which no local options copy can override -- and the
                // border path would touch the live, incrementally updated
                // Schur stack. The direct call touches a LOCAL factor and a
                // LOCAL face and never `border_`; the counters it moves are
                // saved and restored; and the observer's EQP scratch is saved,
                // read and restored, so this pass's own recorded evidence (the
                // MAIN call's, snapshotted long before this point) cannot be
                // overwritten. Nothing the walk reads afterwards is touched.
                //
                // WHAT IT BUYS OVER THE EXISTING COLUMNS: the reading is the
                // bound-ELIMINATED K's own backend triple against
                // `(n_free, me + n_working)`, on EVERY configuration -- never
                // K0's triple against a Haynsworth-adjusted expectation, which
                // M4c §6 item 4 names as a limit of what the shipped trace can
                // say.
                if (Adeg::diag_post_drop_inertia && detail::testing::QpWalkObserver::capturing) {
                    if (!diag_kkt) {
                        diag_kkt = std::make_unique<detail::KktFactor>(threads_, dense_policy_);
                    }
                    const QpCounters saved_counters = counters;
                    const detail::testing::QpWalkEqpEvidence saved_eqp =
                        detail::testing::QpWalkObserver::eqp;
                    detail::testing::QpWalkObserver::eqp = detail::testing::QpWalkEqpEvidence{};
                    detail::InertiaVerdict diag_verdict = detail::InertiaVerdict::kOk;
                    bool diag_ok = true;
                    try {
                        (void)eliminated_candidate(qp, ws, x, *diag_kkt, diag_face, counters,
                                                   diag_verdict, eff_opts);
                    } catch (...) {
                        // SWALLOWED AND COUNTED. A diagnostic may not end a
                        // solve that would otherwise have finished, and a
                        // hypothetical working set is exactly where an
                        // assembly or factorization is entitled to fail.
                        diag_ok = false;
                        ++Adeg::diag_factorization_failures;
                    }
                    const detail::testing::QpWalkEqpEvidence diag_ev =
                        detail::testing::QpWalkObserver::eqp;
                    detail::testing::QpWalkObserver::eqp = saved_eqp;
                    counters = saved_counters;
                    ++Adeg::diag_factorizations;
                    if (diag_ok) {
                        detail::testing::qp_walk_note([&](detail::testing::QpWalkMinorRecord &r) {
                            r.post_drop_factorized = true;
                            r.post_drop_verdict = static_cast<int>(diag_verdict);
                            r.post_drop_inertia_state = diag_ev.state;
                            r.post_drop_inertia_pos = diag_ev.n_pos;
                            r.post_drop_inertia_neg = diag_ev.n_neg;
                            r.post_drop_inertia_zero = diag_ev.n_zero;
                            r.post_drop_inertia_zero_derived = diag_ev.zero_is_derived;
                            r.post_drop_inertia_perturbed = diag_ev.perturbed_pivots;
                            r.post_drop_expected_pos = diag_ev.expected_pos;
                            r.post_drop_expected_neg = diag_ev.expected_neg;
                        });
                    }
                }
            }
#endif
            if (dropped_one) {
                std::fill(seen.shift_refused.begin(), seen.shift_refused.end(), 0);
                continue;
            }
            // THE SADDLE EXIT's dependent blocker: on to the add site. A stagnation reading
            // with nothing to drop off its rows: on to the ordinary step.
        }

        // ==================================================================
        // THE RUNAWAY GUARD, IN THE ITERATE'S CURRENCY, ON A MOVING PASS
        // (section 5, M7 W2 E4 ruling E4-3). `is_runaway` is the SAME predicate
        // the terminal classification asks -- a free component past
        // detail::unbounded_artifact_scale() on a side it is unbounded on -- and
        // what E4 adds is asking it HERE, on a pass that is about to take
        // another step.
        //
        // WHY IT HAS TO BE ASKED HERE. Under the absolute centring the artifact
        // was self-limiting: the regularized answer at the ridge IS the ridge's
        // fixed point, so the next pass's p vanished, the KKT-point test fired,
        // and the classification below read the runaway off the iterate. Under
        // the proximal centring p is the STEP, so the same 1e+08-sized answer is
        // proposed again from the point it just reached, and again, and the walk
        // burns its cap instead of reporting the artifact (E3 §3h: all three
        // runaway fixtures fail). Asked here, the fixtures' own sequence is
        // restored exactly: the first pass takes the ridge step, and the pass
        // that would take a SECOND one reports kNumericalError at an iterate
        // that has genuinely run away -- which is what those fixtures assert
        // (|x(0)| > 1e7 AND the status), and why the guard is placed after the
        // step rather than before it.
        // ==================================================================
        if (is_runaway(qp, x, ws, eff_opts)) {
            status = QpStatus::kNumericalError;
#ifdef HVEN_TESTING
            walk_obs.record().action = detail::testing::QpWalkAction::kTerminal;
#endif
            break;
        }

        // NEGATIVE-CURVATURE RIDE (section 4c). Armed only on the
        // iteration that follows a drop, and only for a step the loop
        // considers real: on a NEGLIGIBLE p (handled above) the direction
        // is rounding noise and section 4b's certification branch is the
        // right judge. Not after THE SADDLE EXIT's dependent blocker, whose
        // ride the add site already has.
        if (dropped.active && !ride_blocked) {
            const double curvature =
                p.dot(qp.H.selfadjointView<Eigen::Upper>() * p) / p.squaredNorm();
#ifdef HVEN_TESTING
            // The seam's record of section 4c's GATE: the quotient the loop
            // just computed, the threshold it is about to be compared against,
            // and the quotient's numerator taken separately so "the direction
            // is not a negative-curvature one" is decidable without
            // reconstructing it. The numerator is recomputed into observer
            // storage rather than lifted out of the expression above: the
            // loop's own arithmetic is left exactly as it was.
            {
                detail::testing::QpWalkMinorRecord &r = walk_obs.record();
                r.curvature = curvature;
                r.curvature_tol = curvature_tol;
                r.p_hp = p.dot(qp.H.selfadjointView<Eigen::Upper>() * p);
            }
#endif
            if (curvature <= curvature_tol) {
                // The EQP just solved is unbounded below along +/-p within
                // this working set, so its "solution" is a saddle. Ride
                // the direction instead; a refused ride never falls through
                // to a step that re-enters the released constraint (THE
                // DECLINED RIDE, section 4c).
                // p.squaredNorm() is nonzero here: the negligible case
                // returned above.
#ifdef HVEN_TESTING
                // The gate FIRED: the ride was actually offered this direction,
                // which is the fact an ordinary zero-step add cannot establish.
                walk_obs.record().curvature_fired = true;
#endif
                const RideOutcome outcome = ride_negative_curvature(
                    qp, dropped, counters, seen, p, Aix, ws, x,
                    eff_opts.independent_working_set ? &pass_view : nullptr, eff_opts, ride);
#ifdef HVEN_TESTING
                if (outcome == RideOutcome::kStepped || outcome == RideOutcome::kUnbounded) {
                    walk_obs.record().action = outcome == RideOutcome::kStepped
                                                   ? detail::testing::QpWalkAction::kRideStepped
                                                   : detail::testing::QpWalkAction::kRideUnbounded;
                    walk_obs.record().ride = outcome == RideOutcome::kStepped;
                    walk_obs.record().ride_outcome =
                        outcome == RideOutcome::kStepped
                            ? detail::testing::QpWalkRideOutcome::kStepped
                            : detail::testing::QpWalkRideOutcome::kUnbounded;
                }
                // A refusal leaves the outcome to the two hooks inside
                // ride_negative_curvature and ride_sign, which are the only
                // places the THREE refusals are distinguishable at all; a
                // dependent blocker is named here.
                if (outcome == RideOutcome::kDependentBlocker) {
                    walk_obs.record().ride_outcome =
                        detail::testing::QpWalkRideOutcome::kDependentBlocker;
                }
#endif
                if (outcome == RideOutcome::kUnbounded) {
                    // Nothing blocks: genuinely unbounded. Same verdict and
                    // same semantics (final iterate reported, multipliers
                    // cleared below) as section 4b's certification branch.
                    status = QpStatus::kNumericalError;
                    break;
                }
                if (outcome == RideOutcome::kStepped) {
                    // Observation only, and broken by a ride whether or not it
                    // moved (QpCounters::degenerate_run_max).
                    degenerate_run = 0;
                    // A RIDE THAT DID NOT MOVE IS A ZERO-MOTION EVENT (4c,
                    // FINITENESS), on the ordinary add path's own test: the point
                    // memory survives it and the blocker is admitted through it,
                    // so the release/re-entry cap bounds a drop -> zero-length
                    // ride -> drop cycle.
                    if (ride.dx_inf > step_tol) {
                        pt_moved(x);
                    }
                    (void)pt_admit(seen, counters, ride.kind == BlockKind::kIneq, ride.idx);
                    refresh_shifts(qp, x, ai_row_norm1, lambda_i, ws, Aix, shift, counters, seen,
                                   eff_opts);
                    continue;
                }
                if (outcome == RideOutcome::kDependentBlocker) {
                    ride_blocked = true;
                    ++counters.dep_ride_blockers;
                } else if (outcome == RideOutcome::kVetoed && eff_opts.independent_working_set) {
                    // THE DECLINED RIDE, refusals (i) and (ii): the ordinary
                    // step is taken only for a null-space veto whose p leaves
                    // the released constraint; otherwise the drop is undone.
                    const bool sign_veto = ride_stays_in_working_set(qp, ws, p);
                    const double leaves_tol =
                        detail::kEngineDenomTol * dropped_gradient_norm(qp, dropped) * p.norm();
                    if (sign_veto) {
                        ++counters.ride_sign_vetoes;
                    }
                    if (sign_veto || dropped_directional(qp, dropped, p) >= -leaves_tol) {
                        if (dropped.is_ineq) {
                            ws.add_ineq(dropped.idx);
                            mark_ineq_seen(seen, counters, dropped.idx);
                        } else {
                            ws.bound_state()[static_cast<std::size_t>(dropped.idx)] = dropped.from;
                            x(dropped.idx) = dropped.from == BoundState::kAtUpper
                                                 ? qp.upper(dropped.idx)
                                                 : qp.lower(dropped.idx);
                            ++counters.ws_adds_bound;
                            mark_bound_seen(seen, counters, dropped.idx);
                        }
                        ++counters.ws_adds;
                        (void)pt_admit(seen, counters, dropped.is_ineq, dropped.idx);
                        if (sign_veto && ride_drop_is_noise(qp, dropped, p, x)) {
                            // THE FLAT FACE (4c): the drop's own multiplier is
                            // below the resolution of the slope it was meant to
                            // predict, so it does not count as exhausted here.
                            pt_mark(seen, dropped.is_ineq, dropped.idx, kPtNoise);
                        }
                        ++counters.ride_declines_fallthrough_blocked;
#ifdef HVEN_TESTING
                        {
                            detail::testing::QpWalkMinorRecord &r = walk_obs.record();
                            r.action = detail::testing::QpWalkAction::kRideUndone;
                            r.block = dropped.is_ineq ? detail::testing::QpWalkBlock::kIneq
                                                      : detail::testing::QpWalkBlock::kBound;
                            r.block_index = dropped.idx;
                            if (!dropped.is_ineq) {
                                r.block_side = dropped.from;
                            }
                        }
#endif
                        continue;
                    }
                }
            }
        }

        // THE ASCENT GUARD (section 4c): no ordinary step ascends its own face. A p that
        // holds the working set from an iterate on its rows, with (Hx + g)'p above its
        // resolution and verified negative curvature, heads for an INDEFINITE face's
        // stationary point -- a saddle, where f(x + alpha p) rises for every alpha in
        // (0, 1] -- so the walk rides -p (descent, negative curvature) to its first blocker
        // instead, as the saddle exit rides d. A pass at which neither the step along p
        // nor the ride along -p would move x is a degenerate pivot, not an ascent: it is
        // left to the ordinary add. THE REGULARIZATION FOOTPRINT (section 4c): a p that holds its
        // pins but leaves working rows by the dual_mu footprint.
        Vec footprint_ride_dir;      // non-empty: the footprint ride's direction (-p)
        Vec ascent_saddle_dir;       // non-empty: THE ASCENT SADDLE RIDE's direction (walk-degen)
        bool ascent_refused = false; // THE ASCENT REFUSAL (walk-degen)
        if (eff_opts.independent_working_set && !ride_blocked) {
            const Vec gx = qp.H.selfadjointView<Eigen::Upper>() * x + qp.g;
            const double slope = gx.dot(p);
            const double php = slope > detail::kEngineDenomTol * gx.norm() * p.norm()
                                   ? p.dot(qp.H.selfadjointView<Eigen::Upper>() * p)
                                   : 0.0;
            QpCounters scratch; // read-only ratio tests: their ties are not this pass's
            // The length of the step along `dir` to its first blocker (capped at 1 or not);
            // `blocked` reports whether one exists.
            const auto reach = [&](const Vec &dir, bool cap_at_unit, bool *blocked) {
                BlockKind k = BlockKind::kNone;
                Index i = -1;
                BoundState st = BoundState::kFree;
                const double a = ratio_test(qp, ws, x, Aix, dir, k, i, st, cap_at_unit, scratch);
                if (blocked != nullptr) {
                    *blocked = k != BlockKind::kNone;
                }
                return a;
            };
            const auto either_moves = [&] {
                if (reach(p, /*cap_at_unit=*/true, nullptr) * p_inf > step_tol) {
                    return true;
                }
                bool blocked = false;
                const double a_ride = reach(Vec(-p), /*cap_at_unit=*/false, &blocked);
                return !blocked || a_ride * p_inf > step_tol;
            };
            bool guard = false;
            if (slope > detail::kEngineDenomTol * gx.norm() * p.norm() &&
                php <= -curvature_tol * p.squaredNorm() &&
                iterate_meets_working_face(qp, ws, x, Aix, ai_row_norm1, lambda_i, ae_row_norm1,
                                           lambda_e, eff_opts)) {
                if (ride_stays_in_working_set(qp, ws, p)) {
                    guard = either_moves();
                } else if (eff_opts.dual_regularization > 0.0 &&
                           verdict != detail::InertiaVerdict::kSuspect) {
                    // p holds its pins exactly here: both EQP producers write a pinned entry at
                    // its bound, and the walk puts x on a pin whenever one joins.
                    if (verdict == detail::InertiaVerdict::kWrong) {
                        // f falls along d = -p for every alpha: -s < 0 and p'Hp < 0 (above).
                        Vec d = -p;
                        bool blocked = false;
                        const double a = reach(d, /*cap_at_unit=*/false, &blocked);
                        const bool ride_moves = a * d.lpNorm<Eigen::Infinity>() > step_tol;
                        if (blocked && ride_moves && !footprint_ride_refused_in &&
                            detail::footprint_rows_within_budget(
                                qp, ws,
                                {.x = Vec(x + a * d),
                                 .ai_row_norm1 = ai_row_norm1,
                                 .ae_row_norm1 = ae_row_norm1,
                                 .feasibility_tol = eff_opts.feasibility_tol})) {
                            ++counters.ascent_footprint_rides;
                            footprint_ride_dir = std::move(d);
                            guard = true;
#ifdef HVEN_TESTING
                            walk_obs.record().ascent_footprint =
                                detail::testing::QpWalkFootprint::kRide;
#endif
                        } else if (!ride_moves &&
                                   !(reach(p, /*cap_at_unit=*/true, nullptr) * p_inf > step_tol)) {
#ifdef HVEN_TESTING
                            walk_obs.record().ascent_footprint =
                                detail::testing::QpWalkFootprint::kDegenerate;
#endif
                        } else if (counters.ascent_footprint_rungs < detail::kMaxFootprintRungs) {
                            ++counters.ascent_footprint_rungs;
                            footprint_rung_from = eff_opts.dual_regularization;
                            eff_opts.dual_regularization *= detail::kDualRegDecreaseFactor;
                            discard_factor_state();
                            if (!last_drop.active) {
                                last_drop = dropped; // the pass is solved again
                            }
                            resolve_pass_again();
#ifdef HVEN_TESTING
                            walk_obs.record().ascent_footprint =
                                detail::testing::QpWalkFootprint::kRung;
                            walk_obs.record().action =
                                detail::testing::QpWalkAction::kFootprintRung;
                            walk_obs.record().dx_inf = 0.0;
#endif
                            continue;
                        } else {
                            ++counters.ascent_footprint_declines;
#ifdef HVEN_TESTING
                            walk_obs.record().ascent_footprint =
                                detail::testing::QpWalkFootprint::kDeclined;
#endif
                            // THE ASCENT SADDLE RIDE (walk-degen; section 4c): under EXACT FACE
                            // STEPS the ordinary step along p is never taken as the verified
                            // ascent it is on this kWrong face (s > 0, p'Hp < 0) when the face
                            // carries a VERIFIED direction of negative curvature: that direction
                            // (the saddle exit's search, its descent sign) is ridden instead.
                            // The footprint branch exists for the one-step refinement's dual_mu
                            // footprint; a converged step that still leaves its rows is the
                            // indefinite face's own ill-conditioning, which no rung removes, and
                            // the ordinary step then cycles (BRITGAS: an exact 7-pass cycle to the
                            // minor cap). None found: the ordinary step stands, as before.
                            if (eff_opts.converged_refinement) {
                                if (!saddle_kkt) {
                                    saddle_kkt = std::make_unique<detail::KktFactor>(threads_,
                                                                                     dense_policy_);
                                }
                                detail::DepFactorView asc_view;
                                Vec d =
                                    saddle_direction(qp, ws, x, *saddle_kkt, saddle_face, counters,
                                                     eff_opts, curvature_tol, asc_view);
                                if (d.size() > 0) {
                                    d = orient_saddle_direction(qp, ws, x, Aix, std::move(d),
                                                                dropped.active ? &dropped : nullptr,
                                                                probe, seen, step_tol);
                                }
                                if (d.size() > 0) {
                                    ++counters.ascent_saddle_rides;
                                    ascent_saddle_dir = std::move(d);
                                    guard = true;
                                } else {
                                    // THE ASCENT REFUSAL: no ride, and the ordinary step is a
                                    // verified ascent on an indefinite face. A walk that ascends
                                    // can only come back (BRITGAS: an exact 7-pass cycle, to the
                                    // minor cap); the solve ends here, kNumericalError, and THE
                                    // ONE-STEP FALLBACK answers it (run_with_fallback).
                                    ascent_refused = true;
                                }
                            }
                        }
                    } else if (const detail::FootprintSlope along_p = detail::footprint_merit_slope(
                                   qp, ws,
                                   {.x = x,
                                    .Aix = Aix,
                                    .gx = gx,
                                    .d = p,
                                    .mu = eff_opts.dual_regularization});
                               !(along_p.slope > along_p.tol)) {
#ifdef HVEN_TESTING
                        walk_obs.record().ascent_footprint =
                            detail::testing::QpWalkFootprint::kMeritFalls;
#endif
                    } else {
                        // kOk, the merit rising along p: nothing to take (section 4c).
                        ++counters.ascent_footprint_declines;
#ifdef HVEN_TESTING
                        walk_obs.record().ascent_footprint =
                            detail::testing::QpWalkFootprint::kDeclined;
#endif
                    }
                }
            }
            if (guard) {
                ++counters.ascent_rides;
#ifdef HVEN_TESTING
                walk_obs.record().ascent_ride = true;
#endif
                const RideOutcome ao = ride_direction(
                    counters, seen, qp,
                    footprint_ride_dir.size() > 0
                        ? footprint_ride_dir
                        : (ascent_saddle_dir.size() > 0 ? ascent_saddle_dir : Vec(-p)),
                    Aix, ws, x, &pass_view, eff_opts, ride);
                if (ao == RideOutcome::kStepped) {
                    degenerate_run = 0;
                    if (ride.dx_inf > step_tol) {
                        pt_moved(x);
                    }
                    (void)pt_admit(seen, counters, ride.kind == BlockKind::kIneq, ride.idx);
                    refresh_shifts(qp, x, ai_row_norm1, lambda_i, ws, Aix, shift, counters, seen,
                                   eff_opts);
#ifdef HVEN_TESTING
                    walk_obs.record().action = detail::testing::QpWalkAction::kRideStepped;
                    walk_obs.record().ride = true;
                    walk_obs.record().ride_outcome = detail::testing::QpWalkRideOutcome::kStepped;
#endif
                    continue;
                }
                if (ao == RideOutcome::kUnbounded) {
                    status = QpStatus::kNumericalError;
#ifdef HVEN_TESTING
                    walk_obs.record().action = detail::testing::QpWalkAction::kRideUnbounded;
                    walk_obs.record().ride_outcome = detail::testing::QpWalkRideOutcome::kUnbounded;
#endif
                    break;
                }
                if (ao == RideOutcome::kDependentBlocker) {
                    // The add site decides it along -p; nothing is re-armed (as the
                    // saddle exit's). Not a 4c ride blocker: dep_ride_blockers and
                    // ride_exchanges stay 4c's and the saddle exit's.
                    ride_blocked = true;
                    saddle_blocked = true;
                    ascent_blocked = true;
#ifdef HVEN_TESTING
                    walk_obs.record().ride_outcome =
                        detail::testing::QpWalkRideOutcome::kDependentBlocker;
#endif
                }
                // kDeclined (a testing arm only): the ordinary step.
            }
        }
        if (ascent_refused) {
            ++counters.ascent_refusals;
            status = QpStatus::kNumericalError;
#ifdef HVEN_TESTING
            walk_obs.record().action = detail::testing::QpWalkAction::kTerminal;
#endif
            break;
        }

        BlockKind kind = BlockKind::kNone;
        Index block_idx = -1;
        BoundState block_state = BoundState::kFree;
        // QPD R1a's context for this pass's ratio test and pass-over scan (null: production's).
        detail::BandCtx band_ctx;
        const detail::BandCtx *band_ptr = nullptr;
        if (seen.band.enabled) {
            band_ctx = detail::BandCtx{&seen.band, x.lpNorm<Eigen::Infinity>(), false};
            band_ptr = &band_ctx;
        }
        const bool band_flagged_in = seen.band.active;
        // The step's direction: the EQP step, or a declined ride's (uncapped).
        const Vec &sdir = ride_blocked ? ride.dir : p;
        if (ride_blocked) {
            kind = ride.kind;
            block_idx = ride.idx;
            block_state = ride.state;
        }
#ifdef HVEN_TESTING
        // M7 W2 M5's ARM B1 may re-decide WHICH constraint blocks, and with it
        // the step, so the step is a MUTABLE local on this path; the `#else`
        // arm below is production's statement, `const` and all, token for
        // token, and the call here is the same call.
        double alpha = ride_blocked ? ride.alpha
                                    : ratio_test(qp, ws, x, Aix, p, kind, block_idx, block_state,
                                                 /*cap_at_unit=*/true, counters, band_ptr);
        // =================================================================
        // ARM B1 -- THE INDEPENDENCE-PRESERVING RATIO TEST
        // (`degeneracy_arm.h`'s ARM B1 block, settler ruling R3).
        //
        // IT RUNS HERE AND NOT INSIDE `ratio_test`, deliberately. The
        // dependency test needs the pass's EFFECTIVE options (the `delta`/`mu`
        // the local factor is assembled at) and a `KktFactor` to build it in,
        // neither of which `ratio_test` is given; and the negative-curvature
        // RIDE reaches `ratio_test` too, while the brief's minimal
        // intervention is the ORDINARY add path alone. Placed here, the arm is
        // asked exactly once per pass, on exactly the decision it is about.
        //
        // WHEN THE ARM PASSES NOTHING OVER IT CHANGES NOTHING AT ALL -- not
        // the blocker, not the step, not a single statement below -- so an
        // armed run on a walk with no dependent blocker is production BY
        // CONSTRUCTION.
        detail::testing::QpB1Outcome b1;
        if (detail::testing::QpDegeneracyArmState::independent_add_on() && !ride_blocked &&
            kind != BlockKind::kNone) {
            // THE ORACLE IS THE ARM'S OWN (amendment A1): a dense
            // rank-revealing QR of the UNREGULARIZED active rows, built inside
            // `b1_select_blocker` from `qp` and `ws` alone. No `KktFactor` is
            // constructed, borrowed or passed in here, on any algebra path --
            // which is a stronger neutrality claim than the superseded design
            // could make, since that one shared the post-drop diagnostic's
            // local factor.
            //
            // `eff_opts.dual_mu` and the working multipliers the pass just
            // priced are handed in rather than re-derived, because A5's leak
            // columns are expressed in units of `mu*||lambda_W||_inf` and two
            // derivations of the same quantity can drift.
            b1 = detail::testing::b1_select_blocker(
                qp, ws, x, Aix, p, eff_opts.dual_regularization,
                detail::testing::b1_working_multiplier_inf(qp, ws, lambda_e, lambda_i),
                kind == BlockKind::kIneq, block_idx);
            if (b1.switched) {
                kind = !b1.has_blocker ? BlockKind::kNone
                       : b1.is_ineq    ? BlockKind::kIneq
                                       : BlockKind::kBound;
                if (b1.has_blocker) {
                    block_idx = b1.idx;
                    if (!b1.is_ineq) {
                        block_state = b1.state;
                    }
                }
                alpha = b1.alpha;
            }
        }
#else
        double alpha = ride_blocked ? ride.alpha
                                    : ratio_test(qp, ws, x, Aix, p, kind, block_idx, block_state,
                                                 /*cap_at_unit=*/true, counters, band_ptr);
#endif

        // QPD-P: a ratio test with more than one near-tied blocker activates the tied members it
        // has not yet relaxed, then runs production's rule again on the perturbed data.
        if (seen.perturb.enabled && !seen.perturb.disabled && !ride_blocked &&
            kind != BlockKind::kNone) {
            std::vector<detail::PerturbMember> tied;
            const Vec Aip = qp.mi() > 0 ? Vec(qp.Ai * p) : Vec();
            const detail::BandCtx pctx{&seen.band, x.lpNorm<Eigen::Infinity>(), false};
            band_repick(qp, ws, x, Aix, p, Aip, alpha, pctx, kind, block_idx, block_state, counters,
                        &tied);
            if (tied.size() > 1) {
                const Index fresh = detail::perturb_activate(seen.perturb, tied);
                if (fresh > 0) {
                    counters.perturb_activations += fresh;
                    // A NEW DATA EPOCH: the activation moved rows or bounds of the walk's QP, so
                    // no level recorded on the previous data is comparable with one read from
                    // here on (section 4 (2)). The current working set's run starts afresh too.
                    cycle_history.new_epoch();
                    alpha = ratio_test(qp, ws, x, Aix, p, kind, block_idx, block_state,
                                       /*cap_at_unit=*/true, counters, nullptr);
                    // R1a and QPD-P are mutually exclusive (QpOptions); no note describes the
                    // re-run's pick.
                    seen.band.notes.clear();
                }
            }
        }

        // THE ADD SITE (independent_working_set). The blocker is tested
        // against the factor this pass holds for `ws`. Independent: admitted.
        // Dependent and implied by the face on an ordinary step: passed over within its members'
        // leak allowance, else the exchange it set aside (blocker_implied_by_face; QC-8 R1/R3).
        // Dependent: exchanged for a member (ExchangePick); with no
        // admissible member, (N1) a VERIFIED Farkas certificate ends kInfeasible, else (N2) the
        // blocker is passed over when its predicted violation at the end of the step stays within
        // feas_tol * row_scale (the next blocker goes through this same rule), else (N3) the solve
        // ends kNumericalError at the current iterate -- never a step past it.
        ExchangePick xpick;
        // THE METRIC-FREE EXCHANGE (design 4.5; select_supported_exchange): with the dense rule on,
        // the leaver comes from the dependency's support, re-tested in ratio order; else
        // select_exchange as before.
        const auto pick_exchange = [&](const detail::DepTest &dt, bool cand_ineq, Index cand,
                                       BoundState cand_state, bool mv, bool unlock) {
            if (pass_view.dense != nullptr) {
                return select_supported_exchange(qp, ws, shift, seen, dt, cand_ineq, cand,
                                                 cand_state, lambda_e, lambda_i, z, mv, unlock,
                                                 exch_band_ptr, *pass_view.dense, counters);
            }
            return select_exchange(qp, ws, shift, seen, dt, cand_ineq, cand, cand_state, lambda_e,
                                   lambda_i, z, mv, unlock, exch_band_ptr);
        };
        // The metric-free exits counted when they stand (QpCounters::indep_exit_*): this pass's
        // pass-overs, committed with its step.
        Index indep_passovers = 0;
        Index indep_implied = 0;
        if (eff_opts.independent_working_set) {
            enum class AddExit { kNone, kInfeasible, kToleranced, kRejected, kTerminate };
            AddExit add_exit = AddExit::kNone;
            std::vector<std::pair<bool, Index>> passed;
            // Parallel to `passed`: an implied blocker's leak allowance (QC-8 R1), else -1
            // (N2's feas_tol * row_scale).
            std::vector<double> passed_allow;
            // QC-8 R3: the sequence's first implied blocker whose exchange pick was set aside,
            // with the step that reached it -- restored if a later N2 check fails.
            struct SetAside {
                BlockKind kind;
                Index idx;
                BoundState state;
                double alpha;
                ExchangePick pick;
                Index passovers;         // the counters before this sequence's pass-overs
                Index implied_passovers; // that the restore puts back
                Index indep_passovers;   // and the metric-free exits' own (pass-local)
                Index indep_implied;
            };
            std::optional<SetAside> set_aside;
            std::optional<PassOverScan> pass_scan; // built at the sequence's first pass-over
            const double xmag = x.lpNorm<Eigen::Infinity>();
            // The oriented blocker c^T x <= d: a row, an upper hit (e_i), or
            // a lower hit (-e_i); its value at x, its rate along p, d, and
            // its feasibility scale.
            struct Oriented {
                double cx, cp, d, scale;
            };
            const auto oriented = [&](bool is_ineq, Index idx, BoundState side) {
                if (is_ineq) {
                    return Oriented{
                        Aix(idx), qp.Ai.row(idx).dot(sdir), qp.bi(idx),
                        std::max({1.0, std::abs(qp.bi(idx)), ai_row_norm1(idx) * xmag})};
                }
                const double sgn = side == BoundState::kAtUpper ? 1.0 : -1.0;
                const double bound = side == BoundState::kAtUpper ? qp.upper(idx) : qp.lower(idx);
                return Oriented{sgn * x(idx), sgn * sdir(idx), sgn * bound,
                                std::max({1.0, std::abs(bound), xmag})};
            };
            bool undecidable_retreat = false;
            bool ride_first = ride_blocked;
            // The sequence's first blocker when D3(b) refused it (THE REFUSED-BLOCKER EXCHANGE).
            struct RefusedBlocker {
                BlockKind kind;
                Index idx;
                BoundState state;
                double alpha;
                Index passovers;         // the counters before this sequence's pass-overs
                Index implied_passovers; // that the exchange puts back
                Index indep_passovers;   // and the metric-free exits' own (pass-local)
                Index indep_implied;
            };
            std::optional<RefusedBlocker> first_refused;
            const Index dep_passovers_in = counters.dep_passovers;
            while (kind != BlockKind::kNone) {
                const bool is_ineq = kind == BlockKind::kIneq;
                const bool moves = alpha * sdir.lpNorm<Eigen::Infinity>() > step_tol;
                // The exchange lock reads the point memory, which a moving step clears (QPD-A2:
                // whether or not the closing flag holds).
                const bool moves_lock = moves;
                // A declined ride's first blocker was tested inside the ride.
                detail::DepTest t = ride_first ? std::move(ride.test)
                                               : test_candidate(qp, ws, pass_view, is_ineq,
                                                                block_idx, counters, eff_opts);
                ride_first = false;
                // A member the previous pass's re-check removed as a dependent
                // deferred add, blocking again at this same point (E2 fix1,
                // D3(b)): the detector's verdict was a proof, so only a
                // DECIDED dependent test (an exchange) may bring it back here.
                const bool known_dependent =
                    !moves && (pt_flags(seen, is_ineq, block_idx) & kPtKnownDependent) != 0;
                if (!t.dependent() && !known_dependent) {
                    break; // the ordinary add
                }
                bool refused = false;
                bool implied = false;
                double implied_allow = -1.0;
                if (t.verdict == detail::DepVerdict::kUndecidable && pass_view.schur != nullptr) {
                    // (D3(a)) THE BORDER RETREAT for an undecidable test: a
                    // stalled refinement on the border path is the swamped-C
                    // class (E2-F1), so the eliminated path's test decides.
                    undecidable_retreat = true;
                    break;
                }
                if (t.verdict != detail::DepVerdict::kDependent) {
                    // (D3(c)) An exact structural dependency -- a pin that
                    // completes a member row on pinned columns, or a row on
                    // pinned columns only -- decides it, coefficients read
                    // off the row.
                    const detail::StructuralDependency sd =
                        detail::structural_dependency(qp, ws, is_ineq, block_idx);
                    if (sd.found) {
                        t = sd.test;
                        ++counters.dep_structural_exact;
                    }
                }
                if (t.verdict != detail::DepVerdict::kDependent && known_dependent) {
                    // (D3(b)) Never re-admitted undecided at zero motion:
                    // no coefficients, so no exchange and no certificate;
                    // the pass-over (N2), or at the end (N3) the refused-
                    // blocker exchange below.
                    refused = true;
                    ++counters.dep_known_dependent_refusals;
                    xpick = ExchangePick{};
                    if (passed.empty() && !ride_blocked) {
                        first_refused = RefusedBlocker{kind,
                                                       block_idx,
                                                       block_state,
                                                       alpha,
                                                       counters.dep_passovers,
                                                       counters.dep_implied_passovers,
                                                       indep_passovers,
                                                       indep_implied};
                    }
                } else if (t.verdict == detail::DepVerdict::kUndecidable) {
                    // Screen-negative and unresolved -- a refinement that
                    // STALLED below kDepUndecidable. (A test with no factor
                    // for this pass's set never reaches here: it did not run,
                    // and E2 fix7 makes it the screen's verdict alone.)
                    // Nothing proves it dependent and no coefficient can pick
                    // an exchange.
                    // Admitted; the next pass's detector tests the grown set
                    // on its own factor, as for a shift add. Found dependent
                    // there, it is removed under dep_recheck_removals and
                    // marked known-dependent at that point (D3(b)).
                    ++counters.dep_deferred_adds;
                    recheck_pending = true;
                    deferred_member = detail::WsMember{is_ineq ? detail::WsMember::Kind::kRow
                                                               : detail::WsMember::Kind::kPin,
                                                       block_idx};
                    break;
                }
                if (!refused) {
                    const Oriented o = oriented(is_ineq, block_idx, block_state);
                    // The entered-at-point lock applies only on a zero-motion
                    // step: the re-entry rule guards zero-motion cycles, and a
                    // step that moves clears the point memory before the
                    // exchange mutates.
                    xpick = pick_exchange(t, is_ineq, block_idx, block_state, moves_lock,
                                          /*unlock=*/false);
                    // THE IMPLIED BLOCKER (ExchangePick's header), before any
                    // exchange: on an ordinary step a proved dependent blocker
                    // the face satisfies is passed over, its rate the leak.
                    implied = !ride_blocked &&
                              blocker_implied_by_face(qp, ws, shift, x, p, t, xpick, is_ineq,
                                                      block_idx, o.scale, eff_opts);
                    if (implied) {
                        implied_allow = implied_leak_allowance(
                            qp, ws, xpick, x, ai_row_norm1, ae_row_norm1, lambda_e, lambda_i, z,
                            pass_view.schur != nullptr, o.scale, eff_opts);
                        if (xpick.found && !set_aside.has_value()) {
                            set_aside = SetAside{kind,
                                                 block_idx,
                                                 block_state,
                                                 alpha,
                                                 std::move(xpick),
                                                 counters.dep_passovers,
                                                 counters.dep_implied_passovers,
                                                 indep_passovers,
                                                 indep_implied};
                        }
                        xpick = ExchangePick{};
                    } else if (xpick.found) {
                        break; // the exchange
                    } else {
                        // (N1) The certificate, tried whenever no member is
                        // admissible (E2 fix1, D1: a locked positive-coefficient
                        // member leaves cond1 false, and the box-based
                        // certificate never needed it; design amendment in the
                        // E2 README). Verified before it may be returned, its
                        // multipliers refined mu-free first (S25'). Only a
                        // certificate within the rounding floor is a Farkas
                        // certificate for THIS QP => kInfeasible. One above it
                        // dropped a box_part coefficient on a coordinate
                        // unbounded on that side, which can make the omitted
                        // term arbitrarily large: it proves the
                        // coefficient-perturbed QP infeasible, not this one =>
                        // kNumericalError where the walk stands, the toleranced
                        // certificate kept (settler S25, S25').
                        QpFarkasCertificate cert;
                        Index cert_solves = 0;
                        // A metric-free near-dependency (t.inexact) is no exact dependency: its
                        // residual is not dropped but read over the box (ruling R2,
                        // verify_near_dependency_farkas); an exact one keeps verify_farkas.
                        bool verified = false;
                        if (t.inexact) {
                            verified = verify_near_dependency_farkas(
                                qp, ws, x, ai_row_norm1, ae_row_norm1, xpick, is_ineq, block_idx,
                                o.scale, eff_opts, cert);
                            ++(verified ? counters.indep_farkas_certificates
                                        : counters.indep_farkas_refusals);
                        } else {
                            verified =
                                verify_farkas(qp, ws, pass_view, t, xpick, is_ineq, block_idx,
                                              o.scale, eff_opts, cert, cert_solves);
                        }
                        counters.dep_test_solves += cert_solves;
                        if (verified) {
                            add_exit = cert.residual <= cert.exact_tol ? AddExit::kInfeasible
                                                                       : AddExit::kToleranced;
                            // THE ROUNDING CHECK (walk-degen): verify_farkas's inequality
                            // (implied - limit > margin) carries no rounding floor of its own,
                            // and on large data its implied bound is a sum of terms whose
                            // rounding can exceed the margin (MEASURED: MM QFFFFF80 and QSCFXM2,
                            // two false kInfeasible on feasible QPs). Before kInfeasible the same
                            // y is read as a row-half certificate (farkas_certifies: widened w,
                            // the sum's own floor), the blocker row with multiplier 1; failing
                            // it, the certificate is TOLERANCED (kNumericalError), not a proof.
                            if (add_exit == AddExit::kInfeasible) {
                                Vec ye_t = -cert.y_e;
                                Vec yi_t = qp.mi() > 0 ? Vec(-cert.y_i) : Vec::Zero(0);
                                bool convertible = true;
                                if (is_ineq) {
                                    if (cert.sign > 0.0) {
                                        yi_t(block_idx) += 1.0;
                                    } else {
                                        convertible = false;
                                    }
                                }
                                if (!convertible ||
                                    !farkas_certifies(qp, x, ai_row_norm1, ae_row_norm1, eff_opts,
                                                      ye_t, yi_t)) {
                                    add_exit = AddExit::kToleranced;
                                    ++counters.farkas_rounding_refusals;
                                }
                            }
                            farkas = std::move(cert);
                            break;
                        }
                        // The design's candidate (cond1 and a structural
                        // violation) that failed verification.
                        if (xpick.cond1 &&
                            violation_is_structural(xpick.g, o.scale, 0.0, eff_opts)) {
                            add_exit = AddExit::kRejected;
                            break;
                        }
                    }
                }
                // (N2) The pass-over: the step with this blocker (and every
                // one passed over before it) excluded, if none of them ends
                // it violated by more than feas_tol * row_scale (an implied
                // blocker: its members' leak allowance, QC-8 R1).
                passed.emplace_back(is_ineq, block_idx);
                passed_allow.push_back(implied_allow);
                if (!pass_scan.has_value()) {
                    pass_scan.emplace(qp, ws, x, Aix, sdir, band_ptr, &counters);
                }
                pass_scan->pass(is_ineq, block_idx);
                BlockKind k2 = BlockKind::kNone;
                Index i2 = -1;
                BoundState s2 = BoundState::kFree;
                const double a2 = pass_scan->next(sdir, k2, i2, s2, /*cap_at_unit=*/!ride_blocked);
                bool within = true;
                for (std::size_t q = 0; q < passed.size(); ++q) {
                    const auto &[pi, pidx] = passed[q];
                    // A passed-over bound is oriented by the side it would
                    // have been hit on.
                    const BoundState side = pi                 ? BoundState::kFree
                                            : sdir(pidx) > 0.0 ? BoundState::kAtUpper
                                                               : BoundState::kAtLower;
                    const Oriented po = oriented(pi, pidx, side);
                    // An implied blocker's allowance is its members' absorbency (R1).
                    const double allow = passed_allow[q] >= 0.0
                                             ? passed_allow[q]
                                             : eff_opts.feasibility_tol * po.scale;
                    if (std::max(0.0, po.cx - po.d + a2 * po.cp) > allow) {
                        within = false;
                    }
                }
                if (!within) {
                    // R-B: the rule would END the solve here (no admissible
                    // member, no verified certificate, no pass-over): on a
                    // zero-motion step off the border path (the border retreat
                    // comes first there), unlock the members locked only by
                    // having entered at this point (ExchangePick's header).
                    // QC-8 R3: an implied pass-over is a preference, never a new end -- the
                    // exchange it set aside comes back, at the step that reached it, before
                    // the unlock.
                    if (set_aside.has_value()) {
                        kind = set_aside->kind;
                        block_idx = set_aside->idx;
                        block_state = set_aside->state;
                        alpha = set_aside->alpha;
                        xpick = std::move(set_aside->pick);
                        // The pass-overs taken since the set-aside are undone with it.
                        counters.dep_passovers = set_aside->passovers;
                        counters.dep_implied_passovers = set_aside->implied_passovers;
                        indep_passovers = set_aside->indep_passovers;
                        indep_implied = set_aside->indep_implied;
                        break; // the exchange
                    }
                    if (!refused && !moves_lock && pass_view.schur == nullptr) {
                        ExchangePick u = pick_exchange(t, is_ineq, block_idx, block_state,
                                                       moves_lock, /*unlock=*/true);
                        if (u.found) {
                            xpick = std::move(u);
                            break; // the exchange
                        }
                    }
                    add_exit = AddExit::kTerminate;
                    break;
                }
                if (implied) {
                    ++counters.dep_implied_passovers;
                } else {
                    ++counters.dep_passovers;
                }
                if (pass_view.dense != nullptr) {
                    ++(implied ? indep_implied : indep_passovers);
                }
                kind = k2;
                block_idx = i2;
                block_state = s2;
                alpha = a2;
            }
            // THE REGULARIZATION FOOTPRINT's row budget, at the point a footprint ride's add site
            // lands on after passing blockers over (section 4c): outside it, the pass is solved
            // again without the ride.
            if (footprint_ride_dir.size() > 0 && ride_blocked && !passed.empty() &&
                add_exit == AddExit::kNone && !undecidable_retreat &&
                !detail::footprint_rows_within_budget(
                    qp, ws,
                    {.x = Vec(x + alpha * sdir),
                     .ai_row_norm1 = ai_row_norm1,
                     .ae_row_norm1 = ae_row_norm1,
                     .feasibility_tol = eff_opts.feasibility_tol})) {
                --counters.ascent_footprint_rides;
                --counters.ascent_rides;
                ++counters.ascent_footprint_ride_refusals;
                counters.dep_passovers = dep_passovers_in;
                footprint_ride_refused = true;
                if (!last_drop.active) {
                    last_drop = dropped;
                }
                resolve_pass_again();
#ifdef HVEN_TESTING
                walk_obs.record().ascent_footprint = detail::testing::QpWalkFootprint::kRideRefused;
                walk_obs.record().ascent_ride = false;
                walk_obs.record().action = detail::testing::QpWalkAction::kFootprintRung;
                walk_obs.record().dx_inf = 0.0;
#endif
                continue;
            }
            if (undecidable_retreat ||
                ((add_exit == AddExit::kTerminate || add_exit == AddExit::kRejected ||
                  add_exit == AddExit::kToleranced) &&
                 pass_view.schur != nullptr)) {
                // THE BORDER RETREAT, once per solve. On the border path the
                // Schur complement of an ill-conditioned K0 can be swamped by
                // rounding: the EQP step leaves its face and the dependency
                // coefficients are inaccurate (a screen-positive test whose
                // residual is far above kDepTol proves it). The pass is redone
                // on the bound-eliminated path the engine already has, before
                // the rule may end the solve.
                eliminated_only = true;
                ++counters.dep_border_retreats;
                farkas = QpFarkasCertificate{}; // a toleranced one is re-derived there
                if (ride_blocked && !saddle_blocked) {
                    last_drop = dropped; // the ride is re-taken on the redone pass
                }
#ifdef HVEN_TESTING
                walk_obs.record().action = detail::testing::QpWalkAction::kEliminatedRetreat;
#endif
                continue;
            }
            if ((add_exit == AddExit::kTerminate || add_exit == AddExit::kRejected) &&
                !ride_blocked && rank_repairs_left > 0) {
                // THE DEAD-END RANK REPAIR (walk_engine.h, Degeneracy): a working set that is
                // itself rank-deficient is restored to full rank -- the members on its null
                // directions released, an inconsistent direction's by the orientation that
                // leaves the released constraint satisfied on the new face -- and the walk
                // goes on from where it stands. Nothing is certified here.
                --rank_repairs_left;
                const detail::RankRepair rr = detail::rank_repair(
                    qp, ws, shift, eff_opts, threads_, detail::kRankBlockCap, dense_policy_);
                counters.dense_factorizations += rr.dense_factorizations;
                if (rr.outcome == detail::RankRepair::Outcome::kRelease) {
                    ++counters.rank_repairs;
                    for (const detail::WsMember &m : rr.release) {
                        const bool row = m.kind == detail::WsMember::Kind::kRow;
                        if (row) {
                            ws.drop_ineq(m.idx);
                            lambda_i(m.idx) = 0.0;
                        } else {
                            ws.bound_state()[static_cast<std::size_t>(m.idx)] = BoundState::kFree;
                            z(m.idx) = 0.0;
                            ++counters.ws_drops_bound;
                        }
                        // A release is a drop for the net identity (QpCounters).
                        ++counters.ws_drops;
                        ++counters.rank_repair_releases;
                        if ((pt_flags(seen, row, m.idx) & kPtReleased) != 0) {
                            ++seen.pt_repair_rereleases; // THE ZERO-MOTION CAP's repair term
                        }
                        pt_release(seen, row, m.idx);
                        // A consistent-case release is implied by the rest of the set: the
                        // regularized test's undecided answer must not re-admit it at this point
                        // (D3(b) refuses it).
                        if (rr.release_consistent[&m - rr.release.data()] != 0) {
                            pt_mark(seen, row, m.idx, kPtKnownDependent);
                        }
                    }
                    farkas = QpFarkasCertificate{};
#ifdef HVEN_TESTING
                    walk_obs.record().action = detail::testing::QpWalkAction::kRankRepair;
                    detail::testing::qp_post_repair_perturb(qp, x, eff_opts, counters.minor_iters,
                                                            gray_hold_issued);
#endif
                    continue;
                }
                ++counters.rank_repair_misses;
            }
            if (add_exit == AddExit::kTerminate && first_refused.has_value() &&
                (pass_view.eliminated != nullptr || pass_view.dense != nullptr)) {
                // THE REFUSED-BLOCKER EXCHANGE (walk_engine.h, Degeneracy): the sequence's first
                // blocker was refused by D3(b) -- known dependent at this point, its regularized
                // test undecided, so it carried no coefficients. They are derived mu-free on this
                // pass's factor and the ordinary exchange (then the R-B unlock) is offered for it,
                // at the step that reached it. None admissible: the end below, as before. Nothing
                // is certified here.
                const bool fr_ineq = first_refused->kind == BlockKind::kIneq;
                Vec a_r = Vec::Zero(n);
                if (fr_ineq) {
                    a_r = qp.Ai.row(first_refused->idx).transpose();
                } else {
                    a_r(first_refused->idx) = 1.0;
                }
                // Metric-free (walk_engine.h): the coefficients from the same dense factor, offered
                // only for a candidate the rule does not admit.
                detail::DepTest ct;
                bool ct_decided = false;
                if (pass_view.dense != nullptr) {
                    pass_view.dense->sync(qp, ws, counters);
                    const detail::IndepReading rd =
                        pass_view.dense->test(qp, fr_ineq, first_refused->idx, counters);
                    ct = pass_view.dense->to_dep_test(qp, ws, rd, fr_ineq, first_refused->idx);
                    ct_decided = rd.verdict != detail::IndepVerdict::kIndependent;
                } else {
                    ct = detail::certificate_coefficients(qp, ws, pass_view, a_r, eff_opts);
                    counters.dep_test_solves += ct.solves;
                    // A coefficient fit is offered only when decided (a NaN rho fails the
                    // comparison).
                    ct_decided = ct.rho < detail::kDepUndecidable;
                }
                ExchangePick fx;
                if (ct_decided) {
                    fx = pick_exchange(ct, fr_ineq, first_refused->idx, first_refused->state,
                                       /*moves=*/false, /*unlock=*/false);
                    if (!fx.found) {
                        fx = pick_exchange(ct, fr_ineq, first_refused->idx, first_refused->state,
                                           /*moves=*/false, /*unlock=*/true);
                    }
                }
                if (fx.found) {
                    kind = first_refused->kind;
                    block_idx = first_refused->idx;
                    block_state = first_refused->state;
                    alpha = first_refused->alpha;
                    // The pass-overs taken since the refusal are undone with it, as SetAside; the
                    // step is the refused blocker's own, at zero motion (D3(b)).
                    assert(first_refused->alpha * sdir.lpNorm<Eigen::Infinity>() <= step_tol);
                    counters.dep_passovers = first_refused->passovers;
                    counters.dep_implied_passovers = first_refused->implied_passovers;
                    indep_passovers = first_refused->indep_passovers;
                    indep_implied = first_refused->indep_implied;
                    xpick = std::move(fx);
                    add_exit = AddExit::kNone;
                    ++counters.dep_refused_exchanges;
                }
            }
            if (add_exit != AddExit::kNone && seen.perturb.active > 0) {
                // QPD-P: an infeasibility certificate (or any refusal) reached with a shift active
                // is not read on perturbed data: restore and resume with activation off.
                detail::perturb_restore(seen.perturb, ws, x);
                ++counters.perturb_resets;
                ++counters.perturb_resumes;
                farkas = QpFarkasCertificate{}; // a certificate read on perturbed data is void
                refresh_shifts(qp, x, ai_row_norm1, lambda_i, ws, Aix, shift, counters, seen,
                               eff_opts);
                cycle_restart();
                continue;
            }
            // THE DEAD-END ROW CERTIFICATE (walk_engine.h, Degeneracy; walk-degen): a dead end
            // that would end kNumericalError on an iterate whose rows carry a structural
            // violation gets the terminal classification's own row-half certificate, verified on
            // the QP's data (a proof wherever it is read). Under EXACT FACE STEPS an inconsistent
            // working face is met here -- its exact step leaves the box and the blocker is
            // dependent -- rather than at the terminal classification of the regularized
            // compromise point. Uncertified, the dead end is counted for THE ONE-STEP FALLBACK
            // (QpEngine::run_with_fallback). Armed under QpOptions::converged_refinement and on
            // that option's fallback walk only (the exact-step path): off it (the default) the
            // add site ends exactly as it did before walk-degen.
            bool dead_end_certified = false;
            bool dead_end_counted = false;
            if ((eff_opts.converged_refinement || fallback_walk_) &&
                (add_exit == AddExit::kTerminate || add_exit == AddExit::kRejected ||
                 add_exit == AddExit::kToleranced)) {
                if (worst_structural_violation(qp, x, Aix, ai_row_norm1, lambda_i, ae_row_norm1,
                                               lambda_e, eff_opts) > 0.0) {
                    dead_end_certified = verify_terminal_farkas(
                        qp, ws, x, ai_row_norm1, ae_row_norm1, pass_view, counters, eff_opts);
                    if (!dead_end_certified) {
                        ++counters.dead_end_uncertified_violations;
                        dead_end_counted = true;
                    }
                }
            }
            bool e4_lockout = false;
            if (add_exit == AddExit::kTerminate && !dead_end_certified &&
                pass_view.dense != nullptr && kind != BlockKind::kNone) {
                // THE FORCED EXITS (design rev C4 E4; invariant I2 of C3): the blocker whose
                // pass-over failed, where the solve would end kNumericalError -- after the
                // set-aside, the unlock, the dead-end rank repair, the refused-blocker exchange and
                // the dead-end certificate, so every QP those settle is settled as before (the
                // monotonicity of C4). At this blocker's own step, consistent with the members
                // passed over before it. Re-read on the pass's factor (metric-free coefficients
                // for any blocker the loop decided otherwise).
                detail::DenseIndependence &dn = *pass_view.dense;
                const bool e_ineq = kind == BlockKind::kIneq;
                const bool e_zero = !(alpha * sdir.lpNorm<Eigen::Infinity>() > step_tol);
                dn.sync(qp, ws, counters);
                const detail::IndepReading rd = dn.test(qp, e_ineq, block_idx, counters);
                if (rd.verdict != detail::IndepVerdict::kIndependent) {
                    // E4a, THE DEGRADED EXCHANGE: a certified-positive leaver, the exchanged set
                    // certified against kDenseFloorTol alone.
                    const detail::DepTest dt = dn.to_dep_test(qp, ws, rd, e_ineq, block_idx);
                    const bool e_moves = alpha * sdir.lpNorm<Eigen::Infinity>() > step_tol;
                    ExchangePick fx = select_supported_exchange(
                        qp, ws, shift, seen, dt, e_ineq, block_idx, block_state, lambda_e, lambda_i,
                        z, e_moves, /*unlock=*/false, exch_band_ptr, dn, counters,
                        /*degraded=*/true);
                    if (!fx.found && !e_moves && pass_view.schur == nullptr) {
                        fx = select_supported_exchange(qp, ws, shift, seen, dt, e_ineq, block_idx,
                                                       block_state, lambda_e, lambda_i, z, e_moves,
                                                       /*unlock=*/true, exch_band_ptr, dn, counters,
                                                       /*degraded=*/true);
                    }
                    // R3's trigger (design rev 2 step 0, measured at the honest end below).
                    e4_lockout = !fx.found && fx.lockout && e_zero &&
                                 rd.verdict == detail::IndepVerdict::kDependent;
                    if (fx.found) {
                        xpick = std::move(fx);
                        add_exit = AddExit::kNone;
                        ++counters.indep_exit_degraded_exchange;
                    } else if (rd.verdict != detail::IndepVerdict::kDependent &&
                               dn.forced_admission(qp, e_ineq, block_idx, counters)) {
                        // E4b, THE DEGRADED ADMISSION: not DEPENDENT, the grown set certified
                        // against kDenseFloorTol; the ordinary add below, approved for sync.
                        xpick = ExchangePick{};
                        add_exit = AddExit::kNone;
                        ++counters.indep_exit_degraded_admission;
                    }
                }
                if (add_exit == AddExit::kNone && dead_end_counted) {
                    --counters.dead_end_uncertified_violations; // not a dead end after all
                }
            }
            if (add_exit != AddExit::kNone) {
                // The iterate the walk stands on: no step past the blocker.
                if (add_exit == AddExit::kInfeasible) {
                    ++counters.dep_infeasible_certificates;
                    status = QpStatus::kInfeasible;
                } else if (add_exit == AddExit::kToleranced) {
                    // Not a proof for this QP (above): conservative, and the
                    // certificate goes out in QpSolution::farkas.
                    ++counters.dep_certificate_toleranced;
                    status = QpStatus::kNumericalError;
                } else {
                    ++(add_exit == AddExit::kRejected ? counters.dep_certificate_rejections
                                                      : counters.dep_blocker_terminations);
                    status = QpStatus::kNumericalError;
                }
                if (dead_end_certified) {
                    ++counters.dead_end_farkas_certificates;
                    status = QpStatus::kInfeasible;
                    farkas = QpFarkasCertificate{}; // blocker-shaped; this one is not (as terminal)
                }
                if (pass_view.dense != nullptr && status == QpStatus::kNumericalError) {
                    ++counters.indep_exit_end;
                    counters.indep_exchange_lockouts += e4_lockout ? 1 : 0;
                }
#ifdef HVEN_TESTING
                walk_obs.record().action = detail::testing::QpWalkAction::kTerminal;
#endif
                break;
            }
            if (ride_blocked && kind == BlockKind::kNone) {
                // Every blocker passed over and nothing else blocks the ride:
                // unbounded, as section 4c's no-blocker branch.
                status = QpStatus::kNumericalError;
#ifdef HVEN_TESTING
                walk_obs.record().action = detail::testing::QpWalkAction::kRideUnbounded;
#endif
                break;
            }
        }

        if (kind != BlockKind::kNone && alpha * sdir.lpNorm<Eigen::Infinity>() <= step_tol) {
            ++counters.degenerate_steps;
            ++degenerate_run;
            counters.degenerate_run_max = std::max(counters.degenerate_run_max, degenerate_run);
#ifdef HVEN_TESTING
            walk_obs.record().degenerate = true;
#endif
        } else {
            degenerate_run = 0;
        }
#ifdef HVEN_TESTING
        {
            detail::testing::QpWalkMinorRecord &r = walk_obs.record();
            r.action = kind == BlockKind::kNone ? detail::testing::QpWalkAction::kMoveOnly
                                                : detail::testing::QpWalkAction::kAdd;
            r.alpha = alpha;
            r.dx_inf = alpha * sdir.lpNorm<Eigen::Infinity>();
            if (kind != BlockKind::kNone) {
                r.block = kind == BlockKind::kBound ? detail::testing::QpWalkBlock::kBound
                                                    : detail::testing::QpWalkBlock::kIneq;
                r.block_index = block_idx;
                if (kind == BlockKind::kBound) {
                    r.block_side = block_state;
                    r.bound_gap = qp.upper(block_idx) - qp.lower(block_idx);
                }
            }
            // =============================================================
            // M7 W2 M5's DIAGNOSTIC HALF, per ADD. In exact arithmetic on an
            // unregularized KKT a constraint linearly DEPENDENT on the working
            // set has `a^T p == 0` exactly -- `p` lies in the working set's
            // null space -- so it cannot block and `kEngineDenomTol` would
            // screen it out. It blocks here anyway on 68.5 % of M4c's core
            // units, and these three numbers are what decide WHY:
            //
            //   `add_a_dot_p`     the blocker's own a^T p;
            //   `add_leak_bound`  `dual_mu * ||lambda||inf`, the size of the
            //                     leak the regularized second block row
            //                     `A_W p = mu * lambda` opens through a
            //                     dependent row;
            //   `add_round_floor` `eps * ||a||2 * ||p||2`, below which a^T p
            //                     says nothing at all.
            //
            // A reader compares them; this hook claims nothing. Everything
            // here is a dot product or a norm over state the loop already
            // holds -- no factorization and no solve.
            if (kind != BlockKind::kNone) {
                const double a_dot_p =
                    kind == BlockKind::kBound ? sdir(block_idx) : qp.Ai.row(block_idx).dot(sdir);
                const double a_norm = kind == BlockKind::kBound ? 1.0 : qp.Ai.row(block_idx).norm();
                double lam_inf = 0.0;
                if (lambda_e.size() > 0) {
                    lam_inf = std::max(lam_inf, lambda_e.lpNorm<Eigen::Infinity>());
                }
                if (lambda_i.size() > 0) {
                    lam_inf = std::max(lam_inf, lambda_i.lpNorm<Eigen::Infinity>());
                }
                const Index dep_rows = qp.me() + detail::testing::qp_walk_ws_size(ws);
                r.add_a_dot_p = a_dot_p;
                r.add_leak_bound = eff_opts.dual_regularization * lam_inf;
                r.add_round_floor = std::numeric_limits<double>::epsilon() * a_norm * sdir.norm();
                r.add_dep_rows = dep_rows;
                // The screen is asked of the set WITH the blocker in it, which
                // is the set the add would create: `me + |W| + 1 > n`.
                r.add_dep_screen = dep_rows + 1 > qp.n() ? 1 : 0;
            }
            // ARM B1's OWN RECORD OF THE SCAN THAT REACHED THAT BLOCKER. Only
            // the pass the arm actually ran on fills these; `b1.ran` is false
            // whenever the arm is unarmed, or refused the pass on its own
            // self-check, and every column below then stays absent.
            if (b1.mismatch) {
                r.add_b1_mismatch = 1;
            }
            if (b1.ran) {
                r.add_b1_mismatch = 0;
                r.add_b1_examined = b1.examined;
                r.add_b1_passed_over = b1.passed_over;
                r.add_b1_tie_size = b1.tie_size;
                r.add_b1_switched = b1.switched ? 1 : 0;
                r.add_b1_no_blocker = b1.has_blocker ? 0 : 1;
                r.add_dep_residual = b1.chosen_dep_residual;
                r.add_dep_verdict = b1.chosen_verdict;
                r.dep_n = qp.n();
                // AMENDMENT A2's READING, A8's THREE-MECHANISM SPLIT and
                // A11's COST, per pass.
                r.add_b1_rank_rows = b1.rows;
                r.add_b1_rank = b1.rank;
                // RULE.md AMENDMENT 1, C4's statistic: the QR's own
                // conditioning read for the decomposition this pass decided
                // against. NaN when no decomposition was taken, which is
                // `kAbsent`, so the assignment carries absence too.
                r.add_b1_cond_r = b1.cond_r;
                r.add_b1_qr_builds = b1.qr_builds;
                r.add_b1_screen_qr_passed = b1.screen_and_qr_passed;
                r.add_b1_qr_only_passed = b1.qr_only_passed;
                r.add_b1_disarmed = b1.disarmed ? 1 : 0;
                // AMENDMENT A5's STRENGTHENED LEAK COLUMNS, for the candidate
                // the arm ADMITTED plus the pass's own denominators. The
                // per-candidate columns describe the chosen candidate; the
                // pass-level ones (`max |A_W p|`, `mu*||lambda_W||_inf`) are
                // what every candidate on the pass is read against.
                r.add_b1_max_retained_leak = b1.max_retained_leak;
                r.add_b1_leak_bound = b1.leak_bound;
                if (!b1.passed.empty()) {
                    const detail::testing::QpB1Candidate &first = b1.passed.front();
                    r.add_b1_passed_a_dot_p = first.a_dot_p;
                    r.add_b1_passed_a_dot_p_norm = first.a_dot_p_normalized;
                    r.add_b1_passed_leak_ratio = first.leak_ratio;
                    r.add_b1_passed_coeff_residual = first.coeff_residual;
                    r.add_b1_passed_residual = first.dep_residual;
                }
                if (b1.switched) {
                    r.add_b1_prod_index = b1.prod_idx;
                    r.add_b1_prod_is_ineq = b1.prod_is_ineq ? 1 : 0;
                }
            }
        }
#endif
        if (kind != BlockKind::kNone) {
            ++counters.ws_adds;
            if (kind == BlockKind::kBound) {
                ++counters.ws_adds_bound;
                mark_bound_seen(seen, counters, block_idx);
            } else {
                mark_ineq_seen(seen, counters, block_idx);
            }
            // QPD R1a: a committed re-pick that leaves a residual is a closing re-pick.
            detail::band_commit(seen.band, counters, qp, ws, kind == BlockKind::kIneq, block_idx);
            // QPD R1c: a leaver dropped with a residual is a closing re-pick tracking the entering
            // blocker.
            commit_exchange_band(seen.band, counters, xpick, kind, block_idx);
        }

        if (ride_blocked) {
            x += alpha * sdir; // a ride step: no landing point, uncapped
        } else {
            x = (alpha >= 1.0) ? eqp.x : Vec(x + alpha * p);
        }
        // The ordinary step ran: a hold issued this pass is spent (a repair or retreat `continue`
        // before here leaves it unspent, and the next pass may hold again).
        gray_hold_next = gray_hold_issued;
        if (gray_hold_forced) {
            gray_return_progress = kind != BlockKind::kNone;
        }
        if (eff_opts.independent_working_set) {
            if (alpha * sdir.lpNorm<Eigen::Infinity>() > step_tol) {
                if (seen.band.active) {
                    // QPD R1a: a flagged pass that moves (it may close a re-pick's residual). Its
                    // lifetime unit is charged at the pass top; the point memory is per point and
                    // clears as on any moving step (design amendment QPD-A2).
                    ++counters.band_closing_passes;
                }
                pt_moved(x); // the iterate moved
            }
            counters.indep_exit_passover += indep_passovers;
            counters.indep_exit_implied += indep_implied;
            if (xpick.found) {
                if (pass_view.dense != nullptr) {
                    ++counters.indep_exit_exchange;
                }
                // THE EXCHANGE: remove j, then the blocker joins below; no
                // ride is armed (the null space is unchanged) unless the step
                // is a declined ride's, which is re-armed. Multipliers per
                // Result 3.4(b): m - sigma v, and sigma on the blocker.
                const std::vector<Index> &aw = ws.active_ineq();
                for (std::size_t k = 0; k < aw.size(); ++k) {
                    lambda_i(aw[k]) -= xpick.sigma * xpick.v_w(static_cast<Index>(k));
                }
                if (me > 0) {
                    lambda_e -= xpick.sigma * xpick.v_e;
                }
                for (Index i = 0; i < n; ++i) {
                    const BoundState st = ws.bound_state()[static_cast<std::size_t>(i)];
                    if (st != BoundState::kFree) {
                        // m = -z on an upper or fixed pin, z on a lower one.
                        z(i) += (st == BoundState::kAtLower ? -1.0 : 1.0) * xpick.sigma *
                                xpick.v_pin(i);
                    }
                }
                if (xpick.j_is_ineq) {
                    ws.drop_ineq(xpick.j);
                    lambda_i(xpick.j) = 0.0;
                    if (xpick.j_shifted) {
                        ++counters.ws_exchanges_shifted;
                        if (!seen.shift_refused.empty()) {
                            seen.shift_refused[static_cast<std::size_t>(xpick.j)] = 1;
                        }
                    }
                } else {
                    ws.bound_state()[static_cast<std::size_t>(xpick.j)] = BoundState::kFree;
                    z(xpick.j) = 0.0;
                }
                if (kind == BlockKind::kIneq) {
                    lambda_i(block_idx) = xpick.sigma;
                } else {
                    z(block_idx) = block_state == BoundState::kAtUpper ? -xpick.sigma : xpick.sigma;
                }
                ++counters.ws_exchanges;
                if (xpick.band_repicked) {
                    ++counters.exchange_band_repicks;
                }
                if (xpick.unlocked) {
                    ++counters.dep_unlocks;
                }
                if (kind == BlockKind::kBound || !xpick.j_is_ineq) {
                    ++counters.ws_exchanges_bound;
                }
                // The release is a drop for the net identity (QpCounters).
                ++counters.ws_drops;
                if (!xpick.j_is_ineq) {
                    ++counters.ws_drops_bound;
                }
                pt_release(seen, xpick.j_is_ineq, xpick.j);
                if (ride_blocked && !ascent_blocked) {
                    // THE DECLINED RIDE (iii): the exchanged set has the same
                    // null space, so the ride is re-armed and re-taken there
                    // on a fresh factor. THE SADDLE EXIT's is not: the next
                    // dead end, if any, reads its own face.
                    ++counters.ride_exchanges;
                    if (!saddle_blocked) {
                        last_drop = dropped;
                    }
                }
            }
            if (kind != BlockKind::kNone) {
                (void)pt_admit(seen, counters, kind == BlockKind::kIneq, block_idx);
            }
        }
        if (kind == BlockKind::kIneq) {
            ws.add_ineq(block_idx);
        } else if (kind == BlockKind::kBound) {
            ws.bound_state()[static_cast<std::size_t>(block_idx)] = block_state;
#ifdef HVEN_TESTING
            // ARM E, §4.1's Cases 2 and 3: when the step taken was the
            // `alpha_min` FLOOR the blocking variable is DELIBERATELY left
            // violating its bound (by at most tau), and §3.3 is the reason --
            // moving it onto the bound here is an extra, unmodelled step
            // `x <- x + mu e_r` with |mu| <= delta, which is both an error of
            // order delta in the constraints and, at a degenerate vertex,
            // exactly what makes the drop/re-add pair move the iterate by
            // nothing at all. THE QUESTION IS ASKED OF THE ONE SHARED
            // PREDICATE (`anti_cycling_arm.h`) that the RIDE's add path
            // below asks too, so the two cannot answer it differently. The
            // guard is written so that the statement below is PRODUCTION'S,
            // unchanged, token for token.
            if (!detail::testing::QpAntiCycleArmState::expand_skips_exact_repin())
#endif
                x(block_idx) = (block_state == BoundState::kAtUpper) ? qp.upper(block_idx)
                                                                     : qp.lower(block_idx);
        }
#ifdef HVEN_TESTING
        // ARM B1's TWO POST-STEP READ-OUTS, taken HERE -- after the working
        // set and the iterate have been mutated, and BEFORE `refresh_shifts`
        // can add a row of its own -- so both describe what the ARM did and
        // not what the pass did afterwards.
        //
        //   * THE HARD INVARIANT (settler ruling R6): `me + |W| - n <= 0`
        //     after every add the arm admitted. A positive value STOPS the
        //     arm; it is recorded and counted here, never absorbed.
        //   * THE PASSED-OVER CONSTRAINTS' VIOLATION at the iterate the walk
        //     actually moved to -- the price of refusing them, measured
        //     rather than hidden.
        if (b1.ran) {
            using Adeg = detail::testing::QpDegeneracyArmState;
            detail::testing::QpWalkMinorRecord &r = walk_obs.record();
            if (kind != BlockKind::kNone) {
                // THE INTEGER WITNESS, kept because it is free and because a
                // positive value is a PROOF. It is no longer the invariant --
                // amendment A2 made that `rank(R) == me + |W|`, which
                // `admit_if_independent` reads off the decomposition on the
                // NEXT pass and which disarms the solve under A9 if it fails.
                // Recording the count here and the rank there is deliberate:
                // the count after an add is decidable without a factorization,
                // and the rank is not.
                const Index rows_after = qp.me() + detail::testing::qp_walk_ws_size(ws);
                r.add_b1_rows_after = rows_after;
                Adeg::indep_rows_minus_n_max =
                    std::max(Adeg::indep_rows_minus_n_max, rows_after - qp.n());
            }
            // THE PASSED-OVER CONSTRAINTS' VIOLATION at the iterate the walk
            // actually moved to, and AMENDMENT A10's PRE-REGISTERED BOUND on
            // it, applied per constraint. A violation the leak cannot account
            // for means the pass-over was WRONG, which is a finding about the
            // rule; it is counted, not absorbed.
            Index exceeded = 0;
            const double viol = detail::testing::b1_passed_over_violation(qp, x, b1, &exceeded);
            r.add_b1_passed_violation = viol;
            r.add_b1_leak_bound_exceeded = exceeded;
            Adeg::indep_max_passed_violation = std::max(Adeg::indep_max_passed_violation, viol);
        }
#endif
        // QPD R1a: the flag's event clear, after this pass's own step and add.
        detail::band_pass_end(seen.band, ws, band_flagged_in, !ride_blocked && alpha >= 1.0);
#ifdef HVEN_TESTING
        walk_obs.record().band_active_end = seen.band.active ? 1 : 0;
        walk_obs.record().pt_memory_end = static_cast<Index>(seen.pt_touched.size());
#endif
        const std::size_t working_rows_before_refresh = ws.active_ineq().size();
        const bool released_row_out = eff_opts.independent_working_set && dropped.active &&
                                      dropped.is_ineq && !in_working(ws, dropped.idx);
        refresh_shifts(qp, x, ai_row_norm1, lambda_i, ws, Aix, shift, counters, seen, eff_opts);
        // THE RELEASE RE-ADMISSION (walk_engine.h, Degeneracy): the refresh just re-admitted the
        // row the previous pass released, so the residual the row was released with was dual_mu's
        // footprint. Every EQP solve from here on converges its mu-free refinement (eqp_solve.h),
        // at the same dual_mu and on the same factor state; once per solve.
        if (released_row_out && in_working(ws, dropped.idx) &&
            eqp_refinement_ == EqpRefinement::kModel && eff_opts.dual_regularization > 0.0) {
            ++counters.converged_refinement_arms;
            eqp_refinement_ = EqpRefinement::kConverged;
        }
        if (standstill_face && kind == BlockKind::kNone && !ride_blocked && alpha >= 1.0) {
            standstill_steps = standstill_steps_in + 1;
            if (standstill_steps >= 2) {
                eliminated_only = true;
                ++counters.standstill_retreats;
                recheck_pending = true;
            }
        }
        // THE STAGNATION READING (walk_engine.h): an idle run of full steps on a fixed working set
        // hands the next pass to the drop rule, or, with the drops spent, ends the walk
        // kIterationLimit here, at the iterate the step just reached. A ride never reaches this
        // line (every ride branch above ends its pass), so "no ride" holds by construction. f_now
        // costs one H mat-vec per qualifying pass.
        if (eff_opts.independent_working_set && kind == BlockKind::kNone && !ride_blocked &&
            alpha >= 1.0 && ws.active_ineq().size() == working_rows_before_refresh) {
            const double f_now =
                qp.g.dot(x) + 0.5 * x.dot(qp.H.selfadjointView<Eigen::Upper>() * x);
            const WorkingRowResidual r_now =
                working_row_residual(qp, ws, x, Aix, ai_row_norm1, ae_row_norm1, eff_opts);
            if (stagnation_idle_in < 0) {
                stagnation_idle = 0;
                stagnation_f = f_now;
                stagnation_r = r_now.largest;
                stagnation_r_over_floor = r_now.in_floor_units > 1.0;
            } else if (f_now < stagnation_f - detail::kStagnationObjectiveTol *
                                                  std::max(1.0, std::abs(stagnation_f)) ||
                       (stagnation_r_over_floor && r_now.largest <= 0.5 * stagnation_r)) {
                stagnation_idle = 0;
                stagnation_f = std::min(stagnation_f, f_now);
                if (r_now.largest < stagnation_r) {
                    stagnation_r = r_now.largest;
                    stagnation_r_over_floor = r_now.in_floor_units > 1.0;
                }
            } else {
                stagnation_idle = stagnation_idle_in + 1;
                if (stagnation_idle >= detail::kStagnationSteps) {
                    if (stagnation_drops_left == 0) {
                        ++counters.stagnation_stops;
#ifdef HVEN_TESTING
                        walk_obs.record().action = detail::testing::QpWalkAction::kStagnationStop;
#endif
                        break;
                    }
                    stagnation_read = true;
                    stagnation_idle = -1;
                }
            }
        }
    }
    // QPD-P: an exit that is not a certified KKT point with a shift still active reports the exact
    // data and exact pins.
    if (seen.perturb.active > 0) {
        detail::perturb_restore(seen.perturb, ws, x);
        ++counters.perturb_resets;
        exit_pins_reseated = true;
    }
    // THE EXIT RE-PRICE (qp-degen D1, review fix): a kIterationLimit exit whose pins were re-seated
    // on the exact data above (a cycle stop's best iterate, or any exit with a shift in force)
    // moved x after its pass priced it, so z would describe the abandoned perturbed point. Every
    // pinned column's z is re-priced AT the exported x by the terminal certificate's step 0
    // (z_i = (Hx + g + Ae'lambda_e + Ai'lambda_i)_i), so stationarity holds there exactly. The row
    // prices are the best pass's own, as on every kIterationLimit exit (the multipliers the last
    // pass priced; re-solving them is a factorization): the re-seat changes rows' data by the
    // perturbation's eps, never the face.
    if (exit_pins_reseated && status == QpStatus::kIterationLimit) {
        Vec zr;
        (void)detail::terminal_certificate(qp, ws, x, lambda_e, lambda_i, z, eff_opts,
                                           std::numeric_limits<double>::infinity(), -1,
                                           /*inertia_trusted=*/false, &zr);
        z = std::move(zr);
    }
#ifdef HVEN_TESTING
    detail::testing::QpWalkObserver::end_solve(static_cast<int>(status));
#endif

    // Commit the hot-start reuse cache iff this solve reached a genuine KKT
    // point (INVALIDATION POLICY). kIterationLimit/kInfeasible/kNumericalError
    // all leave border_valid_ false: border_ may still hold a good K0
    // factorization, but the working set that produced it was never
    // certified. Reuses current_structural_hash/current_values_hash
    // computed above rather than re-hashing H/Ae/Ai.
    // A kInexact exit commits too (qp-cert-contract): the walk ended on its own face, priced on
    // the K0 it built for that face, so the factorization is that face's whatever the reading.
    if (opts_.working_set_algebra == QpWorkingSetAlgebra::kSchurBorder &&
        (status == QpStatus::kOptimal || status == QpStatus::kInexact) && !eliminated_only) {
        border_structural_hash_ = current_structural_hash;
        border_values_hash_ = current_values_hash;
        // Condition (d): commit the EFFECTIVE pair this solve resolved
        // to, not opts_'s own primal_delta/dual_mu -- see the header
        // contract's HOT-START REUSE note and this function's top.
        border_effective_delta_ = eff_opts.primal_regularization;
        border_effective_mu_ = eff_opts.dual_regularization;
        border_exit_bound_state_ = ws.bound_state();
        border_exit_active_ineq_ = ws.active_ineq();
        // Condition (e): commit `border_`'s factor's OWN live (session_id,
        // epoch) identity as of THIS solve's exit, whether unchanged
        // (reuse granted) or freshly advanced (a rebuild_k0 ran). The
        // NEXT solve's reuse gate compares this snapshot against a live
        // re-read, which is what notices another holder rebuilding the
        // object.
        border_kkt_session_id_ = border_->kkt.factor.session_id();
        border_kkt_epoch_ = border_->kkt.factor.epoch();
        border_valid_ = true;
    }

    // On the infeasible and runaway paths the multipliers are pure
    // regularization artifacts of size ~1/dual_mu (1e8 at the defaults)
    // that mean nothing. Report the final iterate -- the caller's evidence
    // of what could not be satisfied -- but do not let those numbers leak
    // out as if they were prices.
    if (status == QpStatus::kInfeasible || status == QpStatus::kNumericalError) {
        lambda_e.setZero();
        lambda_i.setZero();
        z.setZero();
    }

    // THE EXPORT INVARIANT: A FREE VARIABLE CARRIES NO BOUND PRICE.
    // `price()` is the sole producer of `z` and already imposes this rule,
    // but it runs at the TOP of a minor iteration while the working set
    // can still be mutated afterward (drop_worst, the zero-multiplier
    // probe, the ratio test). On a converging exit the last mutation is
    // always followed by another `price()`; on a `kIterationLimit` exit it is
    // not. Re-imposing the rule at the point of export rather than
    // re-labelling `bound_state` is the direction that ADDS no
    // information -- it cannot invent activity -- and `bound_state` is
    // read far more widely.
    //
    // UNCONDITIONAL rather than `if (status == kIterationLimit)`: the invariant
    // is a property of the EXPORT, not of a status. Runs BEFORE section
    // 6's TR exclusion, which only clears MORE of `z`.
    //
    // RULING 5 (stage B; terminal_certificate.h, step 0): on a CERTIFIED exit, z is the re-priced
    // z the certificate read, and a column the working set leaves free that sits exactly on a
    // bound carries a non-zero z only when its multiplier is not negligible and (by D) of the
    // admissible sign. Such a column is EXPORTED AT THAT BOUND with that multiplier, so the
    // invariant holds on the point certified. Only the caller-facing view changes: the hot-start
    // ledger below reads ws, the face K0 was built on.
    // A kInexact exit exports the same way (qp-cert-contract): its multipliers are kept, and are
    // the re-priced ones the reading was taken on.
    std::vector<BoundState> reported_bound_state = ws.bound_state();
    std::vector<Index> bound_exports;
    if (status == QpStatus::kOptimal || status == QpStatus::kInexact) {
        counters.terminal_cert_bound_exports +=
            detail::certified_bound_export(qp, x, z, reported_bound_state);
        for (Index i = 0; i < n; ++i) {
            const auto si = static_cast<std::size_t>(i);
            if (reported_bound_state[si] != ws.bound_state()[si]) {
                bound_exports.push_back(i);
            }
        }
    }
    for (Index i = 0; i < n; ++i) {
        if (reported_bound_state[static_cast<std::size_t>(i)] == BoundState::kFree) {
            z(i) = 0.0;
        }
    }

    // Section 6's reporting exclusions, against the FINAL working set only:
    // finalize tr_active for whichever side a bound ended up pinned at
    // (the zero-radius kFixed flip already set its own indices), then
    // report bound_state kFree and z == 0 for every TR-pinned index.
    // border_exit_bound_state_ above deliberately read ws.bound_state()
    // BEFORE this rewrite: the reuse ledger must see the real, internal
    // pin state, not this caller-facing view.
    if (tr_enabled) {
        for (Index i = 0; i < n; ++i) {
            const auto si = static_cast<std::size_t>(i);
            const BoundState st = reported_bound_state[si];
            if (st == BoundState::kAtLower) {
                tr_active[si] = tr_problem.lower(i) > qp_in.lower(i);
            } else if (st == BoundState::kAtUpper) {
                tr_active[si] = tr_problem.upper(i) < qp_in.upper(i);
            }
            if (tr_active[si]) {
                reported_bound_state[si] = BoundState::kFree;
                z(si) = 0.0;
            }
        }
    }

    QpSolution out;
    out.status = status;
    out.x = std::move(x);
    out.lambda_e = std::move(lambda_e);
    out.lambda_i = std::move(lambda_i);
    out.z = std::move(z);
    out.bound_state = std::move(reported_bound_state);
    out.tr_active = std::move(tr_active);
    out.ineq_active.assign(static_cast<std::size_t>(mi), false);
    for (Index row : ws.active_ineq()) {
        out.ineq_active[static_cast<std::size_t>(row)] = true;
    }
    out.counters = counters;
    out.certificate = terminal_cert;
    out.bound_exports = std::move(bound_exports);
    // A kInexact exit carries it as a refusal did (qp-cert-contract): a caller that refuses the
    // answer reads what it read before.
    if (farkas.present && (status == QpStatus::kInfeasible || status == QpStatus::kNumericalError ||
                           status == QpStatus::kInexact)) {
        out.farkas = std::move(farkas);
    }

    // Emit a record to the ledger if attached.
    if (ledger_ != nullptr) {
        SolveRecord rec;
        rec.label = label_prefix_ + "_" + std::to_string(solve_counter_);
        rec.warm = warm;
        rec.status = status;
        rec.counters = counters;
        ledger_->record(rec);
        ++solve_counter_;
    }

    if (qp_dump_wanted(dump_, status)) [[unlikely]] {
        QpDumpSolve ds;
        ds.qp = &qp_in;
        ds.opts = &opts_;
        ds.threads = threads_;
        ds.overrides = &overrides;
        ds.warm = warm;
        ds.seed = seed;
        ds.hot = hot != nullptr;
        ds.status = status;
        ds.counters = &out.counters;
        ds.max_iter = eff_max_iter;
        ds.x_final = &out.x;
        ds.certificate = &out.certificate;
        write_qp_dump(dump_, dump_tag_, ds);
    }
    if (dump_.enabled()) [[unlikely]] {
        dump_tag_.site = QpDumpTag{}.site;
    }

    return out;
}

Vec QpEngine::start_center(const QpProblem &qp, const QpSolution *seed, WorkingSet &ws) {
    const Index n = qp.n();
    const bool seed_x = seed != nullptr && seed->x.size() == n;

    Vec x(n);
    for (Index i = 0; i < n; ++i) {
        const double lo = qp.lower(i);
        const double up = qp.upper(i);
        x(i) = std::min(std::max(seed_x ? seed->x(i) : 0.0, lo), up);
        if (lo == up) {
            ws.bound_state()[static_cast<std::size_t>(i)] = BoundState::kFixed;
            x(i) = lo;
        }
    }
    return x;
}

void QpEngine::ingest_seed_working_set(const QpProblem &qp_real, const QpProblem &qp_eff,
                                       const QpSolution *seed, WorkingSet &ws, Vec &x) {
    const Index n = qp_real.n();
    const Index mi = qp_real.mi();
    const bool seed_bounds = seed != nullptr && static_cast<Index>(seed->bound_state.size()) == n;
    const bool seed_rows = seed != nullptr && static_cast<Index>(seed->ineq_active.size()) == mi;

    if (seed_bounds) {
        for (Index i = 0; i < n; ++i) {
            const auto si = static_cast<std::size_t>(i);
            // Already pinned by something this function may not override:
            // a genuinely fixed real bound, or section 6's zero-width
            // window flip.
            if (ws.bound_state()[si] == BoundState::kFixed) {
                continue;
            }
            const bool at_lower = seed->bound_state[si] == BoundState::kAtLower;
            const bool at_upper = seed->bound_state[si] == BoundState::kAtUpper;
            if (!at_lower && !at_upper) {
                continue;
            }
            const double bound = at_lower ? qp_real.lower(i) : qp_real.upper(i);
            if (at_lower ? !(bound > -qp_real.infinite_bound) : !(bound < qp_real.infinite_bound)) {
                continue; // no real bound on that side to pin at
            }
            if (bound < qp_eff.lower(i) || bound > qp_eff.upper(i)) {
                continue; // WINDOW-CONSISTENCY RULE: outside the window, dropped
            }
            ws.bound_state()[si] = at_lower ? BoundState::kAtLower : BoundState::kAtUpper;
            x(i) = bound;
        }
    }
    if (seed_rows) {
        for (Index r = 0; r < mi; ++r) {
            if (seed->ineq_active[static_cast<std::size_t>(r)]) {
                ws.add_ineq(r);
            }
        }
    }
}

void QpEngine::mark_ineq_seen(WalkSeen &seen, QpCounters &counters, Index j) {
    auto &flag = seen.ineq[static_cast<std::size_t>(j)];
    if (flag == 0) {
        flag = 1;
        ++counters.distinct_ineq_added;
    }
}

void QpEngine::mark_bound_seen(WalkSeen &seen, QpCounters &counters, Index i) {
    auto &flag = seen.bound[static_cast<std::size_t>(i)];
    if (flag == 0) {
        flag = 1;
        ++counters.distinct_bound_added;
    }
}

void QpEngine::refresh_shifts(const QpProblem &qp, const Vec &x, const Vec &ai_row_norm1,
                              const Vec &lambda_i, WorkingSet &ws, Vec &Aix, Vec &shift,
                              QpCounters &counters, WalkSeen &seen, const QpOptions &opts) const {
    const Index mi = qp.mi();
    if (mi == 0) {
        return;
    }
    Aix = qp.Ai * x;
    const double xmag = x.lpNorm<Eigen::Infinity>();
    for (Index j = 0; j < mi; ++j) {
        const double row_scale = std::max({1.0, std::abs(qp.bi(j)), ai_row_norm1(j) * xmag});
        const double s = Aix(j) - qp.bi(j);
        shift(j) = (s > row_tolerance(row_scale, lambda_i(j), opts)) ? s : 0.0;
        if (shift(j) > 0.0 && !in_working(ws, j)) {
            if (!seen.shift_refused.empty() &&
                seen.shift_refused[static_cast<std::size_t>(j)] != 0) {
                continue;
            }
#ifdef HVEN_TESTING
            // ARM B1 AT THE SHIFT ADD SITE (amendment A3, site 4 of six).
            //
            // The homotopy puts every row carrying a positive shift into the
            // working set, and it does so with no ratio test and no
            // independence question asked -- which is one of the ways a
            // dependent row enters in the first place. Under the arm a
            // dependent shift row is NOT added. Nothing else changes: the
            // shift stays positive, so the row is offered again on the next
            // refresh, and `counters.shift_adds` counts additions MADE, so a
            // refusal leaves it where it was rather than counting an add that
            // did not happen.
            if (detail::testing::QpDegeneracyArmState::independent_add_on()) {
                const detail::testing::QpB1Admission adm = detail::testing::admit_if_independent(
                    qp, ws, detail::testing::b1_site_rank(), /*is_ineq=*/true, j,
                    detail::testing::QpB1Site::kShiftAdd);
                if (!adm.admit && adm.rank_ok) {
                    ++detail::testing::QpDegeneracyArmState::indep_shift_refusals;
                    continue;
                }
            }
#endif
            ws.add_ineq(j);
            ++counters.shift_adds; // observation only -- see QpCounters
            mark_ineq_seen(seen, counters, j);
            if (!seen.pt_ineq.empty()) {
                (void)pt_admit(seen, counters, /*is_ineq=*/true, j);
            }
        }
    }
}

bool QpEngine::iterate_meets_working_face(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                          const Vec &Aix, const Vec &ai_row_norm1,
                                          const Vec &lambda_i, const Vec &ae_row_norm1,
                                          const Vec &lambda_e, const QpOptions &opts) const {
    const double xmag = x.lpNorm<Eigen::Infinity>();
    for (Index j = 0; j < qp.me(); ++j) {
        const double r = std::abs(qp.Ae.row(j).dot(x) - qp.be(j));
        const double row_scale = std::max({1.0, std::abs(qp.be(j)), ae_row_norm1(j) * xmag});
        if (r > row_tolerance(row_scale, lambda_e(j), opts)) {
            return false;
        }
    }
    for (const Index j : ws.active_ineq()) {
        const double r = std::abs(Aix(j) - qp.bi(j));
        const double row_scale = std::max({1.0, std::abs(qp.bi(j)), ai_row_norm1(j) * xmag});
        if (r > row_tolerance(row_scale, lambda_i(j), opts)) {
            return false;
        }
    }
    return true; // pinned columns sit on their bounds exactly
}

QpEngine::WorkingRowResidual QpEngine::working_row_residual(const QpProblem &qp,
                                                            const WorkingSet &ws, const Vec &x,
                                                            const Vec &Aix, const Vec &ai_row_norm1,
                                                            const Vec &ae_row_norm1,
                                                            const QpOptions &opts) const {
    // The floor is row_tolerance(row_scale, 0) = feas_tol * row_scale (row_scale as
    // worst_structural_violation's); a zero floor reads as the smallest normal double, so the
    // measure stays finite.
    const double xmag = x.lpNorm<Eigen::Infinity>();
    WorkingRowResidual r;
    const auto read = [&](double resid, double b, double norm1) {
        const double row_scale = std::max({1.0, std::abs(b), norm1 * xmag});
        r.largest = std::max(r.largest, std::abs(resid));
        r.in_floor_units = std::max(r.in_floor_units,
                                    std::abs(resid) / std::max(row_tolerance(row_scale, 0.0, opts),
                                                               std::numeric_limits<double>::min()));
    };
    for (Index j = 0; j < qp.me(); ++j) {
        read(qp.Ae.row(j).dot(x) - qp.be(j), qp.be(j), ae_row_norm1(j));
    }
    for (const Index j : ws.active_ineq()) {
        read(Aix(j) - qp.bi(j), qp.bi(j), ai_row_norm1(j));
    }
    return r;
}

double QpEngine::row_tolerance(double row_scale, double lambda, const QpOptions &opts) const {
    return std::max(opts.feasibility_tol * row_scale,
                    std::min(opts.dual_regularization * std::abs(lambda),
                             detail::kInfeasibilityAbsorbTol * row_scale));
}

bool QpEngine::violation_is_structural(double v, double row_scale, double lambda,
                                       const QpOptions &opts) const {
    // The margin is the whole test: see the declaration for why the footprint
    // ratio this once also required is subsumed by it once capped.
    return v > detail::kInfeasibilityMarginFactor * row_tolerance(row_scale, lambda, opts);
}

double QpEngine::worst_row_ratio(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                 const Vec &ai_row_norm1, const Vec &lambda_i,
                                 const Vec &ae_row_norm1, const Vec &lambda_e,
                                 const QpOptions &opts) const {
    const double xmag = x.lpNorm<Eigen::Infinity>();
    double worst = 0.0;
    // The strict reading's floor: optimality_tol times the KKT-point test's stationarity scale
    // (a multiplier term below it could be zeroed without failing that test). -1: one-sided.
    double priced_floor = -1.0;
    if (opts.strict_row_certificate && !ws.active_ineq().empty()) {
        double stat_scale = 1.0;
        (void)detail::free_block_stationarity(qp, x, ws, lambda_e, lambda_i, stat_scale);
        priced_floor = opts.optimality_tol * stat_scale;
    }
    const auto read = [&](double resid, double b, double norm1, double lambda) {
        const double row_scale = std::max({1.0, std::abs(b), norm1 * xmag});
        const double ratio = std::abs(resid) / std::max(row_tolerance(row_scale, lambda, opts),
                                                        std::numeric_limits<double>::min());
        // A NaN row is the worst row.
        worst = (std::isnan(ratio) || ratio > worst) ? ratio : worst;
    };
    for (Index j = 0; j < qp.me(); ++j) {
        read(qp.Ae.row(j).dot(x) - qp.be(j), qp.be(j), ae_row_norm1(j), lambda_e(j));
    }
    for (const Index j : ws.active_ineq()) {
        // An inequality row is read one-sided, as worst_structural_violation and terminal_kkt read
        // it: slack is primal feasible (a zero-multiplier working member sitting well inside its
        // row is no gray-zone row). A NaN stays the worst row.
        const double r = qp.Ai.row(j).dot(x) - qp.bi(j);
        // THE STRICT ROW CERTIFICATE (QpOptions::strict_row_certificate; walk_engine.h,
        // Degeneracy): a row whose multiplier carries stationarity is read on both sides -- the
        // point must be ON a row it prices (complementarity).
        if (priced_floor >= 0.0 && lambda_i(j) > 0.0) {
            double amax = 0.0;
            for (Eigen::SparseMatrix<double, Eigen::RowMajor>::InnerIterator it(qp.Ai, j); it;
                 ++it) {
                amax = std::max(amax, std::abs(it.value()));
            }
            if (lambda_i(j) * amax > priced_floor) {
                read(r, qp.bi(j), ai_row_norm1(j), lambda_i(j));
                continue;
            }
        }
        read(std::isnan(r) ? r : std::max(0.0, r), qp.bi(j), ai_row_norm1(j), lambda_i(j));
    }
    return worst;
}

detail::TerminalGateVerdict
QpEngine::terminal_certificate_gate(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                    const Vec &lambda_e, const Vec &lambda_i, const Vec &z,
                                    const Vec &ai_row_norm1, const Vec &ae_row_norm1,
                                    bool defer_on_row_gray, const QpOptions &opts) const {
    detail::TerminalGateVerdict out;
    // THE BOUND HALF. worst_structural_violation reads the rows only, and nothing above reads
    // x against its own box -- the walk keeps it there, the certificate must not assume so. Each
    // bound is read as the row e_i (norm1 = 1, multiplier z(i)) under the rows' own test,
    // against `qp`'s box, so the TR window is included. A structural violation is
    // kNumericalError, NEVER kInfeasible (SDL-4): the point is a KKT point of the working set,
    // not of the QP, and x off its box is the walk's own invariant broken (a pass-over leak),
    // not evidence -- the box alone is feasible (crossed bounds exit at entry) and an
    // infeasible QP is the verified Farkas route's to prove (certificate_bound_refusals).
    const Index n = qp.n();
    const double xmag = x.lpNorm<Eigen::Infinity>();
    double bound_worst = 0.0;
    for (Index i = 0; i < n; ++i) {
        const double below = qp.lower(i) - x(i);
        const double above = x(i) - qp.upper(i);
        const double v = std::max(below, above);
        const double bound = below >= above ? qp.lower(i) : qp.upper(i);
        const double row_scale = std::max({1.0, std::abs(bound), xmag});
        if (v > 0.0 && violation_is_structural(v, row_scale, z(i), opts)) {
            bound_worst = std::max(bound_worst, v);
        }
    }
    // THE SIGN HALF (RDV-5). The drop rule reads the signs before the polish and exempts
    // re-entered members, so the exported multipliers are read again here: a wrong-signed one
    // past the KKT-point test's own relative tolerance is no certificate. Every working row is
    // read.
    double sign_scale = 1.0;
    (void)detail::free_block_stationarity(qp, x, ws, lambda_e, lambda_i, sign_scale);
    const bool signs_hold = detail::dual_signs_hold(
        detail::worst_wrong_sign(qp, ws, lambda_i, z, nullptr), sign_scale, opts);
    out.bound_worst = bound_worst;
    out.signs_hold = signs_hold;
    if (bound_worst > 0.0) {
        out.kind = detail::CertificateRefusal::kBound;
        return out;
    }
    if (!signs_hold) {
        out.kind = detail::CertificateRefusal::kSign;
        return out;
    }
    // KOPT-1X R2: the row contract is read with the multipliers it is handed.
    if (!(worst_row_ratio(qp, ws, x, ai_row_norm1, lambda_i, ae_row_norm1, lambda_e, opts) <=
          1.0)) {
        if (defer_on_row_gray) {
            out.kind = detail::CertificateRefusal::kRowGrayDefer;
            return out;
        }
        out.row_gray = true;
    }
    // No data half is read: QPC shipped C1 alone (191b6d310), so a point that passes the three
    // halves above is certified.
    out.holds = true;
    out.kind = detail::CertificateRefusal::kNone;
    return out;
}

bool QpEngine::certificate_face_resolve(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                        EqpResult &out, QpCounters &counters,
                                        const QpOptions &opts) const {
    // The terminal polish's stage-2 system (polish_terminal_point), on its own budget: dual_mu out
    // of the SYSTEM, the primal delta kept in the factor and backed out by up to
    // kTerminalPolishSteps refinement steps against the unregularized face system (strict
    // decrease). A variant that keeps the pass's dual_mu in the factor and refines for ten steps
    // (OSQP's polish, ProxQP's refinement) was measured on the stage-A refusals and recovers a
    // different, not a larger, set (docs/notes/2026-12-qp-terminal-certificate.md section 9).
    // Charged to terminal_cert_resolves, not `factorizations` (the polish's argument: it
    // searches nothing and reuses nothing); the EQP-level fields the local solve moves are
    // folded back, as the polish folds them.
    ++counters.terminal_cert_resolves;
    QpOptions o = opts;
    o.dual_regularization = 0.0;
    detail::KktFactor local(threads_, dense_policy_);
    EliminatedFace local_face;
    detail::InertiaVerdict v = detail::InertiaVerdict::kWrong;
    QpCounters lc;
    bool ok = true;
    try {
        out = eliminated_candidate(qp, ws, x, local, local_face, lc, v, o);
        if (local_face.factorized) {
            (void)polish_eqp_unregularized(qp, ws, local, o, detail::kTerminalPolishSteps, out);
        }
    } catch (const std::runtime_error &) {
        ok = false;
    }
    counters.eqp_refine_iters += lc.eqp_refine_iters;
    counters.eqp_residual_refusals += lc.eqp_residual_refusals;
    counters.eqp_polish_steps += lc.eqp_polish_steps;
    counters.dense_platform_retakes += lc.dense_platform_retakes;
    counters.dense_flagged_factorizations += lc.dense_flagged_factorizations;
    counters.dense_factorizations += lc.dense_factorizations;
    counters.dense_singular_refactors += lc.dense_singular_refactors;
    counters.sparse_scaled_retakes += lc.sparse_scaled_retakes;
    counters.sparse_matched_retakes += lc.sparse_matched_retakes;
    counters.sparse_retake_refusals += lc.sparse_retake_refusals;
    counters.dense_shifted_solve_refusals += lc.dense_shifted_solve_refusals;
    return ok && out.x.size() == qp.n() && out.x.allFinite() && out.lambda_e.size() == qp.me() &&
           out.lambda_e.allFinite() &&
           out.lambda_w.size() == static_cast<Index>(ws.active_ineq().size()) &&
           out.lambda_w.allFinite() && !(local.dense_shifted && out.residual_refused);
}

detail::InertiaVerdict QpEngine::certificate_inertia_reread(const QpProblem &qp,
                                                            const WorkingSet &ws, const Vec &x,
                                                            QpCounters &counters,
                                                            const QpOptions &opts) const {
    ++counters.terminal_cert_inertia_rereads;
    detail::KktFactor local(threads_, dense_policy_);
    EliminatedFace local_face;
    detail::InertiaVerdict v = detail::InertiaVerdict::kSuspect;
    QpCounters lc;
    try {
        (void)eliminated_candidate(qp, ws, x, local, local_face, lc, v, opts);
    } catch (const std::runtime_error &) {
        v = detail::InertiaVerdict::kSuspect; // no read: nothing is verified
    }
    counters.dense_factorizations += lc.dense_factorizations;
    counters.dense_flagged_factorizations += lc.dense_flagged_factorizations;
    counters.dense_singular_refactors += lc.dense_singular_refactors;
    counters.sparse_scaled_retakes += lc.sparse_scaled_retakes;
    counters.sparse_matched_retakes += lc.sparse_matched_retakes;
    if (v == detail::InertiaVerdict::kOk) {
        ++counters.terminal_cert_inertia_reread_flips;
    }
    return v;
}

detail::TerminalCertOutcome QpEngine::enforce_terminal_certificate(
    const QpProblem &qp, const WorkingSet &ws, Vec &x, Vec &lambda_e, Vec &lambda_i, Vec &z,
    const QpOptions &opts, double cap, Index cap_eq_rows, bool trusted, bool gray_return_allowed,
    bool release_allowed, detail::TerminalCertBudget &budget, QpCounters &counters) const {
    using R = detail::QpCertificateRefusal;
    using A = detail::TerminalCertAction;
    detail::TerminalCertOutcome out;
    Vec zr;
    const auto read = [&](const Vec &xx, const Vec &le, const Vec &li, const Vec &zz, bool tr,
                          Vec &zrep) {
        return detail::terminal_certificate(qp, ws, xx, le, li, zz, opts, cap, cap_eq_rows, tr,
                                            &zrep);
    };
    const auto first_order_holds = [](const detail::TerminalCertificate &c) {
        return c.reason == R::kNone || c.reason == R::kSecondOrderUnverified;
    };
    detail::TerminalCertificate cert = read(x, lambda_e, lambda_i, z, trusted, zr);

    // (1) THE UNREGULARIZED FACE RE-SOLVE, for a first-order failure: adopted iff the
    // certificate's first-order conditions hold on the candidate (the certificate is its only
    // acceptance test; the incumbent stands otherwise).
    bool resolve_tried = false;
    bool resolve_solved = false;
    detail::TerminalCertificate resolve_cert;
    if (!first_order_holds(cert) && budget.resolves_left > 0) {
        --budget.resolves_left;
        resolve_tried = true;
        EqpResult r;
        if (certificate_face_resolve(qp, ws, x, r, counters, opts)) {
            resolve_solved = true;
            Vec le = Vec::Zero(qp.me());
            Vec li = Vec::Zero(qp.mi());
            Vec zz = Vec::Zero(qp.n());
            price(qp, ws, r, le, li, zz);
            Vec zr_c;
            const detail::TerminalCertificate cc = read(r.x, le, li, zz, trusted, zr_c);
            resolve_cert = cc;
            if (first_order_holds(cc)) {
                ++counters.terminal_cert_resolve_adoptions;
                x = r.x;
                lambda_e = std::move(le);
                lambda_i = std::move(li);
                z = std::move(zz);
                zr = std::move(zr_c);
                cert = cc;
            }
        }
    }
    // (2) SECOND ORDER: one fresh inertia read of the terminal face per solve, and nothing else.
    if (cert.reason == R::kSecondOrderUnverified && !budget.reread_spent) {
        budget.reread_spent = true;
        if (certificate_inertia_reread(qp, ws, x, counters, opts) == detail::InertiaVerdict::kOk) {
            cert = read(x, lambda_e, lambda_i, z, true, zr);
        }
    }
    out.cert = cert;
    out.cert.resolve_tried = resolve_tried;
    out.cert.resolve_solved = resolve_solved;
    if (resolve_solved) {
        out.cert.resolve_reason = resolve_cert.reason;
        out.cert.resolve_row = resolve_cert.row;
        out.cert.resolve_bound = resolve_cert.bound;
        out.cert.resolve_stationarity = resolve_cert.stationarity;
        out.cert.resolve_sign = resolve_cert.sign;
        out.cert.resolve_complementarity = resolve_cert.complementarity;
    }
    if (cert.holds) {
        z = std::move(zr); // ruling 4: the multipliers the certificate was read on
        out.action = A::kCertified;
        return out;
    }
    // (3) THE RETURNS TO THE WALK.
    if (cert.reason == R::kRowGray && gray_return_allowed) {
        out.action = A::kReturnGray;
        return out;
    }
    if ((cert.reason == R::kSign || cert.reason == R::kComplementarity) && release_allowed &&
        budget.releases_left > 0) {
        // The member the failing condition names: the worst wrong-signed working member past the
        // sign tolerance (D), or the member hiding the largest share of the complementarity gap
        // (C). A failure that names no member (a free column on its bound) takes no return.
        const auto &bs = ws.bound_state();
        double best = 0.0;
        if (cert.reason == R::kSign) {
            best = detail::kCertificateStationarityFactor * opts.optimality_tol * cert.data_scale;
            for (const Index j : ws.active_ineq()) {
                if (-lambda_i(j) > best) {
                    best = -lambda_i(j);
                    out.release_is_ineq = true;
                    out.release_idx = j;
                }
            }
            for (Index i = 0; i < qp.n(); ++i) {
                const BoundState st = bs[static_cast<std::size_t>(i)];
                const double v = st == BoundState::kAtLower   ? -zr(i)
                                 : st == BoundState::kAtUpper ? zr(i)
                                                              : 0.0;
                if (v > best) {
                    best = v;
                    out.release_is_ineq = false;
                    out.release_idx = i;
                }
            }
            out.release_violation = best;
        } else {
            const double ib = qp.infinite_bound;
            for (const Index j : ws.active_ineq()) {
                const double v =
                    std::max(lambda_i(j), 0.0) * std::max(qp.bi(j) - qp.Ai.row(j).dot(x), 0.0);
                if (v > best) {
                    best = v;
                    out.release_is_ineq = true;
                    out.release_idx = j;
                }
            }
            for (Index i = 0; i < qp.n(); ++i) {
                const BoundState st = bs[static_cast<std::size_t>(i)];
                double dist = 0.0;
                if (st == BoundState::kAtLower) {
                    dist = x(i) - detail::normalize_bound(qp.lower(i), ib);
                } else if (st == BoundState::kAtUpper) {
                    dist = detail::normalize_bound(qp.upper(i), ib) - x(i);
                } else {
                    continue;
                }
                const double v = std::isfinite(dist) ? std::abs(zr(i)) * std::max(dist, 0.0) : 0.0;
                if (v > best) {
                    best = v;
                    out.release_is_ineq = false;
                    out.release_idx = i;
                }
            }
        }
        if (out.release_idx >= 0) {
            --budget.releases_left;
            out.action = A::kRelease;
            return out;
        }
    }
    // (4) THE OUTCOME (qp-cert-contract). The walk stopped at its OWN answer -- a point of its
    // final face, priced on that face -- and the repairs are spent. On a reason that leaves a
    // usable answer of the subproblem (a gray row, a sign, stationarity, complementarity, an
    // unverified second order) the answer is exported kInexact with the multipliers the reading
    // was taken on; whether it is good enough is the caller's decision, never this function's.
    // A structural row, a bound and the row-accuracy cap remain refusals (kNumericalError).
    if (detail::certificate_reason_is_inexact(cert.reason) && x.allFinite()) {
        z = std::move(zr);
        out.action = A::kInexact;
        return out;
    }
    out.action = A::kRefuse;
    return out;
}

double QpEngine::worst_structural_violation(const QpProblem &qp, const Vec &x, const Vec &Aix,
                                            const Vec &ai_row_norm1, const Vec &lambda_i,
                                            const Vec &ae_row_norm1, const Vec &lambda_e,
                                            const QpOptions &opts) const {
    const double xmag = x.lpNorm<Eigen::Infinity>();
    double worst = 0.0;
    for (Index j = 0; j < qp.mi(); ++j) {
        const double v = Aix(j) - qp.bi(j);
        const double row_scale = std::max({1.0, std::abs(qp.bi(j)), ai_row_norm1(j) * xmag});
        if (v > 0.0 && violation_is_structural(v, row_scale, lambda_i(j), opts)) {
            worst = std::max(worst, v);
        }
    }
    if (qp.me() > 0) {
        const Vec resid = qp.Ae * x - qp.be;
        for (Index j = 0; j < qp.me(); ++j) {
            const double v = std::abs(resid(j));
            const double row_scale = std::max({1.0, std::abs(qp.be(j)), ae_row_norm1(j) * xmag});
            if (violation_is_structural(v, row_scale, lambda_e(j), opts)) {
                worst = std::max(worst, v);
            }
        }
    }
    return worst;
}

// See the declaration for what this is for and why it is silent on a
// restoration pass. The lambdas priced here are the CANDIDATE's own
// (eqp.lambda_e / eqp.lambda_w), because the drift being measured is the one
// THOSE multipliers produce.
bool QpEngine::eqp_answer_drifts_off_met_rows(const QpProblem &qp, const WorkingSet &ws,
                                              const Vec &x, const EqpResult &eqp, const Vec &Aix,
                                              const Vec &ai_row_norm1, const Vec &ae_row_norm1,
                                              const QpOptions &opts) const {
    const double xmag = std::max(x.lpNorm<Eigen::Infinity>(), eqp.x.lpNorm<Eigen::Infinity>());
    const auto &aw = ws.active_ineq();
    const Vec r_in_e = qp.me() > 0 ? Vec(qp.Ae * x - qp.be) : Vec();
    const Vec r_out_e = qp.me() > 0 ? Vec(qp.Ae * eqp.x - qp.be) : Vec();
    // THE CLOSED-FACE QUALIFIER, and it is what keeps the check off an
    // INCONSISTENT row set. The invariant being defended is "a step keeps the
    // rows the iterate already met"; it is only defensible when a point meeting
    // ALL of them exists, and the walk's own evidence for that is that the
    // incoming iterate meets all of them. On the canonical inconsistent pair
    // (e_0 = 0 beside e_0 = 1) the incoming iterate meets one row and cannot
    // meet the other, the step MUST leave the one it is on, and the walk's job
    // there is to reach its verdict rather than to hold a row closed. MEASURED:
    // without this qualifier the pre-E2 arm of
    // T7Fix2AFailedStartRepairDoesNotRefineThroughTheProbedFactorization exits
    // the ladder at x0 = 0 instead of walking to the least-squares x0 = 0.5, and
    // ObjectiveInflatedMultiplier's option-off arm loses its point too. Both
    // rows still read kInfeasible, so nothing was wrong -- but a check that
    // speaks where it has nothing to defend is a check that costs answers.
    bool face_closed = true;
    for (Index j = 0; j < qp.me() && face_closed; ++j) {
        const double row_scale = std::max({1.0, std::abs(qp.be(j)), ae_row_norm1(j) * xmag});
        face_closed = std::abs(r_in_e(j)) <= face_row_target(row_scale, eqp.lambda_e(j), opts);
    }
    for (std::size_t k = 0; k < aw.size() && face_closed; ++k) {
        const Index j = aw[k];
        const double row_scale = std::max({1.0, std::abs(qp.bi(j)), ai_row_norm1(j) * xmag});
        face_closed = std::abs(Aix(j) - qp.bi(j)) <=
                      face_row_target(row_scale, eqp.lambda_w(static_cast<Index>(k)), opts);
    }
    if (!face_closed) {
        return false;
    }
    // THE TRIGGER IS A GROSS ONE, and deliberately: `face_row_target` is the
    // classifier's threshold (~1e-05 of a row's scale) and a drift that merely
    // clears it is the ordinary accuracy of a regularized solve, not the pathology
    // this check exists for. What it exists for is a drift of ORDER ONE relative to
    // the row's scale -- dual_mu * |lambda| with |lambda| ~ 1/primal_delta -- and
    // firing on anything less buys nothing and costs the whole rest of the solve a
    // raised primal_delta, because the ladder it routes into is global by design.
    // kEqpRowDriftFloor is that floor, MEASURED: see its own note.
    const double gross = detail::kEqpRowDriftFloor;
    for (Index j = 0; j < qp.me(); ++j) {
        const double row_scale = std::max({1.0, std::abs(qp.be(j)), ae_row_norm1(j) * xmag});
        if (std::abs(r_out_e(j)) >
            std::max(face_row_target(row_scale, eqp.lambda_e(j), opts), gross * row_scale)) {
            return true;
        }
    }
    for (std::size_t k = 0; k < aw.size(); ++k) {
        const Index j = aw[k];
        const double row_scale = std::max({1.0, std::abs(qp.bi(j)), ai_row_norm1(j) * xmag});
        if (std::abs(qp.Ai.row(j).dot(eqp.x) - qp.bi(j)) >
            std::max(face_row_target(row_scale, eqp.lambda_w(static_cast<Index>(k)), opts),
                     gross * row_scale)) {
            return true;
        }
    }
    return false;
}

double QpEngine::face_row_target(double row_scale, double lambda, const QpOptions &opts) const {
    return std::max(detail::kInfeasibilityMarginFactor * row_tolerance(row_scale, lambda, opts),
                    detail::kVerdictRefineRelFloor * row_scale);
}

double QpEngine::working_face_measure(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                      const Vec &Aix, const Vec &ai_row_norm1, const Vec &lambda_i,
                                      const Vec &ae_row_norm1, const Vec &lambda_e,
                                      const QpOptions &opts) const {
    const double xmag = x.lpNorm<Eigen::Infinity>();
    double worst = 0.0;
    if (qp.me() > 0) {
        const Vec resid = qp.Ae * x - qp.be;
        for (Index j = 0; j < qp.me(); ++j) {
            const double row_scale = std::max({1.0, std::abs(qp.be(j)), ae_row_norm1(j) * xmag});
            worst = detail::nan_sticky_max(
                worst, std::abs(resid(j)) / face_row_target(row_scale, lambda_e(j), opts));
        }
    }
    for (const Index j : ws.active_ineq()) {
        const double row_scale = std::max({1.0, std::abs(qp.bi(j)), ai_row_norm1(j) * xmag});
        worst = detail::nan_sticky_max(worst, std::abs(Aix(j) - qp.bi(j)) /
                                                  face_row_target(row_scale, lambda_i(j), opts));
    }
    return worst;
}

// Only x is refined: the multipliers stay the incumbent's by design, so the
// per-row target is built from the same lambda the classifier prices with and
// the target IS the classifier's own threshold. See the declaration.
bool QpEngine::refine_face_for_verdict(const QpProblem &qp, const WorkingSet &ws, Vec &x,
                                       const Vec &Aix, const Vec &ai_row_norm1, const Vec &lambda_i,
                                       const Vec &ae_row_norm1, const Vec &lambda_e,
                                       BorderState &border, QpCounters &counters,
                                       const QpOptions &opts) const {
    if (!border.schur.has_value() || border.schur->needs_refactorization()) {
        return false; // nothing trustworthy to re-form -- see the declaration
    }
    const Index n = qp.n();
    // THE PROXIMAL CENTRE at the verdict site is the point the walk is standing
    // on RIGHT NOW (the terminal branch has already snapped `x` onto the EQP
    // answer), because what this refinement is asked for is the nearest point of
    // the same face that closes its rows -- and because the declaration's rule is
    // that this site re-forms THE SAME system the pass's own solve posed, which is
    // a system centred at the iterate.
    const BorderedSystem sys =
        build_bordered_system(qp, border.k0, border.k0_rows, border.ledger, ws, x, opts);

    // solve_bordered_eqp's own scatter, and where the residue enters: the
    // exact bound is written over a pin the solve satisfies only to
    // O(dual_mu*|y|) -- see bordered_eqp.h's note on pinned variables.
    const auto point_of = [&](const Vec &sol) {
        Vec xc = sol.head(n);
        for (Index i = 0; i < n; ++i) {
            const BoundState st = ws.bound_state()[static_cast<std::size_t>(i)];
            if (st != BoundState::kFree) {
                xc(i) = pinned_value(qp, st, i);
            }
        }
        return xc;
    };
    const auto measure_of = [&](const Vec &xc) {
        const Vec Ai_xc = qp.mi() > 0 ? Vec(qp.Ai * xc) : Vec(Aix);
        return working_face_measure(qp, ws, xc, Ai_xc, ai_row_norm1, lambda_i, ae_row_norm1,
                                    lambda_e, opts);
    };

    Vec best;
    Vec best_x;
    double best_measure = 0.0;
    Index steps = 0;
    try {
        // Replay the incumbent: schur.solve plus the loop solve_bordered_eqp
        // itself ran, so this starts exactly where the walk is and every step
        // below is one the shipped stopping rule declined to take.
        best = border.schur->solve(sys.rhs);
        // solve_bordered_eqp's shifted-K0 gate, at its own point: on the first
        // Schur solve, before any refinement. A refused answer refines nothing
        // (the eliminated twin's rule).
        if (border.kkt.dense_shifted &&
            !(bordered_shifted_backward_error(border.k0.K, sys.border_v, sys.border_d, sys.rhs,
                                              best, border.kkt.dense_scale) <=
              detail::kDenseShiftedBackwardErrorTol)) {
            return false;
        }
        best = refine_bordered_solve_iterated(border.k0.K, n, sys.border_v, sys.border_d,
                                              *border.schur, sys.rhs, best, opts, nullptr, nullptr,
                                              nullptr, border.kkt.dense_shifted, eqp_refinement_);
        best_x = point_of(best);
        best_measure = measure_of(best_x);
        for (Index step = 0; step < detail::kMaxVerdictRefineSteps && best_measure > 1.0; ++step) {
            const Vec r =
                bordered_residual(border.k0.K, n, sys.border_v, sys.border_d, sys.rhs, best, opts);
            const Vec candidate = best + border.schur->solve(r);
            Vec candidate_x = point_of(candidate);
            const double candidate_measure = measure_of(candidate_x);
            if (!(candidate_measure < best_measure)) {
                break; // stagnated, diverging, or NaN -- keep the better point
            }
            best = candidate;
            best_x = std::move(candidate_x);
            best_measure = candidate_measure;
            ++steps;
        }
    } catch (const std::runtime_error &) {
        // A singular Schur complement is a degradation this branch answers by
        // declining to refine; anything else is a genuine backend fault the
        // engine must not hide -- border_solve_or_fall_back's discriminator.
        if (!border.schur->needs_refactorization()) {
            throw;
        }
        return false;
    }
    if (steps == 0) {
        return false; // the face was already inside its target, or would not move
    }
    // CLOSED, OR NOTHING: a refinement that ran out of budget with the face
    // still open has shown the face is not closable, which is evidence FOR the
    // classifier -- see refine_face_for_verdict's declaration for the cost.
    if (!(best_measure <= 1.0)) {
        return false;
    }
    const double before =
        working_face_measure(qp, ws, x, Aix, ai_row_norm1, lambda_i, ae_row_norm1, lambda_e, opts);
    if (!(best_measure < before)) {
        return false; // strict decrease against the WALK's own point, or nothing
    }
    x = std::move(best_x);
    counters.verdict_refine_steps += steps;
    return true;
}

bool QpEngine::refine_eliminated_face_for_verdict(const QpProblem &qp, const WorkingSet &ws, Vec &x,
                                                  const Vec &Aix, const Vec &ai_row_norm1,
                                                  const Vec &lambda_i, const Vec &ae_row_norm1,
                                                  const Vec &lambda_e, const detail::KktFactor &kkt,
                                                  const EliminatedFace &face, QpCounters &counters,
                                                  const QpOptions &opts) const {
    const Index n = qp.n();
    const Index me = qp.me();
    const std::vector<Index> &aw = ws.active_ineq();
    const Index n_working = static_cast<Index>(aw.size());
    if (!face.factorized) {
        // Nothing this iteration solved through `kkt`: only the empty-system
        // short-circuit reaches here, a bordered candidate being the border
        // twin's by the caller's provenance test. See the declaration.
        return false;
    }
    if (ws.num_free() == 0 && me == 0 && aw.empty()) {
        return false; // the empty system eliminated_candidate short-circuits
    }

    // THE SYSTEM solve_eqp SOLVES, re-derived for the CURRENT working set. The rhs below is
    // eqp_solve.h's, and the two must stay in step: a divergence would refine a system the walk
    // never solved, which the strict-decrease rule would then reject rather than adopt.
    const KktAssembly assembly = assemble_kkt(qp, ws, opts);
    const Index n_free = static_cast<Index>(assembly.free_of_full.size());
    const Index dim = n_free + me + n_working;

    Vec x_fixed = Vec::Zero(n);
    for (Index i = 0; i < n; ++i) {
        const BoundState st = ws.bound_state()[static_cast<std::size_t>(i)];
        if (st != BoundState::kFree) {
            x_fixed(i) = pinned_value(qp, st, i);
        }
    }
    // THE SAME rhs solve_eqp SOLVED, proximal term included -- this site's own
    // declaration says the two must stay in step, and the centre is the iterate
    // the walk stands on (the border twin's note above states why).
    Vec rhs(dim);
    for (Index k = 0; k < n_free; ++k) {
        const Index i = assembly.free_of_full[static_cast<std::size_t>(k)];
        rhs(k) = -qp.g(i) - assembly.rhs_shift(k) + opts.primal_regularization * x(i);
    }
    for (Index r = 0; r < me; ++r) {
        rhs(n_free + r) = qp.be(r) - assembly.rhs_shift(n_free + r);
    }
    for (Index k = 0; k < n_working; ++k) {
        rhs(n_free + me + k) =
            qp.bi(aw[static_cast<std::size_t>(k)]) - assembly.rhs_shift(n_free + me + k);
    }

    // The DUAL regularization only: the primal delta is the proximal term of the
    // model on this path too (eqp_solve.h's Iterative refinement section).
    Vec reg = Vec::Zero(dim);
    reg.segment(n_free, me + n_working).setConstant(-opts.dual_regularization);
    const auto residual_of = [&](const Vec &yy) {
        const Vec Kyy = assembly.K.template selfadjointView<Eigen::Upper>() * yy;
        return Vec((rhs - Kyy) + reg.cwiseProduct(yy));
    };
    const auto point_of = [&](const Vec &yy) {
        Vec xc = x_fixed;
        for (Index k = 0; k < n_free; ++k) {
            xc(assembly.free_of_full[static_cast<std::size_t>(k)]) = yy(k);
        }
        return xc;
    };
    const auto measure_of = [&](const Vec &xc) {
        const Vec Ai_xc = qp.mi() > 0 ? Vec(qp.Ai * xc) : Vec(Aix);
        return working_face_measure(qp, ws, xc, Ai_xc, ai_row_norm1, lambda_i, ae_row_norm1,
                                    lambda_e, opts);
    };

    // THE REUSE GUARD: the key carries the working set AND the factor's own
    // identity, so a moved working set and a re-factorized `kkt` both miss.
    // See EliminatedFace and the declaration.
    detail::KktFactor fresh(threads_, dense_policy_);
    const bool reuse = face.holds(ws, kkt);
    const detail::KktFactor &fac = reuse ? kkt : fresh;
    if (!reuse) {
        // `fresh` has never been analyzed, so its factorization below pays an
        // analysis (analysis_decision()'s short-circuit: no pattern is hashed to
        // decide that).
        ++counters.symbolic_analyses;
        // Charged for the ATTEMPT, eliminated_candidate's convention.
        ++counters.factorizations;
        const detail::DenseTallyScope tally(
            fresh, counters.dense_factorizations, counters.dense_flagged_factorizations,
            counters.dense_singular_refactors, counters.dense_platform_retakes);
        const detail::RetakeTallyScope retakes(fresh, counters.sparse_scaled_retakes,
                                               counters.sparse_matched_retakes);
        // THROUGH solve_eqp, not a bare factorize_checked(): the incumbent's
        // factor went through solve_eqp, whose platform solve check may have
        // retaken it in place (kkt_factor.h), so `fresh` must hold the numerics
        // that same procedure leaves -- the platform's, bit for bit, wherever the
        // check passes -- or the replay below would refine through a factorization
        // the walk itself refused. Its answer is discarded (the replay re-derives
        // the incumbent); its factorization is the one charged above, its retakes
        // the scope's.
        (void)solve_eqp(qp, ws, x, fresh, opts, nullptr, eqp_refinement_);
    }
    // NOTHING IS SWALLOWED ON EITHER BRANCH: no backend this engine runs on
    // reports a singular K as a status, so a throw from here is a genuine
    // backend fault the engine must not hide. See the declaration.
    //
    // Replay the CURRENT face's own incumbent -- solve_eqp's solve plus its one
    // mandatory step -- so every step below is one the walk declined.
    Vec best = detail::solve_vec(fac, rhs);
    (void)detail::refine_shifted_solve(assembly.K, rhs, fac, best);
    if (detail::shifted_solve_refused(assembly.K, rhs, fac, best)) {
        return false; // solve_eqp's gate: a refused shifted answer refines nothing
    }
    {
        // solve_eqp's step rule: unconditional, or kept only while falling on a
        // shifted factor (M8 DN-1d).
        const Vec stepped = best + detail::solve_vec(fac, residual_of(best));
        if (!fac.dense_shifted || detail::nan_sticky_inf_norm(residual_of(stepped)) <
                                      detail::nan_sticky_inf_norm(residual_of(best))) {
            best = stepped;
        }
    }
    Vec best_x = point_of(best);
    double best_measure = measure_of(best_x);
    Index steps = 0;
    for (Index step = 0; step < detail::kMaxVerdictRefineSteps && best_measure > 1.0; ++step) {
        const Vec candidate = best + detail::solve_vec(fac, residual_of(best));
        Vec candidate_x = point_of(candidate);
        const double candidate_measure = measure_of(candidate_x);
        if (!(candidate_measure < best_measure)) {
            break; // stagnated, diverging, or NaN -- keep the better point
        }
        best = candidate;
        best_x = std::move(candidate_x);
        best_measure = candidate_measure;
        ++steps;
    }
    if (steps == 0 || !(best_measure <= 1.0)) {
        return false; // CLOSED, OR NOTHING -- the border twin's rule, verbatim
    }
    const double before =
        working_face_measure(qp, ws, x, Aix, ai_row_norm1, lambda_i, ae_row_norm1, lambda_e, opts);
    if (!(best_measure < before)) {
        return false; // strict decrease against the WALK's own point, or nothing
    }
    x = std::move(best_x);
    counters.verdict_refine_steps += steps;
    return true;
}

bool QpEngine::is_runaway(const QpProblem &qp, const Vec &x, const WorkingSet &ws,
                          const QpOptions &opts) const {
    const double limit = detail::unbounded_artifact_scale(opts);
    for (Index i = 0; i < qp.n(); ++i) {
        if (ws.bound_state()[static_cast<std::size_t>(i)] != BoundState::kFree) {
            continue; // pinned at a bound: it did not run away
        }
        const bool grew_up = x(i) > 0.0 && qp.upper(i) > limit;
        const bool grew_down = x(i) < 0.0 && qp.lower(i) < -limit;
        if ((grew_up || grew_down) && std::abs(x(i)) > limit) {
            return true;
        }
    }
    return false;
}

bool QpEngine::in_working(const WorkingSet &ws, Index row) {
    const auto &aw = ws.active_ineq();
    return std::binary_search(aw.begin(), aw.end(), row);
}

EqpResult QpEngine::eqp_candidate(const QpProblem &qp, const WorkingSet &ws, const Vec &x_k,
                                  detail::KktFactor &kkt, EliminatedFace &face, BorderState &border,
                                  QpCounters &counters, detail::InertiaVerdict &verdict,
                                  const QpOptions &opts) const {
    // Invalidated HERE, so only the path that actually factorizes `kkt` this
    // iteration re-arms it: the verdict site refuses to reuse a factorization
    // no call of this iteration produced.
    face.factorized = false;
    if (opts_.working_set_algebra == QpWorkingSetAlgebra::kSchurBorder) {
        return border_candidate(qp, ws, x_k, kkt, face, border, counters, verdict, opts);
    }
    return eliminated_candidate(qp, ws, x_k, kkt, face, counters, verdict, opts);
}

EqpResult QpEngine::eliminated_candidate(const QpProblem &qp, const WorkingSet &ws, const Vec &x_k,
                                         detail::KktFactor &kkt, EliminatedFace &face,
                                         QpCounters &counters, detail::InertiaVerdict &verdict,
                                         const QpOptions &opts) const {
    const bool empty_system = ws.num_free() == 0 && qp.me() == 0 && ws.active_ineq().empty();
    if (empty_system) {
        // Nothing was factorized, and a 0x0 system trivially has the
        // expected (0, 0, 0) inertia: every variable is pinned, so there
        // is no free direction for negative curvature to live in.
        verdict = detail::InertiaVerdict::kOk;
#ifdef HVEN_TESTING
        // The seam's record of WHICH system this pass's direction came out of.
        // A 0x0 one has no backend evidence at all, which is why the state
        // stays ABSENT rather than being filled with an observed (0, 0, 0).
        detail::testing::qp_walk_note_eqp([](detail::testing::QpWalkEqpEvidence &s) {
            s.path = detail::testing::QpWalkEqpPath::kEmptySystem;
            s.expected_pos = 0;
            s.expected_neg = 0;
            s.refine_steps = 0;
        });
#endif
        Vec xf(qp.n());
        for (Index i = 0; i < qp.n(); ++i) {
            xf(i) = (ws.bound_state()[static_cast<std::size_t>(i)] == BoundState::kAtUpper)
                        ? qp.upper(i)
                        : qp.lower(i);
        }
        return EqpResult{std::move(xf), Vec::Zero(0), Vec::Zero(0)};
    }
    ++counters.factorizations;
    EqpResult res = [&] {
        // Counted on a throw too (DN-1c review F5).
        const detail::DenseTallyScope tally(
            kkt, counters.dense_factorizations, counters.dense_flagged_factorizations,
            counters.dense_singular_refactors, counters.dense_platform_retakes);
        const detail::RetakeTallyScope retakes(kkt, counters.sparse_scaled_retakes,
                                               counters.sparse_matched_retakes);
        return solve_eqp(qp, ws, x_k, kkt, opts, nullptr, eqp_refinement_);
    }();
    // Armed only now: solve_eqp has returned, so `kkt` really does hold this
    // face's factorization and the verdict site may solve through it.
    face.capture(ws, kkt);
    // EXTRA steps only, i.e. identically 0 (solver_counters.h): the eliminated path
    // takes its one mandatory step and has no iterated loop.
    counters.eqp_refine_steps += res.refine_steps;
    // THE EQP-SITE RESIDUAL CHECK's cost and verdict (E4-4). A refusal here is
    // terminal for the pass -- the eliminated path IS the retreat the border path
    // falls back to, so there is nothing further to fall back to -- and the walk
    // reads it off the returned result (section 5).
    counters.eqp_refine_iters += res.residual_refine_iters;
    counters.eqp_polish_steps += res.polish_steps;
    if (res.residual_refused) {
        ++counters.eqp_residual_refusals;
    }
    if (res.retake_refused) {
        ++counters.sparse_retake_refusals;
    }
    if (res.shifted_refused) {
        ++counters.dense_shifted_solve_refusals;
    }
    // solve_eqp leaves `kkt` holding the factorization of the
    // bound-ELIMINATED K, whose expected inertia is (n_free, me +
    // n_working, 0) -- the reduced form of the gate in section 4b.
#ifdef HVEN_TESTING
    // SINGLE READ (fix round 2). `inertia()` is not universally a cheap reread
    // of cached session fields: on MKL it is, but Accelerate's accessor makes a
    // genuine, independently fallible `SparseGetInertia` call. A record-only
    // seam may not add one, and evidence read a second time is not provably the
    // evidence that decided the verdict. So the walk's own read happens ONCE,
    // into a local, and the verdict and the trace consume that same object.
    // The two statements below are the production statement above the `#else`,
    // split only by which expression supplies the evidence; nothing is
    // reordered, hoisted out of, or re-evaluated on the production path, which
    // is the `#else` arm verbatim.
    const hven::linear::InertiaEvidence eliminated_inertia = detail::kkt_inertia(kkt);
    verdict = detail::inertia_verdict(eliminated_inertia, ws.num_free(),
                                      qp.me() + static_cast<Index>(ws.active_ineq().size()));
    // The seam's record of the ELIMINATED path's own verdict evidence: the
    // backend's triple for the bound-eliminated K, and the expectation the gate
    // compared it against. The SAME object the line above compared -- not a
    // second query, and nothing recomputed or factorized.
    {
        const Index expected_neg_e = qp.me() + static_cast<Index>(ws.active_ineq().size());
        detail::testing::qp_walk_note_inertia(eliminated_inertia, ws.num_free(), expected_neg_e);
        const Index steps = res.refine_steps;
        detail::testing::qp_walk_note_eqp([steps](detail::testing::QpWalkEqpEvidence &s) {
            s.path = detail::testing::QpWalkEqpPath::kEliminated;
            s.refine_steps = steps;
        });
    }
#else
    verdict = detail::inertia_verdict(detail::kkt_inertia(kkt), ws.num_free(),
                                      qp.me() + static_cast<Index>(ws.active_ineq().size()));
#endif
    return res;
}

EqpResult QpEngine::border_candidate(const QpProblem &qp, const WorkingSet &ws, const Vec &x_k,
                                     detail::KktFactor &kkt, EliminatedFace &face,
                                     BorderState &border, QpCounters &counters,
                                     detail::InertiaVerdict &verdict, const QpOptions &opts) const {
#ifdef HVEN_TESTING
    // The seam's record that BORDER MODE was entered at all: an eliminated
    // path recorded together with this flag is border mode FALLING BACK, which
    // is a different fact from the engine being configured for elimination.
    {
        const bool latched_now = border.latched;
        detail::testing::qp_walk_note_eqp([latched_now](detail::testing::QpWalkEqpEvidence &s) {
            s.border_attempted = true;
            s.latched = latched_now;
        });
    }
#endif
    // LATCHED: bordering has been abandoned for this working-set shape
    // (see border_solve_or_fall_back). Do not sync -- the whole point is
    // that every border added here would be discarded unused, and adding
    // them anyway is what drove dim() past schur_cap and made the wasted
    // work the dominant cost.
    if (border.latched) {
        if (detail::latch_still_holds(ws, border, counters, opts.max_schur_border_dimension)) {
            return eliminated_candidate(qp, ws, x_k, kkt, face, counters, verdict, opts);
        }
        // Bordering may be possible again: a cap latch's pin count fell back to
        // schur_cap or below, or a conditioning latch's rule let it go (see
        // detail::latch_still_holds). The stale stack cannot be incrementally repaired
        // (it was never updated, and the working ROWS may have moved
        // arbitrarily far during the latch), so resume with a clean K0 built
        // from the CURRENT working set.
        border.latched = false;
        ++counters.border_latch_releases;
        rebuild_k0(qp, ws, border, counters, opts);
        sync_borders(qp, ws, border, counters, opts);
        return border_solve_or_fall_back(qp, ws, x_k, kkt, face, border, counters, verdict,
                                         /*rebuilt=*/true, opts);
    }

    // A K0 factorization the backend had to perturb pivots in is
    // untrustworthy whatever the border stack does, so that check comes
    // BEFORE the sync: re-adding borders onto a factorization already
    // known to be discarded is pure waste. This reads the PREVIOUS
    // solve's factorization evidence; `schur.has_value()` implies
    // rebuild_k0 completed. Rebuilds on non-kObserved evidence
    // (defensive, unreachable today), on a present-and-nonzero
    // perturbed-pivot count (MKL), or on a NATIVELY-OBSERVED nonzero zero
    // class (Accelerate; inert on MKL, where it is derived).
    bool rebuilt = false;
    bool k0_untrusted = false;
    if (border.schur.has_value()) {
        // A SHIFTED K0 (a dense shift response) reports every pivot perturbed.
        // K0 depends on the working ROWS alone (pins are borders) and the stack
        // is reset whenever the values or the regularization move, so on the
        // same rows a rebuild would refactor the same K0 into the same shift:
        // none is taken, and the border answer is gated on its backward error
        // (solve_bordered_eqp). Other rows rebuild below.
        if (!(border.kkt.dense_shifted && border.k0_rows == ws.active_ineq())) {
            const hven::linear::InertiaEvidence e = detail::kkt_inertia(border.kkt);
            k0_untrusted = e.state != hven::linear::InertiaEvidence::State::kObserved ||
                           (e.perturbed_pivots.has_value() && *e.perturbed_pivots != 0) ||
                           (!e.zero_is_derived && e.zero != 0);
        }
    }
    if (!border.schur.has_value() || k0_untrusted) {
        rebuild_k0(qp, ws, border, counters, opts); // the seed working set's K0
        rebuilt = true;
    }
    sync_borders(qp, ws, border, counters, opts);
    return border_solve_or_fall_back(qp, ws, x_k, kkt, face, border, counters, verdict, rebuilt,
                                     opts);
}

EqpResult QpEngine::border_solve_or_fall_back(const QpProblem &qp, const WorkingSet &ws,
                                              const Vec &x_k, detail::KktFactor &kkt,
                                              EliminatedFace &face, BorderState &border,
                                              QpCounters &counters, detail::InertiaVerdict &verdict,
                                              bool rebuilt, const QpOptions &opts) const {
#ifdef HVEN_TESTING
    // The seam's record of the border stack as this call FOUND it: "marked for
    // rebuild" is the fact the review asked for, and it is only observable
    // here, before the branch below acts on it.
    {
        const bool marked = border.schur->needs_refactorization();
        detail::testing::qp_walk_note_eqp(
            [marked](detail::testing::QpWalkEqpEvidence &s) { s.needs_refactorization = marked; });
    }
#endif
    if (border.schur->needs_refactorization()) {
        // Rebuilding re-derives K0 from the CURRENT working set, folding
        // the working ROWS that triggered it back into K0. It cannot do
        // the same for PINS: assemble_kkt_full eliminates nothing, so
        // rebuilding when the live borders are all pins over K0's own
        // rows reproduces the identical state -- a permanent trigger that
        // is quadratic in n on a box-shaped QP.
        //
        // So: when a rebuild would be a no-op, LATCH -- serve this and
        // subsequent iterations from the elimination path, where pins ARE
        // eliminable, and stop maintaining a border stack nothing reads.
        if (rebuild_would_be_noop(ws, border)) {
            detail::take_latch(ws, border, counters, opts, /*rebuilt=*/rebuilt);
            return eliminated_candidate(qp, ws, x_k, kkt, face, counters, verdict, opts);
        }
        // A rebuild that has already been spent this iteration, or one
        // that did not clear the flag, also falls back -- but only latches
        // if the state it left behind is the pins-only dead end.
        if (rebuilt) {
            return eliminated_candidate(qp, ws, x_k, kkt, face, counters, verdict, opts);
        }
        rebuild_k0(qp, ws, border, counters, opts);
        sync_borders(qp, ws, border, counters, opts);
        if (border.schur->needs_refactorization()) {
            if (rebuild_would_be_noop(ws, border)) {
                detail::take_latch(ws, border, counters, opts, /*rebuilt=*/true);
            }
            return eliminated_candidate(qp, ws, x_k, kkt, face, counters, verdict, opts);
        }
    }

    // SchurComplement::solve throws BackendError on an exactly
    // singular C. QpEngine::solve owes a QpStatus for every solvable input
    // and must not leak a linear-algebra exception, so a singular factor
    // that slips through the checks above degrades to the elimination path
    // like any other untrustworthy border stack.
    //
    // That must NOT swallow every BackendError: the KKT factor throws the
    // same type for a failed backend factorization (a solve before any
    // successful factorize is a std::logic_error and is not caught here at
    // all), which is a genuine fault
    // kRefactorize mode reports and border mode must not hide. The
    // discriminator is the state the throw leaves behind -- a singular C
    // sets SchurComplement's singular_ flag, so needs_refactorization() is
    // necessarily true afterward. If it is not, this was some other
    // failure and it is rethrown untouched.
    try {
        // The gate reads the system that is about to be solved: K0's
        // pardiso inertia plus the live border stack's own contribution.
        // Evaluated BEFORE the solve so a throw below cannot leave a
        // verdict describing a system that was never solved.
        verdict = border_inertia_verdict(qp, border);
        // A K0 holding dense shifted numerics: the answer is gated on its
        // backward error against the unshifted bordered system
        // (solve_bordered_eqp).
        EqpResult res = solve_bordered_eqp(
            qp, border.k0, border.k0_rows, *border.schur, border.ledger, ws, x_k, opts,
            border.kkt.dense_shifted ? &border.kkt.dense_scale : nullptr, eqp_refinement_);
        // TOTAL steps, mandatory first one included (solver_counters.h).
        counters.border_refine_steps += res.refine_steps;
        counters.eqp_refine_iters += res.residual_refine_iters;
        counters.eqp_polish_steps += res.polish_steps;
        if (res.residual_refused) {
            // THE EQP-SITE RESIDUAL CHECK REFUSED the bordered answer (E4-4): it
            // does not solve the system the Schur stack was handed. That is the
            // same class of failure -- a factor whose answer cannot be trusted --
            // this path already answers by degrading to the bound-eliminated form,
            // so it takes THAT retreat rather than inventing one, and the
            // eliminated twin gets its own residual check on its own factor.
            // A shifted-K0 gate refusal is one of these (shifted_refused implies
            // residual_refused, as on the eliminated path).
            ++counters.eqp_residual_refusals;
            if (res.retake_refused) {
                ++counters.sparse_retake_refusals;
            }
            if (res.shifted_refused) {
                ++counters.dense_shifted_solve_refusals;
                ++counters.dense_shifted_k0_fallbacks;
            }
            // A refusal of kScaled K0 numerics that escalates (kkt_factor.h) still
            // requests the kMatched retake for K0's next factorization.
            detail::request_platform_retake(border.kkt, res.platform_retake);
            return eliminated_candidate(qp, ws, x_k, kkt, face, counters, verdict, opts);
        }
        if (res.platform_retake != detail::PlatformRetake::kNone) {
            // THE PLATFORM SOLVE CHECK FAILED on K0 (kkt_factor.h): the retake is
            // requested on K0's factor (needs_refactorization() then rebuilds K0 on
            // the next pass, which takes it) and this pass takes the eliminated
            // twin, the retreat the refusal above takes.
            detail::request_platform_retake(border.kkt, res.platform_retake);
            return eliminated_candidate(qp, ws, x_k, kkt, face, counters, verdict, opts);
        }
        if (res.border_uncertified) {
            // THE BORDERED ANSWER'S CERTIFICATE FAILED (bordered_eqp.h; M7 W2 BPS): the
            // refinement stopped above its own target. The same retreat as the refusal
            // above, for the same reason -- an answer this factor cannot vouch for -- for
            // this pass only.
            ++counters.border_uncertified_fallbacks;
            return eliminated_candidate(qp, ws, x_k, kkt, face, counters, verdict, opts);
        }
#ifdef HVEN_TESTING
        // The seam's record that the direction THIS pass used came through the
        // BORDER/SCHUR path, with the live stack's dimension and this call's
        // own refinement count. Placed after the solve so a throw cannot leave
        // a path recorded for a solve that never returned.
        {
            const Index dim_now = border.schur->dim();
            const Index steps = res.refine_steps;
            detail::testing::qp_walk_note_eqp(
                [dim_now, steps](detail::testing::QpWalkEqpEvidence &s) {
                    s.path = detail::testing::QpWalkEqpPath::kBorderSchur;
                    s.border_dim = dim_now;
                    s.refine_steps = steps;
                });
        }
#endif
        return res;
    } catch (const std::runtime_error &) {
        if (!border.schur->needs_refactorization()) {
            throw;
        }
        return eliminated_candidate(qp, ws, x_k, kkt, face, counters, verdict, opts);
    }
}

detail::InertiaVerdict QpEngine::border_inertia_verdict(const QpProblem &qp,
                                                        const BorderState &border) const {
    const SchurComplement &schur = *border.schur;
    if (schur.needs_refactorization()) {
        // C's inertia is either unreadable (an exactly singular factor
        // makes expected_neg_eigs_delta() THROW) or not worth reading
        // (past the cap / condition limit). Either way the bordered
        // system's inertia is unknown, not wrong.
        return detail::InertiaVerdict::kSuspect;
    }
    const Index dim = schur.dim();
    const Index neg_c = schur.expected_neg_eigs_delta();
    if (neg_c < 0 || neg_c > dim) {
        return detail::InertiaVerdict::kSuspect;
    }

    // STRUCTURAL expectation for the whole bordered matrix: K0 supplies
    // (n, me + n_w0) and each border supplies one negative eigenvalue,
    // except a kRowDelete, which pairs with the K0 row it kills into an
    // indefinite 2x2 and so supplies one positive and one negative.
    Index deletes = 0;
    for (const BorderLedgerEntry &e : border.ledger) {
        if (e.kind == BorderLedgerEntry::Kind::kRowDelete) {
            ++deletes;
        }
    }
    const Index n_w0 = static_cast<Index>(border.k0_rows.size());
    const Index expected_pos = qp.n() + deletes;
    const Index expected_neg = qp.me() + n_w0 + dim - deletes;

    // ACTUAL inertia = K0's (backend evidence) + C's (Haynsworth).
    // Rather than adding C's contribution to the backend's counts, back
    // it out of the expectation and let the shared helper compare K0's
    // own numbers -- same test, and it keeps the perturbed-pivot policy
    // in one place.
    const Index extra_neg = neg_c;
    const Index extra_pos = dim - neg_c;
#ifdef HVEN_TESTING
    // SINGLE READ (fix round 2), for the reason given at the eliminated path's
    // own verdict site: one `inertia()` call, one object, both consumers. The
    // seam's record of the BORDER path's verdict evidence is therefore K0's own
    // backend triple AS COMPARED, with the expectation C's Haynsworth
    // contribution has already been backed out of. The `#else` arm is the
    // production statement, unchanged.
    const hven::linear::InertiaEvidence k0_inertia = detail::kkt_inertia(border.kkt);
    detail::testing::qp_walk_note_inertia(k0_inertia, expected_pos - extra_pos,
                                          expected_neg - extra_neg);
    return detail::inertia_verdict(k0_inertia, expected_pos - extra_pos, expected_neg - extra_neg);
#else
    return detail::inertia_verdict(detail::kkt_inertia(border.kkt), expected_pos - extra_pos,
                                   expected_neg - extra_neg);
#endif
}

detail::InertiaVerdict QpEngine::probe_inertia(const QpProblem &qp, const WorkingSet &ws,
                                               const Vec &x_k, detail::KktFactor &kkt,
                                               EliminatedFace &face, BorderState &border,
                                               QpCounters &counters, const QpOptions &opts) const {
    detail::InertiaVerdict verdict = detail::InertiaVerdict::kOk;
    // THE LOOP'S OWN KEY, not a throwaway: this call re-factorizes `kkt` for a
    // HYPOTHETICAL working set, so the key must follow it there -- disarmed on
    // the border path, re-armed on the PROBED set otherwise. See EliminatedFace.
    (void)eqp_candidate(qp, ws, x_k, kkt, face, border, counters, verdict, opts);
    return verdict;
}

bool QpEngine::probe_zero_multiplier_drops(
    const QpProblem &qp, const Vec &x_k, const Vec &shift, const Vec &lambda_i, const Vec &z,
    WorkingSet &ws, detail::KktFactor &kkt, EliminatedFace &face, BorderState &border,
    QpCounters &counters, ProbeState &probe, DropRecord &dropped, const QpOptions &opts,
    const std::function<bool(const WorkingSet &, const DropRecord &)> *verify) const {
    struct Candidate {
        bool is_ineq = false;
        Index idx = -1;
        Index seq = -1;
    };
    std::vector<Candidate> cands;
    for (const Index row : ws.active_ineq()) {
        const auto sr = static_cast<std::size_t>(row);
        // A row the homotopy is still driving to feasibility is not
        // WEAKLY active -- x does not sit on it at all, so it excludes no
        // direction of the critical cone (the same reason drop_worst skips
        // it), and refresh_shifts would re-add it next iteration anyway.
        if (shift(row) > 0.0) {
            continue;
        }
        if (probe.ineq_exempt[sr] || std::abs(lambda_i(row)) > opts.optimality_tol) {
            continue;
        }
        cands.push_back({true, row, probe.ineq_seq[sr]});
    }
    for (Index i = 0; i < qp.n(); ++i) {
        const auto si = static_cast<std::size_t>(i);
        const BoundState st = ws.bound_state()[si];
        // kFixed is lower == upper: there is no feasible direction off it
        // to expose, and the drop rule does not release it either.
        if (st != BoundState::kAtLower && st != BoundState::kAtUpper) {
            continue;
        }
        if (probe.bound_exempt[si] || std::abs(z(i)) > opts.optimality_tol) {
            continue;
        }
        cands.push_back({false, i, probe.bound_seq[si]});
    }
    if (cands.empty()) {
        return false;
    }
    // Most recently added first: the newest member of the working set is
    // the one the loop has done the least to justify, and trying it first
    // keeps the common case (one weakly active constraint, just added) to
    // a single probe.
    std::stable_sort(cands.begin(), cands.end(),
                     [](const Candidate &a, const Candidate &b) { return a.seq > b.seq; });

    for (const Candidate &c : cands) {
        const auto si = static_cast<std::size_t>(c.idx);
        const BoundState held = c.is_ineq ? BoundState::kFree : ws.bound_state()[si];
        if (c.is_ineq) {
            ws.drop_ineq(c.idx);
        } else {
            ws.bound_state()[si] = BoundState::kFree;
        }

        const detail::InertiaVerdict verdict =
            probe_inertia(qp, ws, x_k, kkt, face, border, counters, opts);
        // THE VERIFIED PROBE (walk-degen): a kWrong with no verified direction of negative
        // curvature on the reduced face is restored as a kOk is.
        bool unverified = false;
        DropRecord probed;
        probed.active = true;
        probed.is_ineq = c.is_ineq;
        probed.idx = c.idx;
        probed.from = held;
        if (verdict == detail::InertiaVerdict::kWrong && verify != nullptr &&
            !(*verify)(ws, probed)) {
            unverified = true;
            ++counters.probe_unverified_restores;
        }
        if (verdict == detail::InertiaVerdict::kWrong && !unverified) {
#ifdef HVEN_TESTING
            // The seam's per-minor record of the OTHER drop route -- the one
            // QpCounters::ws_drops merges with the Dantzig rule's.
            detail::testing::qp_walk_note([&](detail::testing::QpWalkMinorRecord &r) {
                r.drop_route = detail::testing::QpWalkDropRoute::kZeroProbe;
                r.block = c.is_ineq ? detail::testing::QpWalkBlock::kIneq
                                    : detail::testing::QpWalkBlock::kBound;
                r.block_index = c.idx;
                if (!c.is_ineq) {
                    r.block_side = held;
                    r.bound_gap = qp.upper(c.idx) - qp.lower(c.idx);
                }
                r.decision_multiplier = c.is_ineq ? std::abs(lambda_i(c.idx)) : std::abs(z(c.idx));
                r.decision_tol = opts.optimality_tol;
                r.drop_candidates = static_cast<Index>(cands.size());
            });
#endif
            dropped = DropRecord{};
            dropped.active = true;
            dropped.is_ineq = c.is_ineq;
            dropped.idx = c.idx;
            dropped.from = held;
            // Observation only (see QpCounters): counted HERE, on the
            // branch that KEEPS the drop, never on the restore path
            // below -- a probed-and-restored constraint leaves the
            // working set unchanged and counting it would break the
            // net identity QpCounters states.
            ++counters.ws_drops;
            if (!c.is_ineq) {
                ++counters.ws_drops_bound;
            }
            // The exemption is keyed by CONSTRAINT IDENTITY -- an Ai row
            // index, or a VARIABLE index for a bound -- never by which
            // SIDE a bound was pinned at, so a variable dropped from
            // kAtLower and later re-pinned at kAtUpper inherits it.
            // Deliberately conservative: the two sides share the one
            // direction e_i that a drop frees, so the exemption costs at
            // most a missed drop, never a wrong one, while erring the
            // other way would put an alternating lower/upper pin back
            // inside the cycle this set exists to break.
            if (c.is_ineq) {
                probe.ineq_exempt[si] = true;
            } else {
                probe.bound_exempt[si] = true;
            }
            return true;
        }
        // kOk or kSuspect: put back the CONSTRAINT. Border-mode state is
        // deliberately left as the probe left it -- both `border.ledger`
        // (now describing the REDUCED working set) and `border.latched`.
        // Neither is restored, and neither needs to be: both are DERIVED
        // views that border_candidate reconciles against `ws`
        // unconditionally on its next call (sync_borders re-adds what this
        // restore put back; latch_still_holds re-decides from the current
        // working set against the one the latch was taken on, the probe's
        // included). The only observable consequence is a few extra
        // schur_updates.
#ifdef HVEN_TESTING
        // ARM B1 AT THE ZERO-PROBE'S RESTORATION (amendment A3, site 5 of
        // six) -- AND THIS ONE IS CHECK-ONLY, DELIBERATELY.
        //
        // The statement below puts BACK a member the probe removed for a
        // trial. Refusing it would not change an ADD RULE; it would change the
        // probe's contract, and the walk would silently lose a constraint it
        // never decided to drop. So the predicate is asked, its verdict is
        // COUNTED, and the restoration proceeds either way. What stands behind
        // this site is amendment A2's rank check at the next predicate call:
        // if the restoration really did leave the set dependent, the next add
        // site reads it and A9 disarms the solve.
        //
        // It is also declared UNCOVERED-BY-FIXTURE in `degeneracy_arm.h`:
        // reaching it deliberately needs a probe that removes a member and
        // then rejects the reduced set, which a constructed QP does not
        // produce reliably.
        if (detail::testing::QpDegeneracyArmState::independent_add_on()) {
            const detail::testing::QpB1Admission adm = detail::testing::admit_if_independent(
                qp, ws, detail::testing::b1_site_rank(), c.is_ineq, c.idx,
                detail::testing::QpB1Site::kProbeRestore);
            if (!adm.admit && adm.rank_ok) {
                ++detail::testing::QpDegeneracyArmState::indep_probe_restore_dependent;
            }
        }
#endif
        if (c.is_ineq) {
            ws.add_ineq(c.idx);
        } else {
            ws.bound_state()[si] = held;
        }
    }
    return false;
}

Vec QpEngine::hessian_diagonal(const QpProblem &qp) {
    Vec d = Vec::Zero(qp.n());
    for (Index i = 0; i < qp.n(); ++i) {
        for (SpMatRM::InnerIterator it(qp.H, i); it; ++it) {
            if (it.col() == i) {
                d(i) = it.value();
            }
        }
    }
    return d;
}

bool QpEngine::pin_at_best_bound(const QpProblem &qp, WorkingSet &ws, Vec &x, const Vec &grad,
                                 Index i, double hii) const {
    const double lo = qp.lower(i);
    const double up = qp.upper(i);
    const bool lo_ok = lo > -qp.infinite_bound;
    const bool up_ok = up < qp.infinite_bound;
    if (!lo_ok && !up_ok) {
        return false;
    }
#ifdef HVEN_TESTING
    // ARM B1 AT THE REPAIR PINS (amendment A3, site 6 of six).
    //
    // `repair_temporary_vertex` pins variables until the inertia gate is
    // satisfied, and a pin is a unit row joining the working set with no
    // independence question asked. Under the arm a pin whose unit row is
    // dependent on the set is REFUSED -- and the refusal needs no new path,
    // because `false` here already means "nothing to pin against" and the
    // caller's own loop moves on to the next variable in its order.
    //
    // Declared UNCOVERED-BY-FIXTURE in `degeneracy_arm.h`: the repair fires
    // on a trustworthy WRONG inertia verdict at iteration 0, which a
    // constructed QP does not produce on demand.
    if (detail::testing::QpDegeneracyArmState::independent_add_on()) {
        const detail::testing::QpB1Admission adm = detail::testing::admit_if_independent(
            qp, ws, detail::testing::b1_site_rank(), /*is_ineq=*/false, i,
            detail::testing::QpB1Site::kRepairPin);
        if (!adm.admit && adm.rank_ok) {
            ++detail::testing::QpDegeneracyArmState::indep_repair_pin_refusals;
            return false;
        }
    }
#endif
    const auto si = static_cast<std::size_t>(i);
    const double tol = opts_.feasibility_tol * std::max(1.0, std::abs(x(i)));
    // Already sitting on a bound: pin it exactly where it is, so a warm
    // start's own vertex is never disturbed by the repair.
    if (lo_ok && std::abs(x(i) - lo) <= tol) {
        ws.bound_state()[si] = BoundState::kAtLower;
        x(i) = lo;
        return true;
    }
    if (up_ok && std::abs(x(i) - up) <= tol) {
        ws.bound_state()[si] = BoundState::kAtUpper;
        x(i) = up;
        return true;
    }
    // Otherwise take the bound that lowers the objective more along e_i.
    auto delta_f = [&](double bound) {
        const double t = bound - x(i);
        return grad(i) * t + 0.5 * hii * t * t;
    };
    const bool take_lower =
        lo_ok && (!up_ok || delta_f(lo) <= delta_f(up)); // ties -> lower, deterministically
    ws.bound_state()[si] = take_lower ? BoundState::kAtLower : BoundState::kAtUpper;
    x(i) = take_lower ? lo : up;
    return true;
}

bool QpEngine::reread_wrong_inertia(const QpProblem &qp, const WorkingSet &ws, const Vec &x_k,
                                    QpCounters &counters, const QpOptions &opts,
                                    detail::InertiaVerdict &verdict) const {
    if (!opts.independent_working_set || verdict != detail::InertiaVerdict::kWrong) {
        return false;
    }
    ++counters.dep_inertia_rereads;
    const auto read = [&](double mu) {
        detail::KktFactor local(threads_, dense_policy_);
        EliminatedFace local_face;
        QpOptions o = opts;
        o.dual_regularization = mu;
        detail::InertiaVerdict v = detail::InertiaVerdict::kWrong;
        try {
            (void)eliminated_candidate(qp, ws, x_k, local, local_face, counters, v, o);
        } catch (const std::runtime_error &) {
            v = detail::InertiaVerdict::kWrong; // no read: the kWrong stands
        }
        return v;
    };
    detail::InertiaVerdict reread = read(0.0);
    // R-C' (settler S26): a kSuspect mu-free read says nothing about the sign
    // of the curvature -- a perturbed zero pivot at mu = 0 reads kSuspect on a
    // genuinely indefinite face too -- so it replaces the kWrong only when the
    // eliminated factor at the pass's own mu reads kOk (the border path's K0
    // verdict was the untrustworthy one).
    if (reread == detail::InertiaVerdict::kSuspect &&
        read(opts.dual_regularization) != detail::InertiaVerdict::kOk) {
        reread = detail::InertiaVerdict::kWrong;
    }
    if (reread == detail::InertiaVerdict::kWrong) {
        return false;
    }
    ++counters.dep_inertia_reread_flips;
    verdict = reread;
    return true;
}

bool QpEngine::convex_overrules_wrong_inertia(const QpProblem &qp, const WorkingSet &ws,
                                              const Vec &x, const Vec &lambda_e,
                                              const Vec &lambda_i, QpCounters &counters,
                                              const QpOptions &opts,
                                              detail::InertiaVerdict &verdict) {
    if (!opts.independent_working_set || verdict != detail::InertiaVerdict::kWrong ||
        !(opts.hessian_known_convex || detail::hessian_is_nonneg_diagonal(qp.H))) {
        return false;
    }
    // FIRST ORDER, in the suspect-stall gate's own currency, BEFORE anything
    // changes: a point the gate would refuse keeps the pre-NC4 path, so the
    // certificate never sends a point to the escalation ladder.
    double scale = 1.0;
    const double stat = detail::free_block_stationarity(qp, x, ws, lambda_e, lambda_i, scale);
    if (!detail::free_block_is_stationary(stat, scale, opts)) {
        return false;
    }
    ++counters.convex_certificates;
    verdict = detail::InertiaVerdict::kSuspect;
    return true;
}

bool QpEngine::mu_footprint_open(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                 const Vec &ai_row_norm1, const Vec &lambda_i,
                                 const Vec &ae_row_norm1, const Vec &lambda_e,
                                 const QpOptions &opts) const {
    const double xmag = x.lpNorm<Eigen::Infinity>();
    for (Index j = 0; j < qp.me(); ++j) {
        const double row_scale = std::max({1.0, std::abs(qp.be(j)), ae_row_norm1(j) * xmag});
        if (opts.dual_regularization * std::abs(lambda_e(j)) > opts.feasibility_tol * row_scale) {
            return true;
        }
    }
    for (const Index j : ws.active_ineq()) {
        const double row_scale = std::max({1.0, std::abs(qp.bi(j)), ai_row_norm1(j) * xmag});
        if (opts.dual_regularization * std::abs(lambda_i(j)) > opts.feasibility_tol * row_scale) {
            return true;
        }
    }
    return false;
}

bool QpEngine::refine_terminal_mu_free(const QpProblem &qp, const WorkingSet &ws, Vec &x,
                                       Vec &lambda_e, Vec &lambda_i, Vec &z, QpCounters &counters,
                                       const QpOptions &opts) const {
    ++counters.terminal_mu_refines;
    const Index n = qp.n();
    const Index me = qp.me();
    QpOptions o = opts;
    o.dual_regularization = 0.0;

    // The mu-free EQP of the CURRENT face: one factorization (charged by
    // eliminated_candidate) plus solve_eqp's mandatory unregularized step.
    detail::KktFactor local(threads_, dense_policy_);
    EliminatedFace local_face;
    detail::InertiaVerdict v = detail::InertiaVerdict::kWrong;
    EqpResult r;
    try {
        r = eliminated_candidate(qp, ws, x, local, local_face, counters, v, o);
    } catch (const std::runtime_error &) {
        return false; // no mu-free solve: the existing classification stands
    }
    if (local.dense_shifted && r.residual_refused) {
        return false; // a shifted factor's refused answer is not adopted (M8 DN-1d)
    }

    // Up to kTerminalMuRefineSteps further steps against the residual of the
    // UNREGULARIZED system (primal_delta removed too), each kept only while
    // that residual strictly falls. THE SHARED PRIMITIVE (M7 W2 E4 fix1):
    // eqp_solve.h's polish_eqp_unregularized, which this block was factored
    // into when the terminal polish needed the identical loop -- `o` already
    // carries dual_mu = 0, so what it backs out here is the primal delta, as
    // before, on the same factor and with the same strict-decrease safeguard.
    if (local_face.factorized) {
        (void)polish_eqp_unregularized(qp, ws, local, o, detail::kTerminalMuRefineSteps, r);
    }

    // ADOPTION: every row and every bound of `qp` within feas_tol * row_scale,
    // and nothing non-finite.
    if (!r.x.allFinite() || !r.lambda_e.allFinite() || !r.lambda_w.allFinite()) {
        return false;
    }
    const double xmag = r.x.lpNorm<Eigen::Infinity>();
    if (me > 0) {
        const Vec resid = qp.Ae * r.x - qp.be;
        for (Index j = 0; j < me; ++j) {
            const double row_scale =
                std::max({1.0, std::abs(qp.be(j)), qp.Ae.row(j).cwiseAbs().sum() * xmag});
            if (std::abs(resid(j)) > opts.feasibility_tol * row_scale) {
                return false;
            }
        }
    }
    if (qp.mi() > 0) {
        const Vec resid = qp.Ai * r.x - qp.bi;
        for (Index j = 0; j < qp.mi(); ++j) {
            const double row_scale =
                std::max({1.0, std::abs(qp.bi(j)), qp.Ai.row(j).cwiseAbs().sum() * xmag});
            if (resid(j) > opts.feasibility_tol * row_scale) {
                return false;
            }
        }
    }
    for (Index i = 0; i < n; ++i) {
        const double below = qp.lower(i) - r.x(i);
        const double above = r.x(i) - qp.upper(i);
        const double bound = below >= above ? qp.lower(i) : qp.upper(i);
        const double row_scale = std::max({1.0, std::abs(bound), xmag});
        if (std::max(below, above) > opts.feasibility_tol * row_scale) {
            return false;
        }
    }
    x = r.x;
    price(qp, ws, r, lambda_e, lambda_i, z);
    ++counters.terminal_mu_refine_rescues;
    return true;
}

bool QpEngine::adopt_polished_candidate(const QpProblem &qp, const WorkingSet &ws,
                                        const EqpResult &cand, const WorkingSet &cand_ws,
                                        const detail::TerminalKkt &before, const QpOptions &opts,
                                        bool row_triggered, Vec &x, Vec &lambda_e, Vec &lambda_i,
                                        Vec &z, bool require_clean) const {
    // THE CANDIDATE MUST BE AN ANSWER FOR `ws`: solved on the same inequality members, in the same
    // order, under the same bound states. price() maps lambda_w(k) to ws.active_ineq()[k] and reads
    // z off ws.bound_state(), so an answer for any other face is refused -- whatever its size,
    // since a same-size answer from another face would carry its multipliers onto the wrong rows.
    // The sizes are checked too, so a malformed answer is refused rather than read out of bounds.
    if (cand_ws.active_ineq() != ws.active_ineq() || cand_ws.bound_state() != ws.bound_state() ||
        cand.x.size() != qp.n() || cand.lambda_e.size() != qp.me() ||
        cand.lambda_w.size() != static_cast<Index>(ws.active_ineq().size()) ||
        !cand.x.allFinite() || !cand.lambda_e.allFinite() || !cand.lambda_w.allFinite()) {
        return false;
    }
    Vec cand_le = Vec::Zero(qp.me());
    Vec cand_li = Vec::Zero(qp.mi());
    Vec cand_z = Vec::Zero(qp.n());
    price(qp, ws, cand, cand_le, cand_li, cand_z);
    const detail::TerminalKkt after =
        detail::terminal_kkt(qp, ws, cand.x, cand_le, cand_li, cand_z);

    // ACCEPTANCE, written as a chain of !(good) tests so a NaN anywhere rejects.
    // FEASIBILITY IS KEPT: no row and no bound outside feas_tol that the incumbent
    // met, and nothing worse than the incumbent either way. Then no residual may
    // worsen and at least one must strictly improve -- so a candidate that is
    // merely different is refused, and `terminal_polish_rejected` counts a cost
    // and never a risk.
    //
    // AND THE CANDIDATE MUST PASS THE WALK'S OWN KKT-POINT TEST (fix round 3): its
    // relative stationarity within opt_tol, which IS free_block_is_stationary on
    // the candidate -- terminal_kkt has already divided that residual by the same
    // scale (walk_engine.h's TerminalKkt), so the test needs no second stationarity
    // and keeps the NaN convention above. WHY: the rounding margin below is for ulp
    // ties and may not be spent as HEADROOM ABOVE THE TOLERANCE. Without this test
    // a walk that certified at 0.9 * opt_tol could export a candidate at
    // 3.6 * opt_tol -- a point its own test would have refused -- because the
    // candidate improved complementarity instead. A rejection leaves the walk's own
    // point exactly as it was, which is the conservative side.
    //
    // THE SLACK ON BOTH HALVES (fix round 2): kTerminalPolishWorseFactor, whose own
    // note carries the measurement and the argument. "No worse" means no worse by
    // more than that factor and "strictly better" means better BY that factor, so
    // the decision is a margin on each side instead of a tie-break that one ulp of
    // one residual can settle differently in two builds of the same expression.
    //
    // THE SLACK IS ON THE DUAL RESIDUALS ONLY, AND THE ROWS STAY EXACT: feasibility
    // is the one thing the polish may never trade, so `after.rows` is compared
    // exactly on both halves (the constant's note carries the measured cost of
    // trading it).
    const double slack = detail::kTerminalPolishWorseFactor;
    const bool feasible = after.rows <= std::max(opts.feasibility_tol, before.rows);
    const bool kkt_point = after.stationarity <= opts.optimality_tol;
    // THE ROW CONTRACT (KOPT-1X R2), each side read with its own multipliers: the polish
    // acceptance above compares global residual summaries, which never see the dual_mu*|lambda|
    // footprint a re-priced multiplier set moves.
    Vec ai_norm1 = Vec::Zero(qp.mi());
    Vec ae_norm1 = Vec::Zero(qp.me());
    for (Index j = 0; j < qp.mi(); ++j) {
        ai_norm1(j) = qp.Ai.row(j).cwiseAbs().sum();
    }
    for (Index j = 0; j < qp.me(); ++j) {
        ae_norm1(j) = qp.Ae.row(j).cwiseAbs().sum();
    }
    const double inc_ratio =
        worst_row_ratio(qp, ws, x, ai_norm1, lambda_i, ae_norm1, lambda_e, opts);
    const double cand_ratio =
        worst_row_ratio(qp, ws, cand.x, ai_norm1, cand_li, ae_norm1, cand_le, opts);
    const bool row_contract =
        cand_ratio <= std::max(1.0, inc_ratio) && (!require_clean || cand_ratio <= 1.0);
    // A row-triggered entry floors the incumbent's stationarity at the entry test's own
    // level: an incumbent at rounding must not veto the candidate that fixes its rows.
    const double stat_ref =
        row_triggered
            ? std::max(before.stationarity, detail::kTerminalPolishStatFactor * opts.optimality_tol)
            : before.stationarity;
    const bool no_worse = after.stationarity <= slack * stat_ref && after.rows <= before.rows &&
                          after.complementarity <= slack * before.complementarity;
    const bool strictly_better = slack * after.stationarity < before.stationarity ||
                                 after.rows < before.rows ||
                                 slack * after.complementarity < before.complementarity;
    if (!after.all_finite() || !feasible || !kkt_point || !no_worse || !strictly_better ||
        !row_contract) {
        return false;
    }
    x = cand.x;
    lambda_e = std::move(cand_le);
    lambda_i = std::move(cand_li);
    z = std::move(cand_z);
    return true;
}

bool QpEngine::polish_footprint_open(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                     const Vec &lambda_e, const Vec &lambda_i, const Vec &z,
                                     const Vec &ai_row_norm1, const Vec &ae_row_norm1,
                                     const QpOptions &opts, bool &row_triggered) const {
    // THREE DISJUNCTS, each written as !(v <= t) so a NaN is "open" -- the acceptance
    // test refuses a non-finite candidate anyway, so the cost of being wrong here is
    // one factorization and never an answer.
    //
    // (c) A ROW PAST ITS TOLERANCE comes first: kOptimal promises every equality and
    // working row within 1x of row_tolerance, and a gray-zone row (1x-10x) carries no
    // complementarity or stationarity signal, so nothing else would ever repair it.
    row_triggered =
        !(worst_row_ratio(qp, ws, x, ai_row_norm1, lambda_i, ae_row_norm1, lambda_e, opts) <= 1.0);
    if (row_triggered) {
        return true;
    }
    const detail::TerminalKkt now = detail::terminal_kkt(qp, ws, x, lambda_e, lambda_i, z);
    // (a) THE COMPLEMENTARITY PRODUCT, which is what a consumer reads; the
    // threshold's own note calibrates it.
    if (!(now.complementarity <= detail::kTerminalPolishComplFactor * opts.feasibility_tol)) {
        return true;
    }
    // (b) THE STATIONARITY RESIDUAL, relative to its own scale. The KKT-point test
    // (section 5) admits a point at opt_tol * scale and stops there, by design;
    // where the walk it replaced kept stepping until the answer stopped moving it
    // reached several decades further. That difference is real and it is visible at
    // the driver's own KKT columns, so a point with decades left to gain gets the
    // polish -- which reaches them in ONE solve instead of the extra passes the old
    // walk spent.
    return !(now.stationarity <= detail::kTerminalPolishStatFactor * opts.optimality_tol);
}

bool QpEngine::polish_terminal_point(const QpProblem &qp, const WorkingSet &ws,
                                     const EqpResult &pass_answer, const WorkingSet &pass_ws,
                                     bool row_triggered, Vec &x, Vec &lambda_e, Vec &lambda_i,
                                     Vec &z, QpCounters &counters, const QpOptions &opts) const {
    const detail::TerminalKkt before = detail::terminal_kkt(qp, ws, x, lambda_e, lambda_i, z);

    // STAGE 1, FREE: the pass's OWN EQP answer, which solve_eqp has already taken
    // the regularization back out of (eqp_solve.h's UNREGULARIZED POLISH). On a
    // face with curvature along its null space that answer IS the face's exact KKT
    // point, and the terminal iterate is not: on the stationary-on-working-set
    // disjunct of the KKT-point test nothing moved, deliberately, so the point the
    // walk stands on still carries whatever the previous step left. Adopting the
    // answer here costs NO factorization and no solve -- and it is admissible here
    // and not in the loop because the acceptance test below reads every row and
    // every bound of the problem, which is what the ratio test the walk skips
    // would have protected, and because nothing happens afterwards.
    // A row-triggered entry prefers a stage-1 candidate that closes every row (R2); one that
    // does not is kept as the fallback if stage 2 adopts nothing.
    //
    // ONLY ON THE FACE IT WAS SOLVED ON (`pass_ws`). The walk can reach here with a larger working
    // set than its pass's EQP saw: a zero-motion pass snaps onto that answer and the shift homotopy
    // then adds the rows the snapped point violates (a verdict-site refinement's refresh can add
    // rows the same way). That answer is no KKT point of the face `ws` names, and its lambda_w does
    // not index ws's members; adopt_polished_candidate refuses it, and stage 2 below re-solves `ws`
    // itself.
    if (adopt_polished_candidate(qp, ws, pass_answer, pass_ws, before, opts, row_triggered, x,
                                 lambda_e, lambda_i, z, /*require_clean=*/row_triggered)) {
        ++counters.terminal_polish_adopted;
        return true;
    }
    const auto stage1_fallback = [&]() {
        return row_triggered && adopt_polished_candidate(qp, ws, pass_answer, pass_ws, before, opts,
                                                         row_triggered, x, lambda_e, lambda_i, z);
    };

    // STAGE 2, ONE FACTORIZATION: the face re-solved with the DUAL regularization
    // out of the SYSTEM rather than only out of the refinement target. What stage 1
    // cannot reach is a point whose working-row slack is dual_mu*|lambda| because
    // the system that produced it had -dual_mu on those rows -- the answer is then
    // the right answer to the wrong system, and no refinement of it against the
    // right one converges from a factor whose pivots came from the other. That
    // slack is what the NLP-level complementarity check squares (the B-1 term), so
    // it is worth a factorization at a point the walk has certified.
    ++counters.terminal_polish_solves;
    QpOptions o = opts;
    o.dual_regularization = 0.0;

    // The mu-free EQP of the FINAL face, in a LOCAL factor and a LOCAL face:
    // the pass's own factor and border stack are untouched, and the answer is
    // the bound-ELIMINATED one on both algebras, so the polished point a border
    // solve reports and the one a refactorize solve reports come out of the same
    // system.
    //
    // ITS FACTORIZATION IS CHARGED TO `terminal_polish_solves` AND NOT TO
    // `factorizations`, which is the one place this function departs from
    // refine_terminal_mu_free's accounting, and the reason is what
    // `factorizations` MEANS to its consumers. It is the cost of the active-set
    // SEARCH: every budget is written against it, the hot-handle contract is
    // stated as `qp_factorizations == 0` on a reused K0 (WarmStart's own pins),
    // and the battery's cost tripwire reads it. This solve searches nothing and
    // reuses nothing -- it re-solves a face the walk has already finished with,
    // after the answer is fixed -- so charging it there would make a
    // zero-factorization hot reuse report one factorization and destroy the pin's
    // ability to see a LOST hot reuse at all. Nothing is hidden: the count is
    // `terminal_polish_solves`, one per solve entered, asserted and aggregated
    // into SqpCounters like every other counter, and a consumer that wants the
    // total forms `factorizations + terminal_polish_solves` (ruling E4-17;
    // solver_counters.h and docs/trace-schema-v0.md state the contract).
    //
    // The EQP-level fields the local solve moves ARE folded back below: they
    // describe the solve's own arithmetic, which no other counter reports.
    detail::KktFactor local(threads_, dense_policy_);
    EliminatedFace local_face;
    detail::InertiaVerdict v = detail::InertiaVerdict::kWrong;
    QpCounters local_counters;
    EqpResult r;
    try {
        r = eliminated_candidate(qp, ws, x, local, local_face, local_counters, v, o);
    } catch (const std::runtime_error &) {
        counters.eqp_refine_iters += local_counters.eqp_refine_iters;
        counters.eqp_residual_refusals += local_counters.eqp_residual_refusals;
        counters.eqp_polish_steps += local_counters.eqp_polish_steps;
        counters.dense_platform_retakes += local_counters.dense_platform_retakes;
        counters.dense_flagged_factorizations += local_counters.dense_flagged_factorizations;
        counters.dense_factorizations += local_counters.dense_factorizations;
        counters.dense_singular_refactors += local_counters.dense_singular_refactors;
        counters.sparse_scaled_retakes += local_counters.sparse_scaled_retakes;
        counters.sparse_matched_retakes += local_counters.sparse_matched_retakes;
        counters.sparse_retake_refusals += local_counters.sparse_retake_refusals;
        counters.dense_shifted_solve_refusals += local_counters.dense_shifted_solve_refusals;
        if (stage1_fallback()) {
            ++counters.terminal_polish_adopted;
            return true;
        }
        ++counters.terminal_polish_rejected;
        return false; // no mu-free solve: the walk's own point stands
    }
    counters.eqp_refine_iters += local_counters.eqp_refine_iters;
    counters.eqp_residual_refusals += local_counters.eqp_residual_refusals;
    counters.eqp_polish_steps += local_counters.eqp_polish_steps;
    counters.dense_platform_retakes += local_counters.dense_platform_retakes;
    counters.dense_flagged_factorizations += local_counters.dense_flagged_factorizations;
    counters.dense_factorizations += local_counters.dense_factorizations;
    counters.dense_singular_refactors += local_counters.dense_singular_refactors;
    counters.sparse_scaled_retakes += local_counters.sparse_scaled_retakes;
    counters.sparse_matched_retakes += local_counters.sparse_matched_retakes;
    counters.sparse_retake_refusals += local_counters.sparse_retake_refusals;
    counters.dense_shifted_solve_refusals += local_counters.dense_shifted_solve_refusals;
    // AND THE PRIMAL DELTA BACKED OUT OF THE ANSWER, which is consistent exactly
    // here: at a terminal point the step is going to zero, so the proximal
    // penalty's own term delta*(x - x_k) is going to zero with it and the face's
    // unregularized KKT system is the one the point should satisfy.
    if (local_face.factorized) {
        (void)polish_eqp_unregularized(qp, ws, local, o, detail::kTerminalPolishSteps, r);
    }
    // A shifted factor's refused answer is not adopted (M8 DN-1d).
    if (r.x.size() != qp.n() || !r.x.allFinite() || !r.lambda_e.allFinite() ||
        !r.lambda_w.allFinite() || (local.dense_shifted && r.residual_refused)) {
        if (stage1_fallback()) {
            ++counters.terminal_polish_adopted;
            return true;
        }
        ++counters.terminal_polish_rejected;
        return false;
    }

    if (!adopt_polished_candidate(qp, ws, r, /*cand_ws=*/ws, before, opts, row_triggered, x,
                                  lambda_e, lambda_i, z)) {
        if (stage1_fallback()) {
            ++counters.terminal_polish_adopted;
            return true;
        }
        ++counters.terminal_polish_rejected;
        return false;
    }
    ++counters.terminal_polish_adopted;
    return true;
}

bool QpEngine::repair_temporary_vertex(const QpProblem &qp, WorkingSet &ws, Vec &x,
                                       detail::KktFactor &kkt, EliminatedFace &face,
                                       BorderState &border, QpCounters &counters,
                                       const QpOptions &opts,
                                       detail::DenseIndependence *dense) const {
    const Index n = qp.n();
    const Vec hdiag = hessian_diagonal(qp);

    // Most negative H diagonal first -- that is where the negative
    // curvature is concentrated -- with index order breaking ties, so the
    // repair is deterministic. stable_sort over an already index-ordered
    // list gives that tie-break for free.
    std::vector<Index> order;
    for (Index i = 0; i < n; ++i) {
        if (ws.bound_state()[static_cast<std::size_t>(i)] == BoundState::kFree) {
            order.push_back(i);
        }
    }
    // QPD R1d: the same order on a fixed key (see detail::repair_pin_order); off, the stable_sort
    // of production.
    {
        Index snapped = 0;
        order = detail::repair_pin_order(qp, hdiag, order, opts.degeneracy_repair_key, &snapped);
        counters.repair_order_snaps += snapped;
    }

    const std::vector<BoundState> saved_state = ws.bound_state();
    const Vec saved_x = x;

    // THE REPAIR'S BUDGET (E2 fix8; the measured distribution and the constant are in
    // walk_engine.h). The integer screen used to bound this loop by accident and at the wrong
    // place; this bounds it on purpose. It is a ceiling, not a cost: the pins a SUCCESSFUL
    // repair tries are p50 1, p90 1, p95 2 over the 838 measured repairs. It bounds the probe
    // factorizations too, by construction: one probe per pin below, and at most one per pin
    // in the release pass, so a repair probes at most twice its pin budget.
    //
    // WITH independent_working_set OFF THERE IS NO BUDGET, and that is deliberate. The
    // option-off walk has neither screen nor dependency test, so it never had the accidental
    // bound this budget replaces -- bounding it now would be a NEW restriction on a path this
    // round is not about, and that path is the declared CONTROL arm of every E2 re-take. Its
    // repair stays exactly as unbounded as it has always been; that it is unbounded at all is
    // registered, not fixed here.
    const bool bounded = opts.independent_working_set;
    const Index pin_budget = detail::repair_pin_budget(n);
    bool budget_stopped = false;

    std::vector<Index> pinned;
    detail::InertiaVerdict verdict = detail::InertiaVerdict::kWrong;
    for (const Index i : order) {
        if (bounded && static_cast<Index>(pinned.size()) >= pin_budget) {
            budget_stopped = true;
            break;
        }
        // A pin CERTIFIED dependent on the set leaves null(A_W), and so the inertia,
        // unchanged: skip it. With no factor for `ws` nothing is certified and the pin is
        // tried (E2 fix7's rule, here); the run re-checks.
        if (opts.independent_working_set) {
            // The integer screen, read for its telemetry and for the mandatory-dependence
            // count only -- see E2 FIX8 below for why it does not decide here.
            const bool screen = qp.me() + static_cast<Index>(ws.active_ineq().size()) +
                                    (qp.n() - ws.num_free()) + 1 >
                                qp.n();
            detail::DepFactorView view = dep_factor_view(ws, kkt, face, border);
            view.dense = dense;
            if (screen && counters.mandatory_dependent_entries > 0) {
                ++counters.dep_screen_under_mandatory_dependence;
            }
            // E2 FIX8, THE SCREEN MAY NOT SKIP A REPAIR PIN. It proves the FAMILY
            // {A_W, e_i} dependent, not that e_i lies in span(A_W) -- which is what "a
            // dependent pin leaves the inertia unchanged" needs -- and those coincide only
            // when A_W is itself independent, which a rank-deficient equality Jacobian
            // denies (M5's Q1). At the ADD site the screen's reading is the SAFE
            // direction: do not grow a set that cannot be independent. HERE it is the
            // unsafe one, because a skipped pin that would have cut the negative curvature
            // costs the solve. So a screen-positive candidate is decided by the EXACT
            // structural dependency alone -- e_i's pinned-only row completion, which needs
            // neither a factor nor the screen -- and is otherwise TRIED, counted
            // dep_repair_screen_pins. A screen-NEGATIVE candidate keeps the numerical test
            // unchanged (its own `screen` flag is false there, so its verdict is the
            // measured rho's). MEASURED on ACOPR118's majors 17-20: the screen fired after
            // 70 pins and skipped the remaining 245, where pin 75 -- on a set with
            // me + |W| = 349 > n = 344, so necessarily rank-deficient -- reads kOk and the
            // walk then certifies in both algebras. The loop's own bound is the budget
            // above, not this.
            bool certified_dependent = false;
            if (dense != nullptr) {
                // THE METRIC-FREE TEST decides the pin, screen or not: only an INDEPENDENT pin
                // is tried (walk_engine.h).
                certified_dependent =
                    test_candidate(qp, ws, view, /*is_ineq=*/false, i, counters, opts).dependent();
            } else if (screen) {
                ++counters.dep_repair_screen_pins;
                certified_dependent = detail::structural_dependency(qp, ws, /*is_ineq=*/false, i)
                                          .found; // exact, no factor, no screen
            } else if (view.usable()) {
                certified_dependent =
                    test_candidate(qp, ws, view, /*is_ineq=*/false, i, counters, opts).dependent();
            }
            if (certified_dependent) {
                ++counters.dep_pin_skips;
                continue;
            }
        }
        Vec grad = qp.H.selfadjointView<Eigen::Upper>() * x + qp.g;
        if (!pin_at_best_bound(qp, ws, x, grad, i, hdiag(i))) {
            continue; // unbounded both ways: nothing to pin against
        }
        pinned.push_back(i);
        verdict = probe_inertia(qp, ws, x, kkt, face, border, counters, opts);
        if (verdict != detail::InertiaVerdict::kWrong) {
            break; // repaired, or no longer verifiable
        }
    }
    if (budget_stopped) {
        ++counters.dep_repair_budget_stops;
    }
    if (verdict != detail::InertiaVerdict::kOk) {
        // Either we ran out of variables to pin, or the gate stopped being
        // readable partway through (kSuspect). Neither leaves us able to
        // certify the repaired working set, so undo it entirely. The
        // border stack is left alone: sync_borders reconciles it against
        // ws unconditionally on the next iteration.
        ws.bound_state() = saved_state;
        x = saved_x;
        return false;
    }

    // Release pass: a pin added before the one that actually fixed the
    // inertia may not have been needed. Reverse order (newest first) so
    // the pin most likely to be load-bearing is tried last.
    for (auto it = pinned.rbegin(); it != pinned.rend(); ++it) {
        const auto si = static_cast<std::size_t>(*it);
        const BoundState held = ws.bound_state()[si];
        ws.bound_state()[si] = BoundState::kFree;
        if (probe_inertia(qp, ws, x, kkt, face, border, counters, opts) !=
            detail::InertiaVerdict::kOk) {
            ws.bound_state()[si] = held; // negative curvature is still there: keep the pin
        }
    }
    return true;
}

detail::DepFactorView QpEngine::dep_factor_view(const WorkingSet &ws, const detail::KktFactor &kkt,
                                                const EliminatedFace &face,
                                                const BorderState &border) {
    detail::DepFactorView v;
    if (face.holds(ws, kkt)) {
        v.eliminated = &kkt;
    } else if (border.schur.has_value() && !border.schur->needs_refactorization() &&
               border_holds(ws, border)) {
        v.k0 = &border.k0;
        v.k0_rows = &border.k0_rows;
        v.ledger = &border.ledger;
        v.schur = &*border.schur;
    }
    return v;
}

bool QpEngine::border_holds(const WorkingSet &ws, const BorderState &border) {
    const Index me = border.k0.K.rows() - ws.n() - static_cast<Index>(border.k0_rows.size());
    std::vector<std::uint8_t> row_deleted(border.k0_rows.size(), 0);
    std::vector<Index> rows;
    Index pins = 0;
    for (const BorderLedgerEntry &e : border.ledger) {
        switch (e.kind) {
        case BorderLedgerEntry::Kind::kVarPin:
            if (ws.bound_state()[static_cast<std::size_t>(e.target)] == BoundState::kFree) {
                return false;
            }
            ++pins;
            break;
        case BorderLedgerEntry::Kind::kRowDelete: {
            const Index p = e.target - me;
            if (p < 0 || p >= static_cast<Index>(row_deleted.size())) {
                return false;
            }
            row_deleted[static_cast<std::size_t>(p)] = 1;
            break;
        }
        case BorderLedgerEntry::Kind::kIneqRow:
            rows.push_back(e.target);
            break;
        }
    }
    if (pins != ws.n() - ws.num_free()) {
        return false;
    }
    for (std::size_t p = 0; p < border.k0_rows.size(); ++p) {
        if (row_deleted[p] == 0) {
            rows.push_back(border.k0_rows[p]);
        }
    }
    std::sort(rows.begin(), rows.end());
    return rows == ws.active_ineq();
}

detail::DepTest QpEngine::test_candidate(const QpProblem &qp, const WorkingSet &ws,
                                         const detail::DepFactorView &view, bool is_ineq, Index idx,
                                         QpCounters &counters, const QpOptions &opts) {
    if (view.dense != nullptr) {
        // THE METRIC-FREE TEST (walk_engine.h): the dense rule on the factor brought to `ws`;
        // the regularized factor is not read, and the grey re-read is retired here.
        view.dense->sync(qp, ws, counters);
        const detail::IndepReading r = view.dense->test(qp, is_ineq, idx, counters);
        return view.dense->to_dep_test(qp, ws, r, is_ineq, idx);
    }
    Vec a = Vec::Zero(qp.n());
    if (is_ineq) {
        a = qp.Ai.row(idx).transpose();
    } else {
        a(idx) = 1.0; // the side does not change dependence
    }
    detail::DepTest t = detail::dependency_test(qp, ws, view, a, opts);
    ++counters.dep_tests;
    // R-A (E2 fix3): an exact structural dependency overrules a numerical
    // "independent" at every growth site (walk_engine.h, Degeneracy).
    if (t.verdict == detail::DepVerdict::kIndependent) {
        const detail::StructuralDependency sd = detail::structural_dependency(qp, ws, is_ineq, idx);
        if (sd.found) {
            const Index solves = t.solves;
            t = sd.test;
            t.solves = solves;
            ++counters.dep_structural_first;
        }
    }
    // R-E (E2 fix6): a CONVERGED "independent" in the grey band is re-read with
    // the refinement run to its end on the same factor; a certified rho' makes it
    // dependent with the re-read's coefficients (walk_engine.h, Degeneracy).
    if (t.verdict == detail::DepVerdict::kIndependent && !t.stall_admit &&
        t.rho < detail::kDepUndecidable) {
        ++counters.dep_grey_rereads;
        detail::DepTest r = detail::certificate_coefficients(qp, ws, view, a, opts, &t);
        const Index solves = t.solves + r.solves;
        const double rho_floor =
            r.rho <= detail::kDepTol ? detail::dependency_rounding_floor(qp, ws, r, a) : 0.0;
        if (r.rho + rho_floor <= detail::kDepTol) {
            t = std::move(r);
            t.verdict = detail::DepVerdict::kDependent;
            t.stall_admit = false;
            ++counters.dep_grey_reread_dependent;
        }
        t.solves = solves;
    }
    t.has_first = false;
    t.first_y = Vec();
    t.first_res = Vec();
    // The screen alone decided, with the mandatory rows dependent: possibly a
    // false dependent (the safe direction), counted.
    if (t.screen && !(t.rho <= detail::kDepTol) && counters.mandatory_dependent_entries > 0) {
        ++counters.dep_screen_under_mandatory_dependence;
    }
    counters.dep_test_solves += t.solves;
    if (t.dependent()) {
        ++counters.dep_dependent;
    }
    if (t.verdict == detail::DepVerdict::kUndecidable) {
        ++counters.dep_undecidable;
    }
    if (t.stall_admit) {
        ++counters.dep_stall_admits;
    }
    // E2 fix7: the test did not run (no factor held this pass's set), so the
    // verdict above is the integer screen's alone. Counted after R-A, which
    // may have replaced it by an exact structural dependency -- that one DID
    // decide, so it is not an un-run test.
    if (t.unrun) {
        ++counters.dep_unrun_tests;
    }
    return t;
}

bool QpEngine::remove_entry_dependency(WorkingSet &ws, const Vec &shift,
                                       const detail::EntryDetection &det, const ProbeState *seq,
                                       std::vector<std::uint8_t> &refused,
                                       detail::WsMember *removed) {
    using Kind = detail::WsMember::Kind;
    const auto mandatory = [&](const detail::WsMember &m) {
        return m.kind == Kind::kEq ||
               (m.kind == Kind::kPin &&
                ws.bound_state()[static_cast<std::size_t>(m.idx)] == BoundState::kFixed);
    };
    // Lower key goes first. Entry: 0 seed row, 1 seed pin, 2 shifted row.
    // Re-check: newest first, shifted rows last -- a shifted row is violated,
    // and refusing it would leave the walk no way to restore it (a false
    // kInfeasible on a pinned vertex).
    const auto key = [&](const detail::WsMember &m) -> Index {
        const auto si = static_cast<std::size_t>(m.idx);
        if (seq != nullptr) {
            const bool shifted = m.kind == Kind::kRow && shift(m.idx) > 0.0;
            constexpr Index kShiftedLast = Index{1} << 40;
            return (shifted ? kShiftedLast : 0) -
                   (m.kind == Kind::kPin ? seq->bound_seq[si] : seq->ineq_seq[si]);
        }
        if (m.kind == Kind::kPin) {
            return 1;
        }
        return shift(m.idx) > 0.0 ? 2 : 0;
    };
    const detail::WsMember *pick = nullptr;
    Index pick_key = 0;
    for (const detail::WsMember &m : det.support) {
        if (mandatory(m)) {
            continue;
        }
        const Index k = key(m);
        if (pick == nullptr || k < pick_key || (k == pick_key && m.idx > pick->idx)) {
            pick = &m;
            pick_key = k;
        }
    }
    if (pick == nullptr) {
        return false;
    }
    if (removed != nullptr) {
        *removed = *pick;
    }
    if (pick->kind == Kind::kRow) {
        ws.drop_ineq(pick->idx);
        if (!refused.empty() && shift(pick->idx) > 0.0) {
            refused[static_cast<std::size_t>(pick->idx)] = 1;
        }
    } else {
        ws.bound_state()[static_cast<std::size_t>(pick->idx)] = BoundState::kFree;
    }
    return true;
}

std::uint8_t QpEngine::pt_flags(const WalkSeen &seen, bool is_ineq, Index idx) {
    const std::vector<std::uint8_t> &v = is_ineq ? seen.pt_ineq : seen.pt_bound;
    return v.empty() ? std::uint8_t{0} : v[static_cast<std::size_t>(idx)];
}

void QpEngine::pt_mark(WalkSeen &seen, bool is_ineq, Index idx, std::uint8_t flag) {
    std::vector<std::uint8_t> &v = is_ineq ? seen.pt_ineq : seen.pt_bound;
    if (v.empty()) {
        return;
    }
    std::uint8_t &f = v[static_cast<std::size_t>(idx)];
    if (f == 0) {
        seen.pt_touched.push_back(is_ineq ? idx : -(idx + 1));
    }
    f = static_cast<std::uint8_t>(f | flag);
}

void QpEngine::pt_clear(WalkSeen &seen) {
    for (const Index t : seen.pt_touched) {
        if (t >= 0) {
            seen.pt_ineq[static_cast<std::size_t>(t)] = 0;
        } else {
            seen.pt_bound[static_cast<std::size_t>(-t - 1)] = 0;
        }
    }
    seen.pt_touched.clear();
    seen.pt_repair_rereleases = 0;
    seen.pt_events = 0;
}

void QpEngine::pt_release(WalkSeen &seen, bool is_ineq, Index idx) {
    if (seen.pt_ineq.empty() && seen.pt_bound.empty()) {
        return;
    }
    pt_mark(seen, is_ineq, idx, kPtReleased);
    ++seen.pt_events;
}

bool QpEngine::pt_admit(WalkSeen &seen, QpCounters &counters, bool is_ineq, Index idx) {
    if (seen.pt_ineq.empty() && seen.pt_bound.empty()) {
        return false;
    }
    // h_first_entry (design amendment QPD-A2, section 2.3; Lean `firstEntry`): every exit from W at
    // a point is a release, so a member that entered at this point and is admitted again was
    // released in between.
    assert((pt_flags(seen, is_ineq, idx) & kPtEntered) == 0 ||
           (pt_flags(seen, is_ineq, idx) & kPtReleased) != 0);
    const bool reentry = (pt_flags(seen, is_ineq, idx) & kPtReleased) != 0;
    pt_mark(seen, is_ineq, idx, static_cast<std::uint8_t>(kPtEntered | (reentry ? kPtExempt : 0)));
    if (reentry) {
        ++seen.pt_events;
        ++counters.reentry_exemptions;
    }
    return reentry;
}

QpEngine::ExchangePick QpEngine::select_exchange(const QpProblem &qp, const WorkingSet &ws,
                                                 const Vec &shift, const WalkSeen &seen,
                                                 const detail::DepTest &t, bool is_ineq, Index idx,
                                                 BoundState side, const Vec &lambda_e,
                                                 const Vec &lambda_i, const Vec &z, bool moves,
                                                 bool unlock, const detail::ExchangeBand *xb,
                                                 const LeaverFilter *lf) {
    (void)lambda_e;
    const Index n = qp.n();
    const std::vector<Index> &aw = ws.active_ineq();
    const std::vector<BoundState> &bs = ws.bound_state();
    ExchangePick pk;
    pk.sign = (!is_ineq && side == BoundState::kAtLower) ? -1.0 : 1.0;
    pk.v_e = pk.sign * t.v_e;
    pk.v_w = pk.sign * t.v_w;
    pk.v_pin = Vec::Zero(n);

    // Scaled coefficients |v_k| ||c_k|| and g = sum_k v_k d_k + v_e^T be - d_r. Under the
    // metric-free test, in its matrix B's units (LeaverFilter::dense).
    const detail::DenseIndependence *bsc = lf != nullptr ? lf->dense : nullptr;
    double vmax = 0.0;
    double g = 0.0;
    for (Index r = 0; r < qp.me(); ++r) {
        vmax =
            std::max(vmax, std::abs(pk.v_e(r)) * (bsc != nullptr && bsc->row_has_fixed_mass(true, r)
                                                      ? bsc->row_scale(true, r)
                                                      : qp.Ae.row(r).norm()));
        g += pk.v_e(r) * qp.be(r);
    }
    Vec row_norm(static_cast<Index>(aw.size()));
    for (std::size_t k = 0; k < aw.size(); ++k) {
        const auto kk = static_cast<Index>(k);
        row_norm(kk) = bsc != nullptr && bsc->row_has_fixed_mass(false, aw[k])
                           ? bsc->row_scale(false, aw[k])
                           : qp.Ai.row(aw[k]).norm();
        vmax = std::max(vmax, std::abs(pk.v_w(kk)) * row_norm(kk));
        g += pk.v_w(kk) * qp.bi(aw[k]);
    }
    for (Index i = 0; i < n; ++i) {
        const BoundState st = bs[static_cast<std::size_t>(i)];
        if (st == BoundState::kFree) {
            continue;
        }
        // c = -e_i on a lower pin (d = -l_i); +e_i on an upper or fixed pin.
        const bool lower = st == BoundState::kAtLower;
        pk.v_pin(i) = (lower ? -1.0 : 1.0) * pk.sign * t.v_pin(i);
        if (bsc == nullptr) {
            vmax = std::max(vmax, std::abs(pk.v_pin(i)));
        } else if (st != BoundState::kFixed) {
            vmax = std::max(vmax, std::abs(pk.v_pin(i)) / bsc->col_scale(i));
        }
        g += pk.v_pin(i) *
             (lower ? -qp.lower(i) : (st == BoundState::kAtUpper ? qp.upper(i) : qp.lower(i)));
    }
    g -= is_ineq ? qp.bi(idx) : (side == BoundState::kAtUpper ? qp.upper(idx) : -qp.lower(idx));
    pk.g = g;

    const double tol = detail::kDepCoeffTol * vmax;
    for (std::size_t k = 0; k < aw.size(); ++k) {
        if (shift(aw[k]) > 0.0 && pk.v_w(static_cast<Index>(k)) != 0.0) {
            pk.shifted_coeff = true; // QC-8 R2: any nonzero coefficient disqualifies
        }
    }
    pk.cond1 = true;
    double best_ratio = 0.0;
    double best_m = 0.0;
    double best_scaled = 0.0;
    // The last-resort pool: admissible shift-driven rows, same rule.
    ExchangePick sh;
    bool unshifted_admissible = false; // S1: shifted rows rank last
    double sh_ratio = 0.0;
    double sh_m = 0.0;
    double sh_scaled = 0.0;
    // `bland`: the unlock scan's rule (R-B) -- min ratio, ties to the first
    // candidate in scan order (the lowest index).
    bool bland = false;
    // QPD R1c: the admissible candidates in scan (= fixed key) order, kept only under the band.
    std::vector<detail::ExchangeCand> cand_u;
    std::vector<detail::ExchangeCand> cand_s;
    // Design rev 2 step 0 (ExchangePick::lockout): sign-valid members, those the point memory
    // locks, and those the filter alone refuses.
    Index lk_pos = 0;
    Index lk_locked = 0;
    Index lk_filtered = 0;
    const auto consider = [&](bool row, Index member, double v, double scaled, double m,
                              bool removable, bool shifted = false) {
        if (!(scaled > tol)) {
            return;
        }
        pk.cond1 = false; // a sign-constrained member carries a positive coefficient
        ++lk_pos;
        lk_locked += removable ? 0 : 1;
        if (lf != nullptr && (!(scaled >= lf->kappa * vmax) ||
                              std::find(lf->excluded.begin(), lf->excluded.end(),
                                        std::pair{row, member}) != lf->excluded.end())) {
            lk_filtered += removable ? 1 : 0;
            removable = false; // outside the support, or a leaver this exit already tried
        }
        if (!removable) {
            return;
        }
        if (xb != nullptr) {
            (shifted ? cand_s : cand_u).push_back({row, member, v, scaled, m});
        }
        const double ratio = std::max(m, 0.0) / v;
        if (shifted) {
            if (!sh.found || ratio < sh_ratio ||
                (!bland && ratio == sh_ratio && (m < sh_m || (m == sh_m && scaled > sh_scaled)))) {
                sh.found = true;
                sh.j = member;
                sh_ratio = ratio;
                sh_m = m;
                sh_scaled = scaled;
            }
            return;
        }
        unshifted_admissible = true;
        // Candidates arrive rows first, then pins, each ascending, so a full
        // tie keeps the earlier one.
        const bool better = !pk.found || ratio < best_ratio ||
                            (!bland && ratio == best_ratio &&
                             (m < best_m || (m == best_m && scaled > best_scaled)));
        if (better) {
            pk.found = true;
            pk.j_is_ineq = row;
            pk.j = member;
            best_ratio = ratio;
            best_m = m;
            best_scaled = scaled;
        }
    };
    const auto scan = [&](bool unlock) {
        const auto removable = [&](bool row, Index member) {
            const std::uint8_t f = pt_flags(seen, row, member);
            if (moves || (f & kPtEntered) == 0) {
                return true;
            }
            return unlock && (f & (kPtReleased | kPtExempt)) == 0;
        };
        for (std::size_t k = 0; k < aw.size(); ++k) {
            const auto kk = static_cast<Index>(k);
            const Index row = aw[k];
            consider(true, row, pk.v_w(kk), pk.v_w(kk) * row_norm(kk), lambda_i(row),
                     removable(true, row), shift(row) > 0.0);
        }
        for (Index i = 0; i < n; ++i) {
            const BoundState st = bs[static_cast<std::size_t>(i)];
            if (st == BoundState::kFree || st == BoundState::kFixed) {
                continue; // kFixed is free-signed: mandatory
            }
            const double m = st == BoundState::kAtLower ? z(i) : -z(i);
            consider(false, i, pk.v_pin(i),
                     bsc != nullptr ? pk.v_pin(i) / bsc->col_scale(i) : pk.v_pin(i), m,
                     removable(false, i));
        }
    };
    // THE LOCKED-VERTEX UNLOCK (R-B; ExchangePick's header comment) scans with
    // the locked members made removable and the Bland tie rule.
    bland = unlock && !moves;
    scan(bland);
    // QPD R1c: the leaver is re-decided by the band (never under the locked-vertex unlock, R-B,
    // which keeps its Bland rule); sigma stays the minimum ratio. The shifted pool ranks last.
    if (xb != nullptr && !bland && (pk.found || sh.found)) {
        const bool shifted_pool = !pk.found;
        const std::vector<detail::ExchangeCand> &cands = shifted_pool ? cand_s : cand_u;
        if (!cands.empty()) {
            const detail::ExchangeBandPick bp =
                detail::exchange_band_pick(cands, xb->delta_m, detail::kBandEta);
            const detail::ExchangeCand &c = cands[bp.pick];
            const bool same =
                shifted_pool ? (c.member == sh.j) : (c.row == pk.j_is_ineq && c.member == pk.j);
            pk.band_repicked = !same;
            pk.leaver_e = bp.e;
            pk.leaver_phi = bp.phi;
            if (shifted_pool) {
                sh.j = c.member;
                sh_ratio = bp.sigma;
            } else {
                pk.j_is_ineq = c.row;
                pk.j = c.member;
                best_ratio = bp.sigma;
            }
        }
    }
    pk.unlocked = bland && (pk.found || sh.found);
    pk.lockout = lf != nullptr && !pk.found && !sh.found && lk_locked > 0 &&
                 lk_locked + lk_filtered == lk_pos;
    if (pk.found) {
        pk.sigma = best_ratio;
    } else if (sh.found) {
        pk.found = true;
        pk.j_is_ineq = true;
        pk.j_shifted = true;
        pk.j = sh.j;
        pk.sigma = sh_ratio;
    }
    // A shifted row is never chosen while an unshifted admissible member exists.
    assert(!pk.j_shifted || !unshifted_admissible);
    (void)unshifted_admissible;
    return pk;
}

QpEngine::ExchangePick QpEngine::select_supported_exchange(
    const QpProblem &qp, const WorkingSet &ws, const Vec &shift, const WalkSeen &seen,
    const detail::DepTest &t, bool is_ineq, Index idx, BoundState side, const Vec &lambda_e,
    const Vec &lambda_i, const Vec &z, bool moves, bool unlock, const detail::ExchangeBand *xb,
    detail::DenseIndependence &dense, QpCounters &counters, bool degraded) {
    LeaverFilter lf;
    lf.kappa = degraded ? 0.0 : detail::kDenseLeaverSupportKappa;
    lf.dense = &dense;
    double lam_inf = std::max(1.0, z.size() > 0 ? z.lpNorm<Eigen::Infinity>() : 0.0);
    if (lambda_e.size() > 0) {
        lam_inf = std::max(lam_inf, lambda_e.lpNorm<Eigen::Infinity>());
    }
    if (lambda_i.size() > 0) {
        lam_inf = std::max(lam_inf, lambda_i.lpNorm<Eigen::Infinity>());
    }
    std::vector<std::pair<bool, Index>> tried;
    for (Index tries = 0;;) {
        if (degraded) {
            // Design rev 2 defect 4: the leavers the target exchange already refused at the floor
            // on this set and bracket (DenseIndependence::floor_refused_leavers), re-read each try
            // (a re-measure by a certificate retires them).
            lf.excluded = tried;
            const Index skipped = dense.floor_refused_leavers(is_ineq, idx, lf.excluded);
            if (tries == 0) {
                counters.indep_e4a_excluded += skipped;
            }
        }
        ExchangePick pk = select_exchange(qp, ws, shift, seen, t, is_ineq, idx, side, lambda_e,
                                          lambda_i, z, moves, unlock, xb, &lf);
        if (!pk.found) {
            if (tries == 0 && !degraded) {
                // Does the support name no leaver by construction (mandatory members, and
                // optional ones of the wrong sign only)? The same scaled coefficients (B's units)
                // and max as select_exchange's; kFixed pins are not variables (design rev C1a).
                const std::vector<Index> &aw = ws.active_ineq();
                const std::vector<BoundState> &bs = ws.bound_state();
                double vmax = 0.0;
                for (Index r = 0; r < qp.me(); ++r) {
                    vmax = std::max(vmax, std::abs(pk.v_e(r)) * (dense.row_has_fixed_mass(true, r)
                                                                     ? dense.row_scale(true, r)
                                                                     : qp.Ae.row(r).norm()));
                }
                std::vector<double> optional_scaled; // signed
                for (std::size_t k = 0; k < aw.size(); ++k) {
                    optional_scaled.push_back(pk.v_w(static_cast<Index>(k)) *
                                              (dense.row_has_fixed_mass(false, aw[k])
                                                   ? dense.row_scale(false, aw[k])
                                                   : qp.Ai.row(aw[k]).norm()));
                }
                for (Index i = 0; i < qp.n(); ++i) {
                    const BoundState st = bs[static_cast<std::size_t>(i)];
                    if (st != BoundState::kFree && st != BoundState::kFixed) {
                        optional_scaled.push_back(pk.v_pin(i) / dense.col_scale(i));
                    }
                }
                for (const double v : optional_scaled) {
                    vmax = std::max(vmax, std::abs(v));
                }
                const bool signed_in_support =
                    std::any_of(optional_scaled.begin(), optional_scaled.end(),
                                [&](double v) { return v > 0.0 && v >= lf.kappa * vmax; });
                if (vmax > 0.0 && !signed_in_support) {
                    ++counters.indep_exchange_no_leaver;
                }
            }
            return pk;
        }
        if (!(std::abs(pk.sigma) <= detail::kDenseDualJumpCap * lam_inf)) {
            // Later members in ratio order carry larger ratios: the cap refuses them too.
            ++counters.indep_dual_jump_refusals;
            pk.found = false;
            return pk;
        }
        if (tries > 0) {
            ++counters.indep_exchange_retries;
        }
        if (dense.exchange_retest(qp, pk.j_is_ineq, pk.j, is_ineq, idx, counters, degraded)) {
            return pk;
        }
        ++counters.indep_exchange_retest_refusals;
        if (++tries >= detail::kDenseExchangeTries) {
            pk.found = false;
            return pk;
        }
        lf.excluded.emplace_back(pk.j_is_ineq, pk.j);
        tried.emplace_back(pk.j_is_ineq, pk.j);
    }
}

void QpEngine::commit_exchange_band(detail::BandState &band, QpCounters &counters,
                                    const ExchangePick &pick, BlockKind kind, Index block_idx) {
    if (pick.found && band.enabled) {
        detail::band_exchange_commit(band, counters, pick.leaver_e, pick.leaver_phi,
                                     kind == BlockKind::kIneq, block_idx);
    }
}

bool QpEngine::blocker_implied_by_face(const QpProblem &qp, const WorkingSet &ws, const Vec &shift,
                                       const Vec &x, const Vec &p, const detail::DepTest &t,
                                       const ExchangePick &pick, bool is_ineq, Index idx,
                                       double row_scale, const QpOptions &opts) {
    if (t.verdict != detail::DepVerdict::kDependent || !(t.rho <= detail::kDepTol) ||
        pick.shifted_coeff || (is_ineq && shift(idx) > 0.0)) {
        return false;
    }
    // The representation's residual r (||r|| = rho ||a||, on free columns)
    // moves the face value by r^T (x + p).
    double free_sq = 0.0;
    for (Index i = 0; i < qp.n(); ++i) {
        if (ws.bound_state()[static_cast<std::size_t>(i)] == BoundState::kFree) {
            const double xf = x(i) + p(i); // the face point x + p
            free_sq += xf * xf;
        }
    }
    const double a_norm = is_ineq ? qp.Ai.row(idx).norm() : 1.0;
    return pick.g + t.rho * a_norm * std::sqrt(free_sq) <= opts.feasibility_tol * row_scale;
}

double QpEngine::implied_leak_allowance(const QpProblem &qp, const WorkingSet &ws,
                                        const ExchangePick &pick, const Vec &x,
                                        const Vec &ai_row_norm1, const Vec &ae_row_norm1,
                                        const Vec &lambda_e, const Vec &lambda_i, const Vec &z,
                                        bool border_path, double row_scale, const QpOptions &opts) {
    // Each member's absorbency is its OWN footprint, min(dual_mu * |lambda_k|,
    // kInfeasibilityMarginFactor * kInfeasibilityAbsorbTol * scale_k), floored at
    // feas_tol * scale_k: the regularization leak, capped at the exit's structural band
    // (walk_engine.h, THE LEAK BUDGET). row_tolerance()'s own cap is the absorb tolerance
    // alone; the band is the margin factor above it.
    const double xmag = x.lpNorm<Eigen::Infinity>();
    const auto footprint = [&](double scale, double lambda) {
        return std::max(
            opts.feasibility_tol * scale,
            std::min(opts.dual_regularization * std::abs(lambda),
                     detail::kInfeasibilityMarginFactor * detail::kInfeasibilityAbsorbTol * scale));
    };
    double leak = 0.0;
    if (border_path) {
        // The border path's pin border carries -dual_mu (add_border(pin_variable, -dual_mu)),
        // so a pin leaks dual_mu |z_i| there; the eliminated path holds pins exactly. Capped
        // like the rows' (a pin's scale is max(1, ||x||inf)): left uncapped, a slack pin's
        // O(1e8) multiplier at dual_mu 1e-4 would absorb a violation of 15 (T6b HIGH).
        const double pin_scale = std::max(1.0, xmag);
        for (Index i = 0; i < qp.n(); ++i) {
            if (pick.v_pin(i) != 0.0) {
                leak += std::abs(pick.v_pin(i)) * footprint(pin_scale, z(i));
            }
        }
    }
    for (Index j = 0; j < qp.me(); ++j) {
        if (pick.v_e(j) != 0.0) {
            const double scale = std::max({1.0, std::abs(qp.be(j)), ae_row_norm1(j) * xmag});
            leak += std::abs(pick.v_e(j)) * footprint(scale, lambda_e(j));
        }
    }
    const std::vector<Index> &aw = ws.active_ineq();
    for (std::size_t k = 0; k < aw.size(); ++k) {
        const double v = pick.v_w(static_cast<Index>(k));
        if (v != 0.0) {
            const Index j = aw[k];
            const double scale = std::max({1.0, std::abs(qp.bi(j)), ai_row_norm1(j) * xmag});
            leak += std::abs(v) * footprint(scale, lambda_i(j));
        }
    }
    return std::max(opts.feasibility_tol * row_scale, leak);
}

bool QpEngine::verify_farkas(const QpProblem &qp, const WorkingSet &ws,
                             const detail::DepFactorView &view, const detail::DepTest &t,
                             const ExchangePick &pick, bool is_ineq, Index idx, double row_scale,
                             const QpOptions &opts, QpFarkasCertificate &cert,
                             Index &solves) const {
    const Index n = qp.n();
    const std::vector<Index> &aw = ws.active_ineq();
    cert = QpFarkasCertificate{};
    cert.present = true;
    cert.blocker_is_ineq = is_ineq;
    cert.blocker = idx;
    cert.sign = pick.sign;
    Vec c = Vec::Zero(n);
    if (is_ineq) {
        c = qp.Ai.row(idx).transpose();
    } else {
        c(idx) = 1.0; // unoriented, as the dependency test saw it
    }
    // The multipliers, refined mu-free (S25'); rho == 0 is exact already.
    const bool refine = view.usable() && t.rho > 0.0;
    const detail::DepTest rt =
        refine ? detail::certificate_coefficients(qp, ws, view, c, opts) : detail::DepTest{};
    solves += refine ? rt.solves : 0;
    Vec v_e = refine ? rt.v_e : t.v_e;
    Vec v_w = refine ? rt.v_w : t.v_w;
    const double sign = pick.sign;
    const auto oriented_yi = [&](const Vec &vw) {
        Vec yi = Vec::Zero(qp.mi());
        for (std::size_t k = 0; k < aw.size(); ++k) {
            yi(aw[k]) = std::min(sign * vw(static_cast<Index>(k)), 0.0);
        }
        return yi;
    };
    // The same values on aw's positions (detail::RowSubset: A_W^T at O(nnz(A_W))).
    const auto oriented_yw = [&](const Vec &vw) {
        Vec yw(static_cast<Index>(aw.size()));
        for (std::size_t k = 0; k < aw.size(); ++k) {
            yw(static_cast<Index>(k)) = std::min(sign * vw(static_cast<Index>(k)), 0.0);
        }
        return yw;
    };
    const detail::RowSubset rows_w(qp.Ai, aw);
    // sum of box_part^2 over coordinates with no finite bound on the needed side.
    const auto open_sq = [&](const Vec &ve, const Vec &vw) {
        Vec b = sign * c;
        if (qp.me() > 0) {
            b -= qp.Ae.transpose() * Vec(sign * ve);
        }
        if (qp.mi() > 0) {
            rows_w.add_t(b, oriented_yw(vw), /*subtract=*/true);
        }
        double sq = 0.0;
        for (Index i = 0; i < n; ++i) {
            const double bound = b(i) > 0.0 ? qp.lower(i) : qp.upper(i);
            if (b(i) != 0.0 && !(std::abs(bound) < qp.infinite_bound)) {
                sq += b(i) * b(i);
            }
        }
        return sq;
    };
    // A single-row dependency (one member's scaled coefficient above
    // kDepCoeffTol of the largest): its EXACT coefficient, c's least-squares
    // fit on that row over the free columns, kept when it lowers the residual
    // (S25'; the refinement's contraction is ~ mu ||H|| / ||a||^2 per step,
    // slow on a short row).
    {
        const auto &bs = ws.bound_state();
        double smax = 0.0;
        for (Index r = 0; r < qp.me(); ++r) {
            smax = std::max(smax, std::abs(v_e(r)) * qp.Ae.row(r).norm());
        }
        for (std::size_t k = 0; k < aw.size(); ++k) {
            smax = std::max(smax, std::abs(v_w(static_cast<Index>(k))) * qp.Ai.row(aw[k]).norm());
        }
        Index count = 0;
        bool one_eq = false;
        Index one = -1;
        for (Index r = 0; r < qp.me(); ++r) {
            if (std::abs(v_e(r)) * qp.Ae.row(r).norm() > detail::kDepCoeffTol * smax) {
                ++count;
                one_eq = true;
                one = r;
            }
        }
        for (std::size_t k = 0; k < aw.size(); ++k) {
            const auto kk = static_cast<Index>(k);
            if (std::abs(v_w(kk)) * qp.Ai.row(aw[k]).norm() > detail::kDepCoeffTol * smax) {
                ++count;
                one_eq = false;
                one = kk;
            }
        }
        if (smax > 0.0 && count == 1) {
            const Vec row = one_eq ? Vec(qp.Ae.row(one).transpose())
                                   : Vec(qp.Ai.row(aw[static_cast<std::size_t>(one)]).transpose());
            double ac = 0.0;
            double aa = 0.0;
            for (Index i = 0; i < n; ++i) {
                if (bs[static_cast<std::size_t>(i)] == BoundState::kFree) {
                    ac += row(i) * c(i);
                    aa += row(i) * row(i);
                }
            }
            if (aa > 0.0) {
                Vec e_exact = Vec::Zero(qp.me());
                Vec w_exact = Vec::Zero(static_cast<Index>(aw.size()));
                (one_eq ? e_exact : w_exact)(one) = ac / aa;
                if (open_sq(e_exact, w_exact) < open_sq(v_e, v_w)) {
                    v_e = std::move(e_exact);
                    v_w = std::move(w_exact);
                }
            }
        }
    }
    c *= sign;
    cert.y_e = sign * v_e;
    cert.y_i = oriented_yi(v_w);
    // The rounding floor (kCertExactKappa): ||y||_1 with c's unit coefficient,
    // max_k ||a_k|| over c and the rows the certificate uses, m = me + |W|.
    double y1 = 1.0 + cert.y_e.lpNorm<1>() + cert.y_i.lpNorm<1>();
    double amax = c.norm();
    for (Index r = 0; r < qp.me(); ++r) {
        if (cert.y_e(r) != 0.0) {
            amax = std::max(amax, qp.Ae.row(r).norm());
        }
    }
    for (const Index r : aw) {
        if (cert.y_i(r) != 0.0) {
            amax = std::max(amax, qp.Ai.row(r).norm());
        }
    }
    cert.exact_tol = detail::kCertExactKappa *
                     static_cast<double>(n + qp.me() + static_cast<Index>(aw.size())) *
                     std::numeric_limits<double>::epsilon() * y1 * amax;
    cert.box_part = c;
    double implied = 0.0;
    if (qp.me() > 0) {
        cert.box_part -= qp.Ae.transpose() * cert.y_e;
        implied += cert.y_e.dot(qp.be);
    }
    if (qp.mi() > 0) {
        rows_w.add_t(cert.box_part, oriented_yw(v_w), /*subtract=*/true);
        implied += cert.y_i.dot(qp.bi);
    }
    // A box_part entry on a coordinate with no finite bound on its side is
    // the dependency residual (a dependent test accepted rho <= kDepTol): at
    // or below kDepTol * ||c|| it is dropped and its norm kept in `residual`;
    // above it the certificate needs an infinite bound and fails. A dropped
    // entry above the rounding floor (exact_tol) makes the certificate
    // TOLERANCED -- a proof for the QP with that coefficient zeroed, not for
    // this one -- and the caller ends it kNumericalError, not kInfeasible.
    const double drop_tol = detail::kDepTol * c.norm();
    double dropped_sq = 0.0;
    for (Index i = 0; i < n; ++i) {
        const double b = cert.box_part(i);
        if (b == 0.0) {
            continue;
        }
        const double bound = b > 0.0 ? qp.lower(i) : qp.upper(i);
        if (!(std::abs(bound) < qp.infinite_bound)) {
            if (std::abs(b) <= drop_tol) {
                dropped_sq += b * b;
                continue;
            }
            implied = -std::numeric_limits<double>::infinity();
            break;
        }
        implied += b * bound;
    }
    cert.residual = std::sqrt(dropped_sq);
    cert.implied = implied;
    cert.limit = is_ineq ? qp.bi(idx) : (pick.sign > 0.0 ? qp.upper(idx) : -qp.lower(idx));
    cert.margin = detail::kInfeasibilityMarginFactor * row_tolerance(row_scale, 0.0, opts);
    const bool verified = std::isfinite(implied) && implied - cert.limit > cert.margin;
    if (!verified) {
        cert = QpFarkasCertificate{};
    }
    return verified;
}

bool QpEngine::farkas_certifies(const QpProblem &qp, const Vec &x, const Vec &ai_row_norm1,
                                const Vec &ae_row_norm1, const QpOptions &opts, const Vec &y_e,
                                const Vec &y_i_raw) const {
    static constexpr double kInf = std::numeric_limits<double>::infinity();
    const Index n = qp.n();
    const double gamma = detail::kCertExactKappa * static_cast<double>(n + qp.me() + qp.mi()) *
                         std::numeric_limits<double>::epsilon();
    const double xmag = x.lpNorm<Eigen::Infinity>();
    const Vec y_i = y_i_raw.cwiseMax(0.0);
    Vec w = Vec::Zero(n);
    Vec w_abs = Vec::Zero(n);
    double yb = 0.0;
    double yb_abs = 0.0;
    double margin = 0.0;
    if (qp.me() > 0) {
        w += qp.Ae.transpose() * y_e;
        w_abs += qp.Ae.cwiseAbs().transpose() * y_e.cwiseAbs();
        yb += y_e.dot(qp.be);
        yb_abs += y_e.cwiseAbs().dot(qp.be.cwiseAbs());
        for (Index j = 0; j < qp.me(); ++j) {
            const double rs = std::max({1.0, std::abs(qp.be(j)), ae_row_norm1(j) * xmag});
            margin += std::abs(y_e(j)) * row_tolerance(rs, 0.0, opts);
        }
    }
    if (qp.mi() > 0) {
        w += qp.Ai.transpose() * y_i;
        w_abs += qp.Ai.cwiseAbs().transpose() * y_i;
        yb += y_i.dot(qp.bi);
        yb_abs += y_i.dot(qp.bi.cwiseAbs());
        for (Index j = 0; j < qp.mi(); ++j) {
            if (y_i(j) != 0.0) {
                const double rs = std::max({1.0, std::abs(qp.bi(j)), ai_row_norm1(j) * xmag});
                margin += y_i(j) * row_tolerance(rs, 0.0, opts);
            }
        }
    }
    if (!(margin < kInf)) {
        return false;
    }
    // min of w_i x_i over w_i in [w - e, w + e] and x_i in the box: the corners. Every feasible x
    // has w'x <= y'b, so the QP is infeasible when min w'x > y'b, and that minimum must be FINITE:
    // w_i > 0 needs l_i finite, w_i < 0 needs u_i finite. A computed interval that contains zero
    // does not prove the exact coefficient zero, and any nonzero exact w_i on an unbounded side
    // makes the minimum -inf (a feasible QP can be rescued by a large x_i there): an unbounded
    // needed side is never excused by a rounding bound.
    //
    // EVERY column with an unbounded side (either bound at or beyond infinite_bound) has its
    // coefficient evaluated EXACTLY (ExactSum: error-free products, nonoverlapping expansion),
    // selected structurally and never by the rounded w_abs, which underflows to zero on products
    // far below the double range while the exact w_i is nonzero. A column is "touched" when at
    // least one product a_ij y_i has both factors nonzero; an untouched column is exactly zero.
    // Exact w_i == 0 contributes nothing and carries no error term; exact w_i > 0 with l_i
    // infinite, or < 0 with u_i infinite, rejects; a nonzero exact w_i on a finite needed side
    // keeps the interval, clipped to the exact sign's side. When exactness is refused (non-finite
    // term, product below 2^-960) on a column with an unbounded side the certificate is REJECTED:
    // the rounded interval is not evidence there (it can be exactly {0} while the exact w_i is
    // not). Columns bounded on both sides keep the interval rule.
    std::vector<Index> exact_cols;
    for (Index i = 0; i < n; ++i) {
        if (!(std::abs(qp.lower(i)) < qp.infinite_bound) ||
            !(std::abs(qp.upper(i)) < qp.infinite_bound)) {
            exact_cols.push_back(i);
        }
    }
    std::vector<detail::ExactSign> exact_sign; // sized only when some column has an unbounded side
    if (!exact_cols.empty()) {
        exact_sign.assign(static_cast<std::size_t>(n), detail::ExactSign::kRefused);
        std::vector<Index> slot(static_cast<std::size_t>(n), -1);
        for (std::size_t k = 0; k < exact_cols.size(); ++k) {
            slot[static_cast<std::size_t>(exact_cols[k])] = static_cast<Index>(k);
        }
        std::vector<detail::ExactSum> sums(exact_cols.size());
        const auto accumulate = [&](const SpMatRM &a, const Vec &y) {
            for (Index r = 0; r < a.outerSize(); ++r) {
                const double yr = y(r);
                if (yr == 0.0) {
                    continue;
                }
                for (SpMatRM::InnerIterator it(a, r); it; ++it) {
                    const Index k = slot[static_cast<std::size_t>(it.col())];
                    if (k >= 0) {
                        sums[static_cast<std::size_t>(k)].add_product(it.value(), yr);
                    }
                }
            }
        };
        if (qp.me() > 0) {
            accumulate(qp.Ae, y_e);
        }
        if (qp.mi() > 0) {
            accumulate(qp.Ai, y_i);
        }
        for (std::size_t k = 0; k < exact_cols.size(); ++k) {
            exact_sign[static_cast<std::size_t>(exact_cols[k])] = sums[k].sign();
        }
    }
    double box_min = 0.0;
    double box_abs = 0.0;
    for (Index i = 0; i < n; ++i) {
        const double lo = qp.lower(i);
        const double up = qp.upper(i);
        const bool lo_inf = !(std::abs(lo) < qp.infinite_bound);
        const bool up_inf = !(std::abs(up) < qp.infinite_bound);
        double e = gamma * w_abs(i);
        double w_lo = w(i) - e;
        double w_hi = w(i) + e;
        const detail::ExactSign xs = (lo_inf || up_inf)
                                         ? exact_sign[static_cast<std::size_t>(i)]
                                         : detail::ExactSign::kRefused; // bounded: interval rule
        if ((lo_inf || up_inf) && xs == detail::ExactSign::kRefused) {
            return false; // exactness refused on an unbounded side: no certificate
        }
        if (xs == detail::ExactSign::kZero) {
            continue; // the exact coefficient is zero: no term, no error term
        }
        if (xs == detail::ExactSign::kPositive) {
            if (lo_inf || !(w_hi > 0.0)) {
                return false;
            }
            w_lo = std::max(w_lo, 0.0);
        } else if (xs == detail::ExactSign::kNegative) {
            if (up_inf || !(w_lo < 0.0)) {
                return false;
            }
            w_hi = std::min(w_hi, 0.0);
        }
        const auto corner = [](double wv, double b, bool b_inf, double b_sign) {
            if (wv == 0.0) {
                return 0.0;
            }
            if (b_inf) {
                return (wv > 0.0) == (b_sign > 0.0) ? kInf : -kInf;
            }
            return wv * b;
        };
        const double t = std::min({corner(w_lo, lo, lo_inf, -1.0), corner(w_lo, up, up_inf, 1.0),
                                   corner(w_hi, lo, lo_inf, -1.0), corner(w_hi, up, up_inf, 1.0)});
        if (!(t > -kInf)) {
            return false;
        }
        box_min += t;
        box_abs += std::abs(t);
    }
    const double floor = gamma * (box_abs + yb_abs);
    return std::isfinite(box_min) &&
           box_min - yb > floor + detail::kInfeasibilityMarginFactor * margin;
}

bool QpEngine::verify_near_dependency_farkas(const QpProblem &qp, const WorkingSet &ws,
                                             const Vec &x, const Vec &ai_row_norm1,
                                             const Vec &ae_row_norm1, const ExchangePick &pick,
                                             bool is_ineq, Index idx, double row_scale,
                                             const QpOptions &opts,
                                             QpFarkasCertificate &cert) const {
    const Index n = qp.n();
    const std::vector<Index> &aw = ws.active_ineq();
    cert = QpFarkasCertificate{};
    if (pick.v_e.size() != qp.me() || pick.v_w.size() != static_cast<Index>(aw.size()) ||
        (is_ineq && pick.sign != 1.0)) {
        return false; // no coefficients (a refused test), or an unoriented row: nothing to read
    }
    // The Farkas vector (farkas_certifies's convention: y_e free, y_i >= 0, w = A'y, infeasible
    // iff min_box w'x > y'b beyond the margin). The oriented dependency reads
    // c ~ Ae'v_e + sum_k v_w(k) a_k + sum pins, c'x <= d the blocker; c'x - v_e'Ae x - (the
    // negative-coefficient members) is then the residual row, and y = (-v_e, -min(v_w, 0), 1 on a
    // blocker row) aggregates exactly that. A positive coefficient (a would-be leaver, below the
    // support or refused) is not sign-valid and stays in w, read over the box with the residual.
    Vec y_e = qp.me() > 0 ? Vec(-pick.v_e) : Vec::Zero(0);
    Vec y_i = Vec::Zero(qp.mi());
    for (std::size_t k = 0; k < aw.size(); ++k) {
        y_i(aw[k]) = std::max(-pick.v_w(static_cast<Index>(k)), 0.0);
    }
    if (is_ineq) {
        y_i(idx) += 1.0;
    }
    if (!y_e.allFinite() || !y_i.allFinite() ||
        !farkas_certifies(qp, x, ai_row_norm1, ae_row_norm1, opts, y_e, y_i)) {
        return false;
    }
    // The certificate in verify_farkas's convention, for QpSolution::farkas (blocker-shaped):
    // y_e = v_e, y_i = min(v_w, 0) on the members, box_part = c - Ae'y_e - Ai'y_i over the box.
    cert.present = true;
    cert.blocker_is_ineq = is_ineq;
    cert.blocker = idx;
    cert.sign = pick.sign;
    cert.y_e = pick.v_e;
    cert.y_i = Vec::Zero(qp.mi());
    for (std::size_t k = 0; k < aw.size(); ++k) {
        cert.y_i(aw[k]) = std::min(pick.v_w(static_cast<Index>(k)), 0.0);
    }
    Vec c = Vec::Zero(n);
    if (is_ineq) {
        c = qp.Ai.row(idx).transpose();
    } else {
        c(idx) = pick.sign;
    }
    cert.box_part = c;
    double implied = 0.0;
    if (qp.me() > 0) {
        cert.box_part -= qp.Ae.transpose() * cert.y_e;
        implied += cert.y_e.dot(qp.be);
    }
    if (qp.mi() > 0) {
        cert.box_part -= qp.Ai.transpose() * cert.y_i;
        implied += cert.y_i.dot(qp.bi);
    }
    for (Index i = 0; i < n; ++i) {
        const double b = cert.box_part(i);
        const double bound = b > 0.0 ? qp.lower(i) : qp.upper(i);
        if (b != 0.0 && std::abs(bound) < qp.infinite_bound) {
            implied += b * bound; // an unbounded side carries an exact zero (certified above)
        }
    }
    cert.implied = implied;
    cert.limit = is_ineq ? qp.bi(idx) : (pick.sign > 0.0 ? qp.upper(idx) : -qp.lower(idx));
    cert.margin = detail::kInfeasibilityMarginFactor * row_tolerance(row_scale, 0.0, opts);
    cert.residual = 0.0; // nothing dropped: the residual was read over the box
    cert.exact_tol = 0.0;
    return true;
}

bool QpEngine::verify_terminal_farkas(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                      const Vec &ai_row_norm1, const Vec &ae_row_norm1,
                                      const detail::DepFactorView &view, QpCounters &counters,
                                      const QpOptions &opts) const {
    const auto certifies = [&](const Vec &y_e, const Vec &y_i_raw) {
        return farkas_certifies(qp, x, ai_row_norm1, ae_row_norm1, opts, y_e, y_i_raw);
    };
    // The residual at x: a min-violation point's own certificate (gap ||r||^2).
    {
        const Vec y_e = qp.me() > 0 ? Vec(qp.Ae * x - qp.be) : Vec::Zero(0);
        const Vec y_i = qp.mi() > 0 ? Vec((qp.Ai * x - qp.bi).cwiseMax(0.0)) : Vec::Zero(0);
        if (y_e.allFinite() && y_i.allFinite() && certifies(y_e, y_i)) {
            return true;
        }
    }
    if (view.usable()) {
        return detail::terminal_null_direction(qp, ws, view, x, opts, certifies,
                                               counters.dep_test_solves);
    }
    // The pass's factor no longer holds for ws: a local eliminated factor of it (the saddle
    // exit's pattern).
    detail::KktFactor own(threads_, dense_policy_);
    EliminatedFace own_face;
    detail::InertiaVerdict v = detail::InertiaVerdict::kWrong;
    try {
        (void)eliminated_candidate(qp, ws, x, own, own_face, counters, v, opts);
    } catch (const std::runtime_error &) {
        return false;
    }
    if (!own_face.holds(ws, own)) {
        return false;
    }
    detail::DepFactorView own_view;
    own_view.eliminated = &own;
    return detail::terminal_null_direction(qp, ws, own_view, x, opts, certifies,
                                           counters.dep_test_solves);
}

QpEngine::PassOverScan::PassOverScan(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                     const Vec &Aix, const Vec &p, const detail::BandCtx *band,
                                     QpCounters *counters)
    : passed_ineq_(static_cast<std::size_t>(qp.mi()), 0),
      passed_bound_(static_cast<std::size_t>(qp.n()), 0) {
    constexpr double kInf = std::numeric_limits<double>::infinity();
    // R1a's band data is gathered only for a live (not read-only, budgeted) context.
    const bool banded = band != nullptr && band->state != nullptr && band->state->pick_ratio &&
                        !band->read_only && counters != nullptr;
    if (banded) {
        band_ = *band;
        band_counters_ = counters;
    }
    const double ftol = banded ? band->state->ftol : 0.0;
    const double xinf = banded ? band->x_inf : 0.0;
    if (qp.mi() > 0) {
        const Vec Aip = qp.Ai * p;
        for (Index j = 0; j < qp.mi(); ++j) {
            if (in_working(ws, j) || Aip(j) <= detail::kEngineDenomTol) {
                continue;
            }
            const double slack = std::max(0.0, qp.bi(j) - Aix(j));
            const double ratio = slack / Aip(j);
            if (ratio < kInf) { // the full scan's `ratio < best` never keeps an inf or NaN
                Candidate c{ratio, false, j};
                if (banded) {
                    c.slack = slack;
                    c.rate = Aip(j);
                    c.pivot = Aip(j) / std::max(qp.Ai.row(j).norm(), detail::kEngineDenomTol);
                    for (SpMatRM::InnerIterator it(qp.Ai, j); it; ++it) {
                        c.abs_ax += std::abs(it.value()) * std::abs(x(it.index()));
                        c.abs_ap += std::abs(it.value()) * std::abs(p(it.index()));
                        ++c.nnz;
                    }
                    c.delta =
                        detail::kBandKappaH * ftol *
                        std::max({1.0, std::abs(qp.bi(j)), (*band->state->ai_row_norm1)(j)*xinf});
                }
                cands_.push_back(c);
            }
        }
    }
    for (Index i = 0; i < qp.n(); ++i) {
        if (ws.bound_state()[static_cast<std::size_t>(i)] != BoundState::kFree) {
            continue;
        }
        double ratio = kInf;
        double slack = 0.0;
        double bound = 0.0;
        if (p(i) > detail::kEngineDenomTol && qp.upper(i) < qp.infinite_bound) {
            ratio = std::max(0.0, qp.upper(i) - x(i)) / p(i);
            slack = std::max(0.0, qp.upper(i) - x(i));
            bound = qp.upper(i);
        } else if (p(i) < -detail::kEngineDenomTol && qp.lower(i) > -qp.infinite_bound) {
            ratio = std::min(0.0, qp.lower(i) - x(i)) / p(i);
            slack = std::max(0.0, x(i) - qp.lower(i));
            bound = qp.lower(i);
        }
        if (ratio < kInf) {
            Candidate c{ratio, true, i};
            if (banded) {
                c.slack = slack;
                c.rate = std::abs(p(i));
                c.pivot = std::abs(p(i));
                c.bound_value = bound;
                c.delta = detail::kBandKappaH * ftol *
                          std::min(std::max({1.0, std::abs(bound), xinf}),
                                   band->state->colcap[static_cast<std::size_t>(i)]);
            }
            cands_.push_back(c);
        }
    }
    // (ratio, rows before bounds, index): the full scan visits rows then bounds,
    // each ascending, and keeps the first strict minimum it meets.
    std::sort(cands_.begin(), cands_.end(), [](const Candidate &a, const Candidate &b) {
        if (a.ratio != b.ratio) {
            return a.ratio < b.ratio;
        }
        if (a.bound != b.bound) {
            return !a.bound;
        }
        return a.idx < b.idx;
    });
    if (banded) {
        for (const Candidate &c : cands_) {
            band_gap_max_ = std::max(band_gap_max_, c.delta / c.rate);
        }
    }
}

void QpEngine::PassOverScan::pass(bool is_ineq, Index idx) {
    (is_ineq ? passed_ineq_ : passed_bound_)[static_cast<std::size_t>(idx)] = 1;
}

double QpEngine::PassOverScan::next(const Vec &p, BlockKind &kind, Index &block_idx,
                                    BoundState &block_state, bool cap_at_unit) {
    while (cur_ < cands_.size() && passed(cands_[cur_])) {
        ++cur_;
    }
    double best = std::numeric_limits<double>::infinity();
    kind = BlockKind::kNone;
    if (cur_ < cands_.size()) {
        const Candidate &c = cands_[cur_];
        best = c.ratio;
        block_idx = c.idx;
        if (c.bound) {
            kind = BlockKind::kBound;
            block_state =
                p(c.idx) > detail::kEngineDenomTol ? BoundState::kAtUpper : BoundState::kAtLower;
        } else {
            kind = BlockKind::kIneq;
        }
        // QPD R1a: the same second pass over the unpassed candidates (the shared helpers decide the
        // band and the pick), the step still the unrelaxed minimum's.
        detail::BandState *st = band_.state;
        if (st != nullptr && st->pick_ratio && !st->exhausted && st->budget > 0 &&
            !(cap_at_unit && best > 1.0)) {
            std::vector<detail::BandTie> ties;
            std::vector<const Candidate *> picked;
            // Candidates are sorted by ratio, so the scan ends where no later candidate can still
            // satisfy rho = slack - best * rate <= delta.
            for (std::size_t k = cur_; k < cands_.size(); ++k) {
                const Candidate &d = cands_[k];
                if (d.ratio > best + band_gap_max_) {
                    break;
                }
                if (passed(d)) {
                    continue;
                }
                const double rho = std::max(0.0, d.slack - best * d.rate);
                if (k != cur_ && !(rho <= d.delta)) {
                    continue;
                }
                ties.push_back({d.bound, d.idx, d.pivot});
                picked.push_back(&d);
            }
            // The fixed key order: rows before bounds, each ascending.
            std::vector<std::size_t> order(ties.size());
            for (std::size_t k = 0; k < order.size(); ++k) {
                order[k] = k;
            }
            std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
                if (ties[a].bound != ties[b].bound) {
                    return !ties[a].bound;
                }
                return ties[a].idx < ties[b].idx;
            });
            std::vector<detail::BandTie> keyed;
            keyed.reserve(ties.size());
            for (const std::size_t k : order) {
                keyed.push_back(ties[k]);
            }
            const std::size_t kk = order[detail::band_pick_ties(keyed, detail::kBandEta)];
            const Candidate &pick = *picked[kk];
            if (ties.size() > 1) {
                ++band_counters_->ratio_band_ties;
            }
            const double rho = std::max(0.0, pick.slack - best * pick.rate);
            detail::BandState::Last note;
            note.repicked = &pick != &c;
            note.is_ineq = !pick.bound;
            note.idx = pick.idx;
            note.rho = rho;
            note.phi = detail::band_phi(pick.slack, best * pick.rate);
            if (&pick != &c) {
                // QPD-A1: the residual's evaluation error beyond phi, for the re-pick only.
                note.eval =
                    pick.bound
                        ? detail::band_bound_eval_error(pick.bound_value, pick.slack, best)
                        : detail::band_row_eval_error(pick.nnz, pick.abs_ax, best, pick.abs_ap,
                                                      (*st->ai_row_norm1)(pick.idx));
            }
            st->notes.push_back(note);
            if (&pick != &c) {
                ++band_counters_->ratio_band_repicks;
                block_idx = pick.idx;
                if (pick.bound) {
                    kind = BlockKind::kBound;
                    block_state = p(pick.idx) > detail::kEngineDenomTol ? BoundState::kAtUpper
                                                                        : BoundState::kAtLower;
                } else {
                    kind = BlockKind::kIneq;
                }
            }
        }
    }
    if (!cap_at_unit) {
        return best; // infinite exactly when kind == kNone
    }
    if (kind != BlockKind::kNone && best > 1.0 + detail::kEngineStepTieTol) {
        kind = BlockKind::kNone;
    }
    return std::min(1.0, best);
}

bool QpEngine::rebuild_would_be_noop(const WorkingSet &ws, const BorderState &border) {
    // A rebuild that takes a pending platform retake (kkt_factor.h, THE BORDER
    // PATH) refactors K0 on another session: never the no-op the latch is for.
    if (border.kkt.rebuild_pending) {
        return false;
    }
    if (ws.active_ineq() != border.k0_rows) {
        return false;
    }
    return std::all_of(border.ledger.begin(), border.ledger.end(), [](const BorderLedgerEntry &e) {
        return e.kind == BorderLedgerEntry::Kind::kVarPin;
    });
}

bool detail::latch_still_holds(const WorkingSet &ws, BorderState &border, QpCounters &counters,
                               Index schur_cap) {
    const Index pinned = ws.n() - ws.num_free();
    if (pinned > schur_cap) {
        return true;
    }
    if (border.latch_reason == LatchReason::kCap) {
        return false;
    }
    // A conditioning latch read off a stack the walk had only updated: its C carries the update
    // history (the border order and the drop/add arithmetic) a rebuild does not, so it is first
    // verified on a rebuilt one -- the release the reason-blind latch made at every pass.
    if (!border.latch_rebuilt) {
        return false;
    }
    // Another K0 (its rows) borders another C.
    if (ws.active_ineq() != border.latch_rows) {
        return false;
    }
    // A culprit gone may take an extreme eigenvalue with it (heuristic at kLatchCulpritFrac; an
    // arrival can cure even an indefinite C; the mild rule and the entry bound cover the miss).
    const std::vector<BoundState> &bs = ws.bound_state();
    for (const Index i : border.latch_culprits) {
        if (bs[static_cast<std::size_t>(i)] == BoundState::kFree) {
            return false;
        }
    }
    Index stayed = 0;
    for (const Index i : border.latch_pins) {
        if (bs[static_cast<std::size_t>(i)] != BoundState::kFree) {
            ++stayed;
        }
    }
    const bool arrived = pinned > stayed;
    const bool departed = stayed < static_cast<Index>(border.latch_pins.size());
    // A MILD latch's estimate sits near the limit, where any change of the pin set can carry it
    // under: re-test at every change, as the reason-blind latch did.
    if ((arrived || departed) && border.latch_mild) {
        return false;
    }
    // The very set the latch was taken on re-forms the identical C; any other set counts
    // towards the bound.
    const bool same_set = !arrived && !departed;
    if (!same_set && ++border.latch_changed_entries >= kLatchChangedEntries) {
        return false;
    }
    ++counters.border_latch_holds;
    return true;
}

void detail::take_latch(const WorkingSet &ws, BorderState &border, QpCounters &counters,
                        const QpOptions &opts, bool rebuilt) {
    border.latched = true;
    border.latch_rebuilt = rebuilt;
    border.latch_changed_entries = 0;
    const Index pinned = ws.n() - ws.num_free();
    if (pinned > opts.max_schur_border_dimension) {
        border.latch_reason = LatchReason::kCap;
        ++counters.border_latches_cap;
        return;
    }
    border.latch_reason = LatchReason::kConditioning;
    ++counters.border_latches_conditioning;
    // A latch on an updated stack is released at the next entry (latch_still_holds), before it
    // reads any of the members below.
    if (!rebuilt) {
        return;
    }
    border.latch_pins.clear();
    const std::vector<BoundState> &bs = ws.bound_state();
    for (std::size_t i = 0; i < bs.size(); ++i) {
        if (bs[i] != BoundState::kFree) {
            border.latch_pins.push_back(static_cast<Index>(i));
        }
    }
    border.latch_rows = ws.active_ineq();
    // Whether this C is only MILDLY past its limit.
    border.latch_mild =
        border.schur.has_value() && !border.schur->nearly_singular() &&
        border.schur->cond_estimate() <= kLatchMildCondFactor * opts.schur_condition_max;
    // The culprits: the pins C's two extreme directions live on. Position k of a direction is
    // the k-th border, and every live border is a pin here (the latch is taken only where a
    // rebuild would be a no-op). A direction that cannot be read makes every pin a culprit.
    border.latch_culprits.clear();
    const auto borders = static_cast<Index>(border.ledger.size());
    const Vec lo = border.schur.has_value() ? border.schur->near_null_direction() : Vec();
    const Vec hi = border.schur.has_value() ? border.schur->dominant_direction() : Vec();
    if (lo.size() != borders || hi.size() != borders || borders == 0) {
        border.latch_culprits = border.latch_pins;
        return;
    }
    for (Index k = 0; k < borders; ++k) {
        if (std::abs(lo(k)) >= kLatchCulpritFrac || std::abs(hi(k)) >= kLatchCulpritFrac) {
            border.latch_culprits.push_back(border.ledger[static_cast<std::size_t>(k)].target);
        }
    }
    std::sort(border.latch_culprits.begin(), border.latch_culprits.end());
}

void QpEngine::rebuild_k0(const QpProblem &qp, const WorkingSet &ws, BorderState &border,
                          QpCounters &counters, const QpOptions &opts) const {
#ifdef HVEN_TESTING
    // The seam's record that K0 was FACTORIZED AFRESH on this pass, as opposed
    // to a retained K0 that only had borders synced onto it. One hook here
    // covers every call site the walk has.
    detail::testing::qp_walk_note_eqp(
        [](detail::testing::QpWalkEqpEvidence &s) { s.k0_rebuilt = true; });
#endif
    KktAssembly k0 = assemble_kkt_full(qp, ws, opts);
    std::vector<Index> k0_rows = ws.active_ineq();
    // The analysis decision (QpCounters::symbolic_analyses): decided BEFORE
    // the factorize, which is the only way to know whether THIS call is
    // about to pay the backend's symbolic analysis. TAKEN here and HANDED
    // to factorize_checked() rather than taken twice, so one factorization
    // costs one pattern hash at this layer (kkt_factor.h's
    // AnalysisDecision).
    const detail::AnalysisDecision analysis = detail::analysis_decision(border.kkt, k0.K);
    if (analysis.needed) {
        ++counters.symbolic_analyses;
    }
    {
        const detail::DenseTallyScope tally(
            border.kkt, counters.dense_factorizations, counters.dense_flagged_factorizations,
            counters.dense_singular_refactors, counters.dense_platform_retakes);
        const detail::RetakeTallyScope retakes(border.kkt, counters.sparse_scaled_retakes,
                                               counters.sparse_matched_retakes);
        detail::factorize_checked(
            border.kkt, k0.K, analysis,
            detail::DenseShiftSite{static_cast<Index>(k0.free_of_full.size())});
    }
    ++counters.factorizations;

    // Commit, against a factorization that already succeeded: the two
    // members assigned here are built from locals above, so their
    // allocations are still paid before the factorize and only the
    // (non-throwing) hand-over is deferred.
    border.k0 = std::move(k0);
    border.k0_rows = std::move(k0_rows);
    border.ledger.clear();
    // Constructed AFTER the factorization: add_border caches K0^-1 v
    // against whatever `border.kkt` currently holds. SchurComplement reads
    // only schur_cap/schur_cond_max from `opts` -- both unaffected by
    // QpSolveOverrides -- so passing `opts` rather than opts_ changes
    // nothing observable; it keeps one consistent options value.
    // The dense border factor takes this engine's thread count too (M6 W5
    // T8.8), so the walk's Schur updates run at the width the sparse factors
    // do rather than at whatever MKL's process default happens to be.
    border.schur.emplace(border.kkt, opts, threads_);
}

void QpEngine::sync_borders(const QpProblem &qp, const WorkingSet &ws, BorderState &border,
                            QpCounters &counters, const QpOptions &opts) const {
    const Index n = qp.n();
    const Index me = qp.me();
    const Index n0 = border.k0.K.rows();
    const std::vector<BoundState> &bs = ws.bound_state();
    std::vector<BorderLedgerEntry> &ledger = border.ledger;

    for (Index b = static_cast<Index>(ledger.size()) - 1; b >= 0; --b) {
        const BorderLedgerEntry &e = ledger[static_cast<std::size_t>(b)];
        bool live = true;
        switch (e.kind) {
        case BorderLedgerEntry::Kind::kVarPin:
            live = bs[static_cast<std::size_t>(e.target)] != BoundState::kFree;
            break;
        case BorderLedgerEntry::Kind::kRowDelete:
            // Re-activating a row K0 owns is the exact INVERSE of
            // deactivating it: drop the delete border and K0's own row
            // (with its own dual) is live again -- no add_ineq_row
            // duplicate of a row K0 already carries.
            live = !in_working(ws, border.k0_rows[static_cast<std::size_t>(e.target - me)]);
            break;
        case BorderLedgerEntry::Kind::kIneqRow:
            live = in_working(ws, e.target);
            break;
        }
        if (!live) {
            border.schur->drop_border(b);
            ledger.erase(ledger.begin() + static_cast<std::ptrdiff_t>(b));
            ++counters.schur_updates;
        }
    }

    // THE ADDS ARE ONE BATCH: each add is recorded, and the batch lands at the
    // end with one multi-right-hand-side K0 solve and one factorization
    // (SchurComplement::begin_batch, BATCHING). Nothing reads the stack between
    // two adds of this sync -- needs_refactorization() and the inertia are read
    // by border_solve_or_fall_back after it returns -- so the landed batch is
    // the state the per-add calls would have left. A throw is answered as the
    // per-add path answers it (end_batch's single-solve and factorization
    // replays), and the ledger is trimmed to the stack that survives: it is the
    // stack's prefix.
    SchurComplement &schur = *border.schur;
    schur.begin_batch();
    const auto close_batch = [&]() {
        try {
            schur.end_batch();
        } catch (...) {
            const auto kept = static_cast<std::size_t>(schur.dim());
            counters.schur_updates -=
                static_cast<decltype(counters.schur_updates)>(ledger.size() - kept);
            ledger.erase(ledger.begin() + static_cast<std::ptrdiff_t>(kept), ledger.end());
            throw;
        }
    };
    try {
        for (Index i = 0; i < n; ++i) {
            if (bs[static_cast<std::size_t>(i)] == BoundState::kFree ||
                has_border(ledger, BorderLedgerEntry::Kind::kVarPin, i)) {
                continue;
            }
            // RESERVE BEFORE THE SCHUR MUTATION, in all three add loops. The
            // ledger and the border stack are one structure kept in two
            // places, matched by add-order POSITION, so an add_border() that
            // succeeds followed by a ledger.push_back() that throws on its
            // growth allocation leaves a border the ledger cannot name --
            // undroppable forever, and shifting every later drop by one.
            // Reserving here puts the only throw AHEAD of the border stack
            // mutation. (The add_border side is closed in
            // schur_complement.h: a throwing add leaves the stack as it was.)
            ledger.reserve(ledger.size() + 1);
            border.schur->add_border(BorderOps::pin_variable(i, n0), -opts.dual_regularization);
            ledger.push_back({BorderLedgerEntry::Kind::kVarPin, i});
            ++counters.schur_updates;
        }
        for (std::size_t p = 0; p < border.k0_rows.size(); ++p) {
            const Index k = me + static_cast<Index>(p); // K0 constraint-row index
            if (in_working(ws, border.k0_rows[p]) ||
                has_border(ledger, BorderLedgerEntry::Kind::kRowDelete, k)) {
                continue;
            }
            ledger.reserve(ledger.size() + 1); // see the pin loop above
            border.schur->add_border(BorderOps::delete_k0_row(k, me, n, n0), 0.0);
            ledger.push_back({BorderLedgerEntry::Kind::kRowDelete, k});
            ++counters.schur_updates;
        }
        for (const Index row : ws.active_ineq()) {
            if (std::binary_search(border.k0_rows.begin(), border.k0_rows.end(), row) ||
                has_border(ledger, BorderLedgerEntry::Kind::kIneqRow, row)) {
                continue;
            }
            ledger.reserve(ledger.size() + 1); // see the pin loop above
            border.schur->add_border(BorderOps::add_ineq_row(qp, row, n0),
                                     -opts.dual_regularization);
            ledger.push_back({BorderLedgerEntry::Kind::kIneqRow, row});
            ++counters.schur_updates;
        }
    } catch (...) {
        const std::exception_ptr failure = std::current_exception();
        close_batch(); // its own throw, if any, is the one the per-add path raised first
        std::rethrow_exception(failure);
    }
    close_batch();
}

bool QpEngine::has_border(const std::vector<BorderLedgerEntry> &ledger,
                          BorderLedgerEntry::Kind kind, Index target) {
    return std::any_of(ledger.begin(), ledger.end(), [&](const BorderLedgerEntry &e) {
        return e.kind == kind && e.target == target;
    });
}

void QpEngine::price(const QpProblem &qp, const WorkingSet &ws, const EqpResult &eqp, Vec &lambda_e,
                     Vec &lambda_i, Vec &z) {
    lambda_e = eqp.lambda_e;
    lambda_i.setZero();
    const auto &aw = ws.active_ineq();
    for (std::size_t k = 0; k < aw.size(); ++k) {
        lambda_i(aw[k]) = eqp.lambda_w(static_cast<Index>(k));
    }

    Vec r = qp.H.selfadjointView<Eigen::Upper>() * eqp.x + qp.g;
    if (qp.me() > 0) {
        r += qp.Ae.transpose() * lambda_e;
    }
    if (qp.mi() > 0) {
        r += qp.Ai.transpose() * lambda_i;
    }
    z.setZero();
    for (Index i = 0; i < qp.n(); ++i) {
        if (ws.bound_state()[static_cast<std::size_t>(i)] != BoundState::kFree) {
            z(i) = r(i);
        }
    }
}

bool QpEngine::drop_worst(const QpProblem &qp, const Vec &shift, const Vec &lambda_i, const Vec &z,
                          WorkingSet &ws, DropRecord &dropped, QpCounters &counters,
                          const WalkSeen *pt, double *exempt_worst) const {
    // The zero-motion re-entry rule's filter: a drop-exempt member is no
    // candidate; its violation is reported for the exhaustion test.
    const auto exempt = [&](bool is_ineq, Index idx, double viol) {
        if (pt == nullptr || (pt_flags(*pt, is_ineq, idx) & kPtExempt) == 0) {
            return false;
        }
        // A drop this point already undid on ride_sign's veto does not count
        // toward exhaustion: its multiplier is below the slope's own resolution
        // (4c, THE FLAT FACE).
        if (exempt_worst != nullptr && (pt_flags(*pt, is_ineq, idx) & kPtNoise) == 0) {
            *exempt_worst = std::max(*exempt_worst, viol);
        }
        return true;
    };
    struct Candidate {
        bool is_ineq = false;
        Index idx = -1;
        double violation = 0.0;
        double angle = 0.0; // violation / ||constraint gradient||
    };

#ifdef HVEN_TESTING
    // M7 W2 M5, ARM A -- THE SCALED DROP TOLERANCE. M4c §4.2 read YORKNET's
    // whole recurrent tail as this file's own documented asymmetry firing: the
    // two tests below compare a GRADIENT RESIDUAL against `opt_tol`
    // ABSOLUTELY, while `free_block_stationarity` / `free_block_is_stationary`
    // one header away compare the same class of residual RELATIVELY and say
    // why in their own comment. Under the arm the two tests below become
    // `viol > opt_tol * scale`, with `scale` the value THAT function just
    // computed for this pass -- shared through the arm state, never
    // re-derived. Papers: GMW (1981) §8.3, N&W 2nd ed. §16.5, GMSW (1989) §2.
    //
    // THE GUARDS ARE ADDITIVE. Every production statement below is left token
    // for token as it was; the arm can only remove a candidate the absolute
    // test already admitted, and with the arm off no guard is evaluated at
    // all. The COUNT and the DECISION are the same call
    // (`QpDegeneracyArmState::admits`), asked at both sweeps, so the two can
    // neither diverge from each other nor disagree between the row block and
    // the bound block.
    using Adeg = detail::testing::QpDegeneracyArmState;
    const bool arm_a_on = Adeg::scaled_drop_on();
    const double arm_a_scale = arm_a_on ? Adeg::drop_scale() : 1.0;
    const double arm_a_tol = opts_.optimality_tol * arm_a_scale;
    const Index arm_a_refused_base = Adeg::scaled_candidates_refused;
    double arm_a_pass_max_ratio = 0.0;
#endif
    std::vector<Candidate> cands;
    for (Index row : ws.active_ineq()) {
        if (shift(row) > 0.0) {
            continue; // still being driven to feasibility; sign says nothing
        }
        const double viol = -lambda_i(row);
        if (viol <= opts_.optimality_tol || exempt(true, row, viol)) {
            continue;
        }
#ifdef HVEN_TESTING
        if (arm_a_on && !Adeg::admits(viol, arm_a_tol, arm_a_scale)) {
            arm_a_pass_max_ratio = std::max(arm_a_pass_max_ratio, viol / arm_a_scale);
            continue;
        }
#endif
        const double nrm = qp.Ai.row(row).norm();
        cands.push_back({true, row, viol, viol / std::max(nrm, detail::kEngineDenomTol)});
    }
    for (Index i = 0; i < qp.n(); ++i) {
        const BoundState st = ws.bound_state()[static_cast<std::size_t>(i)];
        double viol = 0.0;
        if (st == BoundState::kAtLower) {
            viol = -z(i);
        } else if (st == BoundState::kAtUpper) {
            viol = z(i);
        } else {
            continue; // kFree has no multiplier, kFixed is not sign-constrained
        }
        if (viol > opts_.optimality_tol && !exempt(false, i, viol)) {
#ifdef HVEN_TESTING
            if (arm_a_on && !Adeg::admits(viol, arm_a_tol, arm_a_scale)) {
                arm_a_pass_max_ratio = std::max(arm_a_pass_max_ratio, viol / arm_a_scale);
                continue;
            }
#endif
            cands.push_back({false, i, viol, viol}); // ||e_i|| == 1
        }
    }
#ifdef HVEN_TESTING
    // The arm's per-pass read-out, recorded whether or not an arm is armed:
    // an OFF trace carries the scale and the scaled tolerance the arm WOULD
    // have used, which is what makes an OFF/ON comparison a comparison of one
    // decision rather than of two differently instrumented runs. The refusal
    // COUNT is DIFFERENCED off the arm's own cumulative counter rather than
    // tallied a second time here, so a candidate can only be counted by the
    // call that refused it.
    {
        const Index refused_here = Adeg::scaled_candidates_refused - arm_a_refused_base;
        // `drop_prevented_by_scale` is the arm's whole claim on YORKNET: not
        // that a different constraint was released, but that the release did
        // not happen. It needs BOTH halves -- an empty candidate set AND at
        // least one refusal -- because an empty set with no refusal is simply
        // a KKT point.
        const bool prevented = cands.empty() && refused_here > 0;
        if (prevented) {
            ++Adeg::scaled_drops_prevented;
        }
        const double published = Adeg::stat_scale;
        detail::testing::qp_walk_note([&](detail::testing::QpWalkMinorRecord &r) {
            r.drop_scale = published;
            r.drop_scaled_tol = opts_.optimality_tol * published;
            r.drop_refused_by_scale = refused_here;
            if (refused_here > 0) {
                r.drop_max_refused_ratio = arm_a_pass_max_ratio;
            }
            r.drop_prevented_by_scale = prevented;
        });
    }
#endif
    if (cands.empty()) {
        return false;
    }

    // Dantzig: most negative multiplier; exact ties go to the largest
    // angle, then to the first candidate (inequalities before bounds,
    // both in ascending index order).
    double best_viol = 0.0;
    for (const auto &c : cands) {
        best_viol = std::max(best_viol, c.violation);
    }
    const double tie_window = best_viol * detail::kEngineDropTieTol;
    const Candidate *pick = nullptr;
    Index in_window = 0; // observation only -- see QpCounters::drop_ties
    for (const auto &c : cands) {
        if (c.violation < best_viol - tie_window) {
            continue;
        }
        ++in_window;
        if (pick == nullptr || c.angle > pick->angle) {
            pick = &c;
        }
    }
    if (in_window > 1) {
        ++counters.drop_ties; // observation only -- see QpCounters
    }
    // QPD R1b: the angle band. The window is unchanged; within it the pick is the first candidate
    // in the fixed key order (the order `cands` was built in) whose angle is within kBandEtaD of
    // the largest.
    if (opts_.degeneracy_drop_band && in_window > 1) {
        std::vector<const Candidate *> win;
        std::vector<double> angles;
        for (const auto &c : cands) {
            if (c.violation < best_viol - tie_window) {
                continue;
            }
            win.push_back(&c);
            angles.push_back(c.angle);
        }
        const Candidate *banded = win[detail::drop_band_pick(angles, detail::kBandEtaD)];
        if (banded != pick) {
            ++counters.drop_band_repicks;
            pick = banded;
        }
    }
    // THE CYCLE-PROOF MEMORY's least-index drop (walk_engine.h, section 4), armed by a solve's
    // first cycle event: the eligible member of smallest index, working rows before bounds.
    if (pt != nullptr && pt->cycle_least_index) {
        const Candidate *least = nullptr;
        for (const auto &c : cands) {
            if (least == nullptr || (c.is_ineq && !least->is_ineq) ||
                (c.is_ineq == least->is_ineq && c.idx < least->idx)) {
                least = &c;
            }
        }
        pick = least;
    }

#ifdef HVEN_TESTING
    // ARM L, the drop half. Bland, "New finite pivoting rules for the simplex
    // method", Mathematics of Operations Research 2 (1977) 103-107: fix ONE
    // total order on the constraint index set and always take the smallest
    // eligible index; a cycle would have to re-enter its own largest-index
    // constraint, which the rule forbids. The order need only be FIXED, which
    // is what licenses one order over two index spaces (inequality rows and
    // variable bounds).
    //
    // THE FORM THAT RUNS BY DEFAULT IS THE TIE-BREAK, not the least-index
    // choice: the order decides only among the Dantzig TIE WINDOW. That is
    // strictly weaker than the rule above, which needs the least index over the
    // whole eligible set; `lex_full_pricing` selects that stronger form and is
    // OFF by default. AND NEITHER FORM IS BLAND'S RULE (FIX ROUND 1, review
    // Important 3): the full-pricing form is a BLAND-STYLE ANALOGUE of the two
    // least-index choices, and Bland's finiteness theorem -- stated for a
    // simplex BASIS moving by a single pivot -- does NOT cover this walk, which
    // has a working set over two index spaces, an EQP re-solve and a snap every
    // minor, a negative-curvature ride and recovery branches. The gap is
    // declared in anti_cycling_arm.h and in the round's README; nothing here
    // is reported as a finiteness guarantee.
    if (detail::testing::QpAntiCycleArmState::lex_on()) {
        using Ac = detail::testing::QpAntiCycleArmState;
        const Candidate *lex = nullptr;
        Ac::LexKey best_key{};
        for (const auto &c : cands) {
            if (!Ac::params.lex_full_pricing && c.violation < best_viol - tie_window) {
                continue;
            }
            Ac::LexKey key{c.idx, 0, c.is_ineq ? 0 : 1};
            if (!c.is_ineq) {
                key.side = ws.bound_state()[static_cast<std::size_t>(c.idx)] == BoundState::kAtUpper
                               ? 1
                               : 0;
            }
            if (lex == nullptr || key < best_key) {
                lex = &c;
                best_key = key;
            }
        }
        if (lex != nullptr) {
            if (lex != pick) {
                ++Ac::lex_drop_switches;
            }
            pick = lex;
        }
    }

    // The seam's per-minor record of WHY this constraint left: the Dantzig
    // violation that picked it, the tolerance a candidate had to clear, the
    // best violation in the set, and the candidate/tie counts behind
    // QpCounters::drop_ties. Read-only -- nothing above or below depends on it.
    detail::testing::qp_walk_note([&](detail::testing::QpWalkMinorRecord &r) {
        r.drop_route = detail::testing::QpWalkDropRoute::kDantzig;
        r.block = pick->is_ineq ? detail::testing::QpWalkBlock::kIneq
                                : detail::testing::QpWalkBlock::kBound;
        r.block_index = pick->idx;
        if (!pick->is_ineq) {
            r.block_side = ws.bound_state()[static_cast<std::size_t>(pick->idx)];
            r.bound_gap = qp.upper(pick->idx) - qp.lower(pick->idx);
        }
        r.decision_multiplier = pick->violation;
        r.best_multiplier = best_viol;
        r.decision_tol = opts_.optimality_tol;
        r.drop_candidates = static_cast<Index>(cands.size());
        r.drop_tied = in_window;

        // THE CANDIDATE SET ITSELF (FIX-ROUND 1), largest violation first, up
        // to the record's fixed capacity. The Dantzig rule picks by violation
        // ALONE, with no regard for whether the post-drop subspace admits a
        // usable direction -- so which OTHER constraints it could have released
        // is a candidate cause, and the identities and violations are the part
        // of that observable WITHOUT the extra factorization a predicted
        // post-drop inertia would need. Sorted on a COPY of the indices:
        // `cands` itself is untouched and the pick above is already made.
        std::vector<std::size_t> order(cands.size());
        for (std::size_t k = 0; k < order.size(); ++k) {
            order[k] = k;
        }
        std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
            return cands[a].violation > cands[b].violation;
        });
        const std::size_t keep =
            std::min(order.size(), detail::testing::QpWalkMinorRecord::kMaxRecordedCandidates);
        for (std::size_t k = 0; k < keep; ++k) {
            const Candidate &c = cands[order[k]];
            detail::testing::QpWalkDropCandidate &slot = r.candidates[k];
            slot.block = c.is_ineq ? detail::testing::QpWalkBlock::kIneq
                                   : detail::testing::QpWalkBlock::kBound;
            slot.index = c.idx;
            slot.side =
                c.is_ineq ? BoundState::kFree : ws.bound_state()[static_cast<std::size_t>(c.idx)];
            slot.violation = c.violation;
        }
        r.candidates_recorded = static_cast<Index>(keep);
    });
    if (arm_a_on) {
        // Counted on the branch that KEEPS the drop, never before it: the
        // function returns `true` from here on, so a drop counted here is a
        // drop the arm made.
        ++Adeg::scaled_drops_made;
    }
#endif
    dropped = DropRecord{};
    dropped.active = true;
    dropped.is_ineq = pick->is_ineq;
    dropped.idx = pick->idx;
    dropped.violation = pick->violation;
    ++counters.ws_drops; // observation only -- see QpCounters
    if (!pick->is_ineq) {
        ++counters.ws_drops_bound;
    }
    if (pick->is_ineq) {
        ws.drop_ineq(pick->idx);
    } else {
        const auto si = static_cast<std::size_t>(pick->idx);
        dropped.from = ws.bound_state()[si];
        ws.bound_state()[si] = BoundState::kFree;
    }
    return true;
}

double QpEngine::dropped_directional(const QpProblem &qp, const DropRecord &dropped,
                                     const Vec &d) const {
    if (dropped.is_ineq) {
        return qp.Ai.row(dropped.idx).dot(d);
    }
    const double di = d(dropped.idx);
    return (dropped.from == BoundState::kAtUpper) ? di : -di;
}

bool QpEngine::ride_stays_in_working_set(const QpProblem &qp, const WorkingSet &ws,
                                         const Vec &p) const {
    const double pn = p.norm();
    for (Index j = 0; j < qp.me(); ++j) {
        if (std::abs(qp.Ae.row(j).dot(p)) > detail::kRideNullspaceTol * qp.Ae.row(j).norm() * pn) {
            return false;
        }
    }
    for (const Index row : ws.active_ineq()) {
        if (std::abs(qp.Ai.row(row).dot(p)) >
            detail::kRideNullspaceTol * qp.Ai.row(row).norm() * pn) {
            return false;
        }
    }
    for (Index i = 0; i < qp.n(); ++i) {
        if (ws.bound_state()[static_cast<std::size_t>(i)] != BoundState::kFree &&
            std::abs(p(i)) > detail::kRideNullspaceTol * pn) {
            return false; // ||e_i|| == 1
        }
    }
    return true;
}

int QpEngine::ride_sign(const QpProblem &qp, const DropRecord &dropped, const Vec &p, const Vec &x,
                        bool *predicted) const {
    const Vec gx = qp.H.selfadjointView<Eigen::Upper>() * x + qp.g;
    const double slope = gx.dot(p);
    const double slope_tol = detail::kEngineDenomTol * gx.norm() * p.norm();
    const double leaves = -dropped_directional(qp, dropped, p);
    const double leaves_tol =
        detail::kEngineDenomTol * dropped_gradient_norm(qp, dropped) * p.norm();

    // DESCENT picks the sign, and only strict descent qualifies -- a flat
    // direction has no descending sign and declines. THE FLAT FACE (4c): the
    // MEASURED slope is the exact directional derivative of the objective and
    // decides WHENEVER IT RESOLVES; the drop's own PREDICTED slope decides only
    // below that resolution, where the measured one says nothing. A ride
    // therefore never ascends a slope the arithmetic could read.
    const double s_pred = opts_.independent_working_set
                              ? dropped.violation * dropped_directional(qp, dropped, p)
                              : 0.0;
    int sign = 0;
    if (slope < -slope_tol) {
        sign = 1;
    } else if (slope > slope_tol) {
        sign = -1;
    } else if (s_pred < -slope_tol || s_pred > slope_tol) {
        sign = s_pred < 0.0 ? 1 : -1;
        if (predicted != nullptr) {
            *predicted = true;
        }
    }
#ifdef HVEN_TESTING
    // The OTHER TWO of section 4c's three refusals, and the four numbers that
    // separate them: a FLAT slope (no descending sign exists) is not the same
    // failure as descent and release-feasibility DISAGREEING, and kDeclined
    // says neither. The classification duplicates the test on the next line
    // READ-ONLY -- it does not replace it, and nothing below reads it.
    {
        const bool flat = sign == 0;
        const bool disagree = !flat && static_cast<double>(sign) * leaves < -leaves_tol;
        detail::testing::qp_walk_note([&](detail::testing::QpWalkMinorRecord &r) {
            r.ride_slope = slope;
            r.ride_slope_tol = slope_tol;
            r.ride_leaves = leaves;
            r.ride_leaves_tol = leaves_tol;
            r.ride_sign_chosen = (flat || disagree) ? 0 : sign;
            if (flat) {
                r.ride_outcome = detail::testing::QpWalkRideOutcome::kSlopeFlatVeto;
            } else if (disagree) {
                r.ride_outcome = detail::testing::QpWalkRideOutcome::kSignDisagreementVeto;
            }
        });
    }
#endif
    // FEASIBILITY vetoes it: the descending sign must not step back into
    // the constraint the drop rule just released.
    if (sign == 0 || static_cast<double>(sign) * leaves < -leaves_tol) {
        return 0; // no admissible sign: decline
    }
    return sign;
}

bool QpEngine::ride_drop_is_noise(const QpProblem &qp, const DropRecord &dropped, const Vec &p,
                                  const Vec &x) const {
    // THE FLAT FACE (4c). g'p = s + rho'p with rho the point's own first-order
    // residual, so the difference of the two slopes ride_sign already has IS
    // that residual along p -- no extra solve, and nothing to estimate. The
    // resolution of the slope is the larger of the dot product's own floor and
    // that residual; a multiplier at or below it did not predict anything.
    const Vec gx = qp.H.selfadjointView<Eigen::Upper>() * x + qp.g;
    const double slope = gx.dot(p);
    const double s_pred = dropped.violation * dropped_directional(qp, dropped, p);
    const double resolution =
        std::max(detail::kEngineDenomTol * gx.norm() * p.norm(), std::abs(slope - s_pred));
    return std::abs(s_pred) <= resolution;
}

double QpEngine::dropped_gradient_norm(const QpProblem &qp, const DropRecord &dropped) {
    return dropped.is_ineq ? qp.Ai.row(dropped.idx).norm() : 1.0; // ||e_i|| == 1
}

QpEngine::RideOutcome QpEngine::ride_negative_curvature(
    const QpProblem &qp, const DropRecord &dropped, QpCounters &counters, WalkSeen &seen,
    const Vec &p, const Vec &Aix, WorkingSet &ws, Vec &x, const detail::DepFactorView *dep,
    const QpOptions &opts, RideBlocker &blocked) const {
    if (!ride_stays_in_working_set(qp, ws, p)) {
#ifdef HVEN_TESTING
        // The FIRST of section 4c's three refusals: `p` leaves the RETAINED
        // working set's nullspace. QpEngine::RideOutcome folds all three into
        // kDeclined, so this is the only place this one is observable.
        detail::testing::qp_walk_note([](detail::testing::QpWalkMinorRecord &r) {
            r.ride_outcome = detail::testing::QpWalkRideOutcome::kNullspaceVeto;
        });
#endif
        return RideOutcome::kVetoed;
    }
    bool predicted = false;
    const int sign = ride_sign(qp, dropped, p, x, &predicted);
    if (sign == 0) {
        return RideOutcome::kVetoed;
    }
    if (predicted) {
        ++counters.ride_predicted_signs;
    }
    const Vec dir = (sign < 0) ? Vec(-p) : p;
    return ride_direction(counters, seen, qp, dir, Aix, ws, x, dep, opts, blocked);
}

Vec QpEngine::saddle_direction(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                               detail::KktFactor &kkt, EliminatedFace &face, QpCounters &counters,
                               const QpOptions &opts, double curvature_tol,
                               detail::DepFactorView &view) const {
    view = detail::DepFactorView{};
    QpOptions o = opts;
    o.dual_regularization = 0.0;
    detail::InertiaVerdict v = detail::InertiaVerdict::kWrong;
    try {
        (void)eliminated_candidate(qp, ws, x, kkt, face, counters, v, o);
    } catch (const std::runtime_error &) {
        return Vec(); // no factor: no direction, and the exit stands
    }
    if (!face.holds(ws, kkt)) {
        return Vec(); // the empty system: no free direction at all
    }
    view.eliminated = &kkt;
    Index solves = 0;
    Vec d = detail::face_negative_curvature(qp, ws, view, o, curvature_tol, solves);
    counters.saddle_direction_solves += solves;
    if (d.size() > 0 && ride_stays_in_working_set(qp, ws, d)) {
        return d;
    }
    // THE SHIFTED SEARCH (walk_engine.h, kSaddleShiftFactor): once, on a local factor of the
    // same face with H + sigma I; `view` keeps naming the unshifted factor the add site reads.
    ++counters.saddle_shifted_searches;
    QpOptions os = o;
    os.primal_regularization =
        o.primal_regularization + detail::kSaddleShiftFactor * detail::hessian_scale(qp);
    detail::KktFactor shifted(threads_, dense_policy_);
    EliminatedFace shifted_face;
    try {
        (void)eliminated_candidate(qp, ws, x, shifted, shifted_face, counters, v, os);
    } catch (const std::runtime_error &) {
        return Vec();
    }
    if (!shifted_face.holds(ws, shifted)) {
        return Vec();
    }
    detail::DepFactorView shifted_view;
    shifted_view.eliminated = &shifted;
    solves = 0;
    d = detail::face_negative_curvature(qp, ws, shifted_view, os, curvature_tol, solves);
    counters.saddle_direction_solves += solves;
    if (d.size() == 0 || !ride_stays_in_working_set(qp, ws, d)) {
        return Vec();
    }
    ++counters.saddle_shifted_directions;
    return d;
}

Vec QpEngine::orient_saddle_direction(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                      const Vec &Aix, Vec d, const DropRecord *released,
                                      const ProbeState &probe, const WalkSeen &seen,
                                      double step_tol) const {
    const Vec gx = qp.H.selfadjointView<Eigen::Upper>() * x + qp.g;
    const double slope = gx.dot(d);
    const double slope_tol = detail::kEngineDenomTol * gx.norm() * d.norm();
    const double dhd = d.dot(qp.H.selfadjointView<Eigen::Upper>() * d);
    // The comparisons below are read-only ratio tests; their tie counts are not this
    // pass's (the ride's own ratio test counts).
    QpCounters scratch;
    const auto first_blocker = [&](const Vec &dir, BlockKind &kind, Index &idx) {
        BoundState side = BoundState::kFree;
        return ratio_test(qp, ws, x, Aix, dir, kind, idx, side, /*cap_at_unit=*/false, scratch);
    };
    int sign = 1;
    if (slope > slope_tol) {
        sign = -1;
    } else if (slope >= -slope_tol) {
        // A FLAT slope -- the stationary point's own case: both signs descend
        // (d'Hd < 0), and the one with the larger decrease to its first blocker
        // is taken; a tie prefers the sign that leaves the released constraint.
        BlockKind kp = BlockKind::kNone;
        BlockKind km = BlockKind::kNone;
        Index ip = -1;
        Index im = -1;
        const double ap = first_blocker(d, kp, ip);
        const double am = first_blocker(Vec(-d), km, im);
        const auto decrease = [&](BlockKind kind, double a, double s) {
            return kind == BlockKind::kNone ? -std::numeric_limits<double>::infinity()
                                            : a * s + 0.5 * a * a * dhd;
        };
        const double dp = decrease(kp, ap, slope);
        const double dm = decrease(km, am, -slope);
        if (dm < dp) {
            sign = -1;
        } else if (!(dp < dm) && released != nullptr &&
                   dropped_directional(qp, *released, d) > 0.0) {
            sign = -1;
        }
    }
    if (sign < 0) {
        d = -d;
    }
    // A zero-length ride into the constraint the previous pass released, into any
    // probe-exempt member, or into any member the point memory holds released here,
    // undoes a drop instead of leaving the saddle: not a direction.
    BlockKind kind = BlockKind::kNone;
    Index idx = -1;
    const double a = first_blocker(d, kind, idx);
    if (kind != BlockKind::kNone && a * d.lpNorm<Eigen::Infinity>() <= step_tol) {
        const bool is_ineq = kind == BlockKind::kIneq;
        const auto si = static_cast<std::size_t>(idx);
        if ((released != nullptr && is_ineq == released->is_ineq && idx == released->idx) ||
            (is_ineq ? probe.ineq_exempt[si] : probe.bound_exempt[si]) ||
            (pt_flags(seen, is_ineq, idx) & kPtReleased) != 0) {
            return Vec();
        }
    }
    return d;
}

QpEngine::RideOutcome QpEngine::ride_direction(QpCounters &counters, WalkSeen &seen,
                                               const QpProblem &qp, const Vec &dir, const Vec &Aix,
                                               WorkingSet &ws, Vec &x,
                                               const detail::DepFactorView *dep,
                                               const QpOptions &opts, RideBlocker &blocked) const {
    BlockKind kind = BlockKind::kNone;
    Index block_idx = -1;
    BoundState block_state = BoundState::kFree;
    // QPD R1a: the ride's ratio test is the same two-pass test.
    detail::BandCtx band_ctx;
    const detail::BandCtx *band_ptr = nullptr;
    if (seen.band.enabled) {
        band_ctx = detail::BandCtx{&seen.band, x.lpNorm<Eigen::Infinity>(), false};
        band_ptr = &band_ctx;
    }
    const double alpha = ratio_test(qp, ws, x, Aix, dir, kind, block_idx, block_state,
                                    /*cap_at_unit=*/false, counters, band_ptr);
    if (kind == BlockKind::kNone) {
        return RideOutcome::kUnbounded;
    }
#ifdef HVEN_TESTING
    // ARM B1 AT THE RIDE'S ADD SITE (amendment A3, site 2 of six).
    //
    // IT IS ASKED HERE, BEFORE THE RIDE MUTATES ANYTHING. `x`, the counters
    // and the working set are all still untouched at this line, so a refusal
    // leaves no half-applied ride behind -- it returns `kDeclined`, a verdict
    // production already has and already handles (the caller falls through to
    // the ordinary step). That is why this hook refuses by DECLINING rather
    // than by skipping the two mutation statements below: skipping them would
    // leave `x` moved along a direction whose blocker never joined, which is
    // not a rule anyone pre-registered.
    //
    // THE RIDE TAKES ITS BLOCKER FROM THE SAME `ratio_test` the ordinary add
    // path uses, so an independence rule that covered one and not the other
    // would be a rule with a hole in exactly the place section 4c's ride
    // exists to reach.
    if (detail::testing::QpDegeneracyArmState::independent_add_on()) {
        const detail::testing::QpB1Admission adm = detail::testing::admit_if_independent(
            qp, ws, detail::testing::b1_site_rank(), kind == BlockKind::kIneq, block_idx,
            detail::testing::QpB1Site::kRideAdd);
        if (!adm.admit && adm.rank_ok) {
            // NO `ride_outcome` IS WRITTEN HERE. The three values that enum
            // carries are production's own three refusals, and a fourth
            // reason wearing one of their labels would corrupt every existing
            // read-out of it. The refusal is recorded where it belongs: in the
            // arm's own counter.
            ++detail::testing::QpDegeneracyArmState::indep_ride_refusals;
            return RideOutcome::kDeclined;
        }
    }
#endif
    if (dep != nullptr) {
        detail::DepTest t =
            test_candidate(qp, ws, *dep, kind == BlockKind::kIneq, block_idx, counters, opts);
        if (t.dependent()) {
            // Not admitted and nothing mutated: the caller's add-site rule
            // decides it (section 4c, THE DECLINED RIDE).
            blocked.kind = kind;
            blocked.idx = block_idx;
            blocked.state = block_state;
            blocked.alpha = alpha;
            blocked.dir = dir;
            blocked.test = std::move(t);
            return RideOutcome::kDependentBlocker;
        }
    }

    x += alpha * dir;
    ++counters.ws_adds; // observation only -- see QpCounters
    if (kind == BlockKind::kBound) {
        ++counters.ws_adds_bound;
        mark_bound_seen(seen, counters, block_idx);
    } else {
        mark_ineq_seen(seen, counters, block_idx);
    }
    detail::band_commit(seen.band, counters, qp, ws, kind == BlockKind::kIneq, block_idx);
    if (kind == BlockKind::kIneq) {
        ws.add_ineq(block_idx);
    } else {
        ws.bound_state()[static_cast<std::size_t>(block_idx)] = block_state;
#ifdef HVEN_TESTING
        // ARM E, §4.1's Cases 2 and 3 ON THE RIDE (FIX ROUND 1, review
        // Important 2). The ride reaches its blocker through the SAME
        // `ratio_test` the ordinary add path uses, so armed with E it can be
        // handed an `alpha_min` FLOOR step here exactly as that path can; and
        // re-pinning the blocker exactly would undo the positive move the
        // floor exists to create. The predicate is the one the ordinary path
        // asks, not a copy of it. The guard is written so that the statement
        // below is PRODUCTION'S, unchanged, token for token.
        if (!detail::testing::QpAntiCycleArmState::expand_skips_exact_repin())
#endif
            x(block_idx) =
                (block_state == BoundState::kAtUpper) ? qp.upper(block_idx) : qp.lower(block_idx);
    }
    // WHAT THE RIDE DID, for the caller's point memory (4c, FINITENESS): the
    // blocker it admitted and the motion it made. `dir` is deliberately not
    // copied -- the ride has already taken it.
    blocked.kind = kind;
    blocked.idx = block_idx;
    blocked.state = block_state;
    blocked.alpha = alpha;
    blocked.dx_inf = alpha * dir.lpNorm<Eigen::Infinity>();
#ifdef HVEN_TESTING
    // The blocker a RIDE admitted. QpCounters folds it into ws_adds with every
    // other addition (that field's own doc says so), which is one of the six
    // mechanisms M3a addendum F could not separate.
    detail::testing::qp_walk_note([&](detail::testing::QpWalkMinorRecord &r) {
        r.block = kind == BlockKind::kBound ? detail::testing::QpWalkBlock::kBound
                                            : detail::testing::QpWalkBlock::kIneq;
        r.block_index = block_idx;
        r.alpha = alpha;
        r.p_inf = dir.lpNorm<Eigen::Infinity>();
        r.dx_inf = alpha * dir.lpNorm<Eigen::Infinity>();
        if (kind == BlockKind::kBound) {
            r.block_side = block_state;
            r.bound_gap = qp.upper(block_idx) - qp.lower(block_idx);
        }
    });
#endif
    return RideOutcome::kStepped;
}

#ifdef HVEN_TESTING
// ===========================================================================
// M7 W2 M4's TWO ANTI-CYCLING ARMS, entirely inside this `#ifdef` so a
// production translation unit sees no token of them. Both are OFF by default;
// the switch and the parameters are in
// `include/hven/detail/qp/walk/anti_cycling_arm.h`, which states what each arm
// is, which paper it comes from, and what it is NOT claimed to prove.
//
// Every rule below carries the citation of the rule it transcribes:
//   EXPAND = Gill, Murray, Saunders and Wright, "A practical anti-cycling
//   procedure for linearly constrained optimization", Mathematical
//   Programming 45 (1989) 437-474;
//   Bland = Bland, "New finite pivoting rules for the simplex method",
//   Mathematics of Operations Research 2 (1977) 103-107.
// ===========================================================================
namespace {

using AcState = detail::testing::QpAntiCycleArmState;
using AcKey = detail::testing::QpAntiCycleArmState::LexKey;

/// EXPAND §4.5's `t` DEFAULTS TO hven's OWN engine threshold, BY CONSTRUCTION
/// (FIX ROUND 1, review Important 5). `QpAntiCycleParams::negligible_pivot` is
/// now READ by `arm_candidates` below, so it has to be true, and not merely
/// documented, that a default-parameter arm considers exactly the constraints
/// production considers. `anti_cycling_arm.h` cannot name
/// `detail::kEngineDenomTol` in its initializer -- `walk_engine.h` includes that
/// header, through `walk_trace.h`, ABOVE its own declaration of the constant
/// -- so the two literals are tied together HERE instead, where both are
/// visible, and a future edit to either one fails the build.
static_assert(detail::testing::QpAntiCycleParams{}.negligible_pivot == detail::kEngineDenomTol,
              "ARM E's default negligible-pivot tolerance must BE hven's own engine threshold: "
              "at the default the arms' candidate set is production's candidate set");

/// AND THE SAME TIE FOR M7 W2 M5's ARM B1, for the same reason and in the same
/// place. `degeneracy_arm.h` cannot name these two constants either --
/// `walk_engine.h` includes that file, through `walk_trace.h`, ABOVE its own
/// declarations of them -- so the literals are tied together HERE, where both
/// are visible. b1 re-enumerates the ratio test's candidates; if its
/// eligibility constants ever drifted from the engine's, it would be scanning
/// a DIFFERENT candidate set than the one it claims to re-order, and its own
/// per-pass self-check against production's blocker would start refusing
/// passes for a reason no counter could name. A future edit to either side
/// fails the build instead. (The absent-bound cutoff needs no tie: both read
/// the subproblem's own QpProblem::infinite_bound.)
static_assert(detail::testing::QpDegeneracyParams{}.negligible_pivot == detail::kEngineDenomTol,
              "ARM B1's candidate enumeration must use hven's own ratio-test pivot threshold");
static_assert(detail::testing::QpDegeneracyParams{}.step_tie_tol == detail::kEngineStepTieTol,
              "ARM B1's cap-at-unit convention must use hven's own step-tie tolerance");

/// `QpEngine::BlockKind`'s three values, re-declared here because that enum is
/// a PRIVATE nested type of `QpEngine` and these helpers are free functions.
/// Declaring a friend, or moving the helpers into the class, would mean
/// editing `walk_engine.h` -- which would move the DWARF line programme of every
/// inline function below the edit in the three production objects that include
/// it, for no gain. The two call sites translate, and the translation is
/// exhaustive.
enum class ArmBlock : int { kNone = 0, kIneq = 1, kBound = 2 };

/// One candidate of the ratio test, carrying everything BOTH arms need: the
/// step production itself would compute, the "textbook" exact step of EXPAND
/// (3.1)'s `step` function, the relaxed step of its first pass (3.2), the
/// pivot element (3.3a) selects on, and ARM L's lexicographic key.
struct ArmCandidate {
    bool is_ineq = false;
    Index idx = -1;
    BoundState state = BoundState::kFree; ///< the side a BOUND would be pinned at
    double prod_step = 0.0;               ///< production's own ratio, clamps included
    double step_exact = 0.0;              ///< EXPAND (3.1): the step to the EXACT bound
    double step_relaxed = 0.0;            ///< EXPAND (3.2): the step to the bound widened by delta
    double pivot = 0.0;                   ///< |p_r|, the pivot element
    AcKey key{};
};

/// EVERY CONSTRAINT PRODUCTION'S RATIO TEST WOULD CONSIDER, in production's own
/// scan order (inequality rows ascending, then bounds ascending), with the two
/// extra steps and the pivot attached.
///
/// The eligibility tests are PRODUCTION'S at the DEFAULT parameters -- the
/// working-set skip, and the negligible-pivot test against EXPAND §4.5's `t`,
/// which the arm reads from `QpAntiCycleParams::negligible_pivot` and whose
/// default is `detail::kEngineDenomTol` by the `static_assert` below. So at the
/// default neither arm can block on a constraint production would not have
/// considered; what an arm may do is choose a DIFFERENT one of them, and take
/// a different step. A leg that sets a NON-default `t` is deliberately changing
/// the eligible set, which is §4.5's own parameter doing §4.5's own job (FIX
/// ROUND 1, review Important 5: the field used to be printed and ignored).
std::vector<ArmCandidate> arm_candidates(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                         const Vec &Aix, const Vec &p, double delta) {
    std::vector<ArmCandidate> out;
    if (qp.mi() > 0) {
        const Vec Aip = qp.Ai * p;
        const auto &aw = ws.active_ineq();
        for (Index j = 0; j < qp.mi(); ++j) {
            if (std::binary_search(aw.begin(), aw.end(), j) ||
                Aip(j) <= AcState::params.negligible_pivot) {
                continue;
            }
            ArmCandidate c;
            c.is_ineq = true;
            c.idx = j;
            c.pivot = Aip(j);
            c.prod_step = std::max(0.0, qp.bi(j) - Aix(j)) / Aip(j);
            c.step_exact = (qp.bi(j) - Aix(j)) / Aip(j);
            c.step_relaxed = (qp.bi(j) + delta - Aix(j)) / Aip(j);
            c.key = AcKey{j, 0, 0};
            out.push_back(c);
        }
    }
    for (Index i = 0; i < qp.n(); ++i) {
        if (ws.bound_state()[static_cast<std::size_t>(i)] != BoundState::kFree) {
            continue;
        }
        ArmCandidate c;
        if (p(i) > AcState::params.negligible_pivot && qp.upper(i) < qp.infinite_bound) {
            c.state = BoundState::kAtUpper;
            c.prod_step = std::max(0.0, qp.upper(i) - x(i)) / p(i);
            c.step_exact = (qp.upper(i) - x(i)) / p(i);
            c.step_relaxed = (qp.upper(i) + delta - x(i)) / p(i);
            c.key = AcKey{i, 1, 1};
        } else if (p(i) < -AcState::params.negligible_pivot && qp.lower(i) > -qp.infinite_bound) {
            c.state = BoundState::kAtLower;
            // The SIGNED-ZERO site the census named: with x(i) exactly on its
            // lower bound this is `min(0, 0)/negative` == -0.0, which neither
            // beats nor is beaten by a +0.0 earlier in the scan, so the just-
            // released bound blocks at a zero step and is re-pinned.
            c.prod_step = std::min(0.0, qp.lower(i) - x(i)) / p(i);
            c.step_exact = (qp.lower(i) - x(i)) / p(i);
            c.step_relaxed = (qp.lower(i) - delta - x(i)) / p(i);
            c.key = AcKey{i, 0, 1};
        } else {
            continue;
        }
        c.is_ineq = false;
        c.idx = i;
        c.pivot = std::abs(p(i));
        out.push_back(c);
    }
    return out;
}

/// ARM E — the EXPAND procedure of §4.1, transcribed.
///
///   (first pass)   `(alpha_1, r_1) <- ratio_test(x, p, l - delta e, u + delta e, t)`
///                  — EXPAND §4.1's pseudo-code line 1, which is Harris's (3.2).
///   (second pass)  `r <- arg max |p_j|` over `j` with `step(x_j, p_j, l_j, u_j) <= alpha_1`,
///                  `alpha_2 <- step(x_r, p_r, l_r, u_r)` — (3.3a) and (3.3b).
///   (floor)        `alpha_min <- tau/|p_r|`; `alpha <- max{alpha_2, alpha_min}`
///                  — EXPAND §4.1's last two pseudo-code lines, and §8.1's
///                  `alpha_blk = max{alpha_min, alpha_2}` for the linearly
///                  constrained / QP context this walk is.
///
/// `alpha_min > 0` strictly, so ARM E NEVER returns the zero step production's
/// signed-zero ratio returns, and a constraint whose exact step is zero or
/// negative is handled by §4.1's Cases 2 and 3 rather than by a re-pin.
double expand_ratio_test(const QpProblem &qp, const WorkingSet &ws, const Vec &x, const Vec &Aix,
                         const Vec &p, ArmBlock &kind, Index &block_idx, BoundState &block_state,
                         bool cap_at_unit, QpCounters &counters) {
    kind = ArmBlock::kNone;
    AcState::last_step_was_floor = false;
    const std::vector<ArmCandidate> cands = arm_candidates(qp, ws, x, Aix, p, AcState::delta);
    if (cands.empty()) {
        return std::numeric_limits<double>::infinity();
    }

    // FIRST PASS (3.2). alpha_1 is an UPPER BOUND on the allowable step: a
    // step of alpha_1 cannot violate any individual bound by more than delta.
    double alpha1 = std::numeric_limits<double>::infinity();
    for (const ArmCandidate &c : cands) {
        alpha1 = std::min(alpha1, c.step_relaxed);
    }

    // SECOND PASS (3.3a): the largest pivot among the constraints whose EXACT
    // step does not exceed alpha_1. Production's own pick and its tie count
    // are computed in the same sweep, so `pivot_switches` measures how often
    // the arm actually moved the choice and `counters.ratio_ties` keeps
    // meaning what it means on the OFF leg.
    const ArmCandidate *pick = nullptr;
    const ArmCandidate *prod_pick = nullptr;
    double prod_best = std::numeric_limits<double>::infinity();
    Index tied = 0;
    for (const ArmCandidate &c : cands) {
        if (c.prod_step < prod_best) {
            prod_best = c.prod_step;
            prod_pick = &c;
            tied = 1;
        } else if (c.prod_step == prod_best) {
            ++tied;
        }
        if (c.step_exact <= alpha1 && (pick == nullptr || c.pivot > pick->pivot)) {
            pick = &c;
        }
    }
    if (pick == nullptr) {
        // Unreachable: the candidate attaining alpha_1 has step_exact <
        // step_relaxed == alpha_1, because delta > 0 and its pivot is
        // non-negligible. Kept so that a future change to either step cannot
        // make this function return an uninitialized pick.
        return std::numeric_limits<double>::infinity();
    }

    const double alpha2 = pick->step_exact;                       // (3.3b)
    const double alpha_min = AcState::params.tau() / pick->pivot; // §4.1
    double alpha = std::max(alpha2, alpha_min);
    if (alpha > alpha2) {
        // §4.1 Cases 2 and 3: the blocking constraint moves a total distance
        // of tau and ends the minor violating its bound by at most delta.
        AcState::last_step_was_floor = true;
        ++AcState::min_steps;
    }

    kind = pick->is_ineq ? ArmBlock::kIneq : ArmBlock::kBound;
    block_idx = pick->idx;
    if (!pick->is_ineq) {
        block_state = pick->state;
    }
    if (tied > 1) {
        ++counters.ratio_ties; // observation only -- see QpCounters
    }
    if (prod_pick != nullptr &&
        (prod_pick->is_ineq != pick->is_ineq || prod_pick->idx != pick->idx)) {
        ++AcState::pivot_switches;
    }

    detail::testing::qp_walk_note([&](detail::testing::QpWalkMinorRecord &r) {
        r.raw_ratio = alpha;
        r.ratio_tied = tied;
        r.ratio_capped = cap_at_unit;
    });

    // hven's own cap-at-unit convention, applied to the arm's step exactly as
    // production applies it to its own.
    if (!cap_at_unit) {
        return alpha;
    }
    if (alpha > 1.0 + detail::kEngineStepTieTol) {
        kind = ArmBlock::kNone; // the full step is interior: nothing joins
    }
    return std::min(1.0, alpha);
}

/// ARM L applied to the ratio test. Among every constraint that ATTAINS the
/// minimum ratio production just computed -- signed zeros included, since
/// `-0.0 == 0.0` compares true -- take the lexicographically smallest
/// `(index, side, block)`. Bland (1977) requires only that the order be FIXED;
/// this one is index-major, which is deliberately not production's block-major
/// scan order, since a rule that reproduced that order would change nothing.
void lex_retie_ratio(const QpProblem &qp, const WorkingSet &ws, const Vec &x, const Vec &Aix,
                     const Vec &p, double best, ArmBlock &kind, Index &block_idx,
                     BoundState &block_state) {
    if (kind == ArmBlock::kNone) {
        return;
    }
    const std::vector<ArmCandidate> cands = arm_candidates(qp, ws, x, Aix, p, 0.0);
    const ArmCandidate *pick = nullptr;
    for (const ArmCandidate &c : cands) {
        if (c.prod_step != best) {
            continue;
        }
        if (pick == nullptr || c.key < pick->key) {
            pick = &c;
        }
    }
    if (pick == nullptr) {
        return;
    }
    const ArmBlock new_kind = pick->is_ineq ? ArmBlock::kIneq : ArmBlock::kBound;
    if (new_kind != kind || pick->idx != block_idx) {
        ++AcState::lex_ratio_switches;
    }
    kind = new_kind;
    block_idx = pick->idx;
    if (!pick->is_ineq) {
        block_state = pick->state;
    }
}

} // namespace
#endif // HVEN_TESTING

double QpEngine::ratio_test(const QpProblem &qp, const WorkingSet &ws, const Vec &x, const Vec &Aix,
                            const Vec &p, BlockKind &kind, Index &block_idx,
                            BoundState &block_state, bool cap_at_unit, QpCounters &counters,
                            const detail::BandCtx *band) {
#ifdef HVEN_TESTING
    // ARM E takes the whole ratio test: the two-pass EXPAND procedure is not
    // production's single pass with a parameter changed, and writing it as one
    // would make the OFF path a specialization rather than the production code
    // itself. With no arm on, control never reaches here.
    if (AcState::expand_on()) {
        if (band != nullptr && band->state != nullptr && !band->read_only) {
            band->state->notes.clear(); // the arm re-decides: no R1a note describes it
        }
        ArmBlock arm_kind = ArmBlock::kNone;
        const double arm_alpha = expand_ratio_test(qp, ws, x, Aix, p, arm_kind, block_idx,
                                                   block_state, cap_at_unit, counters);
        kind = arm_kind == ArmBlock::kIneq    ? BlockKind::kIneq
               : arm_kind == ArmBlock::kBound ? BlockKind::kBound
                                              : BlockKind::kNone;
        return arm_alpha;
    }
#endif
    double best = std::numeric_limits<double>::infinity();
    kind = BlockKind::kNone;
    Index tied = 0;

    Vec Aip; // the rows' rates, kept for R1a's second pass
    if (qp.mi() > 0) {
        Aip = qp.Ai * p;
        for (Index j = 0; j < qp.mi(); ++j) {
            if (in_working(ws, j) || Aip(j) <= detail::kEngineDenomTol) {
                continue;
            }
            // No shift term is needed here: refresh_shifts() puts every
            // row carrying a positive shift INTO the working set, and
            // working rows are skipped above, so a row reaching this line
            // always has shift == 0. Were that invariant ever broken the
            // omission is the safe direction -- slack clamps to 0, the
            // row blocks at alpha = 0 and is added, which restores it.
            const double slack = std::max(0.0, qp.bi(j) - Aix(j));
            const double ratio = slack / Aip(j);
            if (ratio < best) {
                best = ratio;
                kind = BlockKind::kIneq;
                block_idx = j;
                tied = 1; // observation only -- see this function's note
            } else if (ratio == best) {
                ++tied; // observation only
            }
        }
    }
    for (Index i = 0; i < qp.n(); ++i) {
        if (ws.bound_state()[static_cast<std::size_t>(i)] != BoundState::kFree) {
            continue;
        }
        double ratio = std::numeric_limits<double>::infinity();
        BoundState hit = BoundState::kFree;
        if (p(i) > detail::kEngineDenomTol && qp.upper(i) < qp.infinite_bound) {
            ratio = std::max(0.0, qp.upper(i) - x(i)) / p(i);
            hit = BoundState::kAtUpper;
        } else if (p(i) < -detail::kEngineDenomTol && qp.lower(i) > -qp.infinite_bound) {
            ratio = std::min(0.0, qp.lower(i) - x(i)) / p(i);
            hit = BoundState::kAtLower;
        }
        if (ratio < best) {
            best = ratio;
            kind = BlockKind::kBound;
            block_idx = i;
            block_state = hit;
            tied = 1; // observation only
        } else if (hit != BoundState::kFree && ratio == best) {
            ++tied; // observation only
        }
    }
    if (kind != BlockKind::kNone && tied > 1) {
        ++counters.ratio_ties; // observation only -- see QpCounters
    }
    // QPD R1a, the second pass. The step is the unrelaxed minimum's (H-min); only WHICH near-tied
    // blocker joins is re-decided. Not at the unit-step edge (a capped step past 1 blocks nothing),
    // not on a read-only probe, not once the lifetime budget is spent.
    if (band != nullptr && band->state != nullptr && band->state->pick_ratio && !band->read_only &&
        !band->state->exhausted && band->state->budget > 0 && kind != BlockKind::kNone &&
        !(cap_at_unit && best > 1.0)
#ifdef HVEN_TESTING
        && !AcState::lex_on()
#endif
    ) {
        band_repick(qp, ws, x, Aix, p, Aip, best, *band, kind, block_idx, block_state, counters);
    }
#ifdef HVEN_TESTING
    // ARM L, the ratio-test half: re-decide the TIE -- and only the tie --
    // by the fixed lexicographic order. `best` is the uncapped minimum, so the
    // re-tie happens before hven's cap-at-unit convention below, exactly where
    // production made its own choice.
    if (AcState::lex_on()) {
        ArmBlock arm_kind = kind == BlockKind::kIneq    ? ArmBlock::kIneq
                            : kind == BlockKind::kBound ? ArmBlock::kBound
                                                        : ArmBlock::kNone;
        lex_retie_ratio(qp, ws, x, Aix, p, best, arm_kind, block_idx, block_state);
        kind = arm_kind == ArmBlock::kIneq    ? BlockKind::kIneq
               : arm_kind == ArmBlock::kBound ? BlockKind::kBound
                                              : BlockKind::kNone;
    }
    // The seam's per-minor reading of the ratio test: the UNCAPPED minimum and
    // its exact multiplicity, before the cap-at-unit clamp below can hide
    // either. Read-only; `best`, `tied` and `kind` are not touched.
    detail::testing::qp_walk_note([&](detail::testing::QpWalkMinorRecord &r) {
        r.raw_ratio = best;
        r.ratio_tied = kind == BlockKind::kNone ? 0 : tied;
        r.ratio_capped = cap_at_unit;
    });
#endif

    if (!cap_at_unit) {
        return best; // infinite exactly when kind == kNone
    }
    if (kind != BlockKind::kNone && best > 1.0 + detail::kEngineStepTieTol) {
        kind = BlockKind::kNone; // the full step is interior: nothing joins
    }
    return std::min(1.0, best);
}

std::vector<Index> detail::repair_pin_order(const QpProblem &qp, const Vec &hdiag,
                                            const std::vector<Index> &free_vars, bool fixed_key,
                                            Index *snapped) {
    std::vector<Index> order = free_vars;
    if (snapped != nullptr) {
        *snapped = 0;
    }
    if (!fixed_key) {
        std::stable_sort(order.begin(), order.end(),
                         [&](Index a, Index b) { return hdiag(a) < hdiag(b); });
        return order;
    }
    double s_h = 0.0;
    for (Index r = 0; r < qp.H.outerSize(); ++r) {
        for (SpMatRM::InnerIterator it(qp.H, r); it; ++it) {
            s_h = std::max(s_h, std::abs(it.value()));
        }
    }
    const double floor = detail::kBandTauD * s_h;
    Vec key = hdiag;
    for (const Index i : order) {
        if (std::abs(hdiag(i)) <= floor) {
            if (hdiag(i) != 0.0 && snapped != nullptr) {
                ++*snapped;
            }
            key(i) = 0.0;
        }
    }
    // Ascending (key, index): `order` is index-ascending on entry, but the key is stated in the
    // comparator so the order never rests on the caller's.
    std::sort(order.begin(), order.end(),
              [&](Index a, Index b) { return key(a) < key(b) || (key(a) == key(b) && a < b); });
    return order;
}

std::size_t detail::drop_band_pick(const std::vector<double> &angles, double eta_d) {
    double best = 0.0;
    for (const double a : angles) {
        best = std::max(best, a);
    }
    const double bar = (1.0 - eta_d) * best;
    for (std::size_t k = 0; k < angles.size(); ++k) {
        if (angles[k] >= bar) {
            return k;
        }
    }
    return 0; // unreachable for a nonempty list: the maximum clears its own bar
}

// ---------------------------------------------------------------------------------------------
// QPD R1a: the two-pass largest-pivot ratio test, the closing flag and the lifetime budget
// ---------------------------------------------------------------------------------------------

std::size_t detail::band_pick_ties(const std::vector<BandTie> &ties, double eta) {
    double best = 0.0;
    for (const BandTie &t : ties) {
        best = std::max(best, t.pivot);
    }
    const double bar = (1.0 - eta) * best;
    for (std::size_t k = 0; k < ties.size(); ++k) {
        if (ties[k].pivot >= bar) {
            return k; // the first in the fixed key order
        }
    }
    return 0; // unreachable for a nonempty set: the largest pivot clears its own bar
}

std::vector<double> detail::band_column_caps(const QpProblem &qp) {
    std::vector<double> cap(static_cast<std::size_t>(qp.n()),
                            std::numeric_limits<double>::infinity());
    const auto scan = [&](const SpMatRM &A, const Vec &b) {
        for (Index k = 0; k < A.rows(); ++k) {
            Index nnz = 0;
            for (SpMatRM::InnerIterator it(A, k); it; ++it) {
                if (it.value() != 0.0) {
                    ++nnz;
                }
            }
            const double scale = std::max(1.0, std::abs(b(k)));
            for (SpMatRM::InnerIterator it(A, k); it; ++it) {
                if (it.value() != 0.0) {
                    double &c = cap[static_cast<std::size_t>(it.col())];
                    c = std::min(c, scale / (std::abs(it.value()) * static_cast<double>(nnz)));
                }
            }
        }
    };
    scan(qp.Ae, qp.be);
    scan(qp.Ai, qp.bi);
    return cap;
}

bool detail::band_member_in_w(const BandMember &m, const WorkingSet &ws) {
    switch (m.kind) {
    case BandMember::Kind::kEq:
        return true; // an equality row is always working
    case BandMember::Kind::kIneq:
        return std::binary_search(ws.active_ineq().begin(), ws.active_ineq().end(), m.idx);
    case BandMember::Kind::kPin:
        return ws.bound_state()[static_cast<std::size_t>(m.idx)] != BoundState::kFree;
    }
    return false;
}

namespace {

void band_clear(detail::BandState &st) {
    st.active = false;
    st.tracked.clear();
    st.entry_count = 0;
}

// One budget unit. The budget reaching 0 exhausts R1a (and R1c): the flag clears and every later
// pick is production's. Returns true when this unit exhausted it.
bool band_consume(detail::BandState &st, QpCounters &counters) {
    if (st.exhausted) {
        return true;
    }
    if (--st.budget <= 0) {
        st.budget = 0;
        st.exhausted = true;
        ++counters.band_budget_exhausted;
        band_clear(st);
        return true;
    }
    return false;
}

// Drops the tracked members that have left W (an equality row never does). `entry_count` is the
// number of leading members that were tracked at the pass's entry and stays their count.
void band_prune(detail::BandState &st, const WorkingSet &ws) {
    std::size_t kept = 0;
    std::size_t kept_entry = 0;
    for (std::size_t k = 0; k < st.tracked.size(); ++k) {
        if (!detail::band_member_in_w(st.tracked[k], ws)) {
            continue;
        }
        if (k < st.entry_count) {
            ++kept_entry;
        }
        st.tracked[kept++] = st.tracked[k];
    }
    st.tracked.resize(kept);
    st.entry_count = kept_entry;
}

} // namespace

void detail::band_commit(BandState &st, QpCounters &counters, const QpProblem &qp,
                         const WorkingSet &ws, bool is_ineq, Index idx) {
    // The note of THE committed blocker, looked up by (kind, idx): the pass-over scan and the
    // set-aside / refused-blocker restores commit a blocker an earlier decision of the pass picked,
    // so the pass's latest note is not necessarily its.
    BandState::Last last;
    bool found = false;
    for (std::size_t k = st.notes.size(); k-- > 0;) {
        if (st.notes[k].is_ineq == is_ineq && st.notes[k].idx == idx) {
            last = st.notes[k];
            st.notes.erase(st.notes.begin() + static_cast<std::ptrdiff_t>(k));
            found = true;
            break;
        }
    }
    // Every other note of the same blocker is consumed with it: notes of one blocker in one pass
    // describe the one decision this commit acts on, and one committed re-pick spends one unit
    // (design v3.1 section 2.1.4). A note left behind would charge a later commit of the same
    // blocker in the same pass a second time.
    if (found) {
        st.notes.erase(std::remove_if(st.notes.begin(), st.notes.end(),
                                      [&](const BandState::Last &n) {
                                          return n.is_ineq == is_ineq && n.idx == idx;
                                      }),
                       st.notes.end());
    }
    if (!st.enabled || st.exhausted || !found || !last.repicked ||
        !(last.rho > last.phi + last.eval)) {
        return;
    }
    // A closing re-pick: it spends a unit whatever it tracks.
    std::vector<BandMember> tracked;
    if (is_ineq) {
        tracked.push_back({BandMember::Kind::kIneq, idx});
    } else {
        ++counters.band_pin_shift_admits;
        for (const Index j : ws.active_ineq()) {
            if (qp.Ai.coeff(j, idx) != 0.0) {
                tracked.push_back({BandMember::Kind::kIneq, j});
            }
        }
        for (Index k = 0; k < qp.me(); ++k) {
            if (qp.Ae.coeff(k, idx) != 0.0) {
                tracked.push_back({BandMember::Kind::kEq, k});
            }
        }
    }
    if (band_consume(st, counters)) {
        return;
    }
    if (tracked.empty()) {
        return; // a pin with no working row in its column perturbs nothing the EQP closes
    }
    ++counters.band_closing_repicks;
    for (const BandMember &m : tracked) {
        const bool known =
            std::any_of(st.tracked.begin(), st.tracked.end(),
                        [&](const BandMember &t) { return t.kind == m.kind && t.idx == m.idx; });
        if (!known) {
            st.tracked.push_back(m);
        }
    }
    st.active = true;
}

void detail::band_pass_top(BandState &st, QpCounters &counters, const WorkingSet &ws) {
    st.notes.clear(); // a note describes a decision of its own pass
    if (!st.active) {
        st.entry_count = 0;
        return;
    }
    // Members that left W are dropped; none left clears the flag (amendment to design 1.2: an
    // equality row never leaves, and a set partly out of W would otherwise never clear).
    band_prune(st, ws);
    if (st.tracked.empty()) {
        band_clear(st);
        return;
    }
    st.entry_count = st.tracked.size();
    ++counters.band_flag_extra_passes;
    (void)band_consume(st, counters);
}

void detail::band_pass_end(BandState &st, const WorkingSet &ws, bool was_flagged_in,
                           bool full_step) {
    if (!st.active) {
        return;
    }
    band_prune(st, ws);
    if (st.tracked.empty()) {
        band_clear(st);
        return;
    }
    if (was_flagged_in && full_step) {
        // The event clears the members tracked at the pass's entry (every survivor is in W). A
        // member this very pass's closing commit added stays: its face has not been solved yet.
        st.tracked.erase(st.tracked.begin(),
                         st.tracked.begin() + static_cast<std::ptrdiff_t>(st.entry_count));
        st.entry_count = 0;
        if (st.tracked.empty()) {
            band_clear(st);
        }
    }
}

void QpEngine::band_repick(const QpProblem &qp, const WorkingSet &ws, const Vec &x, const Vec &Aix,
                           const Vec &p, const Vec &Aip, double alpha_min,
                           const detail::BandCtx &ctx, BlockKind &kind, Index &block_idx,
                           BoundState &block_state, QpCounters &counters,
                           std::vector<detail::PerturbMember> *collect) {
    detail::BandState &st = *ctx.state;
    struct Info {
        bool is_ineq;
        Index idx;
        BoundState hit;
        double rho;
        double slack;
        double step_rate;
    };
    std::vector<detail::BandTie> ties;
    std::vector<Info> info;
    constexpr std::size_t kNone = static_cast<std::size_t>(-1);
    std::size_t jmin_pos = kNone;
    const BlockKind jmin_kind = kind;
    const Index jmin_idx = block_idx;

    if (qp.mi() > 0) {
        const Vec &an1 = *st.ai_row_norm1;
        for (Index j = 0; j < qp.mi(); ++j) {
            if (in_working(ws, j) || Aip(j) <= detail::kEngineDenomTol) {
                continue;
            }
            const double slack = std::max(0.0, qp.bi(j) - Aix(j));
            const double rate = Aip(j);
            const double rho = std::max(0.0, slack - alpha_min * rate);
            const double delta = detail::kBandKappaH * st.ftol *
                                 std::max({1.0, std::abs(qp.bi(j)), an1(j) * ctx.x_inf});
            const bool is_jmin = jmin_kind == BlockKind::kIneq && jmin_idx == j;
            if (!is_jmin && !(rho <= delta)) {
                continue;
            }
            if (is_jmin) {
                jmin_pos = ties.size();
            }
            const double nrm = std::max(qp.Ai.row(j).norm(), detail::kEngineDenomTol);
            ties.push_back({false, j, rate / nrm});
            info.push_back({true, j, BoundState::kFree, rho, slack, alpha_min * rate});
        }
    }
    for (Index i = 0; i < qp.n(); ++i) {
        if (ws.bound_state()[static_cast<std::size_t>(i)] != BoundState::kFree) {
            continue;
        }
        double slack = 0.0;
        double bound = 0.0;
        BoundState hit = BoundState::kFree;
        if (p(i) > detail::kEngineDenomTol && qp.upper(i) < qp.infinite_bound) {
            slack = std::max(0.0, qp.upper(i) - x(i));
            bound = qp.upper(i);
            hit = BoundState::kAtUpper;
        } else if (p(i) < -detail::kEngineDenomTol && qp.lower(i) > -qp.infinite_bound) {
            slack = std::max(0.0, x(i) - qp.lower(i));
            bound = qp.lower(i);
            hit = BoundState::kAtLower;
        } else {
            continue;
        }
        const double rate = std::abs(p(i));
        const double rho = std::max(0.0, slack - alpha_min * rate);
        const double colcap = st.colcap[static_cast<std::size_t>(i)];
        const double delta = detail::kBandKappaH * st.ftol *
                             std::min(std::max({1.0, std::abs(bound), ctx.x_inf}), colcap);
        const bool is_jmin = jmin_kind == BlockKind::kBound && jmin_idx == i;
        if (!is_jmin && !(rho <= delta)) {
            continue;
        }
        if (is_jmin) {
            jmin_pos = ties.size();
        }
        ties.push_back({true, i, rate});
        info.push_back({false, i, hit, rho, slack, alpha_min * rate});
    }
    if (collect != nullptr) {
        for (const Info &i : info) {
            collect->push_back({i.is_ineq, i.idx, i.hit == BoundState::kAtUpper});
        }
        return; // QPD-P reads the near-tie set only
    }
    if (jmin_pos == kNone) {
        return; // the first pass's pick is not in the candidate set: leave production's answer
    }
    if (ties.size() > 1) {
        ++counters.ratio_band_ties;
    }
    const std::size_t k = detail::band_pick_ties(ties, detail::kBandEta);
    const Info &pick = info[k];
    detail::BandState::Last note;
    note.repicked = k != jmin_pos;
    note.is_ineq = pick.is_ineq;
    note.idx = pick.idx;
    note.rho = pick.rho;
    note.phi = detail::band_phi(pick.slack, pick.step_rate);
    if (k != jmin_pos) {
        // QPD-A1: the residual's evaluation error beyond phi, for the re-pick only.
        if (pick.is_ineq) {
            double abs_ax = 0.0;
            double abs_ap = 0.0;
            Index nnz = 0;
            for (SpMatRM::InnerIterator it(qp.Ai, pick.idx); it; ++it) {
                abs_ax += std::abs(it.value()) * std::abs(x(it.index()));
                abs_ap += std::abs(it.value()) * std::abs(p(it.index()));
                ++nnz;
            }
            note.eval = detail::band_row_eval_error(nnz, abs_ax, alpha_min, abs_ap,
                                                    (*st.ai_row_norm1)(pick.idx));
        } else {
            const double bound =
                pick.hit == BoundState::kAtUpper ? qp.upper(pick.idx) : qp.lower(pick.idx);
            note.eval = detail::band_bound_eval_error(bound, pick.slack, alpha_min);
        }
    }
    st.notes.push_back(note);
    if (k != jmin_pos) {
        ++counters.ratio_band_repicks;
        kind = pick.is_ineq ? BlockKind::kIneq : BlockKind::kBound;
        block_idx = pick.idx;
        if (!pick.is_ineq) {
            block_state = pick.hit;
        }
    }
}

// ---------------------------------------------------------------------------------------------
// QPD R1c: the exchange band
// ---------------------------------------------------------------------------------------------

detail::ExchangeBandPick detail::exchange_band_pick(const std::vector<ExchangeCand> &cands,
                                                    double delta_m, double eta) {
    // sigma_min, bitwise production's: the minimum over the admissible members of max(m, 0) / v.
    double sigma = std::numeric_limits<double>::infinity();
    for (const ExchangeCand &c : cands) {
        sigma = std::min(sigma, std::max(c.m, 0.0) / c.v);
    }
    // The band X: members the step sigma_min would leave within delta_m of zero.
    const auto residual = [&](const ExchangeCand &c) {
        return std::max(0.0, std::max(c.m, 0.0) - sigma * c.v);
    };
    double max_scaled = 0.0;
    for (const ExchangeCand &c : cands) {
        if (residual(c) <= delta_m) {
            max_scaled = std::max(max_scaled, c.scaled);
        }
    }
    const double bar = (1.0 - eta) * max_scaled;
    ExchangeBandPick out;
    out.sigma = sigma;
    for (std::size_t k = 0; k < cands.size(); ++k) {
        if (residual(cands[k]) <= delta_m && cands[k].scaled >= bar) {
            out.pick = k; // the first in the fixed key order
            break;
        }
    }
    const ExchangeCand &c = cands[out.pick];
    out.e = residual(c);
    out.phi = band_phi(std::max(c.m, 0.0), sigma * c.v);
    return out;
}

void detail::band_exchange_commit(BandState &st, QpCounters &counters, double e, double phi,
                                  bool entering_is_ineq, Index entering_idx) {
    if (!st.enabled || st.exhausted || !(e > phi)) {
        return;
    }
    ++counters.exchange_leaver_residual_drops;
    if (band_consume(st, counters)) {
        return;
    }
    ++counters.band_closing_repicks;
    const BandMember m{entering_is_ineq ? BandMember::Kind::kIneq : BandMember::Kind::kPin,
                       entering_idx};
    const bool known = std::any_of(st.tracked.begin(), st.tracked.end(), [&](const BandMember &t) {
        return t.kind == m.kind && t.idx == m.idx;
    });
    if (!known) {
        st.tracked.push_back(m);
    }
    st.active = true;
}

// ---------------------------------------------------------------------------------------------
// QPD-P: lazy, index-keyed data perturbation
// ---------------------------------------------------------------------------------------------

double detail::perturb_weyl(Index k) {
    const double phi_g = 0.5 * (std::sqrt(5.0) - 1.0);
    const double v = phi_g * static_cast<double>(k);
    return v - std::floor(v);
}

void detail::perturb_init(PerturbState &st, QpProblem &work, const QpProblem &exact, const Vec &x0,
                          const std::vector<double> &colcap, double ftol) {
    const Index n = exact.n();
    const Index mi = exact.mi();
    st.enabled = true;
    st.disabled = false;
    st.active = 0;
    st.work = &work;
    st.exact_bi = exact.bi;
    st.exact_lower = exact.lower;
    st.exact_upper = exact.upper;
    st.row_on.assign(static_cast<std::size_t>(mi), 0);
    st.upper_on.assign(static_cast<std::size_t>(n), 0);
    st.lower_on.assign(static_cast<std::size_t>(n), 0);
    st.eps_row.assign(static_cast<std::size_t>(mi), 0.0);
    st.eps_bound.assign(static_cast<std::size_t>(n), 0.0);
    const double xinf = x0.size() > 0 ? x0.lpNorm<Eigen::Infinity>() : 0.0;
    for (Index j = 0; j < mi; ++j) {
        const double s0 =
            std::max({1.0, std::abs(exact.bi(j)), exact.Ai.row(j).cwiseAbs().sum() * xinf});
        st.eps_row[static_cast<std::size_t>(j)] =
            ftol * s0 * (kPerturbLo + kPerturbSpan * perturb_weyl(j + 1));
    }
    for (Index i = 0; i < n; ++i) {
        const double bound = std::max(
            std::abs(exact.lower(i)) < exact.infinite_bound ? std::abs(exact.lower(i)) : 0.0,
            std::abs(exact.upper(i)) < exact.infinite_bound ? std::abs(exact.upper(i)) : 0.0);
        const double s0 = std::max({1.0, bound, xinf});
        double eps = ftol * s0 * (kPerturbLo + kPerturbSpan * perturb_weyl(mi + i + 1));
        if (static_cast<std::size_t>(i) < colcap.size()) {
            eps = std::min(eps, kPerturbBoundCap * ftol * colcap[static_cast<std::size_t>(i)]);
        }
        st.eps_bound[static_cast<std::size_t>(i)] = eps;
    }
}

Index detail::perturb_activate(PerturbState &st, const std::vector<PerturbMember> &members) {
    Index fresh = 0;
    for (const PerturbMember &m : members) {
        const auto k = static_cast<std::size_t>(m.idx);
        if (m.is_ineq) {
            if (st.row_on[k] == 0) {
                st.row_on[k] = 1;
                st.work->bi(m.idx) = st.exact_bi(m.idx) + st.eps_row[k];
                ++fresh;
            }
        } else if (m.upper) {
            if (st.upper_on[k] == 0) {
                st.upper_on[k] = 1;
                st.work->upper(m.idx) = st.exact_upper(m.idx) + st.eps_bound[k];
                ++fresh;
            }
        } else if (st.lower_on[k] == 0) {
            st.lower_on[k] = 1;
            st.work->lower(m.idx) = st.exact_lower(m.idx) - st.eps_bound[k];
            ++fresh;
        }
    }
    st.active += fresh;
    return fresh;
}

void detail::perturb_restore(PerturbState &st, const WorkingSet &ws, Vec &x) {
    st.work->bi = st.exact_bi;
    st.work->lower = st.exact_lower;
    st.work->upper = st.exact_upper;
    const std::vector<BoundState> &bs = ws.bound_state();
    for (std::size_t i = 0; i < bs.size(); ++i) {
        const Index c = static_cast<Index>(i);
        if (bs[i] == BoundState::kAtUpper) {
            x(c) = st.exact_upper(c);
        } else if (bs[i] == BoundState::kAtLower || bs[i] == BoundState::kFixed) {
            x(c) = st.exact_lower(c);
        } else {
            // A free coordinate may sit in the relaxed margin outside its exact box: clamp it in
            // before the shifts are refreshed against the exact data.
            x(c) = std::min(std::max(x(c), st.exact_lower(c)), st.exact_upper(c));
        }
    }
    st.active = 0;
    st.disabled = true;
    std::fill(st.row_on.begin(), st.row_on.end(), 0);
    std::fill(st.upper_on.begin(), st.upper_on.end(), 0);
    std::fill(st.lower_on.begin(), st.lower_on.end(), 0);
}

// ---------------------------------------------------------------------------------------------
// THE CYCLE-PROOF MEMORY's working-set history (walk_engine.h, section 4, rule 2)
// ---------------------------------------------------------------------------------------------

bool detail::cycle_level_progress(double rho, double f, double phi, double rho_ref, double f_ref) {
    const double on_rows = kInfeasibilityMarginFactor;
    if (rho_ref > on_rows && rho < rho_ref * (1.0 - kCycleObjectiveTol)) {
        return true;
    }
    return rho <= std::max(on_rows, rho_ref) && f < f_ref - phi;
}

detail::CycleHistory::CycleHistory(const QpProblem &qp, const Vec &ae_row_norm1,
                                   const Vec &ai_row_norm1, const QpOptions &opts)
    : qp_(qp), ae_row_norm1_(ae_row_norm1), ai_row_norm1_(ai_row_norm1),
      // row_tolerance(row_scale, lambda) at its smallest over lambda, the feasibility floor (no
      // footprint term): at the footprint's cap, points ~1e-7 x row_scale off the rows read as on
      // them and genuine row progress there was ignored (NET3 default major 42).
      tol_factor_(opts.feasibility_tol), working_mark_(static_cast<std::size_t>(qp.mi()), 0) {}

double detail::CycleHistory::row_level(const Vec &x, const std::vector<Index> &working) const {
    const Index me = qp_.me();
    const Index mi = qp_.mi();
    const double xmag = x.lpNorm<Eigen::Infinity>();
    double level = 0.0;
    const auto read = [&](double r, double b, double norm1) {
        const double row_scale = std::max({1.0, std::abs(b), norm1 * xmag});
        // A met row is 0 even at a zero tolerance (feasibility_tol = 0 reads 0/0 otherwise).
        const double ratio = r == 0.0 ? 0.0 : r / (tol_factor_ * row_scale);
        level = std::max(level, ratio == ratio ? ratio : std::numeric_limits<double>::infinity());
    };
    for (Index j = 0; j < me; ++j) {
        read(std::abs(qp_.Ae.row(j).dot(x) - qp_.be(j)), qp_.be(j), ae_row_norm1_(j));
    }
    if (mi > 0) {
        for (const Index j : working) {
            working_mark_[static_cast<std::size_t>(j)] = 1;
        }
        const Vec aix = qp_.Ai * x;
        for (Index j = 0; j < mi; ++j) {
            const double r = aix(j) - qp_.bi(j);
            const bool w = working_mark_[static_cast<std::size_t>(j)] != 0;
            read(w ? std::abs(r) : std::max(0.0, r), qp_.bi(j), ai_row_norm1_(j));
        }
        for (const Index j : working) {
            working_mark_[static_cast<std::size_t>(j)] = 0;
        }
    }
    return level;
}

bool detail::CycleHistory::on_pass(std::uint64_t sig1, std::uint64_t sig2,
                                   const std::vector<Index> &working, const Vec &x, double f,
                                   double phi, Index moves) {
    const double rho = row_level(x, working);
    const bool changed = !have_last_ || sig1 != last_sig1_ || sig2 != last_sig2_;
    if (!changed) {
        if (!run_valid_ || cycle_level_progress(rho, f, phi, run_rho_, run_f_)) {
            run_valid_ = true;
            run_rho_ = rho;
            run_f_ = f;
        }
        return false;
    }
    if (have_last_) {
        // The previous working set was left here: at L(x, S), or lower where a pass on it
        // started lower (a drop).
        double leave_rho = row_level(x, last_working_);
        double leave_f = f;
        if (run_valid_ && !cycle_level_progress(leave_rho, leave_f, phi, run_rho_, run_f_)) {
            leave_rho = run_rho_;
            leave_f = run_f_;
        }
        // Per working set the lowest leave level is kept; a leave at the same level refreshes the
        // stamp. A first-signature collision keeps the entry already there.
        const auto [it, fresh] =
            history_.try_emplace(last_sig1_, Leave{last_sig2_, leave_rho, leave_f, moves});
        if (!fresh && it->second.sig2 == last_sig2_) {
            Leave &e = it->second;
            if (cycle_level_progress(leave_rho, leave_f, phi, e.rho, e.f)) {
                e = Leave{last_sig2_, leave_rho, leave_f, moves};
            } else if (!cycle_level_progress(e.rho, e.f, phi, leave_rho, leave_f)) {
                e.stamp = moves;
            }
        }
    }
    const auto it = history_.find(sig1);
    const bool event = it != history_.end() && it->second.sig2 == sig2 &&
                       it->second.stamp < moves &&
                       !cycle_level_progress(rho, f, phi, it->second.rho, it->second.f);
    have_last_ = true;
    last_sig1_ = sig1;
    last_sig2_ = sig2;
    last_working_ = working;
    run_valid_ = true;
    run_rho_ = rho;
    run_f_ = f;
    return event;
}

void detail::CycleHistory::new_epoch() {
    history_.clear();
    run_valid_ = false;
}

void detail::CycleHistory::restart() {
    history_.clear();
    have_last_ = false;
    run_valid_ = false;
}

void detail::CycleHistory::clear_history() { history_.clear(); }

} // namespace hven
