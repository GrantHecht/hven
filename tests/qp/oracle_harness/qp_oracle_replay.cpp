// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// qp_oracle_replay -- the replay half of the QP oracle harness (tests/qp/oracle_harness/README.md).
// A TEST-ONLY tool, like hven_witness_replay: a plain executable, no gtest, no ctest registration,
// not linked into anything else. It loads one D4QP dump (docs/qp-dump-format.md; the loader is
// tests/qp/support/qp_dump.h), solves it under each named ARM on a fresh engine, and writes one
// result file per arm for the harness's Python judge (judge.py), which recomputes every KKT
// quantity on its own. Nothing here classifies.
//
// usage: hven_qp_oracle_replay DUMP OUTDIR ARM[,ARM...]
//
// Arms (each a fresh engine; the dump's own QpOptions, seed and overrides unless stated):
//   base   the walk as dumped                 wit  base + stationarity_witness_reading
//   rk db rb eb pt   base + ONE degeneracy option (repair_key, drop_band, ratio_band,
//                    exchange_band, perturbation)
//   on     base with walk-degen's converged_refinement and strict_row_certificate both on;
//          off both off; cr / src only that one of the two on
//   bmf omf   base / on with the EXPERIMENTAL metric_free_independence on (qp-indep S1), the
//          default independence_sigma_tol; bmf7 omf7 / bmf5 omf5 the same at tau_sigma 1e-7 / 1e-5
//   ipqp   detail::IpqpEngine, default IpqpOptions, the trust region folded into the box
//   ssn    detail::SsnEngine, default SsnOptions, start x = the dump's seed x (or 0) with zero
//          multipliers, the dump's overrides
// A dump whose `result` line carries `src=external` (corpus B, written by mm_convert.py) runs on
// default-constructed QpOptions instead of the dumped opts line.
//
// Result file OUTDIR/<arm>.res, text:
//   QPRES 1 / arm A / status S / wall_s W / then `k <name> <value>` counter lines (minors, facts,
//   the QPD and witness tables, the terminal certificate gate's reading on the exported point:
//   gate_holds, gate_kind, gate_bound_worst, gate_signs_hold, gate_row_gray), then the vectors
//   `x n`, `lambda_e me`, `lambda_i mi`, `z n`, `tr_active n` (one value per line, %.17g).
// An arm that throws writes `status threw` and the message on a `what` line, no vectors.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

#include <hven/core/solver_counters.h>
#include <hven/detail/qp/ipqp/ipqp_engine.h>
#include <hven/detail/qp/ssn/ssn_engine.h>
#include <hven/detail/qp/walk/walk_engine.h>
#include <hven/detail/qp/working_set.h>

#include "qp/support/qp_dump.h"

