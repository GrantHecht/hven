// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// PROBE BATTERY DRIVER (mac/sqp-probes): drives the SQP engine over every
// in-repo problem set that runs with no external data, and writes one CSV row
// per solve:
//
//   leg "hs"       -- the 27 Hock-Schittkowski models
//                     (tests/model/support/hs_problems.h), published starts,
//                     cited f*, library-default options.
//   leg "hswp"     -- the same 27 problems warm-restarted with POISONED
//                     multipliers (lambda negated, tests/warmstart/
//                     test_warm_start.cpp's own poison recipe): the leg that
//                     makes the warm full-step mode and its watchdog do real
//                     work.
//   leg "sweep"    -- the 6-problem NONCONVEX PARAMETRIC corpus
//                     (tests/model/support/hs_sweeps.h: HS10/15/26/33/40/77
//                     re-posed along p), each run as ONE warm-chained
//                     continuation over its pinned grid on one driver -- the
//                     corpus built precisely to adjudicate warm_full_step and
//                     the globalization levers. One row per grid point.
//   leg "fx"       -- 5 restoration/elastic fixture problems transcribed from
//                     tests/sqp/test_sqp_restoration.cpp (InfeasibleCircleLine,
//                     StalledValley, BoxBlockedEquality, CircleInequality) and
//                     funnel.h's pinned restoration-signature counterexample
//                     (min x s.t. x^2 = 1 from x0 = 0.01).
//   leg "f7"       -- the F7 collocation corpus cells (bench/corpus_cells.h),
//                     every taxonomy including the warm hops, capped by
//                     --max-nodes. Options are the census's tolerances/budgets
//                     but the PROBE LEVERS (warm_full_step, qp_failure_step,
//                     adaptive_dual_regularization) stay at LIBRARY defaults so
//                     an arm that flips a default acts on this leg too --
//                     a declared deviation from corpus_options().
//
// Each row carries the solve status, stop reason, resolved start level, the
// major/step/restoration/elastic/SOC counters, the four probe counters of the
// shared instrumentation commit ((a) sqp.restoration_resumes_above_width,
// (b) diagnostics.qp_failure_steps_accepted -- the pre-existing counter,
// reused, (c) sqp.failure_steps_accepted_off_rows,
// (d) sqp.resume_rewidenings), the returned objective against the cited f*
// where one exists, and an independent model-level KKT self-check at the
// returned point (tests/sqp/support/nlp_kkt_check.h, the repo's own check)
// scored by the corpus's own gate rule (stationarity and complementarity
// <= 1e-6 * max(1, dual_scale), primal <= 1e-6 * max(1, x_scale), applied to
// kOptimal claims). kAcceptable claims are scored against the SQP acceptable
// tier's own absolute thresholds (1e-2 / 1e-3 / 1e-3 / 1e-3).
//
// THIS IS BENCH-LOCAL, NOT PART OF THE LIBRARY SURFACE, and exists only on the
// probe branch. Counters are the asserted currency (CLAUDE.md section 7);
// wall_s is informational. Run arms sequentially, one process at a time, with
// VECLIB_MAXIMUM_THREADS=1.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include <Eigen/Core>
#include <Eigen/SparseCore>
#include <fmt/format.h>

#include <hven/core/solver_status.h>
#include <hven/core/start_level.h>
#include <hven/detail/model/nlp_model.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/solver/result_access.h>
#include <hven/detail/warmstart/sqp_warm_access.h>
#include <hven/sqp/sqp_solver.h>

#include "corpus_cells.h"
#include "model/support/hs_problems.h"
#include "model/support/hs_sweeps.h"
#include "sqp/support/nlp_kkt_check.h"

