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
//   base   the walk as dumped                 wit  base + qp.stationarity_witness_reading
//   on     base with walk-degen's converged_refinement and strict_row_certificate both on;
//          off both off; cr / src only that one of the two on
//   ipqp   detail::IpqpEngine, default IpqpOptions, the trust region folded into the box
//   ssn    detail::SsnEngine, default SsnOptions, start x = the dump's seed x (or 0) with zero
//          multipliers, the dump's overrides
//   kernel        detail::KernelQpAdapter: the active-set kernel as an engine for the same problem,
//                 the answer compared with x = 0 as for a main subproblem, the tolerance of the NLP
//                 1e-6. Not in a build with HVEN_FP_MODE=FAST.
//   kernel_plain  the same without that comparison, as for every other subproblem
//   kernel_judged as kernel, and an inexact answer has to meet the SQP driver's default bounds: one
//                 that does not is refused, and a side can be let go for them (signs_freed). For
//                 the elastic rungs, `_rung<number>` in the dump's name, x = 0 is no reference
// A dump whose `result` line carries `src=external` (corpus B, written by mm_convert.py) runs on
// default-constructed QpOptions instead of the dumped opts line.
//
// Result file OUTDIR/<arm>.res, text:
//   QPRES 1 / arm A / status S / [reason R, a kInexact walk answer's QpInexactReason spelling] /
//   wall_s W / then `k <name> <value>` counter lines (minors, facts,
//   the perturbation and cycle-proof counters, the witness counters, the terminal certificate
//   gate's reading on the exported point: gate_holds, gate_kind, gate_bound_worst, gate_signs_hold,
//   gate_row_gray), then the vectors `x n`, `lambda_e me`, `lambda_i mi`, `z n`, `tr_active n` (one
//   value per line, %.17g).
// A kernel arm without an answer has the status `refused` and the adapter's word as its reason. Its
// lines `s <name> <word>` say how the kernel ended; `proof_e me` and `proof_i mi` follow the
// vectors where there is a proof of infeasibility, for the box with the trust region folded in, and
// `k proof_without_radius` says whether the same proof holds without it. `signs_freed_at K` and K
// indices follow `tr_active` where a side was let go. kernel_judge.py reads them. An arm that
// throws writes `status threw` and the message on a `what` line, no vectors.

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

