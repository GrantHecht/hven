// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// THE FEASIBILITY PHASE of the walk (QpOptions::feasibility_phase, EXPERIMENTAL, default off).
// Design and evidence: docs/notes/2026-12-qp-phase1.md. A QPOPT/LSSOL-style phase 1 on the walk's
// own KKT system: the working set W (equality rows always, working inequality rows, pins) is held
// exactly by every EQP step; every VIOLATED non-working constraint -- an inequality row, or a free
// variable outside the effective box -- is an elastic term of
//   phi_1(x) = sum_{V_I} (a_j x - b_j) / s_j + sum_{V_B} dist(x_i, [l_i, u_i]) / s_i,
// weights frozen at entry. Each minor solves one EQP on W with the gradient c = grad phi_1 in the
// QP's own metric H + delta*I (only the right-hand side differs from the ordinary walk's, so the
// factor and the border stack are the ones phase 2 uses), orients it downhill (phi_1 is piecewise
// linear, so the metric only shapes the direction), and takes a long step that passes violated
// constraints' breakpoints while phi_1 keeps falling and stops at the first breakpoint where it
// stops falling or at the first satisfied ("hard") constraint, which joins W. Drops only at a
// phase-1 stationary point, on a wrong-signed phase-1 multiplier. A stationary point with
// violations left offers its LP duals to the strict Farkas verifier (farkas_certifies);
// unverified is kNumericalError, never kInfeasible. Zero-length steps at a repeated working set
// arm a lazy outward perturbation of the tied hard constraints (Wolfe), restored exactly before the
// hand-off; past kPhase1Restores restores, ties take the least-index rule. Everything runs under
// the solve's one minor cap and one QpCounters.
//
// Kept in its own TU, deliberately: the ordinary loop in walk_engine.cpp is not restructured;
// phase 1 calls only its primitives (eqp_candidate / eliminated_candidate, the dependency test,
// the entry detector, the Farkas verifiers).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <unordered_set>
#include <vector>

#include <hven/detail/core/stop_poll.h>
#include <hven/detail/qp/walk/degeneracy_band.h>
#include <hven/detail/qp/walk/walk_engine.h>
#include <hven/detail/qp/walk/walk_trace.h>