namespace {

using hven::Index;
using hven::SolveStatus;
using hven::SqpOptions;
using hven::SqpResult;
using hven::SqpSolver;
using hven::Vec;
using hven::detail::NlpModel;
using SpMatRM = Eigen::SparseMatrix<double, Eigen::RowMajor>;

constexpr double kProbeInfBound = 1e20;
constexpr double kGateRel = 1.0e-6; // the corpus gate's own kKktGateRel

// ---------------------------------------------------------------------------
// The fixture models (leg "fx"): transcribed verbatim from
// tests/sqp/test_sqp_restoration.cpp (a test .cpp cannot be included), plus
// funnel.h's pinned restoration-signature counterexample. The transcription
// is a probe-branch convenience, never a product path.
// ---------------------------------------------------------------------------

// tests/sqp/test_sqp_restoration.cpp InfeasibleCircleLineModel: min x0+x1 s.t.
// x0^2+x1^2 = 1, x0+x1 = 2, start (2,2). The NLP is infeasible; at the start
// the two gradients are parallel with inconsistent rhs.
class FxInfeasibleCircleLine : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 2; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return x(0) + x(1); }
    Vec eval_grad(const Vec &) const override { return Vec::Ones(2); }
    Vec eval_ce(const Vec &x) const override {
        Vec c(2);
        c << x(0) * x(0) + x(1) * x(1) - 1.0, x(0) + x(1) - 2.0;
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double, const Vec &lambda_e, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = 2.0 * lambda_e(0);
        h.insert(1, 1) = 2.0 * lambda_e(0);
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM j(2, 2);
        j.insert(0, 0) = 2.0 * x(0);
        j.insert(0, 1) = 2.0 * x(1);
        j.insert(1, 0) = 1.0;
        j.insert(1, 1) = 1.0;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -kProbeInfBound);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, kProbeInfBound);
        return u;
    }
    Vec start_point() const override { return Vec::Constant(2, 2.0); }
};

// tests/sqp/test_sqp_restoration.cpp StalledValleyModel.
class FxStalledValley : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override {
        return -10.0 * x(1) + 5.0 * x(1) * x(1) - 0.01 * x(0) + 0.0005 * x(0) * x(0);
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(2);
        g << 0.001 * x(0) - 0.01, 10.0 * x(1) - 10.0;
        return g;
    }
    Vec eval_ce(const Vec &x) const override {
        Vec c(1);
        c << x(1) + 1000.0 * x(0) * x(0);
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &lambda_e,
                      const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale * 0.001 + lambda_e(0) * 2000.0;
        h.insert(1, 1) = obj_scale * 10.0;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM j(1, 2);
        j.insert(0, 0) = 2000.0 * x(0);
        j.insert(0, 1) = 1.0;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -kProbeInfBound);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, kProbeInfBound);
        return u;
    }
    Vec start_point() const override {
        Vec x(2);
        x << 0.0, 0.5;
        return x;
    }
};

// tests/sqp/test_sqp_restoration.cpp BoxBlockedEqualityModel:
// min 1/2||x||^2 s.t. x0 = 5, 0 <= x <= 1 -- infeasible through the box.
class FxBoxBlockedEquality : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return 0.5 * x.squaredNorm(); }
    Vec eval_grad(const Vec &x) const override { return x; }
    Vec eval_ce(const Vec &x) const override {
        Vec c(1);
        c << x(0) - 5.0;
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale;
        h.insert(1, 1) = obj_scale;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override {
        SpMatRM j(1, 2);
        j.insert(0, 0) = 1.0;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override {
        static const Vec l = Vec::Zero(2);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Ones(2);
        return u;
    }
    Vec start_point() const override { return Vec::Constant(2, 0.5); }
};

// tests/sqp/test_sqp_restoration.cpp CircleInequalityModel:
// min x0 s.t. x0^2 + x1^2 - 4 <= 0, -3 <= x <= 3. Feasible; f* = -2.
class FxCircleInequality : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 0; }
    Index mi() const override { return 1; }
    double eval_f(const Vec &x) const override { return x(0); }
    Vec eval_grad(const Vec &) const override {
        Vec g(2);
        g << 1.0, 0.0;
        return g;
    }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override {
        Vec c(1);
        c << x(0) * x(0) + x(1) * x(1) - 4.0;
        return c;
    }
    SpMatRM eval_hess(const Vec &, double, const Vec &, const Vec &lambda_i) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = 2.0 * lambda_i(0);
        h.insert(1, 1) = 2.0 * lambda_i(0);
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_jac_i(const Vec &x) const override {
        SpMatRM j(1, 2);
        j.insert(0, 0) = 2.0 * x(0);
        j.insert(0, 1) = 2.0 * x(1);
        j.makeCompressed();
        return j;
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -3.0);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, 3.0);
        return u;
    }
    Vec start_point() const override { return Vec::Constant(2, 2.0); }
};

