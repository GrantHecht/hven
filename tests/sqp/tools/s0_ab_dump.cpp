// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// hven_s0_ab_dump -- the A/B regression dump of the second-order report (a REPORTING-ONLY
// change). Test-only: never installed, never run by ctest. For each cell it writes every
// PRE-EXISTING result field to <outdir>/<cell>.dump, so two builds (BASE, the parent of the
// first commit adding the report, and its head) can be compared field by field:
//
//   * SQP cells (every shipped HS problem x qp_mode {walk, ssn, ipqp} x hessian_mode {exact,
//     lbfgs_damped}, plus walk/exact with advanced.ssn_certify_from_face and ssn/exact with it):
//     status, stop reason, every counter (dump_counters), x/lambda/z/g/f and the shared
//     diagnostics as hex floats (%a), the best iterate, the serialized warm start, every QP-engine
//     ledger record (status, inexact reason, every QpCounters field), and every trace line of the
//     JSON-lines sink (17 significant digits; wall-clock keys are masked by the comparator, and
//     on the report side the new keys are deleted by name).
//   * QP cells (the walk, SSN and IPQP engines called directly on small fixtures): every
//     QpSolution / SsnResult / IpqpResult member a caller can read, vectors as %a, the walk's
//     terminal certificate member by member, and the walk's ledger records.
//
// It reads only members that exist at BASE. A cell added after BASE is run on BASE by building
// this file against the BASE library (it names no report member); the evidence artifact says which
// cells were added when.
//
// Usage: hven_s0_ab_dump <outdir> [substring-filter]   (MKL_NUM_THREADS=1 expected)

#include <cmath>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <optional>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

#include <Eigen/Dense>

#include <hven/core/ledger.h>
#include <hven/core/solver_counters.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/qp/ipqp/ipqp_engine.h>
#include <hven/detail/qp/ssn/ssn_engine.h>
#include <hven/detail/qp/walk/walk_engine.h>
#include <hven/sqp/sqp_solver.h>
#include <hven/trace/json_lines_trace_sink.h>
#include <hven/warmstart/warm_start.h>

#include "model/support/hs_problems.h"
#include "support/sqp_walk.h"