namespace {

using hven::Index;
using hven::QpStatus;
using hven::Vec;
using hven::detail::QpSolution;
using hven::test_support::QpDump;

const char *status_name(QpStatus s) {
    switch (s) {
    case QpStatus::kOptimal:
        return "optimal";
    case QpStatus::kIterationLimit:
        return "iteration_limit";
    case QpStatus::kInfeasible:
        return "infeasible";
    case QpStatus::kNumericalError:
        return "numerical_error";
    case QpStatus::kInexact:
        return "inexact";
    }
    return "other";
}

// The effective trust-region radius of the dumped solve (+inf override = the options' radius).
double effective_tr(const QpDump &d) {
    return std::isfinite(d.overrides.trust_region_radius) ? d.overrides.trust_region_radius
                                                          : d.opts.trust_region_radius;
}

// The effective box: the real bounds intersected with |x - x0|_inf <= tr about
// x0 = clamp(seed_x or 0, lower, upper) (docs/qp-dump-format.md).
void effective_box(const QpDump &d, Vec &lo, Vec &up) {
    lo = d.qp.lower;
    up = d.qp.upper;
    const double tr = effective_tr(d);
    if (!std::isfinite(tr)) {
        return;
    }
    const Index n = d.qp.n();
    for (Index i = 0; i < n; ++i) {
        const double x0 = std::clamp(d.has_seed ? d.seed.x(i) : 0.0, d.qp.lower(i), d.qp.upper(i));
        lo(i) = std::max(lo(i), x0 - tr);
        up(i) = std::min(up(i), x0 + tr);
    }
}

struct ArmOut {
    std::string status;
    double wall = 0.0;
    std::vector<std::pair<std::string, double>> k;
    Vec x, le, li, z;
    std::vector<bool> tr_active;
    std::string what;
};

void put_vec(std::FILE *f, const char *name, const Vec &v) {
    std::fprintf(f, "%s %ld\n", name, static_cast<long>(v.size()));
    for (Index i = 0; i < v.size(); ++i) {
        std::fprintf(f, "%.17g\n", v(i));
    }
}

void write_out(const std::string &path, const std::string &arm, const ArmOut &o) {
    const std::string tmp = path + ".tmp";
    std::FILE *f = std::fopen(tmp.c_str(), "w");
    if (f == nullptr) {
        throw std::runtime_error("cannot write " + tmp);
    }
    std::fprintf(f, "QPRES 1\narm %s\nstatus %s\nwall_s %.6f\n", arm.c_str(), o.status.c_str(),
                 o.wall);
    if (!o.what.empty()) {
        std::string w = o.what;
        std::replace(w.begin(), w.end(), '\n', ' ');
        std::fprintf(f, "what %s\n", w.c_str());
    }
    for (const auto &[name, v] : o.k) {
        std::fprintf(f, "k %s %.17g\n", name.c_str(), v);
    }
    if (o.status != "threw") {
        put_vec(f, "x", o.x);
        put_vec(f, "lambda_e", o.le);
        put_vec(f, "lambda_i", o.li);
        put_vec(f, "z", o.z);
        std::fprintf(f, "tr_active %ld\n", static_cast<long>(o.tr_active.size()));
        for (const bool b : o.tr_active) {
            std::fprintf(f, "%d\n", b ? 1 : 0);
        }
    }
    std::fclose(f);
    std::filesystem::rename(tmp, path);
}

// The walk's own terminal certificate gate (QpEngine::terminal_certificate_gate), read on the
// EXPORTED point against the effective box. The working set is rebuilt from the exported
// bound_state / ineq_active, with each TR-held index pinned at the effective bound it sits on (the
// export reports those kFree). This is the gate as a caller can reconstruct it, not the walk's
// internal working set; the harness records it as the walk's own certificate's reading.
void gate_reading(const QpDump &d, const hven::QpOptions &opts, const QpSolution &s, ArmOut &o) {
    using hven::BoundState;
    const Index n = d.qp.n();
    if (s.x.size() != n || static_cast<Index>(s.bound_state.size()) != n ||
        static_cast<Index>(s.ineq_active.size()) != d.qp.mi()) {
        return;
    }
    hven::detail::QpProblem q = d.qp;
    effective_box(d, q.lower, q.upper);
    hven::detail::WorkingSet ws(n, q.mi());
    for (Index i = 0; i < n; ++i) {
        BoundState b = s.bound_state[static_cast<std::size_t>(i)];
        const bool tr = static_cast<std::size_t>(i) < s.tr_active.size() &&
                        s.tr_active[static_cast<std::size_t>(i)];
        if (tr) {
            b = std::abs(s.x(i) - q.lower(i)) <= std::abs(q.upper(i) - s.x(i))
                    ? BoundState::kAtLower
                    : BoundState::kAtUpper;
        }
        ws.bound_state()[static_cast<std::size_t>(i)] = b;
    }
    for (Index j = 0; j < q.mi(); ++j) {
        if (s.ineq_active[static_cast<std::size_t>(j)]) {
            ws.add_ineq(j);
        }
    }
    Vec ai1 = Vec::Zero(q.mi());
    Vec ae1 = Vec::Zero(q.me());
    for (Index r = 0; r < q.Ai.outerSize(); ++r) {
        for (Eigen::SparseMatrix<double, Eigen::RowMajor>::InnerIterator it(q.Ai, r); it; ++it) {
            ai1(r) += std::abs(it.value());
        }
    }
    for (Index r = 0; r < q.Ae.outerSize(); ++r) {
        for (Eigen::SparseMatrix<double, Eigen::RowMajor>::InnerIterator it(q.Ae, r); it; ++it) {
            ae1(r) += std::abs(it.value());
        }
    }
    // The TR-held z is exported as 0; the gate reads z at a pinned index, so hand it the
    // stationarity residual there (the internal TR dual), as qp_dump_kkt reads it.
    Vec z = s.z;
    {
        Vec r = q.H.selfadjointView<Eigen::Upper>() * s.x + q.g;
        if (q.me() > 0 && s.lambda_e.size() == q.me()) {
            r += q.Ae.transpose() * s.lambda_e;
        }
        if (q.mi() > 0 && s.lambda_i.size() == q.mi()) {
            r += q.Ai.transpose() * s.lambda_i;
        }
        for (Index i = 0; i < n; ++i) {
            if (static_cast<std::size_t>(i) < s.tr_active.size() &&
                s.tr_active[static_cast<std::size_t>(i)]) {
                z(i) = r(i);
            }
        }
    }
    hven::QpOptions eff = opts;
    if (d.overrides.dual_regularization >= 0.0) {
        eff.dual_regularization = d.overrides.dual_regularization;
    }
    if (d.overrides.primal_regularization >= 0.0) {
        eff.primal_regularization = d.overrides.primal_regularization;
    }
    try {
        const hven::detail::QpEngine engine(opts, d.threads, hven::linear::DensePolicy::kNever);
        const auto v = engine.terminal_certificate_gate(q, ws, s.x, s.lambda_e, s.lambda_i, z, ai1,
                                                        ae1, false, eff);
        o.k.emplace_back("gate_holds", v.holds ? 1.0 : 0.0);
        o.k.emplace_back("gate_kind", static_cast<double>(static_cast<int>(v.kind)));
        o.k.emplace_back("gate_bound_worst", v.bound_worst);
        o.k.emplace_back("gate_signs_hold", v.signs_hold ? 1.0 : 0.0);
        o.k.emplace_back("gate_row_gray", v.row_gray ? 1.0 : 0.0);
    } catch (const std::exception &) {
        o.k.emplace_back("gate_threw", 1.0);
    }
}

void walk_counters(const hven::QpCounters &c, ArmOut &o) {
    o.k.emplace_back("minors", static_cast<double>(c.minor_iters));
    o.k.emplace_back("facts", static_cast<double>(c.factorizations));
    o.k.emplace_back("degenerate_steps", static_cast<double>(c.degenerate_steps));
    // walk-degen round 2: the refinement's cost and the new exits' counters.
    o.k.emplace_back("eqp_refine_steps", static_cast<double>(c.eqp_refine_steps));
    o.k.emplace_back("border_refine_steps", static_cast<double>(c.border_refine_steps));
    o.k.emplace_back("eqp_polish_steps", static_cast<double>(c.eqp_polish_steps));
    o.k.emplace_back("dead_end_farkas_certificates",
                     static_cast<double>(c.dead_end_farkas_certificates));
    o.k.emplace_back("dead_end_uncertified_violations",
                     static_cast<double>(c.dead_end_uncertified_violations));
    o.k.emplace_back("probe_unverified_restores", static_cast<double>(c.probe_unverified_restores));
    o.k.emplace_back("ascent_saddle_rides", static_cast<double>(c.ascent_saddle_rides));
    o.k.emplace_back("ascent_refusals", static_cast<double>(c.ascent_refusals));
    o.k.emplace_back("farkas_rounding_refusals", static_cast<double>(c.farkas_rounding_refusals));
    // qp-indep S1: the cost counters and the metric-free test's own (0 with the option off).
    o.k.emplace_back("schur_updates", static_cast<double>(c.schur_updates));
    o.k.emplace_back("dep_test_solves", static_cast<double>(c.dep_test_solves));
    o.k.emplace_back("dense_factorizations", static_cast<double>(c.dense_factorizations));
#define HVEN_QPR_INDEP(f) o.k.emplace_back(#f, static_cast<double>(c.f));
    HVEN_QPR_INDEP(indep_tests)
    HVEN_QPR_INDEP(indep_independent)
    HVEN_QPR_INDEP(indep_dependent)
    HVEN_QPR_INDEP(indep_near_dependent)
    HVEN_QPR_INDEP(indep_undecided)
    HVEN_QPR_INDEP(indep_remeasures)
    HVEN_QPR_INDEP(indep_qr_updates)
    HVEN_QPR_INDEP(indep_qr_refreshes)
    HVEN_QPR_INDEP(indep_ungated_growth)
    HVEN_QPR_INDEP(indep_readings)
    HVEN_QPR_INDEP(indep_reading_releases)
    HVEN_QPR_INDEP(indep_reading_stuck)
    HVEN_QPR_INDEP(indep_fixed_part_readings)
    HVEN_QPR_INDEP(indep_reading_fallbacks)
    HVEN_QPR_INDEP(indep_cap_passes)
    HVEN_QPR_INDEP(indep_exit_implied)
    HVEN_QPR_INDEP(indep_exit_exchange)
    HVEN_QPR_INDEP(indep_exit_passover)
    HVEN_QPR_INDEP(indep_exit_end)
    HVEN_QPR_INDEP(indep_exchange_retest_refusals)
    HVEN_QPR_INDEP(indep_exchange_retries)
    HVEN_QPR_INDEP(indep_dual_jump_refusals)
    HVEN_QPR_INDEP(indep_exchange_no_leaver)
    HVEN_QPR_INDEP(indep_farkas_certificates)
    HVEN_QPR_INDEP(indep_farkas_refusals)
    HVEN_QPR_INDEP(indep_remeasure_cache_hits)
    HVEN_QPR_INDEP(indep_witnessed)
    HVEN_QPR_INDEP(indep_degraded_readings)
    HVEN_QPR_INDEP(indep_degraded_passes)
    HVEN_QPR_INDEP(indep_normal_returns)
    HVEN_QPR_INDEP(indep_exchange_lemma_passes)
    HVEN_QPR_INDEP(indep_exit_degraded_exchange)
    HVEN_QPR_INDEP(indep_exit_degraded_admission)
    HVEN_QPR_INDEP(indep_exchange_lockouts)
    HVEN_QPR_INDEP(indep_marginal_drops)
    HVEN_QPR_INDEP(indep_marginal_cert_reads)
    HVEN_QPR_INDEP(indep_marginal_cert_holds)
    HVEN_QPR_INDEP(indep_remeasure_budget_refusals)
    HVEN_QPR_INDEP(indep_floor_remeasures)
    HVEN_QPR_INDEP(indep_e4a_excluded)
    HVEN_QPR_INDEP(eqp_nullspace_passes)
    HVEN_QPR_INDEP(eqp_nullspace_uncertified)
    HVEN_QPR_INDEP(eqp_nullspace_not_current)
    HVEN_QPR_INDEP(eqp_nullspace_order_cap)
    HVEN_QPR_INDEP(eqp_nullspace_singular)
    HVEN_QPR_INDEP(eqp_nullspace_nonfinite)
    HVEN_QPR_INDEP(eqp_nullspace_order_max)
    HVEN_QPR_INDEP(eqp_nullspace_order_sum)
    HVEN_QPR_INDEP(eqp_nullspace_indefinite)
    // qp-indep design rev 6 P0: the certification census.
    HVEN_QPR_INDEP(indep_census_passes)
    HVEN_QPR_INDEP(indep_census_certified)
    HVEN_QPR_INDEP(indep_census_fallback)
    HVEN_QPR_INDEP(indep_census_above_cap)
    HVEN_QPR_INDEP(indep_census_return_under_cap)
    HVEN_QPR_INDEP(indep_census_entry)
    HVEN_QPR_INDEP(indep_census_unread_growth)
    HVEN_QPR_INDEP(indep_census_untested_growth)
    HVEN_QPR_INDEP(indep_census_below_tau_growth)
    HVEN_QPR_INDEP(indep_census_degraded)
    HVEN_QPR_INDEP(indep_census_shape_mismatch)
    HVEN_QPR_INDEP(indep_census_not_current)
    HVEN_QPR_INDEP(indep_census_order_cap)
    HVEN_QPR_INDEP(indep_census_singular)
    HVEN_QPR_INDEP(indep_census_nonfinite)
    HVEN_QPR_INDEP(indep_census_entry_seeded)
    HVEN_QPR_INDEP(indep_census_release_discards)
    HVEN_QPR_INDEP(indep_census_refused_rho_at_rank_tol)
    HVEN_QPR_INDEP(indep_census_refused_rho_above_rank_tol)
    HVEN_QPR_INDEP(indep_census_nf_max)
    HVEN_QPR_INDEP(indep_census_nf_max_above_cap)
    HVEN_QPR_INDEP(indep_census_order_max)
    HVEN_QPR_INDEP(indep_census_order_max_above_cap)
#undef HVEN_QPR_INDEP
    o.k.emplace_back("row_accuracy_polish_opens", static_cast<double>(c.row_accuracy_polish_opens));
    o.k.emplace_back("terminal_polish_solves", static_cast<double>(c.terminal_polish_solves));
    o.k.emplace_back("terminal_polish_adopted", static_cast<double>(c.terminal_polish_adopted));
    o.k.emplace_back("dep_blocker_terminations", static_cast<double>(c.dep_blocker_terminations));
    o.k.emplace_back("zero_motion_exhausted", static_cast<double>(c.zero_motion_exhausted));
    // qp-degen D1: the cycle-proof memory, and the stops and LA cost the crawler tables read.
    o.k.emplace_back("cycle_events", static_cast<double>(c.cycle_events));
    o.k.emplace_back("cycle_stops", static_cast<double>(c.cycle_stops));
    o.k.emplace_back("point_memory_holds", static_cast<double>(c.point_memory_holds));
    o.k.emplace_back("stagnation_stops", static_cast<double>(c.stagnation_stops));
    o.k.emplace_back("zero_motion_cap_hits", static_cast<double>(c.zero_motion_cap_hits));
    o.k.emplace_back("symbolic_analyses", static_cast<double>(c.symbolic_analyses));
#define HVEN_QPH_PUT(f, absent) o.k.emplace_back(#f, static_cast<double>(c.f));
    HVEN_QPD_COUNTERS_FIELDS(HVEN_QPH_PUT)
#undef HVEN_QPH_PUT
#define HVEN_QPH_PUT(f, absent) o.k.emplace_back(#f, static_cast<double>(c.witness.f));
    HVEN_WITNESS_COUNTERS_FIELDS(HVEN_QPH_PUT)
#undef HVEN_QPH_PUT
}

// qp-terminal-cert: the walk's own terminal certificate reading at its kOptimal exit
// (QpSolution::certificate; detail/qp/walk/terminal_certificate.h), as the walk took it, and the
// terminal_cert_* counters. cert_read = 0 where no kOptimal exit was reached.
void cert_reading(const QpSolution &s, ArmOut &o) {
    const auto &c = s.certificate;
    o.k.emplace_back("cert_read", c.read ? 1.0 : 0.0);
    o.k.emplace_back("cert_holds", c.holds ? 1.0 : 0.0);
    o.k.emplace_back("cert_reason", static_cast<double>(static_cast<int>(c.reason)));
    o.k.emplace_back("cert_row", c.row);
    o.k.emplace_back("cert_bound", c.bound);
    o.k.emplace_back("cert_cap", c.cap);
    o.k.emplace_back("cert_cap_resid", c.cap_residual);
    o.k.emplace_back("cert_cap_floor", c.cap_floor);
    o.k.emplace_back("cert_stat", c.stationarity);
    o.k.emplace_back("cert_sign", c.sign);
    o.k.emplace_back("cert_compl", c.complementarity);
    o.k.emplace_back("cert_nonconvex", c.nonconvex ? 1.0 : 0.0);
    o.k.emplace_back("cert_trusted", c.inertia_trusted ? 1.0 : 0.0);
    o.k.emplace_back("cert_weak", static_cast<double>(c.weakly_active));
    o.k.emplace_back("cert_repriced", static_cast<double>(c.repriced));
    o.k.emplace_back("cert_resolve_tried", c.resolve_tried ? 1.0 : 0.0);
    o.k.emplace_back("cert_resolve_solved", c.resolve_solved ? 1.0 : 0.0);
    o.k.emplace_back("cert_resolve_reason",
                     static_cast<double>(static_cast<int>(c.resolve_reason)));
    o.k.emplace_back("cert_resolve_row", c.resolve_row);
    o.k.emplace_back("cert_resolve_bound", c.resolve_bound);
    o.k.emplace_back("cert_resolve_stat", c.resolve_stationarity);
    o.k.emplace_back("cert_resolve_sign", c.resolve_sign);
    o.k.emplace_back("cert_resolve_compl", c.resolve_complementarity);
    const hven::QpCounters &k = s.counters;
#define HVEN_QPH_CERT(f) o.k.emplace_back(#f, static_cast<double>(k.f));
    HVEN_QPH_CERT(terminal_cert_reads)
    HVEN_QPH_CERT(terminal_cert_row_structural)
    HVEN_QPH_CERT(terminal_cert_row_gray)
    HVEN_QPH_CERT(terminal_cert_bound)
    HVEN_QPH_CERT(terminal_cert_cap)
    HVEN_QPH_CERT(terminal_cert_sign)
    HVEN_QPH_CERT(terminal_cert_stationarity)
    HVEN_QPH_CERT(terminal_cert_complementarity)
    HVEN_QPH_CERT(terminal_cert_second_order)
    HVEN_QPH_CERT(terminal_cert_weakly_active)
    HVEN_QPH_CERT(terminal_cert_reprices)
    HVEN_QPH_CERT(terminal_cert_resolves)
    HVEN_QPH_CERT(terminal_cert_resolve_adoptions)
    HVEN_QPH_CERT(terminal_cert_gray_returns)
    HVEN_QPH_CERT(terminal_cert_releases)
    HVEN_QPH_CERT(terminal_cert_inertia_rereads)
    HVEN_QPH_CERT(terminal_cert_inertia_reread_flips)
    HVEN_QPH_CERT(terminal_cert_refusals)
    HVEN_QPH_CERT(terminal_cert_bound_exports)
#undef HVEN_QPH_CERT
}

ArmOut run_walk(const QpDump &d, const hven::QpOptions &opts) {
    ArmOut o;
    const auto t0 = std::chrono::steady_clock::now();
    const hven::detail::QpEngine engine(opts, d.threads, hven::linear::DensePolicy::kNever);
    const QpSolution s =
        d.has_seed ? engine.solve(d.qp, d.seed, d.overrides) : engine.solve(d.qp, d.overrides);
    o.wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    o.status = status_name(s.status);
    o.x = s.x;
    o.le = s.lambda_e;
    o.li = s.lambda_i;
    o.z = s.z;
    o.tr_active = s.tr_active;
    walk_counters(s.counters, o);
    gate_reading(d, opts, s, o);
    cert_reading(s, o);
    return o;
}

ArmOut run_ipqp(const QpDump &d, const hven::QpOptions &opts) {
    ArmOut o;
    hven::detail::QpProblem q = d.qp;
    effective_box(d, q.lower, q.upper);
    hven::QpSolveOverrides ov = d.overrides;
    ov.trust_region_radius = std::numeric_limits<double>::infinity();
    hven::QpOptions io = opts;
    io.trust_region_radius = std::numeric_limits<double>::infinity();
    const auto t0 = std::chrono::steady_clock::now();
    hven::detail::IpqpEngine engine(io, d.threads);
    const hven::detail::IpqpResult r = engine.solve(q, nullptr, hven::IpqpOptions{}, ov);
    o.wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    o.status = status_name(r.status);
    o.x = r.x;
    o.le = r.lambda_e;
    o.li = r.lambda_i;
    o.z = r.z;
    o.tr_active.assign(static_cast<std::size_t>(q.n()), false);
    o.k.emplace_back("ipqp_iters", static_cast<double>(r.counters.ipqp_iters));
    o.k.emplace_back("escape_reason", static_cast<double>(static_cast<int>(r.escape_reason)));
    o.k.emplace_back("declined_pinned", r.declined_pinned ? 1.0 : 0.0);
    return o;
}

ArmOut run_ssn(const QpDump &d, const hven::QpOptions &opts) {
    ArmOut o;
    const Index n = d.qp.n();
    hven::detail::SsnStart st;
    st.x = d.has_seed ? Vec(d.seed.x) : Vec(Vec::Zero(n));
    st.lambda_e = Vec::Zero(d.qp.me());
    st.lambda_i = Vec::Zero(d.qp.mi());
    st.z = Vec::Zero(n);
    const auto t0 = std::chrono::steady_clock::now();
    hven::detail::SsnEngine engine(opts, d.threads, hven::linear::DensePolicy::kNever);
    hven::detail::SsnResult r;
    engine.solve(d.qp, st, hven::detail::SsnOptions{}, d.overrides, &r);
    o.wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    o.status = status_name(r.status);
    o.x = r.x;
    o.le = r.lambda_e;
    o.li = r.lambda_i;
    o.z = r.z;
    o.tr_active.assign(static_cast<std::size_t>(n), false);
    o.k.emplace_back("ssn_iters", static_cast<double>(r.iters));
    o.k.emplace_back("escape_reason", static_cast<double>(static_cast<int>(r.escape_reason)));
    return o;
}

} // namespace