#ifdef HVEN_QPH_KERNEL
#include <hven/detail/sqp/kernel_qp_adapter.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>
#include <hven/sqp/sqp_options.h>
#endif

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
    std::string reason; ///< QpSolution::inexact_reason's spelling; empty when absent
    double wall = 0.0;
    std::vector<std::pair<std::string, double>> k;
    std::vector<std::pair<std::string, std::string>> s;
    Vec x, le, li, z;
    std::vector<bool> tr_active;
    Vec proof_e, proof_i;
    std::vector<Index> signs_freed_at;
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
    std::fprintf(f, "QPRES 1\narm %s\nstatus %s\n", arm.c_str(), o.status.c_str());
    if (!o.reason.empty()) {
        std::fprintf(f, "reason %s\n", o.reason.c_str());
    }
    std::fprintf(f, "wall_s %.6f\n", o.wall);
    if (!o.what.empty()) {
        std::string w = o.what;
        std::replace(w.begin(), w.end(), '\n', ' ');
        std::fprintf(f, "what %s\n", w.c_str());
    }
    for (const auto &[name, v] : o.k) {
        std::fprintf(f, "k %s %.17g\n", name.c_str(), v);
    }
    for (const auto &[name, v] : o.s) {
        std::fprintf(f, "s %s %s\n", name.c_str(), v.c_str());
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
        if (!o.signs_freed_at.empty()) {
            std::fprintf(f, "signs_freed_at %ld\n", static_cast<long>(o.signs_freed_at.size()));
            for (const Index j : o.signs_freed_at) {
                std::fprintf(f, "%ld\n", static_cast<long>(j));
            }
        }
        if (o.proof_e.size() + o.proof_i.size() > 0) {
            put_vec(f, "proof_e", o.proof_e);
            put_vec(f, "proof_i", o.proof_i);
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
void gate_reading(const QpDump &d, const hven::QpOptions &opts,
                  const hven::detail::QpExperimental &experimental, const QpSolution &s,
                  ArmOut &o) {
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
        const hven::detail::QpEngine engine(opts, d.threads, hven::linear::DensePolicy::kNever,
                                            experimental);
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
    o.k.emplace_back("degenerate_steps", static_cast<double>(c.diagnostics.degenerate_steps));
    // walk-degen round 2: the refinement's cost and the new exits' counters.
    o.k.emplace_back("eqp_refine_steps", static_cast<double>(c.diagnostics.eqp_refine_steps));
    o.k.emplace_back("border_refine_steps", static_cast<double>(c.diagnostics.border_refine_steps));
    o.k.emplace_back("eqp_polish_steps", static_cast<double>(c.diagnostics.eqp_polish_steps));
    o.k.emplace_back("farkas_rounding_refusals",
                     static_cast<double>(c.diagnostics.farkas_rounding_refusals));
    o.k.emplace_back("terminal_polish_solves",
                     static_cast<double>(c.diagnostics.terminal_polish_solves));
    o.k.emplace_back("terminal_polish_adopted",
                     static_cast<double>(c.diagnostics.terminal_polish_adopted));
    o.k.emplace_back("dep_blocker_terminations",
                     static_cast<double>(c.diagnostics.dep_blocker_terminations));
    o.k.emplace_back("zero_motion_exhausted",
                     static_cast<double>(c.diagnostics.zero_motion_exhausted));
    // qp-degen D1: the cycle-proof memory, and the stops and LA cost the crawler tables read.
    o.k.emplace_back("cycle_events", static_cast<double>(c.diagnostics.cycle_events));
    o.k.emplace_back("cycle_stops", static_cast<double>(c.diagnostics.cycle_stops));
    o.k.emplace_back("point_memory_holds", static_cast<double>(c.diagnostics.point_memory_holds));
    o.k.emplace_back("stagnation_stops", static_cast<double>(c.diagnostics.stagnation_stops));
    o.k.emplace_back("zero_motion_cap_hits",
                     static_cast<double>(c.diagnostics.zero_motion_cap_hits));
    o.k.emplace_back("symbolic_analyses", static_cast<double>(c.symbolic_analyses));
    // The degeneracy perturbation (armed by the cycle-proof memory) and the cycle-proof memory
    // again, in the order the removed degeneracy-arm table printed them (those arms' counters were
    // removed in 0.2.0).
#define HVEN_QPH_PUT(f) o.k.emplace_back(#f, static_cast<double>(c.diagnostics.f));
    HVEN_QPH_PUT(perturb_activations)
    HVEN_QPH_PUT(perturb_resets)
    HVEN_QPH_PUT(perturb_resumes)
    HVEN_QPH_PUT(cycle_events)
    HVEN_QPH_PUT(cycle_stops)
    HVEN_QPH_PUT(point_memory_holds)
#undef HVEN_QPH_PUT
    // The experimental counters the solve wrote (none on the base arm), by name.
    for (const auto &[name, value] : c.diagnostics.experimental.written()) {
        o.k.emplace_back(name, static_cast<double>(value));
    }
}

// qp-terminal-cert: the walk's own terminal certificate reading at its kOptimal exit
// (QpSolution::certificate; detail/qp/walk/terminal_certificate.h), as the walk took it, and the
// QpCounters::diagnostics.terminal_certificate counters. cert_read = 0 where no kOptimal exit was
// reached.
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
    o.k.emplace_back("cert_floor_ratio", c.floor_ratio);
    o.k.emplace_back("cert_exact_columns", static_cast<double>(c.exact_columns));
    o.k.emplace_back("cert_multiplier_repairs", static_cast<double>(c.multiplier_repairs));
    o.k.emplace_back("cert_multipliers_repaired", c.multipliers_repaired ? 1.0 : 0.0);
    const hven::QpCounters &k = s.counters;
#define HVEN_QPH_CERT(f)                                                                           \
    o.k.emplace_back("terminal_certificate." #f,                                                   \
                     static_cast<double>(k.diagnostics.terminal_certificate.f));
    HVEN_QPH_CERT(reads)
    HVEN_QPH_CERT(row_structural)
    HVEN_QPH_CERT(row_feasibility)
    HVEN_QPH_CERT(bound)
    HVEN_QPH_CERT(cap)
    HVEN_QPH_CERT(sign)
    HVEN_QPH_CERT(stationarity)
    HVEN_QPH_CERT(complementarity)
    HVEN_QPH_CERT(second_order)
    HVEN_QPH_CERT(weakly_active)
    HVEN_QPH_CERT(reprices)
    HVEN_QPH_CERT(resolves)
    HVEN_QPH_CERT(resolve_adoptions)
    HVEN_QPH_CERT(gray_returns)
    HVEN_QPH_CERT(releases)
    HVEN_QPH_CERT(inertia_rereads)
    HVEN_QPH_CERT(inertia_reread_flips)
    HVEN_QPH_CERT(refusals)
    HVEN_QPH_CERT(bound_exports)
#undef HVEN_QPH_CERT
    // The second-order label's integer (QpSecondOrder), appended after every pre-existing key.
    o.k.emplace_back("cert_second_order",
                     static_cast<double>(static_cast<int>(s.second_order.value)));
}

// The dump's experimental configuration (none for an external dump), which an arm then edits.
hven::detail::QpExperimental dump_experimental(const QpDump &d) {
    return d.external ? hven::detail::QpExperimental{} : d.experimental;
}

// With @p dump_dir non-empty the engine's own writer records the solve there (version 2, policy
// kAll): the real writer's output, for the dump round trip (qpio_selftest.py).
ArmOut run_walk(const QpDump &d, const hven::QpOptions &opts,
                const hven::detail::QpExperimental &experimental, const std::string &dump_dir) {
    ArmOut o;
    const auto t0 = std::chrono::steady_clock::now();
    hven::detail::QpEngine engine(opts, d.threads, hven::linear::DensePolicy::kNever, experimental);
    if (!dump_dir.empty()) {
        hven::detail::QpDumpConfig cfg;
        cfg.dir = dump_dir;
        cfg.policy = hven::QpDumpPolicy::kAll;
        engine.set_dump(cfg);
    }
    const QpSolution s =
        d.has_seed ? engine.solve(d.qp, d.seed, d.overrides) : engine.solve(d.qp, d.overrides);
    o.wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    o.status = status_name(s.status);
    if (s.inexact_reason) {
        o.reason = hven::to_string(*s.inexact_reason);
    }
    o.x = s.x;
    o.le = s.lambda_e;
    o.li = s.lambda_i;
    o.z = s.z;
    o.tr_active = s.tr_active;
    walk_counters(s.counters, o);
    gate_reading(d, opts, experimental, s, o);
    cert_reading(s, o);
    return o;
}

ArmOut run_ipqp(const QpDump &d, const hven::QpOptions &opts) {
    ArmOut o;
    hven::detail::QpProblem q = d.qp;
    effective_box(d, q.lower, q.upper);
    hven::detail::QpSolveOverrides ov = d.overrides;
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

#ifdef HVEN_QPH_KERNEL
ArmOut run_kernel(const QpDump &d, const hven::QpOptions &opts, bool compare_with_zero,
                  bool judged) {
    namespace kernel = hven::detail::kernel;
    ArmOut o;
    hven::detail::KernelQpAdapter adapter{opts};
    const hven::SqpOptions sqp;
    const auto bounds = hven::detail::qp_inexact_bounds(opts, sqp.common.feasibility_tol,
                                                        sqp.common.optimality_tol);
    const auto t0 = std::chrono::steady_clock::now();
    const hven::detail::KernelQpAnswer a = adapter.solve({.qp = d.qp,
                                                          .seed = d.has_seed ? &d.seed : nullptr,
                                                          .radius = effective_tr(d),
                                                          .inexact = judged ? &bounds : nullptr,
                                                          .compare_with_zero = compare_with_zero,
                                                          .nlp_feasibility_tol = 1e-6});
    o.wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (a.usable()) {
        o.status = status_name(a.solution.status);
        if (a.solution.inexact_reason) {
            o.reason = hven::to_string(*a.solution.inexact_reason);
        }
        o.x = a.solution.x;
        o.le = a.solution.lambda_e;
        o.li = a.solution.lambda_i;
        o.z = a.solution.z;
        o.tr_active = a.solution.tr_active;
        o.signs_freed_at = a.sides_let_go;
        o.proof_e = a.proof_e;
        o.proof_i = a.proof_i;
        if (a.solution.status == QpStatus::kInfeasible) {
            o.k.emplace_back("proof_without_radius", a.without_window ? 1.0 : 0.0);
        }
        if (a.solution.status == QpStatus::kInexact) {
            // What the SQP driver would do with it at its default tolerances (QpInexactVerdict).
            o.k.emplace_back("driver_verdict",
                             static_cast<double>(static_cast<int>(hven::detail::qp_inexact_verdict(
                                 a.solution.certificate, bounds))));
        }
    } else {
        o.status = "refused";
        o.reason = to_string(a.refusal);
    }
    o.k.emplace_back("solves", a.solves);
    if (a.solves > 0) {
        o.k.emplace_back("kernel_status", static_cast<double>(static_cast<int>(a.status)));
        o.s.emplace_back("kernel_reason", kernel::to_string(a.reason));
        o.k.emplace_back("minors", static_cast<double>(a.iterations));
        o.k.emplace_back("facts", static_cast<double>(a.factorizations));
        o.k.emplace_back("start", static_cast<double>(static_cast<int>(a.start)));
        o.k.emplace_back("report", static_cast<double>(static_cast<int>(a.report)));
        o.k.emplace_back("basis_evidence", static_cast<double>(static_cast<int>(a.basis_evidence)));
        o.k.emplace_back("basic_structurals", static_cast<double>(a.basic_structurals));
        o.k.emplace_back("superbasics", static_cast<double>(a.superbasics));
    }
    const hven::detail::KernelQpCounters &c = adapter.counters();
#define HVEN_QPH_KERNEL_PUT(f) o.k.emplace_back(#f, static_cast<double>(c.f));
    HVEN_QPH_KERNEL_PUT(zero_read)
    HVEN_QPH_KERNEL_PUT(zero_failed)
    HVEN_QPH_KERNEL_PUT(zero_repaired)
    HVEN_QPH_KERNEL_PUT(zero_given_unproved)
    HVEN_QPH_KERNEL_PUT(zero_failed_again)
    HVEN_QPH_KERNEL_PUT(zero_repeat_no_point)
    HVEN_QPH_KERNEL_PUT(zero_repeat_infeasible)
    HVEN_QPH_KERNEL_PUT(zero_repeat_refused)
    HVEN_QPH_KERNEL_PUT(zero_failed_convex)
    HVEN_QPH_KERNEL_PUT(optimal_read_inexact)
    HVEN_QPH_KERNEL_PUT(inexact_read_optimal)
    HVEN_QPH_KERNEL_PUT(signs_freed)
    HVEN_QPH_KERNEL_PUT(signs_off_side)
    HVEN_QPH_KERNEL_PUT(signs_too_dear)
#undef HVEN_QPH_KERNEL_PUT
    if (a.let_go.multiplier > 0.0) {
        o.k.emplace_back("let_go_multiplier", a.let_go.multiplier);
        o.k.emplace_back("let_go_relative", a.let_go.relative);
        o.k.emplace_back("let_go_gain", a.let_go.gain);
        o.k.emplace_back("let_go_decrease", a.let_go.decrease);
    }
    o.k.emplace_back("zero_missed", a.zero.missed);
    o.k.emplace_back("zero_value_hi", a.zero.value_hi);
    o.k.emplace_back("zero_allowance", a.zero.allowance);
    o.k.emplace_back("zero_last_read", a.zero.read ? 1.0 : 0.0);
    // 0 not compared, 1 holds, 2 unproved (ZeroComparison)
    o.k.emplace_back("against_zero", static_cast<double>(static_cast<int>(a.against_zero)));
    o.k.emplace_back("zero_first_excess", a.zero_first_excess);
    return o;
}
#endif

#ifdef HVEN_QPH_KERNEL
// `rung_algebra` is the site of a main subproblem that is solved again.
bool is_elastic_rung(const std::string &dump_path) {
    const std::string name = std::filesystem::path(dump_path).filename().string();
    const std::string tag = "_rung";
    const std::size_t at = name.rfind(tag);
    return at != std::string::npos && at + tag.size() < name.size() &&
           name[at + tag.size()] >= '0' && name[at + tag.size()] <= '9';
}
#endif

std::string arm_dump_dir(const std::string &root, const std::string &arm) {
    return root.empty() ? std::string() : (std::filesystem::path(root) / arm).string();
}

} // namespace

int main(int argc, char **argv) {
    if (argc != 4 && argc != 5) {
        std::fprintf(stderr, "usage: hven_qp_oracle_replay DUMP OUTDIR ARM[,ARM...] [DUMPDIR]\n");
        return 2;
    }
    // DUMPDIR: each walk arm's solve is also written by the library's QP dump writer into
    // DUMPDIR/<arm>/ (version 2).
    const std::string dump_root = argc == 5 ? argv[4] : "";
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
    if (d.external) {
        base = hven::QpOptions{};
    }
    std::filesystem::create_directories(outdir);
    int rc = 0;
    for (const std::string &arm : arms) {
        ArmOut o;
        try {
            hven::QpOptions opts = base;
            if (arm == "base") {
                o = run_walk(d, opts, dump_experimental(d), arm_dump_dir(dump_root, arm));
            } else if (arm == "wit") {
                hven::detail::QpExperimental exp = dump_experimental(d);
                exp.stationarity_witness_reading = true;
                o = run_walk(d, opts, exp, arm_dump_dir(dump_root, arm));
            } else if (arm == "on" || arm == "off" || arm == "cr" || arm == "src") {
                // walk-degen's experimental keys, set explicitly whatever the dump carries:
                // on both, off neither, cr / src only that one.
                hven::detail::QpExperimental exp = dump_experimental(d);
                exp.converged_refinement = arm == "on" || arm == "cr";
                exp.strict_row_certificate = arm == "on" || arm == "src";
                o = run_walk(d, opts, exp, arm_dump_dir(dump_root, arm));
            } else if (arm == "ipqp") {
                o = run_ipqp(d, opts);
            } else if (arm == "ssn") {
                o = run_ssn(d, opts);
#ifdef HVEN_QPH_KERNEL
            } else if (arm == "kernel" || arm == "kernel_plain" || arm == "kernel_judged") {
                const bool judged = arm == "kernel_judged";
                o = run_kernel(d, opts,
                               arm != "kernel_plain" && !(judged && is_elastic_rung(dump_path)),
                               judged);
#endif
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
