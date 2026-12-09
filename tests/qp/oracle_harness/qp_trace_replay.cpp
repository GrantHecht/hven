// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// qp_trace_replay -- the per-minor companion of qp_oracle_replay
// (tests/qp/oracle_harness/README.md). A TEST-ONLY diagnostic tool built against the HVEN_TESTING
// library (the walk's read-only trace seam, walk_trace.h): it solves one D4QP dump under one arm
// and prints the status, every nonzero QpCounters field, and one TSV line per minor iteration.
// Nothing here classifies or decides.
//
// usage: hven_qp_trace_replay DUMP ARM
//   ARM: base | rk | db | rb | eb | pt | on | off | cr | src   (as in qp_oracle_replay)

#include <cmath>
#include <cstdio>
#include <exception>
#include <string>

#include <hven/core/solver_counters.h>
#include <hven/detail/qp/walk/walk_engine.h>
#include <hven/detail/qp/walk/walk_trace.h>

#include "qp/support/qp_dump.h"

namespace {

using hven::detail::testing::QpWalkMinorRecord;
using hven::detail::testing::QpWalkObserver;

void print_counters(const hven::QpCounters &c) {
#define HVEN_QPT_PUT(f)                                                                            \
    if (static_cast<double>(c.f) != 0.0) {                                                         \
        std::printf("k %s %.17g\n", #f, static_cast<double>(c.f));                                 \
    }
    HVEN_QPT_PUT(factorizations)
    HVEN_QPT_PUT(schur_updates)
    HVEN_QPT_PUT(minor_iters)
    HVEN_QPT_PUT(eqp_refine_steps)
    HVEN_QPT_PUT(border_refine_steps)
    HVEN_QPT_PUT(eqp_refine_iters)
    HVEN_QPT_PUT(eqp_residual_refusals)
    HVEN_QPT_PUT(eqp_row_drift_refusals)
    HVEN_QPT_PUT(eqp_polish_steps)
    HVEN_QPT_PUT(verdict_refine_steps)
    HVEN_QPT_PUT(suspect_escalations)
    HVEN_QPT_PUT(dual_regularization_decreases)
    HVEN_QPT_PUT(k0_reused)
    HVEN_QPT_PUT(symbolic_analyses)
    HVEN_QPT_PUT(ws_adds)
    HVEN_QPT_PUT(ws_drops)
    HVEN_QPT_PUT(shift_adds)
    HVEN_QPT_PUT(degenerate_steps)
    HVEN_QPT_PUT(degenerate_run_max)
    HVEN_QPT_PUT(ws_adds_bound)
    HVEN_QPT_PUT(ws_drops_bound)
    HVEN_QPT_PUT(distinct_ineq_added)
    HVEN_QPT_PUT(distinct_bound_added)
    HVEN_QPT_PUT(drop_ties)
    HVEN_QPT_PUT(ratio_ties)
    HVEN_QPT_PUT(dep_test_solves)
    HVEN_QPT_PUT(dep_tests)
    HVEN_QPT_PUT(dep_dependent)
    HVEN_QPT_PUT(dep_undecidable)
    HVEN_QPT_PUT(entry_dependency_removals)
    HVEN_QPT_PUT(mandatory_dependent_entries)
    HVEN_QPT_PUT(dep_recheck_removals)
    HVEN_QPT_PUT(dep_ride_blockers)
    HVEN_QPT_PUT(ride_exchanges)
    HVEN_QPT_PUT(ride_declines_fallthrough_blocked)
    HVEN_QPT_PUT(ride_sign_vetoes)
    HVEN_QPT_PUT(ride_predicted_signs)
    HVEN_QPT_PUT(eq_drift_violations)
    HVEN_QPT_PUT(saddle_exits)
    HVEN_QPT_PUT(saddle_exit_misses)
    HVEN_QPT_PUT(saddle_direction_solves)
    HVEN_QPT_PUT(convex_certificates)
    HVEN_QPT_PUT(ascent_rides)
    HVEN_QPT_PUT(ascent_footprint_rides)
    HVEN_QPT_PUT(ascent_footprint_rungs)
    HVEN_QPT_PUT(ascent_footprint_rung_reverts)
    HVEN_QPT_PUT(ascent_footprint_ride_refusals)
    HVEN_QPT_PUT(ascent_footprint_declines)
    HVEN_QPT_PUT(dep_pin_skips)
    HVEN_QPT_PUT(ws_count_violations)
    HVEN_QPT_PUT(dep_untested_growth)
    HVEN_QPT_PUT(dep_screen_under_mandatory_dependence)
    HVEN_QPT_PUT(ws_exchanges)
    HVEN_QPT_PUT(ws_exchanges_bound)
    HVEN_QPT_PUT(ws_exchanges_shifted)
    HVEN_QPT_PUT(dep_infeasible_certificates)
    HVEN_QPT_PUT(dep_certificate_toleranced)
    HVEN_QPT_PUT(dep_certificate_rejections)
    HVEN_QPT_PUT(dep_passovers)
    HVEN_QPT_PUT(dep_blocker_terminations)
    HVEN_QPT_PUT(dep_deferred_adds)
    HVEN_QPT_PUT(dep_border_retreats)
    HVEN_QPT_PUT(standstill_retreats)
    HVEN_QPT_PUT(border_uncertified_fallbacks)
    HVEN_QPT_PUT(dep_structural_exact)
    HVEN_QPT_PUT(dep_known_dependent_refusals)
    HVEN_QPT_PUT(dep_uncertified_trims)
    HVEN_QPT_PUT(dep_uncertified_fallbacks)
    HVEN_QPT_PUT(dep_stall_admits)
    HVEN_QPT_PUT(dep_unrun_tests)
    HVEN_QPT_PUT(dep_repair_screen_pins)
    HVEN_QPT_PUT(dep_repair_budget_stops)
    HVEN_QPT_PUT(dep_repair_restarts)
    HVEN_QPT_PUT(dep_implied_passovers)
    HVEN_QPT_PUT(rank_repairs)
    HVEN_QPT_PUT(rank_repair_releases)
    HVEN_QPT_PUT(rank_repair_misses)
    HVEN_QPT_PUT(dep_refused_exchanges)
    HVEN_QPT_PUT(reentry_exemptions)
    HVEN_QPT_PUT(zero_motion_exhausted)
    HVEN_QPT_PUT(zero_motion_cap_hits)
    HVEN_QPT_PUT(dep_structural_first)
    HVEN_QPT_PUT(dep_unlocks)
    HVEN_QPT_PUT(dep_inertia_rereads)
    HVEN_QPT_PUT(dep_inertia_reread_flips)
    HVEN_QPT_PUT(dep_grey_rereads)
    HVEN_QPT_PUT(dep_grey_reread_dependent)
    HVEN_QPT_PUT(terminal_mu_refines)
    HVEN_QPT_PUT(terminal_mu_refine_rescues)
    HVEN_QPT_PUT(terminal_polish_solves)
    HVEN_QPT_PUT(terminal_polish_rejected)
    HVEN_QPT_PUT(terminal_polish_adopted)
    HVEN_QPT_PUT(certificate_sign_refusals)
    HVEN_QPT_PUT(saddle_shifted_searches)
    HVEN_QPT_PUT(saddle_shifted_directions)
    HVEN_QPT_PUT(terminal_polish_sign_reverts)
    HVEN_QPT_PUT(certificate_bound_refusals)
    HVEN_QPT_PUT(terminal_polish_bound_reverts)
    HVEN_QPT_PUT(terminal_farkas_certificates)
    HVEN_QPT_PUT(certificate_row_refusals)
    HVEN_QPT_PUT(stagnation_drops)
    HVEN_QPT_PUT(stagnation_stops)
    HVEN_QPT_PUT(border_latches_cap)
    HVEN_QPT_PUT(border_latches_conditioning)
    HVEN_QPT_PUT(border_latch_releases)
    HVEN_QPT_PUT(border_latch_holds)
    HVEN_QPT_PUT(inertia_suspect_verdicts)
    HVEN_QPT_PUT(inertia_wrong_verdicts)
    HVEN_QPT_PUT(dense_platform_retakes)
    HVEN_QPT_PUT(dense_flagged_factorizations)
    HVEN_QPT_PUT(dense_singular_refactors)
    HVEN_QPT_PUT(dense_shifted_solve_refusals)
    HVEN_QPT_PUT(dense_shifted_k0_fallbacks)
    HVEN_QPT_PUT(dense_shifted_terminations)
    HVEN_QPT_PUT(dense_solve_residual_refusals)
    HVEN_QPT_PUT(dense_factorizations)
    HVEN_QPT_PUT(optimal_row_gray_exits)
    HVEN_QPT_PUT(dead_end_farkas_certificates)
    HVEN_QPT_PUT(dead_end_uncertified_violations)
    HVEN_QPT_PUT(one_step_fallbacks)
    HVEN_QPT_PUT(one_step_fallback_verdicts)
    HVEN_QPT_PUT(phase1_entries)
    HVEN_QPT_PUT(phase1_minors)
    HVEN_QPT_PUT(phase1_restarts)
    HVEN_QPT_PUT(phase1_drops)
    HVEN_QPT_PUT(phase1_breakpoints_passed)
    HVEN_QPT_PUT(phase1_perturbations)
    HVEN_QPT_PUT(phase1_restores)
    HVEN_QPT_PUT(phase1_projection_entries)
    HVEN_QPT_PUT(phase1_certificates)
    HVEN_QPT_PUT(phase1_unverified_infeasible)
    HVEN_QPT_PUT(phase1_drift_after_handoff)
    HVEN_QPT_PUT(phase1_bland_steps)
    HVEN_QPT_PUT(probe_unverified_restores)
    HVEN_QPT_PUT(ascent_saddle_rides)
    HVEN_QPT_PUT(ascent_refusals)
    HVEN_QPT_PUT(farkas_rounding_refusals)
    HVEN_QPT_PUT(row_accuracy_polish_opens)
    HVEN_QPT_PUT(sparse_scaled_retakes)
    HVEN_QPT_PUT(sparse_matched_retakes)
    HVEN_QPT_PUT(sparse_retake_refusals)
    HVEN_QPT_PUT(symbolic_analysis_reuses)
    HVEN_QPT_PUT(converged_refinement_arms)
    HVEN_QPT_PUT(certificate_gate_refusals)
    HVEN_QPT_PUT(repair_order_snaps)
    HVEN_QPT_PUT(drop_band_repicks)
    HVEN_QPT_PUT(ratio_band_ties)
    HVEN_QPT_PUT(ratio_band_repicks)
    HVEN_QPT_PUT(band_closing_repicks)
    HVEN_QPT_PUT(band_pin_shift_admits)
    HVEN_QPT_PUT(band_flag_extra_passes)
    HVEN_QPT_PUT(band_closing_passes)
    HVEN_QPT_PUT(band_budget_exhausted)
    HVEN_QPT_PUT(exchange_band_repicks)
    HVEN_QPT_PUT(exchange_leaver_residual_drops)
    HVEN_QPT_PUT(perturb_activations)
    HVEN_QPT_PUT(perturb_resets)
    HVEN_QPT_PUT(perturb_resumes)
#undef HVEN_QPT_PUT
}

int side_code(hven::BoundState s) { return static_cast<int>(s); }

void print_records() {
    std::printf(
        "T minor action block idx side route alpha p_inf dx_inf degen ride raw_ratio tied "
        "capped dmult dtol ws_in ws_out sig_out obj_in x_inf active_res stat_free "
        "stat_scale dual_mu pdelta inertia a_dot_p dep_rows dep_screen dep_res dep_verdict "
        "exch_idx exch_coef b1_examined b1_passed b1_pass_viol b1_rank_rows b1_rank "
        "shift_adds facts eqp_path rel_idx p_rel refine slope php in_face asc_ride asc_fp\n");
    for (const QpWalkMinorRecord &r : QpWalkObserver::records) {
        std::printf(
            "T %ld %d %d %ld %d %d %.3e %.3e %.3e %d %d %.3e %ld %d %.3e %.3e %ld %ld %016llx "
            "%.12e %.3e %.3e %.3e %.3e %.3e %.3e %d %.3e %ld %d %.3e %d %ld %.3e %ld %ld "
            "%.3e %ld %ld %ld %ld %d %ld %.3e %ld %.3e %.3e %d %d %d\n",
            static_cast<long>(r.minor), static_cast<int>(r.action), static_cast<int>(r.block),
            static_cast<long>(r.block_index), side_code(r.block_side),
            static_cast<int>(r.drop_route), r.alpha, r.p_inf, r.dx_inf, r.degenerate ? 1 : 0,
            r.ride ? 1 : 0, r.raw_ratio, static_cast<long>(r.ratio_tied), r.ratio_capped ? 1 : 0,
            r.decision_multiplier, r.decision_tol, static_cast<long>(r.ws_size_in),
            static_cast<long>(r.ws_size_out), static_cast<unsigned long long>(r.ws_sig_out),
            r.obj_in, r.x_inf, r.active_res_inf, r.stat_free_inf, r.stat_scale, r.dual_mu,
            r.primal_delta, r.inertia_verdict, r.add_a_dot_p, static_cast<long>(r.add_dep_rows),
            r.add_dep_screen, r.add_dep_residual, r.add_dep_verdict,
            static_cast<long>(r.add_exchanged_index), r.add_exchange_coefficient,
            static_cast<long>(r.add_b1_examined), static_cast<long>(r.add_b1_passed_over),
            r.add_b1_passed_violation, static_cast<long>(r.add_b1_rank_rows),
            static_cast<long>(r.add_b1_rank), static_cast<long>(r.shift_adds),
            static_cast<long>(r.pass_factorizations), static_cast<int>(r.eqp_path),
            static_cast<long>(r.released_index), r.p_released,
            static_cast<long>(r.eqp_call_refine_steps), r.step_slope, r.step_php, r.step_in_face,
            r.ascent_ride ? 1 : 0, static_cast<int>(r.ascent_footprint));
    }
}

} // namespace

int main(int argc, char **argv) {
    if (argc != 3) {
        std::fprintf(stderr, "usage: hven_qp_trace_replay DUMP ARM\n");
        return 2;
    }
    const std::string arm = argv[2];
    hven::test_support::QpDump d;
    try {
        d = hven::test_support::load_qp_dump(argv[1]);
    } catch (const std::exception &e) {
        std::fprintf(stderr, "qp_trace_replay: %s\n", e.what());
        return 3;
    }
    hven::QpOptions opts = d.opts;
    if (d.result.find("src=external") != std::string::npos) {
        opts = hven::QpOptions{};
    }
    if (arm == "rk") {
        opts.degeneracy_repair_key = true;
    } else if (arm == "db") {
        opts.degeneracy_drop_band = true;
    } else if (arm == "rb") {
        opts.degeneracy_ratio_band = true;
    } else if (arm == "eb") {
        opts.degeneracy_exchange_band = true;
    } else if (arm == "pt") {
        opts.degeneracy_perturbation = true;
    } else if (arm == "on" || arm == "off" || arm == "cr" || arm == "src") {
        opts.converged_refinement = arm == "on" || arm == "cr";
        opts.strict_row_certificate = arm == "on" || arm == "src";
    } else if (arm == "p1" || arm == "p1on") {
        opts.feasibility_phase = true;
        opts.converged_refinement = arm == "p1on";
        opts.strict_row_certificate = arm == "p1on";
    } else if (arm != "base") {
        std::fprintf(stderr, "qp_trace_replay: unknown arm %s\n", arm.c_str());
        return 2;
    }
    QpWalkObserver::reset();
    QpWalkObserver::active = true;
    QpWalkObserver::capture_solve = 0;
    try {
        const hven::detail::QpEngine engine(opts, d.threads, hven::linear::DensePolicy::kNever);
        const hven::detail::QpSolution s =
            d.has_seed ? engine.solve(d.qp, d.seed, d.overrides) : engine.solve(d.qp, d.overrides);
        std::printf("status %d\nn %ld me %ld mi %ld max_iter %ld warm %d\n",
                    static_cast<int>(s.status), static_cast<long>(d.qp.n()),
                    static_cast<long>(d.qp.me()), static_cast<long>(d.qp.mi()),
                    static_cast<long>(QpWalkObserver::max_iter), QpWalkObserver::warm ? 1 : 0);
        print_counters(s.counters);
    } catch (const std::exception &e) {
        std::printf("status threw\nwhat %s\n", e.what());
    }
    print_records();
    return 0;
}