// funnel.h's pinned restoration-signature counterexample: min x s.t.
// x^2 - 1 = 0 from x0 = 0.01 (f* = -1 at x = -1).
class FxSquaredEquality : public NlpModel {
  public:
    Index n() const override { return 1; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return x(0); }
    Vec eval_grad(const Vec &) const override { return Vec::Ones(1); }
    Vec eval_ce(const Vec &x) const override {
        Vec c(1);
        c << x(0) * x(0) - 1.0;
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double, const Vec &lambda_e, const Vec &) const override {
        SpMatRM h(1, 1);
        h.insert(0, 0) = 2.0 * lambda_e(0);
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM j(1, 1);
        j.insert(0, 0) = 2.0 * x(0);
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 1); }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(1, -kProbeInfBound);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(1, kProbeInfBound);
        return u;
    }
    Vec start_point() const override { return Vec::Constant(1, 0.01); }
};

// ---------------------------------------------------------------------------
// Scoring: the repo's own model-level KKT self-check
// (tests/sqp/support/nlp_kkt_check.h) at the returned point, with the corpus
// gate's scale denominators (bench/corpus_cells.h record_kkt_check).
// ---------------------------------------------------------------------------
struct ScoredKkt {
    hven::test_support::NlpKktResidual r;
    double dual_scale = 1.0;
    double x_scale = 1.0;
};

ScoredKkt score_kkt(const NlpModel &model, const SqpResult &sol, double bound_tol) {
    ScoredKkt s;
    s.r = hven::test_support::self_check_kkt(model, sol, bound_tol);
    const auto &rows = hven::detail::engine_rows(sol);
    if (rows.lambda_e.size() > 0) {
        s.dual_scale = std::max(s.dual_scale, rows.lambda_e.lpNorm<Eigen::Infinity>());
    }
    if (rows.lambda_i.size() > 0) {
        s.dual_scale = std::max(s.dual_scale, rows.lambda_i.lpNorm<Eigen::Infinity>());
    }
    if (sol.z.size() > 0) {
        s.dual_scale = std::max(s.dual_scale, sol.z.lpNorm<Eigen::Infinity>());
    }
    s.x_scale = sol.x.size() > 0 ? std::max(1.0, sol.x.lpNorm<Eigen::Infinity>()) : 1.0;
    return s;
}

std::string gate_verdict(SolveStatus status, const ScoredKkt &k) {
    if (status != SolveStatus::kOptimal) {
        return "unchecked";
    }
    const double dual_bound = kGateRel * std::max(1.0, k.dual_scale);
    const double primal_bound = kGateRel * k.x_scale;
    const bool finite = std::isfinite(k.r.stationarity) && std::isfinite(k.r.primal) &&
                        std::isfinite(k.r.complementarity);
    const bool ok = finite && k.r.stationarity <= dual_bound && k.r.complementarity <= dual_bound &&
                    k.r.primal <= primal_bound;
    return ok ? "ok" : "WRONG";
}

// The SQP acceptable tier's own absolute thresholds (sqp_options.h: 1e-2
// stationarity, 1e-3 feasibility, 1e-3 complementarity, 1e-3 dual sign),
// re-read at the model level for kAcceptable claims.
std::string acceptable_verdict(SolveStatus status, const ScoredKkt &k) {
    if (status != SolveStatus::kAcceptable) {
        return "unchecked";
    }
    const bool ok = k.r.stationarity <= 1e-2 && k.r.primal <= 1e-3 && k.r.complementarity <= 1e-3 &&
                    k.r.dual_sign <= 1e-3;
    return ok ? "ok" : "WRONG";
}

long exp_counter(const SqpResult &res, const char *name) {
    try {
        return static_cast<long>(res.counters.diagnostics.experimental.get(name));
    } catch (const std::exception &) {
        return -1;
    }
}