namespace hven::detail {

namespace {

std::uint64_t ws_signature(const WorkingSet &ws) {
    std::uint64_t h = 0x9e3779b97f4a7c15ULL;
    const auto mix = [&h](std::uint64_t v) {
        h ^= v + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
    };
    for (std::size_t i = 0; i < ws.bound_state().size(); ++i) {
        if (ws.bound_state()[i] != BoundState::kFree) {
            mix((static_cast<std::uint64_t>(i) << 3) |
                static_cast<std::uint64_t>(ws.bound_state()[i]));
        }
    }
    mix(0xabcdefULL);
    for (const Index j : ws.active_ineq()) {
        mix(static_cast<std::uint64_t>(j));
    }
    return h;
}

// One elastic or hard event along the phase-1 direction.
struct Phase1Event {
    double alpha = 0.0;
    double jump = 0.0; // slope increase at a breakpoint (0 for a hard constraint)
    bool is_ineq = false;
    Index idx = -1;
    BoundState side = BoundState::kFree; // the bound reached (a bound event)
};

} // namespace

QpEngine::Phase1Exit QpEngine::run_phase1(Phase1Context &c) const {
    const QpProblem &qp = c.qp;
    WorkingSet &ws = c.ws;
    Vec &x = c.x;
    QpCounters &counters = c.counters;
    QpOptions &opts = c.eff_opts;
    const Index n = qp.n();
    const Index me = qp.me();
    const Index mi = qp.mi();
    const double inf_b = qp.infinite_bound;
    const auto finite = [inf_b](double b) { return std::abs(b) < inf_b; };

    // The walk's own tolerance for "violated": row_tolerance(row_scale, 0) at the current x.
    const auto row_tol = [&](double b, double norm1, double xmag) {
        return row_tolerance(std::max({1.0, std::abs(b), norm1 * xmag}), 0.0, opts);
    };
    const auto bound_tol = [&](double b, double xmag) {
        return row_tolerance(std::max({1.0, std::abs(b), xmag}), 0.0, opts);
    };

    // ---- Is the start infeasible at all? (x0 is in the box: start_center clamps it.) ----
    {
        const double xmag = x.lpNorm<Eigen::Infinity>();
        bool violated = false;
        if (me > 0) {
            const Vec r = qp.Ae * x - qp.be;
            for (Index j = 0; j < me && !violated; ++j) {
                violated = std::abs(r(j)) > row_tol(qp.be(j), c.ae_row_norm1(j), xmag);
            }
        }
        if (mi > 0 && !violated) {
            const Vec r = qp.Ai * x - qp.bi;
            for (Index j = 0; j < mi && !violated; ++j) {
                violated = r(j) > row_tol(qp.bi(j), c.ai_row_norm1(j), xmag);
            }
        }
        if (!violated) {
            return Phase1Exit::kSkipped; // the ordinary walk, exactly as with the option off
        }
    }
    ++counters.phase1_entries;

    // Phase 1 always converges its own refinement (the working rows to the refinement floor);
    // the mode run() set is restored on every way out.
    const EqpRefinement mode_in = eqp_refinement_;
    eqp_refinement_ = EqpRefinement::kConverged;
    struct ModeRestore {
        EqpRefinement &mode;
        EqpRefinement in;
        ~ModeRestore() { mode = in; }
    } const mode_restore{eqp_refinement_, mode_in};

    // The phase-1 work copy: identical data, its own gradient each minor; the lazy perturbation
    // relaxes its bi / box. H, Ae, Ai are the effective problem's, so every factor and border
    // built on it is the one phase 2 reuses.
    QpProblem qp1 = qp;

    // Frozen weights (section 3.1): the walk's row and bound scales at entry.
    const double xmag0 = x.lpNorm<Eigen::Infinity>();
    Vec s_row(mi);
    for (Index j = 0; j < mi; ++j) {
        s_row(j) = std::max({1.0, std::abs(qp.bi(j)), c.ai_row_norm1(j) * xmag0});
    }
    const auto s_bound = [&](Index i) {
        double b = 0.0;
        if (finite(qp.lower(i))) {
            b = std::max(b, std::abs(qp.lower(i)));
        }
        if (finite(qp.upper(i))) {
            b = std::max(b, std::abs(qp.upper(i)));
        }
        return std::max({1.0, b, xmag0});
    };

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
        c.face.factorized = false;
    };

    // One minor of the shared cap; false = the cap or a stop request.
    const auto spend = [&]() {
        if (counters.minor_iters >= c.eff_max_iter) {
            return false;
        }
        if (detail::poll_stop(c.stop, detail::StopPollSite::kWalk)) {
            return false;
        }
        ++counters.minor_iters;
        ++counters.phase1_minors;
        return true;
    };