namespace {

using namespace hven;
using hven::IpqpOptions;
using hven::detail::IpqpEngine;
using hven::detail::IpqpResult;
using hven::detail::QpEngine;
using hven::detail::QpExperimental;
using hven::detail::QpProblem;
using hven::detail::QpSolution;
using hven::detail::QpSolveOverrides;
using hven::detail::SsnEngine;
using hven::detail::SsnOptions;
using hven::detail::SsnResult;
using hven::detail::SsnSafeguards;
using hven::detail::SsnStart;

// ---- printing ---------------------------------------------------------------------------------

std::string hexf(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%a", v);
    return buf;
}

struct Out {
    std::ostringstream os;
    void line(const std::string &k, const std::string &v) { os << k << ' ' << v << '\n'; }
    template <class T> void put(const std::string &k, const T &v) {
        if constexpr (std::is_same_v<T, double>) {
            line(k, hexf(v));
        } else if constexpr (std::is_same_v<T, bool>) {
            line(k, v ? "1" : "0");
        } else if constexpr (std::is_enum_v<T>) {
            line(k, std::to_string(static_cast<long long>(v)));
        } else if constexpr (std::is_integral_v<T>) {
            line(k, std::to_string(static_cast<long long>(v)));
        } else {
            static_assert(sizeof(T) == 0, "unsupported field type");
        }
    }
    template <class T> void put(const std::string &k, const std::optional<T> &v) {
        if (v.has_value()) {
            put(k, *v);
        } else {
            line(k, "nullopt");
        }
    }
    void vec(const std::string &k, const Eigen::Ref<const Eigen::VectorXd> &v) {
        std::string s = std::to_string(v.size());
        for (Index i = 0; i < v.size(); ++i) {
            s += ' ' + hexf(v(i));
        }
        line(k, s);
    }
    void bools(const std::string &k, const std::vector<bool> &v) {
        std::string s = std::to_string(v.size()) + ' ';
        for (const bool b : v) {
            s += b ? '1' : '0';
        }
        line(k, s);
    }
    template <class E> void enums(const std::string &k, const std::vector<E> &v) {
        std::string s = std::to_string(v.size());
        for (const E &e : v) {
            s += ' ' + std::to_string(static_cast<long long>(e));
        }
        line(k, s);
    }
    void ints(const std::string &k, const std::vector<Index> &v) {
        std::string s = std::to_string(v.size());
        for (const Index e : v) {
            s += ' ' + std::to_string(static_cast<long long>(e));
        }
        line(k, s);
    }
};

#define HVEN_S0_DUMP_FIELD(f, absent, doc) o.put(pfx + #f, c.f);

void qp_counters(Out &o, const std::string &pfx0, const QpCounters &c0) {
    {
        const QpCounters &c = c0;
        const std::string pfx = pfx0;
        HVEN_QP_COUNTERS_FIELDS(HVEN_S0_DUMP_FIELD)
    }
    {
        const QpDiagnosticCounters &c = c0.diagnostics;
        const std::string pfx = pfx0 + "diagnostics.";
        HVEN_QP_DIAGNOSTIC_COUNTERS_FIELDS(HVEN_S0_DUMP_FIELD)
    }
    {
        const TerminalCertificateCounters &c = c0.diagnostics.terminal_certificate;
        const std::string pfx = pfx0 + "diagnostics.terminal_certificate.";
        HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS(HVEN_S0_DUMP_FIELD)
    }
    for (const auto &[name, value] : c0.diagnostics.experimental.written()) {
        o.put(pfx0 + "diagnostics.experimental." + name, value);
    }
}

void ssn_counters(Out &o, const std::string &pfx, const SsnCounters &c) {
    HVEN_SSN_COUNTERS_FIELDS(HVEN_S0_DUMP_FIELD)
}

void ipqp_counters(Out &o, const std::string &pfx, const IpqpCounters &c) {
    HVEN_IPQP_COUNTERS_FIELDS(HVEN_S0_DUMP_FIELD)
}

#undef HVEN_S0_DUMP_FIELD

void certificate(Out &o, const std::string &p, const detail::TerminalCertificate &c) {
    o.put(p + "read", c.read);
    o.put(p + "holds", c.holds);
    o.put(p + "reason", c.reason);
    o.put(p + "failed", static_cast<long long>(c.failed));
    o.put(p + "row", c.row);
    o.put(p + "bound", c.bound);
    o.put(p + "cap", c.cap);
    o.put(p + "cap_residual", c.cap_residual);
    o.put(p + "cap_floor", c.cap_floor);
    o.put(p + "stationarity", c.stationarity);
    o.put(p + "sign", c.sign);
    o.put(p + "dual_sign", c.dual_sign);
    o.put(p + "complementarity", c.complementarity);
    o.put(p + "nonconvex", c.nonconvex);
    o.put(p + "inertia_trusted", c.inertia_trusted);
    o.put(p + "weakly_active", c.weakly_active);
    o.put(p + "repriced", c.repriced);
    o.put(p + "data_scale", c.data_scale);
    o.put(p + "curvature", c.curvature);
    o.put(p + "resolve_tried", c.resolve_tried);
    o.put(p + "resolve_solved", c.resolve_solved);
    o.put(p + "resolve_reason", c.resolve_reason);
    o.put(p + "resolve_row", c.resolve_row);
    o.put(p + "resolve_bound", c.resolve_bound);
    o.put(p + "resolve_stationarity", c.resolve_stationarity);
    o.put(p + "resolve_sign", c.resolve_sign);
    o.put(p + "resolve_complementarity", c.resolve_complementarity);
}

void qp_solution(Out &o, const std::string &p, const QpSolution &s) {
    o.put(p + "status", s.status);
    o.vec(p + "x", s.x);
    o.vec(p + "lambda_e", s.lambda_e);
    o.vec(p + "lambda_i", s.lambda_i);
    o.vec(p + "z", s.z);
    o.enums(p + "bound_state", s.bound_state);
    o.bools(p + "ineq_active", s.ineq_active);
    o.bools(p + "tr_active", s.tr_active);
    o.put(p + "farkas.present", s.farkas.present);
    o.put(p + "farkas.blocker_is_ineq", s.farkas.blocker_is_ineq);
    o.put(p + "farkas.blocker", s.farkas.blocker);
    o.put(p + "farkas.sign", s.farkas.sign);
    o.vec(p + "farkas.y_e", s.farkas.y_e);
    o.vec(p + "farkas.y_i", s.farkas.y_i);
    o.vec(p + "farkas.box_part", s.farkas.box_part);
    o.put(p + "farkas.implied", s.farkas.implied);
    o.put(p + "farkas.limit", s.farkas.limit);
    o.put(p + "farkas.margin", s.farkas.margin);
    o.put(p + "farkas.residual", s.farkas.residual);
    o.put(p + "farkas.exact_tol", s.farkas.exact_tol);
    certificate(o, p + "certificate.", s.certificate);
    o.ints(p + "bound_exports", s.bound_exports);
    o.put(p + "inexact_reason", s.inexact_reason);
    o.put(p + "inexact_disposition", s.inexact_disposition);
    qp_counters(o, p + "counters.", s.counters);
}

void ledger_records(Out &o, const Ledger &ledger) {
    o.put("ledger.records", static_cast<Index>(ledger.records().size()));
    Index k = 0;
    for (const SolveRecord &r : ledger.records()) {
        const std::string p = "ledger." + std::to_string(k++) + ".";
        o.line(p + "label", r.label);
        o.put(p + "warm", r.warm);
        o.put(p + "status", r.status);
        o.put(p + "inexact_reason", r.inexact_reason);
        qp_counters(o, p + "counters.", r.counters);
    }
}

// ---- SQP cells ----------------------------------------------------------------------------------

struct SqpConfig {
    const char *name;
    QpMode qp_mode;
    SqpHessianMode hessian;
    bool certify_from_face;
};

const SqpConfig kSqpConfigs[] = {
    {"walk_exact", QpMode::kWalk, SqpHessianMode::kExact, false},
    {"ssn_exact", QpMode::kSsn, SqpHessianMode::kExact, false},
    {"ipqp_exact", QpMode::kIpqp, SqpHessianMode::kExact, false},
    {"walk_lbfgs", QpMode::kWalk, SqpHessianMode::kLbfgsDamped, false},
    {"ssn_lbfgs", QpMode::kSsn, SqpHessianMode::kLbfgsDamped, false},
    {"ipqp_lbfgs", QpMode::kIpqp, SqpHessianMode::kLbfgsDamped, false},
    {"walk_exact_cff", QpMode::kWalk, SqpHessianMode::kExact, true},
    {"ssn_exact_cff", QpMode::kSsn, SqpHessianMode::kExact, true},
};

std::string sqp_cell(int hs, const SqpConfig &cfg) {
    SqpOptions opts = hven::test_support::with_sqp_walk();
    opts.qp_mode = cfg.qp_mode;
    opts.hessian_mode = cfg.hessian;
    opts.advanced.ssn_certify_from_face = cfg.certify_from_face;
    const test_support::HsProblem p = test_support::make_hs(hs);
    SqpSolver driver(opts);
    std::ostringstream trace;
    JsonLinesTraceSink sink(trace);
    driver.attach_trace(&sink);
    Ledger ledger;
    driver.attach_ledger(&ledger, "s0ab");
    const SqpResult r = driver.solve(detail::problem_ref(*p.model), (*p.model).start_point());

    Out o;
    o.put("status", r.status);
    o.put("stop_reason", r.stop_reason);
    o.line("message", r.message);
    o.put("returned_best_iterate", r.returned_best_iterate);
    o.put("returned_pre_restoration_point", r.returned_pre_restoration_point);
    o.put("infeasibility_certified", r.infeasibility_certified);
    o.put("infeasibility_second_order", r.infeasibility_second_order);
    o.vec("x", r.x);
    o.vec("lambda", r.lambda);
    o.vec("z", r.z);
    o.vec("g", r.g);
    o.put("f", r.f);
    o.put("stationarity", r.stationarity);
    o.put("feasibility", r.feasibility);
    o.put("complementarity", r.complementarity);
    o.put("iterations", r.iterations);
    o.put("history.size", static_cast<Index>(r.history.size()));
    o.put("best_iterate.present", r.best_iterate.has_value());
    if (r.best_iterate.has_value()) {
        o.put("best_iterate.iteration", r.best_iterate->iteration);
        o.put("best_iterate.event_index", r.best_iterate->event_index);
        o.put("best_iterate.recovering", r.best_iterate->recovering);
        o.put("best_iterate.step_norm", r.best_iterate->step_norm);
        o.vec("best_iterate.x", r.best_iterate->x);
        o.vec("best_iterate.lambda", r.best_iterate->lambda);
        o.vec("best_iterate.z", r.best_iterate->z);
        o.put("best_iterate.f", r.best_iterate->f);
        o.put("best_iterate.stationarity", r.best_iterate->stationarity);
        o.put("best_iterate.feasibility", r.best_iterate->feasibility);
        o.put("best_iterate.complementarity", r.best_iterate->complementarity);
    }
    {
        std::string hex;
        try {
            for (const std::byte b : serialize_warm_start(r.warm_start)) {
                char buf[3];
                std::snprintf(buf, sizeof buf, "%02x", static_cast<unsigned>(b));
                hex += buf;
            }
        } catch (const std::exception &e) {
            hex = std::string("unserializable: ") + e.what();
        }
        o.line("warm_start.bytes", hex);
    }
    {
        std::ostringstream c;
        dump_counters(r, c);
        std::istringstream in(c.str());
        std::string l;
        while (std::getline(in, l)) {
            o.line("counters", l);
        }
    }
    ledger_records(o, ledger);
    {
        std::istringstream in(trace.str());
        std::string l;
        while (std::getline(in, l)) {
            o.line("trace", l);
        }
    }
    return o.os.str();
}

// ---- QP cells -----------------------------------------------------------------------------------

QpProblem make_qp(const Eigen::MatrixXd &H, const Eigen::VectorXd &g, const Eigen::MatrixXd &Ae,
                  const Eigen::VectorXd &be, const Eigen::MatrixXd &Ai, const Eigen::VectorXd &bi,
                  const Eigen::VectorXd &lo, const Eigen::VectorXd &up) {
    QpProblem qp;
    const Eigen::MatrixXd Hu = H.triangularView<Eigen::Upper>();
    qp.H = Hu.sparseView();
    qp.g = g;
    qp.Ae = Ae.sparseView();
    qp.Ae.resize(Ae.rows(), H.rows());
    qp.Ae = Ae.sparseView();
    qp.be = be;
    qp.Ai = Ai.sparseView();
    qp.Ai.resize(Ai.rows(), H.rows());
    qp.Ai = Ai.sparseView();
    qp.bi = bi;
    qp.lower = lo;
    qp.upper = up;
    return qp;
}

Eigen::VectorXd v2(double a, double b) { return Eigen::Vector2d(a, b); }
Eigen::MatrixXd none(Index n) { return Eigen::MatrixXd(0, n); }

struct QpFixture {
    const char *name;
    QpProblem qp;
};

std::vector<QpFixture> qp_fixtures() {
    std::vector<QpFixture> f;
    const double inf = std::numeric_limits<double>::infinity();
    { // test_qp_terminal_certificate.cpp's reading fixture: nonconvex, box
        Eigen::Matrix2d H;
        H << -1.0, 0.0, 0.0, 1.0;
        f.push_back({"diag_indef_box", make_qp(H, v2(0.1, 0.0), none(2), Eigen::VectorXd(0),
                                               none(2), Eigen::VectorXd(0), v2(-1, -1), v2(1, 1))});
    }
    { // convex diagonal, one active bound and one inequality row
        Eigen::Matrix2d H;
        H << 2.0, 0.0, 0.0, 1.0;
        Eigen::MatrixXd Ai(1, 2);
        Ai << 1.0, 1.0;
        f.push_back({"diag_convex_row",
                     make_qp(H, v2(-4.0, -1.0), none(2), Eigen::VectorXd(0), Ai,
                             Eigen::VectorXd::Constant(1, 1.5), v2(0, 0), v2(inf, 0.25))});
    }
    { // PD, not diagonal, one equality row
        Eigen::Matrix2d H;
        H << 2.0, 0.5, 0.5, 1.0;
        Eigen::MatrixXd Ae(1, 2);
        Ae << 1.0, -1.0;
        f.push_back(
            {"pd_nondiag_eq", make_qp(H, v2(-1.0, 1.0), Ae, Eigen::VectorXd::Constant(1, 0.2),
                                      none(2), Eigen::VectorXd(0), v2(-2, -2), v2(2, 2))});
    }
    { // the report's limitation fixtures L1, L2 (cold here; the seeded solve is a separate cell)
        Eigen::Matrix2d H;
        H << 0.0, -1.0, -1.0, 0.0;
        f.push_back({"L1", make_qp(H, v2(0, 0), none(2), Eigen::VectorXd(0), none(2),
                                   Eigen::VectorXd(0), v2(0, 0), v2(1, 1))});
        Eigen::Matrix2d H2;
        H2 << 1.0, -2.0, -2.0, 1.0;
        f.push_back({"L2", make_qp(H2, v2(0, 0), none(2), Eigen::VectorXd(0), none(2),
                                   Eigen::VectorXd(0), v2(0, 0), v2(1, 1))});
    }
    return f;
}

std::string walk_cell(const QpFixture &fx, QpWorkingSetAlgebra alg, bool declared, bool seeded) {
    QpOptions opts;
    opts.working_set_algebra = alg;
    opts.hessian_known_convex = declared;
    QpEngine engine(opts, 1, linear::DensePolicy::kNever, QpExperimental{});
    Ledger ledger;
    engine.attach_ledger(&ledger, "s0ab");
    QpSolution s;
    if (seeded) {
        QpSolution seed;
        seed.x = Eigen::VectorXd::Zero(fx.qp.n());
        seed.z = Eigen::VectorXd::Zero(fx.qp.n());
        seed.lambda_e = Eigen::VectorXd(0);
        seed.lambda_i = Eigen::VectorXd(0);
        seed.bound_state.assign(static_cast<std::size_t>(fx.qp.n()), BoundState::kAtLower);
        seed.tr_active.assign(static_cast<std::size_t>(fx.qp.n()), false);
        s = engine.solve(fx.qp, seed);
    } else {
        s = engine.solve(fx.qp);
    }
    Out o;
    qp_solution(o, "qp.", s);
    ledger_records(o, ledger);
    return o.os.str();
}

std::string ssn_cell(const QpFixture &fx, SsnSafeguards guard, int deferred_mode) {
    // deferred_mode: 0 none, 1 defer + finish, 2 defer + discard
    SsnEngine engine(QpOptions{}, 0, linear::DensePolicy::kNever);
    SsnStart start;
    SsnOptions sopts;
    sopts.safeguards = guard;
    sopts.defer_certification = deferred_mode != 0;
    SsnResult r;
    engine.solve(fx.qp, start, sopts, &r);
    Out o;
    o.put("deferred.pending", r.certification_deferred);
    if (r.certification_deferred) {
        if (deferred_mode == 1) {
            o.put("finish", engine.finish_deferred_certification(&r));
        } else if (deferred_mode == 2) {
            engine.discard_deferred_certification();
        }
    }
    o.put("status", r.status);
    o.put("escape_reason", r.escape_reason);
    o.put("certification_deferred", r.certification_deferred);
    o.put("farkas_fired", r.farkas_fired);
    o.put("farkas_refusals", r.farkas_refusals);
    o.vec("x", r.x);
    o.vec("lambda_e", r.lambda_e);
    o.vec("lambda_i", r.lambda_i);
    o.vec("z", r.z);
    o.put("iters", r.iters);
    o.put("factorizations", r.factorizations);
    o.put("symbolic_analyses", r.symbolic_analyses);
    o.put("symbolic_analysis_reuses", r.symbolic_analysis_reuses);
    o.put("pattern_rebuilds", r.pattern_rebuilds);
    o.put("fb_residual", r.fb_residual);
    o.bools("ineq_active", r.ineq_active);
    o.enums("bound_state", r.bound_state);
    o.bools("tr_active", r.tr_active);
    o.put("tr_violation", r.tr_violation);
    o.bools("ineq_uncertain", r.ineq_uncertain);
    o.bools("bound_uncertain", r.bound_uncertain);
    o.put("prox_sigma", r.prox_sigma);
    o.line("escape_detail", r.escape_detail);
    ssn_counters(o, "counters.", r.counters);
    o.put("dense_factorizations", r.dense_factorizations);
    return o.os.str();
}

std::string ipqp_cell(const QpFixture &fx) {
    IpqpEngine engine(QpOptions{});
    Ledger ledger;
    engine.attach_ledger(&ledger, "s0ab");
    const IpqpResult r = engine.solve(fx.qp, nullptr, IpqpOptions{}, QpSolveOverrides{});
    Out o;
    o.put("status", r.status);
    o.put("escape_reason", r.escape_reason);
    o.put("restart_grade", r.restart_grade);
    o.put("declined_pinned", r.declined_pinned);
    o.put("certificate_downgraded", r.certificate_downgraded);
    o.put("inertia_evidence_failed", r.inertia_evidence_failed);
    o.put("read_kept_tight", r.read_kept_tight);
    o.put("read_barrier_noise_exponent_min", r.read_barrier_noise_exponent_min);
    o.put("read_barrier_noise_exponent_max", r.read_barrier_noise_exponent_max);
    o.vec("x", r.x);
    o.vec("lambda_e", r.lambda_e);
    o.vec("lambda_i", r.lambda_i);
    o.vec("z", r.z);
    o.vec("s", r.s);
    o.vec("zl", r.zl);
    o.vec("zu", r.zu);
    o.put("mu", r.mu);
    o.put("rho", r.rho);
    o.put("delta", r.delta);
    o.put("rho_mod", r.rho_mod);
    o.enums("ineq_face", r.ineq_face);
    o.enums("lower_face", r.lower_face);
    o.enums("upper_face", r.upper_face);
    o.bools("ineq_active", r.ineq_active);
    o.enums("bound_state", r.bound_state);
    o.bools("tr_active", r.tr_active);
    ipqp_counters(o, "counters.", r.counters);
    o.put("dense_factorizations", r.dense_factorizations);
    ledger_records(o, ledger);
    return o.os.str();
}

// ---- driver -------------------------------------------------------------------------------------

struct Cell {
    std::string name;
    std::function<std::string()> run;
};

std::vector<Cell> cells() {
    std::vector<Cell> c;
    for (const int hs : test_support::hs_numbers()) {
        for (const SqpConfig &cfg : kSqpConfigs) {
            c.push_back({"sqp_hs" + std::to_string(hs) + "_" + cfg.name,
                         [hs, &cfg] { return sqp_cell(hs, cfg); }});
        }
    }
    for (const QpFixture &fx : qp_fixtures()) {
        for (const auto &[alg, an] :
             {std::pair{QpWorkingSetAlgebra::kSchurBorder, "border"},
              std::pair{QpWorkingSetAlgebra::kRefactorize, "refactorize"}}) {
            for (const bool declared : {false, true}) {
                const std::string base =
                    std::string("walk_") + fx.name + "_" + an + (declared ? "_declared" : "");
                c.push_back({base, [fx, alg = alg, declared] {
                                 return walk_cell(fx, alg, declared, false);
                             }});
                if (std::string(fx.name) == "L1" || std::string(fx.name) == "L2") {
                    c.push_back({base + "_seeded", [fx, alg = alg, declared] {
                                     return walk_cell(fx, alg, declared, true);
                                 }});
                }
            }
        }
        c.push_back({std::string("ssn_") + fx.name + "_bare",
                     [fx] { return ssn_cell(fx, SsnSafeguards::kBare, 0); }});
        c.push_back({std::string("ssn_") + fx.name + "_full",
                     [fx] { return ssn_cell(fx, SsnSafeguards::kFull, 0); }});
        c.push_back({std::string("ssn_") + fx.name + "_deferred_finish",
                     [fx] { return ssn_cell(fx, SsnSafeguards::kFull, 1); }});
        c.push_back({std::string("ssn_") + fx.name + "_deferred_discard",
                     [fx] { return ssn_cell(fx, SsnSafeguards::kFull, 2); }});
        c.push_back({std::string("ipqp_") + fx.name, [fx] { return ipqp_cell(fx); }});
    }
    return c;
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 2) {
        std::cerr << "usage: hven_s0_ab_dump <outdir> [substring-filter]\n";
        return 2;
    }
    const std::filesystem::path dir = argv[1];
    const std::string filter = argc > 2 ? argv[2] : "";
    std::filesystem::create_directories(dir);
    int failures = 0, written = 0;
    for (const Cell &cell : cells()) {
        if (!filter.empty() && cell.name.find(filter) == std::string::npos) {
            continue;
        }
        std::string text;
        try {
            text = cell.run();
        } catch (const std::exception &e) {
            text = std::string("exception ") + e.what() + "\n";
            ++failures;
        }
        std::ofstream f(dir / (cell.name + ".dump"), std::ios::binary);
        f << text;
        ++written;
    }
    std::cout << "hven_s0_ab_dump: " << written << " cells, " << failures << " exceptions\n";
    return 0;
}