struct Tally {
    int total = 0;
    int wrong = 0;
    int miss = 0;
};

const char *kCsvHeader =
    "problem,leg,status,stop_reason,start_level,majors,steps_accepted,rejected_steps,"
    "qp_failures_routed,failure_steps_judged,failure_steps_accepted,failure_steps_off_rows,"
    "restoration_entries,restoration_iters,reduction_resumes,resumes_above_width,"
    "resume_rewidenings,watchdog_restores,elastic_activations,soc_steps,nonfinite_rollbacks,"
    "f,f_star,f_check,kkt_stationarity,kkt_primal,kkt_complementarity,kkt_dual_sign,"
    "dual_scale,x_scale,gate_koptimal,gate_kacceptable,wall_s_informational\n";

void emit_row(std::ofstream &csv, Tally &tally, const std::string &name, const char *leg,
              const NlpModel &model, const SqpResult &res, double f_star, double bound_tol,
              double wall_s) {
    const ScoredKkt k = score_kkt(model, res, bound_tol);
    const std::string gate = gate_verdict(res.status, k);
    const std::string acc = acceptable_verdict(res.status, k);
    const bool have_f_star = std::isfinite(f_star);
    bool f_checked = false;
    bool f_ok = true;
    if (have_f_star && res.status == SolveStatus::kOptimal) {
        f_checked = true;
        f_ok = std::abs(res.f - f_star) <= 1e-6 * std::max(1.0, std::abs(f_star));
    }
    const auto &c = res.counters;
    csv << fmt::format(
        "{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{:.9e},{},{},{:.3e},"
        "{:.3e},{:.3e},{:.3e},{:.3e},{:.3e},{},{},{:.3f}\n",
        name, leg, hven::to_string(res.status), hven::to_string(res.stop_reason),
        hven::to_string(c.start_level_used), c.major_iters, c.steps_accepted, c.rejected_steps,
        c.qp_failures_routed, c.diagnostics.qp_failure_steps_judged,
        c.diagnostics.qp_failure_steps_accepted,
        exp_counter(res, "sqp.failure_steps_accepted_off_rows"), c.restoration_entries,
        c.restoration_iters, c.diagnostics.restoration_reduction_resumes,
        exp_counter(res, "sqp.restoration_resumes_above_width"),
        exp_counter(res, "sqp.resume_rewidenings"), c.watchdog_restores, c.elastic_activations,
        c.soc_steps, c.nonfinite_step_rollbacks, res.f,
        have_f_star ? fmt::format("{:.9e}", f_star) : std::string("nan"),
        f_checked ? (f_ok ? "ok" : "MISS") : "unchecked", k.r.stationarity, k.r.primal,
        k.r.complementarity, k.r.dual_sign, k.dual_scale, k.x_scale, gate, acc, wall_s);
    csv.flush();
    ++tally.total;
    if (gate == "WRONG" || acc == "WRONG") {
        ++tally.wrong;
    }
    if (f_checked && !f_ok) {
        ++tally.miss;
    }
    fmt::print("{:34} {:6} {:18} gate={} acc={}\n", name, leg, hven::to_string(res.status), gate,
               acc);
}

void emit_exception_row(std::ofstream &csv, Tally &tally, const std::string &name, const char *leg,
                        const std::exception &e) {
    std::string what = e.what();
    std::replace(what.begin(), what.end(), ',', ';');
    std::replace(what.begin(), what.end(), '\n', ' ');
    csv << fmt::format("{},{},exception,{},none,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,"
                       "nan,nan,unchecked,nan,nan,nan,nan,nan,nan,unchecked,unchecked,0.0\n",
                       name, leg, what);
    csv.flush();
    ++tally.total;
    fmt::print("{:34} {:6} exception: {}\n", name, leg, what);
}

// Library-default options, with only the holds the protocol requires. The
// probe levers (warm_full_step, qp_failure_step, adaptive_dual_regularization,
// restoration_resume_reduction) are untouched, so an arm that flips a shipped
// default acts on every leg of this battery.
SqpOptions base_options() {
    SqpOptions o;
    o.common.threads = 1;
    o.common.verbosity = hven::Verbosity::kSilent;
    return o;
}