int main(int argc, char **argv) {
    if (argc != 4) {
        std::fprintf(stderr, "usage: hven_qp_oracle_replay DUMP OUTDIR ARM[,ARM...]\n");
        return 2;
    }
    const std::string dump_path = argv[1];
    const std::string outdir = argv[2];
    std::vector<std::string> arms;
    {
        std::stringstream ss(argv[3]);
        std::string a;
        while (std::getline(ss, a, ',')) {
            if (!a.empty()) {
                arms.push_back(a);
            }
        }
    }
    QpDump d;
    try {
        d = hven::test_support::load_qp_dump(dump_path);
    } catch (const std::exception &e) {
        std::fprintf(stderr, "qp_oracle_replay: %s\n", e.what());
        return 3;
    }
    hven::QpOptions base = d.opts;
    if (d.result.find("src=external") != std::string::npos) {
        base = hven::QpOptions{};
    }
    std::filesystem::create_directories(outdir);
    int rc = 0;
    for (const std::string &arm : arms) {
        ArmOut o;
        try {
            hven::QpOptions opts = base;
            if (arm == "base") {
                o = run_walk(d, opts);
            } else if (arm == "wit") {
                opts.stationarity_witness_reading = true;
                o = run_walk(d, opts);
            } else if (arm == "rk") {
                opts.degeneracy_repair_key = true;
                o = run_walk(d, opts);
            } else if (arm == "db") {
                opts.degeneracy_drop_band = true;
                o = run_walk(d, opts);
            } else if (arm == "rb") {
                opts.degeneracy_ratio_band = true;
                o = run_walk(d, opts);
            } else if (arm == "eb") {
                opts.degeneracy_exchange_band = true;
                o = run_walk(d, opts);
            } else if (arm == "pt") {
                opts.degeneracy_perturbation = true;
                o = run_walk(d, opts);
            } else if (arm == "on" || arm == "off" || arm == "cr" || arm == "src") {
                // walk-degen's experimental switches, set explicitly whatever the dump carries:
                // on both, off neither, cr / src only that one.
                opts.converged_refinement = arm == "on" || arm == "cr";
                opts.strict_row_certificate = arm == "on" || arm == "src";
                o = run_walk(d, opts);
            } else if (arm == "bmf" || arm == "omf" || arm == "bmf7" || arm == "omf7" ||
                       arm == "bmf5" || arm == "omf5") {
                // qp-indep S1: the experimental metric-free independence test on the base or the
                // on arm, at the default tau_sigma or 1e-7 / 1e-5.
                const bool on_arm = arm[0] == 'o';
                opts.converged_refinement = on_arm;
                opts.strict_row_certificate = on_arm;
                if (!on_arm) {
                    opts.converged_refinement = base.converged_refinement;
                    opts.strict_row_certificate = base.strict_row_certificate;
                }
                opts.metric_free_independence = true;
                if (arm.size() == 4) {
                    opts.independence_sigma_tol = arm[3] == '7' ? 1e-7 : 1e-5;
                }
                o = run_walk(d, opts);
            } else if (arm == "ipqp") {
                o = run_ipqp(d, opts);
            } else if (arm == "ssn") {
                o = run_ssn(d, opts);
            } else {
                std::fprintf(stderr, "qp_oracle_replay: unknown arm %s\n", arm.c_str());
                rc = 2;
                continue;
            }
        } catch (const std::exception &e) {
            o = ArmOut{};
            o.status = "threw";
            o.what = e.what();
        }
        try {
            write_out(outdir + "/" + arm + ".res", arm, o);
        } catch (const std::exception &e) {
            std::fprintf(stderr, "qp_oracle_replay: %s\n", e.what());
            rc = 3;
        }
    }
    return rc;
}