    // One EQP on W through the walk's own path. `refused` = non-finite or residual-refused.
    const auto solve = [&](const QpProblem &P, detail::InertiaVerdict &verdict, bool &refused) {
        verdict = detail::InertiaVerdict::kOk;
        EqpResult e =
            c.eliminated_only
                ? eliminated_candidate(P, ws, x, c.kkt, c.face, counters, verdict, opts)
                : eqp_candidate(P, ws, x, c.kkt, c.face, *border_, counters, verdict, opts);
        if (verdict == detail::InertiaVerdict::kSuspect) {
            ++counters.inertia_suspect_verdicts;
        } else if (verdict == detail::InertiaVerdict::kWrong) {
            ++counters.inertia_wrong_verdicts;
        }
        refused = !e.x.allFinite() || e.residual_refused || e.shifted_refused;
        return e;
    };
    // The suspect ladder's rung (section 4b's): a decade of primal_delta, factor state
    // discarded. False when the ladder is spent.
    const auto escalate = [&]() {
        if (counters.suspect_escalations >= detail::kMaxSuspectEscalations) {
            return false;
        }
        ++counters.suspect_escalations;
        opts.primal_regularization *= detail::kSuspectDeltaFactor;
        discard_factor_state();
        return true;
    };
    const auto snap_pins = [&](const QpProblem &P) {
        for (Index i = 0; i < n; ++i) {
            const BoundState st = ws.bound_state()[static_cast<std::size_t>(i)];
            if (st == BoundState::kAtUpper) {
                x(i) = P.upper(i);
            } else if (st == BoundState::kAtLower || st == BoundState::kFixed) {
                x(i) = P.lower(i);
            }
        }
    };
    const auto clamp_to_box = [&] {
        for (Index i = 0; i < n; ++i) {
            x(i) = std::min(std::max(x(i), qp.lower(i)), qp.upper(i));
        }
    };
    // The projection onto the face (zero phase-1 gradient: g1 = -H x), one EQP.
    const auto project = [&](detail::InertiaVerdict &verdict, bool &refused) {
        qp1.g = -(qp1.H.selfadjointView<Eigen::Upper>() * x);
        return solve(qp1, verdict, refused);
    };
    Vec &Aix = c.Aix;
    const auto working_rows_met = [&] {
        Aix = qp.Ai * x;
        return working_row_residual(qp, ws, x, Aix, c.ai_row_norm1, c.ae_row_norm1, opts)
                   .in_floor_units <= detail::kInfeasibilityMarginFactor;
    };
    // The infeasible exits: x clamped (the l1 minimum-violation point's box image, the elastic
    // seed); multipliers are cleared by run()'s tail.
    const auto unverified = [&] {
        ++counters.certificate_row_refusals;
        ++counters.phase1_unverified_infeasible;
        return Phase1Exit::kNumericalError;
    };

    // =====================================================================================
    // ENTRY (section 3.1): the crash set is the seed W plus the seeding refresh_shifts' rows
    // (already in `ws`). Face entry: one EQP on W taken in full, with the QP's own gradient when
    // its verdict is kOk and it is no runaway, else the projection. An inconsistent W restarts
    // without the crash rows, then without the seed members (equality rows and kFixed only).
    // =====================================================================================
    const Vec x0 = x;
    int ladder = 0;
    Index entry_detector_removals = 0;
    for (;;) {
        if (!spend()) {
            return Phase1Exit::kIterationLimit;
        }
#ifdef HVEN_TESTING
        detail::testing::QpWalkMinorScope walk_obs(ws, x, counters, counters.minor_iters - 1);
        walk_obs.record().action = detail::testing::QpWalkAction::kPhase1;
#endif
        detail::InertiaVerdict verdict = detail::InertiaVerdict::kOk;
        bool refused = false;
        EqpResult e = solve(qp, verdict, refused);
        const bool take_qp = !refused && verdict == detail::InertiaVerdict::kOk &&
                             !is_runaway(qp, e.x, ws, opts);
        if (!take_qp) {
            if (refused && escalate()) {
                continue; // the same entry at the next rung
            }
            ++counters.phase1_projection_entries;
            e = project(verdict, refused);
            if (refused) {
                if (escalate()) {
                    continue;
                }
                return Phase1Exit::kNumericalError;
            }
        }
        // The entry detector (independent_working_set), on the factor this pass holds for W.
        if (opts.independent_working_set) {
            const detail::DepFactorView view = dep_factor_view(ws, c.kkt, c.face, *border_);
            const detail::EntryDetection det = detail::detect_dependency(qp, ws, view, opts);
            counters.dep_test_solves += det.solves;
            if (det.found && entry_detector_removals < n + mi + me &&
                remove_entry_dependency(ws, c.shift, det, nullptr, c.shift_refused)) {
                ++counters.entry_dependency_removals;
                ++counters.phase1_restarts;
                ++entry_detector_removals;
                x = x0;
                continue;
            }
            if (det.found) {
                ++counters.mandatory_dependent_entries;
            }
        }
        x = e.x;
        snap_pins(qp);
        if (working_rows_met()) {
            break;
        }
        // W is inconsistent: the restart ladder (section 3.1 step 3).
        x = x0;
        if (ladder == 0) {
            ++ladder;
            ++counters.phase1_restarts;
            std::vector<Index> crash;
            for (const Index j : ws.active_ineq()) {
                if (c.shift(j) > 0.0) {
                    crash.push_back(j);
                }
            }
            for (const Index j : crash) {
                ws.drop_ineq(j);
                if (!c.shift_refused.empty()) {
                    c.shift_refused[static_cast<std::size_t>(j)] = 1;
                }
            }
            if (!crash.empty()) {
                continue;
            }
        }
        if (ladder == 1) {
            ++ladder;
            ++counters.phase1_restarts;
            const std::vector<Index> rows = ws.active_ineq();
            for (const Index j : rows) {
                ws.drop_ineq(j);
            }
            for (Index i = 0; i < n; ++i) {
                auto &st = ws.bound_state()[static_cast<std::size_t>(i)];
                if (st == BoundState::kAtLower || st == BoundState::kAtUpper) {
                    st = BoundState::kFree;
                }
            }
            continue;
        }
        // The affine system (equality rows with the fixed variables) is inconsistent: its
        // residual is offered to the row half's certificate (verify_terminal_farkas).
        x = e.x;
        clamp_to_box();
        Aix = qp.Ai * x;
        if (verify_terminal_farkas(qp, ws, x, c.ai_row_norm1, c.ae_row_norm1,
                                   dep_factor_view(ws, c.kkt, c.face, *border_), counters, opts)) {
            ++counters.terminal_farkas_certificates;
            ++counters.phase1_certificates;
            return Phase1Exit::kInfeasible;
        }
        return unverified();
    }