template <typename Fn> SqpResult timed(Fn &&fn, double &wall_s) {
    const auto t0 = std::chrono::steady_clock::now();
    SqpResult r = fn();
    wall_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    return r;
}

} // namespace

int main(int argc, char **argv) {
    std::string out_path;
    long max_nodes = 2000;
    long lowcap = 6;
    bool skip_f7 = false;
    bool lowcap_only = false;
    for (int a = 1; a < argc; ++a) {
        const std::string arg = argv[a];
        if (arg == "--out" && a + 1 < argc) {
            out_path = argv[++a];
        } else if (arg == "--max-nodes" && a + 1 < argc) {
            max_nodes = std::stol(argv[++a]);
        } else if (arg == "--lowcap" && a + 1 < argc) {
            lowcap = std::stol(argv[++a]);
        } else if (arg == "--skip-f7") {
            skip_f7 = true;
        } else if (arg == "--lowcap-only") {
            lowcap_only = true;
        } else {
            fmt::print(stderr, "usage: hven_sqp_probe_battery --out <csv> [--max-nodes N] "
                               "[--lowcap N] [--skip-f7] [--lowcap-only]\n");
            return 2;
        }
    }
    if (out_path.empty()) {
        fmt::print(stderr, "--out is required\n");
        return 2;
    }

    std::ofstream csv(out_path);
    csv << kCsvHeader;
    Tally tally;

    // --- leg "hs": the HS battery cold, library defaults -------------------
    // --- leg "hswp": the same problems, warm restart with negated lambdas --
    for (const int number : lowcap_only ? std::vector<int>{} : hven::test_support::hs_numbers()) {
        const std::string name = fmt::format("hs{:03d}", number);
        try {
            hven::test_support::HsProblem hs = hven::test_support::make_hs(number);
            std::shared_ptr<NlpModel> model(std::move(hs.model));
            const Vec x0 = model->start_point();
            double wall = 0.0;
            SqpSolver cold_driver(base_options());
            const SqpResult cold = timed(
                [&] { return cold_driver.solve(hven::detail::problem_ref(*model), x0); }, wall);
            emit_row(csv, tally, name, "hs", *model, cold, hs.f_star,
                     base_options().common.feasibility_tol, wall);

            // The poison recipe of tests/warmstart/test_warm_start.cpp: negate
            // the carried multipliers, keep everything else, warm re-solve
            // from the PUBLISHED start point on a fresh driver.
            hven::detail::SqpWarmState poisoned =
                hven::detail::SqpWarmAccess::state(cold.sqp_warm_start);
            poisoned.lambda_e = -poisoned.lambda_e;
            poisoned.lambda_i = -poisoned.lambda_i;
            SqpSolver warm_driver(base_options());
            const SqpResult warm = timed(
                [&] {
                    return warm_driver.solve(hven::detail::problem_ref(*model), x0,
                                             hven::detail::SqpWarmAccess::wrap(poisoned));
                },
                wall);
            emit_row(csv, tally, name, "hswp", *model, warm, hs.f_star,
                     base_options().common.feasibility_tol, wall);
        } catch (const std::exception &e) {
            emit_exception_row(csv, tally, name, "hs", e);
        }
    }

    // --- legs "hslc3"/"hslc2": the HS battery under a STARVED QP minor cap -
    // A mechanism-exercising vehicle, NOT a product configuration, declared as
    // such: qp.max_iterations is clamped to 3 and then 2 so walk subproblems
    // end kIterationLimit with usable iterates, which is the one in-repo way
    // to make the failed-QP trial-step path (audit entry 11), the retry
    // ladder, elastic exhaustion and the restoration entry/resume paths
    // (audit entry 31) fire on problems this small (calibrated: cap 3 gives
    // 32 judged failure steps and 6 restoration entries at baseline, cap 2
    // gives 252/15 with off-row accepts and a reduction resume; cap >= 4
    // gives almost nothing). Identical across every arm; these rows rank the
    // arms' handling of QP failure, not the problems. --lowcap-only --lowcap N
    // runs just this leg at cap N (the calibration mode).
    for (const long cap : lowcap_only ? std::vector<long>{lowcap} : std::vector<long>{3, 2}) {
        const std::string leg = fmt::format("hslc{}", cap);
        for (const int number : hven::test_support::hs_numbers()) {
            const std::string name = fmt::format("hs{:03d}", number);
            try {
                hven::test_support::HsProblem hs = hven::test_support::make_hs(number);
                std::shared_ptr<NlpModel> model(std::move(hs.model));
                const Vec x0 = model->start_point();
                SqpOptions o = base_options();
                o.qp.max_iterations = cap;
                double wall = 0.0;
                SqpSolver driver(o);
                const SqpResult res = timed(
                    [&] { return driver.solve(hven::detail::problem_ref(*model), x0); }, wall);
                emit_row(csv, tally, name, leg.c_str(), *model, res, hs.f_star,
                         o.common.feasibility_tol, wall);
            } catch (const std::exception &e) {
                emit_exception_row(csv, tally, name, leg.c_str(), e);
            }
        }
    }

    // --- leg "sweep": the nonconvex parametric corpus, warm-chained --------
    for (const hven::test_support::HsSweepSpec &spec :
         lowcap_only ? std::vector<hven::test_support::HsSweepSpec>{}
                     : hven::test_support::hs_sweep_specs()) {
        try {
            auto model = hven::test_support::make_hs_sweep(spec.number);
            SqpOptions o = base_options();
            o.common.max_iterations = spec.max_iter;
            SqpSolver driver(o);
            SqpResult prev;
            bool have_prev = false;
            for (double p = spec.p0; p <= spec.p1 + 1e-12; p += spec.dp) {
                const std::string name = fmt::format("hs{:02d}sweep@p{:.2f}", spec.number, p);
                model->set_parameters(Vec::Constant(1, p));
                double wall = 0.0;
                SqpResult res;
                if (!have_prev) {
                    res = timed(
                        [&] {
                            return driver.solve(hven::detail::problem_ref(*model),
                                                model->start_point());
                        },
                        wall);
                } else {
                    const hven::detail::SqpWarmState &ws =
                        hven::detail::SqpWarmAccess::state(prev.sqp_warm_start);
                    const Vec xw = ws.x.size() == model->n() ? ws.x : model->start_point();
                    res = timed(
                        [&] {
                            return driver.solve(hven::detail::problem_ref(*model), xw,
                                                hven::detail::SqpWarmAccess::wrap(ws));
                        },
                        wall);
                }
                emit_row(csv, tally, name, "sweep", *model, res,
                         std::numeric_limits<double>::quiet_NaN(), o.common.feasibility_tol, wall);
                prev = std::move(res);
                have_prev = true;
            }
        } catch (const std::exception &e) {
            emit_exception_row(csv, tally, fmt::format("hs{:02d}sweep", spec.number), "sweep", e);
        }
    }

    // --- leg "fx": the restoration/elastic fixtures ------------------------
    if (!lowcap_only) {
        const auto run_fx = [&](const std::string &name, const NlpModel &model, double f_star) {
            try {
                double wall = 0.0;
                SqpSolver driver(base_options());
                const SqpResult res = timed(
                    [&] {
                        return driver.solve(
                            hven::detail::problem_ref(const_cast<NlpModel &>(model)),
                            model.start_point());
                    },
                    wall);
                emit_row(csv, tally, name, "fx", model, res, f_star,
                         base_options().common.feasibility_tol, wall);
            } catch (const std::exception &e) {
                emit_exception_row(csv, tally, name, "fx", e);
            }
        };
        const double nan = std::numeric_limits<double>::quiet_NaN();
        FxInfeasibleCircleLine fx1;
        run_fx("fx_infeasible_circle_line", fx1, nan); // expected kInfeasible
        FxStalledValley fx2;
        run_fx("fx_stalled_valley", fx2, nan);
        FxBoxBlockedEquality fx3;
        run_fx("fx_box_blocked_equality", fx3, nan); // expected infeasible exit
        FxCircleInequality fx4;
        run_fx("fx_circle_inequality", fx4, -2.0);
        FxSquaredEquality fx5;
        run_fx("fx_squared_equality", fx5, -1.0);
    }

    // --- leg "f7": the corpus cells, every taxonomy, capped by --max-nodes -
    if (!skip_f7 && !lowcap_only) {
        namespace cd = hven::corpus::detail;
        using hven::corpus::ConstraintFamily;
        using hven::corpus::CorpusCell;
        using hven::corpus::StartTaxonomy;
        for (const CorpusCell &cell : hven::corpus::all_cells()) {
            if (cell.n_nodes > max_nodes) {
                continue;
            }
            try {
                hven::test_support::F7CollocationChain model = cd::make_model(cell);
                // The census's tolerances and budgets (corpus_cells.h), with
                // the PROBE LEVERS left at LIBRARY defaults -- a declared
                // deviation from corpus_options(), which pins warm_full_step
                // true and adaptive_dual_regularization false.
                SqpOptions opts = base_options();
                opts.common.optimality_tol = 1e-8;
                opts.common.feasibility_tol = 1e-8;
                opts.common.max_iterations = 10;
                if (cell.ctag == ConstraintFamily::kPathInterface) {
                    opts.qp.max_iterations = 20000;
                }
                SqpSolver driver(opts);
                double wall = 0.0;
                SqpResult res;
                switch (cell.start) {
                case StartTaxonomy::kNeutralCold: {
                    model.set_parameters(Vec::Constant(1, cell.p));
                    const Vec x0 = model.start_point();
                    res = timed([&] { return cd::budgeted_solve(driver, model, x0); }, wall);
                    break;
                }
                case StartTaxonomy::kPhysicsInformed: {
                    model.set_parameters(Vec::Constant(1, cell.p));
                    const Vec x0 = cd::physics_informed_start(model, cell.p);
                    res = timed([&] { return cd::budgeted_solve(driver, model, x0); }, wall);
                    break;
                }
                case StartTaxonomy::kCorrupted: {
                    model.set_parameters(Vec::Constant(1, cell.p0));
                    const SqpResult seed = cd::budgeted_solve(driver, model, model.start_point());
                    const hven::detail::SqpWarmState corrupted =
                        cd::corrupt_warm_start(cd::SqpWarmStateOf(seed));
                    model.set_parameters(Vec::Constant(1, cell.p));
                    res = timed(
                        [&] { return cd::budgeted_solve(driver, model, corrupted.x, corrupted); },
                        wall);
                    break;
                }
                case StartTaxonomy::kActivityOnly: {
                    model.set_parameters(Vec::Constant(1, cell.p));
                    const double mu = cd::crossover_mu_for_n(cell.n_nodes);
                    const cd::IpIterate it = cd::f7_ip_iterate(
                        model, cell.p, mu, cd::physics_informed_start(model, cell.p));
                    const hven::detail::SqpWarmState crossover = from_interior_point(
                        it.x, it.lambda_e, it.lambda_i, it.slack_i, it.z_lower, it.z_upper,
                        model.lower(), model.upper(), hven::IpmCrossoverOptions{});
                    res = timed(
                        [&] { return cd::budgeted_solve(driver, model, crossover.x, crossover); },
                        wall);
                    break;
                }
                case StartTaxonomy::kFullWarm: {
                    model.set_parameters(Vec::Constant(1, cell.p0));
                    const SqpResult seed = cd::budgeted_solve(driver, model, model.start_point());
                    model.set_parameters(Vec::Constant(1, cell.p));
                    res = timed(
                        [&] {
                            return cd::budgeted_solve(driver, model, cd::SqpWarmStateOf(seed).x,
                                                      cd::SqpWarmStateOf(seed));
                        },
                        wall);
                    break;
                }
                }
                emit_row(csv, tally, std::string(cell.id), "f7", model, res,
                         std::numeric_limits<double>::quiet_NaN(), 1e-8, wall);
            } catch (const std::exception &e) {
                emit_exception_row(csv, tally, std::string(cell.id), "f7", e);
            }
        }
    }

    fmt::print("battery done: {} solves, {} gate-wrong, {} f*-miss\n", tally.total, tally.wrong,
               tally.miss);
    return 0;
}