    // =====================================================================================
    // THE PHASE-1 LOOP (sections 3.2-3.5).
    // =====================================================================================
    bool perturbed = false;
    bool bland = false;
    Index restores = 0;
    std::unordered_set<std::uint64_t> point_sigs; // working sets seen at this point
    std::vector<std::uint8_t> passed_row(static_cast<std::size_t>(mi), 0);
    std::vector<std::uint8_t> passed_bound(static_cast<std::size_t>(n), 0);
    std::vector<Index> passed_list; // rows j as j, bounds i as -(i + 1)
    Index zero_run = 0;
    const Index zero_cap = 2 * (n + mi) + 8;
    const auto point_moved = [&] {
        point_sigs.clear();
        for (const Index k : passed_list) {
            if (k >= 0) {
                passed_row[static_cast<std::size_t>(k)] = 0;
            } else {
                passed_bound[static_cast<std::size_t>(-k - 1)] = 0;
            }
        }
        passed_list.clear();
        zero_run = 0;
    };
    const auto restore_exact = [&](detail::InertiaVerdict &verdict, bool &refused) {
        qp1.bi = qp.bi;
        qp1.lower = qp.lower;
        qp1.upper = qp.upper;
        snap_pins(qp);
        perturbed = false;
        ++restores;
        ++counters.phase1_restores;
        const EqpResult e = project(verdict, refused);
        if (!refused) {
            x = e.x;
            snap_pins(qp);
        }
        point_moved();
    };

    Vec cgrad(n);
    std::vector<Index> v_rows;
    std::vector<Index> v_bounds;
    std::vector<int> v_bound_sign(static_cast<std::size_t>(n), 0); // +1 above upper, -1 below lower
    std::vector<Phase1Event> events;
    for (;;) {
        // ---- V at x, on the exact data, at the walk's tolerance ----
        const double xmag = x.lpNorm<Eigen::Infinity>();
        Aix = qp.Ai * x;
        v_rows.clear();
        v_bounds.clear();
        for (Index j = 0; j < mi; ++j) {
            if (!in_working(ws, j) && Aix(j) - qp.bi(j) > row_tol(qp.bi(j), c.ai_row_norm1(j), xmag)) {
                v_rows.push_back(j);
            }
        }
        for (Index i = 0; i < n; ++i) {
            v_bound_sign[static_cast<std::size_t>(i)] = 0;
            if (ws.bound_state()[static_cast<std::size_t>(i)] != BoundState::kFree) {
                continue;
            }
            if (x(i) > qp.upper(i) + bound_tol(qp.upper(i), xmag)) {
                v_bound_sign[static_cast<std::size_t>(i)] = 1;
                v_bounds.push_back(i);
            } else if (x(i) < qp.lower(i) - bound_tol(qp.lower(i), xmag)) {
                v_bound_sign[static_cast<std::size_t>(i)] = -1;
                v_bounds.push_back(i);
            }
        }
        if (v_rows.empty() && v_bounds.empty()) {
            if (perturbed) {
                // THE RESTORE (section 3.4): exact data, exact pins, one projection on W.
                if (!spend()) {
                    return Phase1Exit::kIterationLimit;
                }
                detail::InertiaVerdict verdict = detail::InertiaVerdict::kOk;
                bool refused = false;
                restore_exact(verdict, refused);
                if (refused) {
                    return Phase1Exit::kNumericalError;
                }
                continue;
            }
            // THE HAND-OFF (section 3.6): x into the box (it is within tolerance of it).
            clamp_to_box();
            return Phase1Exit::kHandOff;
        }
        if (!spend()) {
            clamp_to_box();
            return Phase1Exit::kIterationLimit;
        }
#ifdef HVEN_TESTING
        detail::testing::QpWalkMinorScope walk_obs(ws, x, counters, counters.minor_iters - 1);
        walk_obs.record().action = detail::testing::QpWalkAction::kPhase1;
#endif
        // ---- the phase-1 gradient and the EQP (section 3.2) ----
        cgrad.setZero();
        for (const Index j : v_rows) {
            for (Eigen::SparseMatrix<double, Eigen::RowMajor>::InnerIterator it(qp.Ai, j); it;
                 ++it) {
                cgrad(it.col()) += it.value() / s_row(j);
            }
        }
        for (const Index i : v_bounds) {
            cgrad(i) += static_cast<double>(v_bound_sign[static_cast<std::size_t>(i)]) / s_bound(i);
        }
        qp1.g = cgrad - qp1.H.selfadjointView<Eigen::Upper>() * x;
        detail::InertiaVerdict verdict = detail::InertiaVerdict::kOk;
        bool refused = false;
        const EqpResult e = solve(qp1, verdict, refused);
        if (refused) {
            if (escalate()) {
                continue;
            }
            clamp_to_box();
            return Phase1Exit::kNumericalError;
        }
        Vec p = e.x - x;
        for (Index i = 0; i < n; ++i) { // pins do not move
            if (ws.bound_state()[static_cast<std::size_t>(i)] != BoundState::kFree) {
                p(i) = 0.0;
            }
        }
        // The phase-1 multipliers: the LP's own at stationarity. r = c + A_E' l_E + A_W' l_W.
        price(qp1, ws, e, c.lambda_e, c.lambda_i, c.z);
        Vec r = cgrad;
        Vec ae_term = Vec::Zero(n);
        Vec ai_term = Vec::Zero(n);
        if (me > 0) {
            ae_term = qp.Ae.transpose() * c.lambda_e;
            r += ae_term;
        }
        if (mi > 0) {
            ai_term = qp.Ai.transpose() * c.lambda_i;
            r += ai_term;
        }
        const double lp_scale =
            std::max({cgrad.lpNorm<Eigen::Infinity>(), ae_term.lpNorm<Eigen::Infinity>(),
                      ai_term.lpNorm<Eigen::Infinity>(), std::numeric_limits<double>::min()});
        double free_res = 0.0;
        for (Index i = 0; i < n; ++i) {
            if (ws.bound_state()[static_cast<std::size_t>(i)] == BoundState::kFree) {
                free_res = std::max(free_res, std::abs(r(i)));
            }
        }
        const double p_inf = p.lpNorm<Eigen::Infinity>();
        const double step_tol = detail::qp_no_motion_tol(opts.feasibility_tol, xmag);
        const bool stationary =
            p_inf <= step_tol || free_res <= opts.optimality_tol * lp_scale;

        if (stationary) {
            // ---- drops (section 3.4): a strictly wrong-signed phase-1 multiplier ----
            const double thr = opts.optimality_tol * lp_scale;
            bool drop_row = false;
            Index drop_idx = -1;
            double best = 0.0;
            for (const Index j : ws.active_ineq()) {
                const double viol = -c.lambda_i(j);
                if (viol > thr) {
                    const double key = bland ? -static_cast<double>(j)
                                             : viol / std::max(qp.Ai.row(j).norm(),
                                                               detail::kEngineDenomTol);
                    if (drop_idx < 0 || key > best) {
                        best = key;
                        drop_idx = j;
                        drop_row = true;
                    }
                }
            }
            for (Index i = 0; i < n; ++i) {
                const BoundState st = ws.bound_state()[static_cast<std::size_t>(i)];
                const double zi = r(i); // the LP's bound multiplier
                const double viol = st == BoundState::kAtLower   ? -zi
                                    : st == BoundState::kAtUpper ? zi
                                                                 : 0.0;
                if (viol > thr) {
                    const double key = bland ? -static_cast<double>(mi + i) : viol;
                    if (drop_idx < 0 || key > best) {
                        best = key;
                        drop_idx = i;
                        drop_row = false;
                    }
                }
            }
            if (drop_idx >= 0) {
                if (drop_row) {
                    ws.drop_ineq(drop_idx);
                } else {
                    ws.bound_state()[static_cast<std::size_t>(drop_idx)] = BoundState::kFree;
                    ++counters.ws_drops_bound;
                }
                ++counters.ws_drops;
                ++counters.phase1_drops;
                continue;
            }
            // ---- a stationary positive sum (section 3.5) ----
            if (perturbed && restores < detail::kPhase1Restores) {
                restore_exact(verdict, refused);
                if (refused) {
                    clamp_to_box();
                    return Phase1Exit::kNumericalError;
                }
                continue;
            }
            Vec y_e = c.lambda_e;
            Vec y_i = Vec::Zero(mi);
            for (const Index j : ws.active_ineq()) {
                y_i(j) = std::max(0.0, c.lambda_i(j));
            }
            for (const Index j : v_rows) {
                y_i(j) = 1.0 / s_row(j);
            }
            clamp_to_box();
            if (farkas_certifies(qp, x, c.ai_row_norm1, c.ae_row_norm1, opts, y_e, y_i)) {
                ++counters.phase1_certificates;
                return Phase1Exit::kInfeasible;
            }
            Aix = qp.Ai * x;
            if (verify_terminal_farkas(qp, ws, x, c.ai_row_norm1, c.ae_row_norm1,
                                       dep_factor_view(ws, c.kkt, c.face, *border_), counters,
                                       opts)) {
                ++counters.terminal_farkas_certificates;
                ++counters.phase1_certificates;
                return Phase1Exit::kInfeasible;
            }
            return unverified();
        }

        // ---- orientation (section 3.2 step 3) ----
        double slope = cgrad.dot(p);
        if (slope > 0.0) {
            p = -p;
            slope = -slope;
        }
        if (!(std::abs(slope) > 1e3 * std::numeric_limits<double>::epsilon() *
                                    cgrad.lpNorm<Eigen::Infinity>() * p_inf)) {
            // A degenerate direction off a nonstationary point: the metric is indefinite.
            if (escalate()) {
                continue;
            }
            clamp_to_box();
            return Phase1Exit::kNumericalError;
        }

        // ---- the long-step line search (section 3.3) ----
        const Vec Aip = mi > 0 ? Vec(qp.Ai * p) : Vec();
        const Vec Aix1 = Aix; // exact = work matrix
        const auto line_search = [&](Phase1Event &stop, Index &passed) {
            events.clear();
            // Hard constraints: Harris pass 1 with a fraction of the walk's tolerance.
            double alpha_relaxed = std::numeric_limits<double>::infinity();
            std::vector<Phase1Event> hard;
            for (Index j = 0; j < mi; ++j) {
                if (in_working(ws, j) || passed_row[static_cast<std::size_t>(j)] != 0) {
                    continue;
                }
                const bool violated =
                    std::find(v_rows.begin(), v_rows.end(), j) != v_rows.end();
                const double rate = Aip(j);
                if (violated) {
                    if (rate < -detail::kEngineDenomTol) {
                        events.push_back({(Aix1(j) - qp1.bi(j)) / (-rate), -rate / s_row(j), true,
                                          j, BoundState::kFree});
                    }
                    continue;
                }
                if (rate <= detail::kEngineDenomTol) {
                    continue;
                }
                const double slack = std::max(0.0, qp1.bi(j) - Aix1(j));
                const double tol = 0.1 * row_tol(qp.bi(j), c.ai_row_norm1(j), xmag);
                alpha_relaxed = std::min(alpha_relaxed, (slack + tol) / rate);
                hard.push_back({slack / rate, rate, true, j, BoundState::kFree});
            }
            for (Index i = 0; i < n; ++i) {
                if (ws.bound_state()[static_cast<std::size_t>(i)] != BoundState::kFree ||
                    passed_bound[static_cast<std::size_t>(i)] != 0) {
                    continue;
                }
                const double pi = p(i);
                const int vs = v_bound_sign[static_cast<std::size_t>(i)];
                if (vs > 0 && pi < -detail::kEngineDenomTol) {
                    events.push_back({(x(i) - qp1.upper(i)) / (-pi), -pi / s_bound(i), false, i,
                                      BoundState::kAtUpper});
                } else if (vs < 0 && pi > detail::kEngineDenomTol) {
                    events.push_back({(qp1.lower(i) - x(i)) / pi, pi / s_bound(i), false, i,
                                      BoundState::kAtLower});
                }
                // The far side is hard for every free variable moving toward it.
                if (pi > detail::kEngineDenomTol && finite(qp1.upper(i)) && vs <= 0) {
                    const double slack = std::max(0.0, qp1.upper(i) - x(i));
                    const double tol = 0.1 * bound_tol(qp.upper(i), xmag);
                    alpha_relaxed = std::min(alpha_relaxed, (slack + tol) / pi);
                    hard.push_back({slack / pi, pi, false, i, BoundState::kAtUpper});
                } else if (pi < -detail::kEngineDenomTol && finite(qp1.lower(i)) && vs >= 0) {
                    const double slack = std::max(0.0, x(i) - qp1.lower(i));
                    const double tol = 0.1 * bound_tol(qp.lower(i), xmag);
                    alpha_relaxed = std::min(alpha_relaxed, (slack + tol) / (-pi));
                    hard.push_back({slack / (-pi), -pi, false, i, BoundState::kAtLower});
                }
            }
            // Harris pass 2: among ratios within the relaxed minimum, the largest pivot (Bland:
            // the least index, rows before bounds).
            const Phase1Event *hpick = nullptr;
            for (const Phase1Event &h : hard) {
                if (h.alpha > alpha_relaxed) {
                    continue;
                }
                if (hpick == nullptr) {
                    hpick = &h;
                    continue;
                }
                const bool better =
                    bland ? (h.is_ineq ? h.idx : mi + h.idx) <
                                (hpick->is_ineq ? hpick->idx : mi + hpick->idx)
                          : h.jump > hpick->jump;
                if (better) {
                    hpick = &h;
                }
            }
            const double alpha_h =
                hpick != nullptr ? hpick->alpha : std::numeric_limits<double>::infinity();
            std::sort(events.begin(), events.end(),
                      [](const Phase1Event &a, const Phase1Event &b) { return a.alpha < b.alpha; });
            double d = slope;
            passed = 0;
            for (const Phase1Event &ev : events) {
                if (ev.alpha >= alpha_h) {
                    break;
                }
                d += ev.jump;
                if (d >= 0.0) {
                    stop = ev;
                    return true;
                }
                ++passed;
            }
            if (hpick != nullptr) {
                stop = *hpick;
                stop.jump = 0.0;
                return true;
            }
            return false;
        };
        Phase1Event stop;
        Index passed = 0;
        if (!line_search(stop, passed)) {
            // No breakpoint and no blocker along a descent direction: rounding (phi_1 >= 0).
            clamp_to_box();
            return Phase1Exit::kNumericalError;
        }
        double alpha = std::max(0.0, stop.alpha);
        if (alpha * p_inf <= step_tol) {
            // ---- a zero-length step (section 3.4) ----
            const std::uint64_t sig = ws_signature(ws);
            const bool repeat = !point_sigs.insert(sig).second;
            if (repeat && !bland) {
                if (restores < detail::kPhase1Restores) {
                    // THE PHASE-1 PERTURBATION: every tied hard constraint relaxed outward by an
                    // index-keyed shift (QPD-P's Weyl key), so the re-run step is positive.
                    Index fresh = 0;
                    for (Index j = 0; j < mi; ++j) {
                        if (in_working(ws, j) || Aip(j) <= detail::kEngineDenomTol ||
                            std::find(v_rows.begin(), v_rows.end(), j) != v_rows.end()) {
                            continue;
                        }
                        const double t = row_tol(qp.bi(j), c.ai_row_norm1(j), xmag);
                        if (qp1.bi(j) - Aix1(j) <= t) {
                            const double eps =
                                t * (detail::kPerturbLo + detail::kPerturbSpan *
                                                              detail::perturb_weyl(j + 1));
                            qp1.bi(j) = std::max(qp1.bi(j), Aix1(j)) + eps;
                            ++fresh;
                        }
                    }
                    for (Index i = 0; i < n; ++i) {
                        if (ws.bound_state()[static_cast<std::size_t>(i)] != BoundState::kFree ||
                            v_bound_sign[static_cast<std::size_t>(i)] != 0) {
                            continue;
                        }
                        const double w = detail::perturb_weyl(mi + i + 1);
                        if (p(i) > detail::kEngineDenomTol && finite(qp1.upper(i))) {
                            const double t = bound_tol(qp.upper(i), xmag);
                            if (qp1.upper(i) - x(i) <= t) {
                                qp1.upper(i) = std::max(qp1.upper(i), x(i)) +
                                               t * (detail::kPerturbLo + detail::kPerturbSpan * w);
                                ++fresh;
                            }
                        } else if (p(i) < -detail::kEngineDenomTol && finite(qp1.lower(i))) {
                            const double t = bound_tol(qp.lower(i), xmag);
                            if (x(i) - qp1.lower(i) <= t) {
                                qp1.lower(i) = std::min(qp1.lower(i), x(i)) -
                                               t * (detail::kPerturbLo + detail::kPerturbSpan * w);
                                ++fresh;
                            }
                        }
                    }
                    if (fresh > 0) {
                        perturbed = true;
                        counters.phase1_perturbations += fresh;
                        if (!line_search(stop, passed)) {
                            clamp_to_box();
                            return Phase1Exit::kNumericalError;
                        }
                        alpha = std::max(0.0, stop.alpha);
                    }
                } else {
                    bland = true; // past the restore budget: least-index ties from here on
                }
            }
            if (bland && alpha * p_inf <= step_tol) {
                ++counters.phase1_bland_steps;
            }
            if (alpha * p_inf <= step_tol && ++zero_run > zero_cap) {
                ++counters.zero_motion_cap_hits;
                clamp_to_box();
                return Phase1Exit::kNumericalError;
            }
        }
        // ---- the step ----
        if (alpha * p_inf > step_tol) {
            x += alpha * p;
            point_moved();
        }
        counters.phase1_breakpoints_passed += passed;
        // ---- the constraint met joins W, after the dependency test ----
        bool dependent = false;
        if (opts.independent_working_set) {
            const detail::DepFactorView view = dep_factor_view(ws, c.kkt, c.face, *border_);
            dependent =
                test_candidate(qp1, ws, view, stop.is_ineq, stop.idx, counters, opts).dependent();
        }
        const bool breakpoint = stop.jump > 0.0;
        if (dependent) {
            // A breakpoint member is now satisfied and stays out of W; a dependent hard blocker
            // is passed over at this point (its rate is rounding in exact arithmetic).
            if (!breakpoint) {
                if (stop.is_ineq) {
                    passed_row[static_cast<std::size_t>(stop.idx)] = 1;
                    passed_list.push_back(stop.idx);
                } else {
                    passed_bound[static_cast<std::size_t>(stop.idx)] = 1;
                    passed_list.push_back(-stop.idx - 1);
                }
            }
            continue;
        }
        if (stop.is_ineq) {
            ws.add_ineq(stop.idx);
        } else {
            ws.bound_state()[static_cast<std::size_t>(stop.idx)] = stop.side;
            x(stop.idx) = stop.side == BoundState::kAtUpper ? qp1.upper(stop.idx)
                                                            : qp1.lower(stop.idx);
            ++counters.ws_adds_bound;
        }
        ++counters.ws_adds;
    }
}

} // namespace hven::detail
