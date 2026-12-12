// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// PROBE BATTERY DRIVER (mac/ipm-probes): drives the interior-point engine over
// every in-repo problem that runs with no external data -- the 27
// Hock-Schittkowski models (tests/model/support/hs_problems.h) and the
// dual-bindable F7 collocation cells of the replay corpus (bench/corpus_cells.h,
// bench/crossover_legs.h) -- and writes one CSV row per problem: solver status,
// iterations, factorizations, line-search trials, committed-rejected steps,
// non-finite rollbacks, adapter-counted model evaluations, the returned
// objective against the cited f* where one exists, and an independent
// model-level KKT self-check at the returned point scored by the corpus's own
// gate rule (bench/corpus_cells.h kkt_gate_verdict: stationarity and
// complementarity <= 1e-6 * max(1, dual_scale), primal <= 1e-6 * max(1,
// x_scale), applied to kOptimal claims). kAcceptable claims are additionally
// scored against the acceptable tier's own absolute thresholds (stationarity
// 1e-2, feasibility 1e-3, complementarity 1e-3), model-level.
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
#include <hven/detail/model/nlp_adapter.h>
#include <hven/detail/model/nlp_model.h>
#include <hven/detail/model/problem_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>

#include "crossover_legs.h"
#include "model/support/hs_problems.h"

namespace {

using hven::Index;
using hven::Vec;

// ---------------------------------------------------------------------------
// Evaluation-counting decorator: the engine sees this Nlp; every callback is
// forwarded verbatim and tallied. Identical across every arm (it lives in the
// shared instrumentation commit).
// ---------------------------------------------------------------------------
class CountingNlp final : public hven::Nlp {
  public:
    explicit CountingNlp(std::shared_ptr<hven::Nlp> inner) : inner_(std::move(inner)) {}

    mutable long n_f = 0, n_grad = 0, n_g = 0, n_jac = 0, n_hess = 0;

    hven::NlpDimensions dimensions() const override { return inner_->dimensions(); }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl,
                hven::VecRef gu) const override {
        inner_->bounds(xl, xu, gl, gu);
    }
    double eval_f(hven::ConstVecRef x) const override {
        ++n_f;
        return inner_->eval_f(x);
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef grad) const override {
        ++n_grad;
        inner_->eval_grad_f(x, grad);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        ++n_g;
        inner_->eval_g(x, g);
    }
    void jacobian_structure(hven::IndexVecRef rows, hven::IndexVecRef cols) const override {
        inner_->jacobian_structure(rows, cols);
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef values) const override {
        ++n_jac;
        inner_->eval_jacobian(x, values);
    }
    bool has_hessian() const override { return inner_->has_hessian(); }
    void hessian_structure(hven::IndexVecRef rows, hven::IndexVecRef cols) const override {
        inner_->hessian_structure(rows, cols);
    }
    void eval_hessian(hven::ConstVecRef x, double obj_factor, hven::ConstVecRef lambda,
                      hven::VecRef values) const override {
        ++n_hess;
        inner_->eval_hessian(x, obj_factor, lambda, values);
    }
    std::string name() const override { return inner_->name(); }

  private:
    std::shared_ptr<hven::Nlp> inner_;
};

// ---------------------------------------------------------------------------
// Model-level KKT self-check at the returned point, recomputed FROM THE MODEL
// (never the engine's own residuals). The math mirrors
// tests/sqp/support/nlp_kkt_check.h and bench/model_surface_kkt.h: stationarity
// = |grad f + Je'le + Ji'li - z|_inf, primal = worst violation, complementarity
// = max(|li_j * ci_j|, |z_i * dist_i|), dual_sign telemetry-only.
// ---------------------------------------------------------------------------
struct KktCheck {
    double stationarity = -1.0;
    double primal = -1.0;
    double complementarity = -1.0;
    double dual_sign = -1.0;
    double dual_scale = 1.0;
    double x_scale = 1.0;
    bool scorable = false;
};

KktCheck self_check(const hven::detail::NlpModel &model, const Vec &x, const Vec &lambda,
                    const Vec &z) {
    constexpr double kBoundTol = 1e-8;
    KktCheck r;
    const Index n = model.n();
    const Index me = model.me();
    const Index mi = model.mi();
    if (!x.allFinite() || !lambda.allFinite() || !z.allFinite() ||
        lambda.size() != me + mi || z.size() != n) {
        return r; // unscorable
    }
    const Vec lambda_e = me > 0 ? Vec(lambda.head(me)) : Vec(0);
    const Vec lambda_i = mi > 0 ? Vec(lambda.tail(mi)) : Vec(0);
    const Vec &lo = model.lower();
    const Vec &up = model.upper();
    for (Index i = 0; i < n; ++i) {
        if (std::isnan(lo(i)) || std::isnan(up(i)))
            return r;
    }
    Vec grad;
    model.eval_grad_in_place(x, grad);
    if (me > 0) {
        Eigen::SparseMatrix<double, Eigen::RowMajor> je;
        model.eval_jac_e_in_place(x, je);
        grad += je.transpose() * lambda_e;
    }
    if (mi > 0) {
        Eigen::SparseMatrix<double, Eigen::RowMajor> ji;
        model.eval_jac_i_in_place(x, ji);
        grad += ji.transpose() * lambda_i;
    }
    Vec ce(0), ci(0);
    if (me > 0)
        model.eval_ce_in_place(x, ce);
    if (mi > 0)
        model.eval_ci_in_place(x, ci);
    if (!grad.allFinite() || !ce.allFinite() || !ci.allFinite())
        return r;

    r.stationarity = (grad - z).lpNorm<Eigen::Infinity>();
    r.primal = 0.0;
    r.dual_sign = 0.0;
    r.complementarity = 0.0;
    for (Index i = 0; i < n; ++i) {
        r.primal = std::max(r.primal, std::max(0.0, lo(i) - x(i)));
        r.primal = std::max(r.primal, std::max(0.0, x(i) - up(i)));
        const bool at_lower = (x(i) - lo(i)) <= kBoundTol;
        const bool at_upper = (up(i) - x(i)) <= kBoundTol;
        if (at_lower && !at_upper) {
            r.dual_sign = std::max(r.dual_sign, std::max(0.0, -z(i)));
        } else if (at_upper && !at_lower) {
            r.dual_sign = std::max(r.dual_sign, std::max(0.0, z(i)));
        } else if (!at_lower && !at_upper) {
            r.dual_sign = std::max(r.dual_sign, std::abs(z(i)));
        }
        if (std::isfinite(lo(i)) || std::isfinite(up(i))) {
            const double dist = std::min(x(i) - lo(i), up(i) - x(i));
            r.complementarity = std::max(r.complementarity, std::abs(z(i) * dist));
        }
    }
    if (me > 0)
        r.primal = std::max(r.primal, ce.lpNorm<Eigen::Infinity>());
    for (Index j = 0; j < mi; ++j) {
        r.primal = std::max(r.primal, std::max(0.0, ci(j)));
        r.dual_sign = std::max(r.dual_sign, std::max(0.0, -lambda_i(j)));
        r.complementarity = std::max(r.complementarity, std::abs(lambda_i(j) * ci(j)));
    }
    r.dual_scale = std::max(1.0, std::max(lambda_e.size() ? lambda_e.lpNorm<Eigen::Infinity>() : 0.0,
                                          std::max(lambda_i.size()
                                                       ? lambda_i.lpNorm<Eigen::Infinity>()
                                                       : 0.0,
                                                   z.size() ? z.lpNorm<Eigen::Infinity>() : 0.0)));
    r.x_scale = std::max(1.0, x.lpNorm<Eigen::Infinity>());
    r.scorable = true;
    return r;
}

// The corpus's own gate rule (bench/corpus_cells.h, kkt_gate_verdict), applied
// to kOptimal claims. Returns "ok", "WRONG", or "unchecked".
std::string gate_verdict(hven::SolveStatus status, const KktCheck &k) {
    constexpr double kGateRel = 1.0e-6;
    if (status != hven::SolveStatus::kOptimal)
        return "unchecked";
    if (!k.scorable)
        return "WRONG"; // a kOptimal claim with an unscorable point is a wrong answer
    const double dual_bound = kGateRel * k.dual_scale;
    const double primal_bound = kGateRel * k.x_scale;
    const bool ok =
        k.stationarity <= dual_bound && k.complementarity <= dual_bound && k.primal <= primal_bound;
    return ok ? "ok" : "WRONG";
}

// The acceptable tier's own thresholds (ipm_solver.cpp
// interior_point_iterate_acceptable: stationarity 1e-2, equality/inequality
// 1e-3, complementarity 1e-3, absolute), re-read at the model level for
// kAcceptable claims.
std::string acceptable_verdict(hven::SolveStatus status, const KktCheck &k) {
    if (status != hven::SolveStatus::kAcceptable)
        return "unchecked";
    if (!k.scorable)
        return "WRONG";
    const bool ok = k.stationarity <= 1e-2 && k.primal <= 1e-3 && k.complementarity <= 1e-3;
    return ok ? "ok" : "WRONG";
}

struct RowResult {
    std::string csv;
    std::string status;
    std::string gate;
    std::string acc;
    bool f_checked = false;
    bool f_ok = true;
};

long exp_counter(const hven::IpmResult &res, const char *name) {
    try {
        return static_cast<long>(res.counters.diagnostics.experimental.get(name));
    } catch (const std::exception &) {
        return -1;
    }
}

RowResult run_one(const std::string &name, const std::shared_ptr<hven::Nlp> &declared,
                  const hven::detail::NlpModel *check_model, const Vec &x0, double f_star,
                  int max_iters, int refinement, const std::string &acceptance) {
    auto counting = std::make_shared<CountingNlp>(declared);
    RowResult out;
    try {
        hven::IpmOptions o;
        o.common.threads = 1;
        o.common.verbosity = hven::Verbosity::kSilent;
        o.common.max_iterations = max_iters;
        o.linear.max_refinement_steps = refinement;
        // The acceptance strategy under probe: the library default (kFilter)
        // or the funnel on the same switching skeleton. Reported separately,
        // never pooled (owner scope update, 2026-12-12).
        if (acceptance == "funnel") {
            o.advanced.acceptance_mode = hven::IpmAcceptanceMode::kFunnel;
        } else if (acceptance != "filter") {
            throw std::invalid_argument("acceptance must be filter or funnel");
        }

        auto program = hven::detail::make_nlp_program(counting);
        hven::IpmSolver solver(o);
        const auto t0 = std::chrono::steady_clock::now();
        const hven::IpmResult res = solver.solve(hven::detail::problem_ref(*program), x0);
        const double wall_s =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

        KktCheck k;
        if (check_model != nullptr) {
            k = self_check(*check_model, res.x, res.lambda, res.z);
        }
        out.status = hven::to_string(res.status);
        out.gate = gate_verdict(res.status, k);
        out.acc = acceptable_verdict(res.status, k);
        const bool have_f_star = std::isfinite(f_star);
        bool f_ok = true;
        if (have_f_star && (res.status == hven::SolveStatus::kOptimal)) {
            out.f_checked = true;
            f_ok = std::abs(res.f - f_star) <= 1e-6 * std::max(1.0, std::abs(f_star));
            out.f_ok = f_ok;
        }
        out.csv = fmt::format(
            "{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{:.9e},{},{},{:.3e},{:.3e},"
            "{:.3e},{:.3e},{:.3e},{:.3e},{},{},{:.3f}\n",
            name, out.status, hven::to_string(res.stop_reason), res.iterations,
            res.counters.factorizations, res.counters.inertia_corrections,
            exp_counter(res, "ipm.line_search_trials"),
            exp_counter(res, "ipm.committed_rejected_steps"),
            exp_counter(res, "ipm.never_commit_terminations"),
            exp_counter(res, "ipm.invariant_violations"),
            exp_counter(res, "ipm.invariant_violations_after_commit"),
            res.counters.nonfinite_step_rollbacks, res.counters.soc_steps,
            res.counters.restoration_entries, counting->n_f, counting->n_g, counting->n_grad,
            counting->n_jac, counting->n_hess, res.f,
            have_f_star ? fmt::format("{:.9e}", f_star) : std::string("nan"),
            out.f_checked ? (f_ok ? "ok" : "MISS") : "unchecked", k.stationarity, k.primal,
            k.complementarity, k.dual_sign, k.dual_scale, k.x_scale, out.gate, out.acc, wall_s);
    } catch (const std::exception &e) {
        out.status = "exception";
        out.gate = "unchecked";
        out.acc = "unchecked";
        std::string what = e.what();
        std::replace(what.begin(), what.end(), ',', ';');
        std::replace(what.begin(), what.end(), '\n', ' ');
        out.csv = fmt::format("{},exception,{},-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,nan,"
                              "nan,unchecked,nan,nan,nan,nan,nan,nan,unchecked,unchecked,0.0\n",
                              name, what);
    }
    return out;
}

const char *kCsvHeader =
    "problem,status,stop_reason,iters,factorizations,inertia_corrections,ls_trials,"
    "committed_rejected,never_commit_terms,invariant_violations,invariant_violations_after_commit,"
    "nonfinite_rollbacks,soc_steps,restoration_entries,"
    "evals_f,evals_g,evals_grad,evals_jac,evals_hess,f,f_star,f_check,kkt_stationarity,"
    "kkt_primal,kkt_complementarity,kkt_dual_sign,dual_scale,x_scale,gate_koptimal,"
    "gate_kacceptable,wall_s_informational\n";

} // namespace

int main(int argc, char **argv) {
    std::string out_path;
    std::string acceptance = "filter";
    long max_nodes = 2000;
    int refinement = 0;
    int max_iters = 500;
    bool skip_f7 = false;
    for (int a = 1; a < argc; ++a) {
        const std::string arg = argv[a];
        if (arg == "--out" && a + 1 < argc) {
            out_path = argv[++a];
        } else if (arg == "--max-nodes" && a + 1 < argc) {
            max_nodes = std::stol(argv[++a]);
        } else if (arg == "--refinement" && a + 1 < argc) {
            refinement = std::stoi(argv[++a]);
        } else if (arg == "--max-iters" && a + 1 < argc) {
            max_iters = std::stoi(argv[++a]);
        } else if (arg == "--acceptance" && a + 1 < argc) {
            acceptance = argv[++a];
        } else if (arg == "--skip-f7") {
            skip_f7 = true;
        } else {
            fmt::print(stderr,
                       "usage: hven_ipm_probe_battery --out <csv> [--acceptance filter|funnel] "
                       "[--max-nodes N] [--refinement N] [--max-iters N] [--skip-f7]\n");
            return 2;
        }
    }
    if (out_path.empty()) {
        fmt::print(stderr, "--out is required\n");
        return 2;
    }

    std::ofstream csv(out_path);
    csv << kCsvHeader;

    int wrong = 0, miss = 0, total = 0;

    // --- the HS battery: 27 problems, published starts, cited f* ---
    for (const int number : hven::test_support::hs_numbers()) {
        hven::test_support::HsProblem hs = hven::test_support::make_hs(number);
        std::shared_ptr<hven::detail::NlpModel> model(std::move(hs.model));
        const Vec x0 = model->start_point();
        const auto declared = std::make_shared<hven::crossover::ModelAsNlpProblem>(
            model, fmt::format("hs{:03d}", number));
        const RowResult row = run_one(fmt::format("hs{:03d}", number), declared, model.get(), x0,
                                      hs.f_star, max_iters, refinement, acceptance);
        csv << row.csv;
        csv.flush();
        ++total;
        if (row.gate == "WRONG" || row.acc == "WRONG")
            ++wrong;
        if (row.f_checked && !row.f_ok)
            ++miss;
        fmt::print("{:12} {:16} gate={} acc={}\n", fmt::format("hs{:03d}", number), row.status,
                   row.gate, row.acc);
    }

    // --- the F7 collocation cells of the replay corpus (dual-bindable starts,
    // capped by --max-nodes to keep the smoke run bounded) ---
    if (!skip_f7) {
        for (const hven::corpus::CorpusCell &cell : hven::corpus::all_cells()) {
            if (!hven::crossover::cell_dual_binds(cell))
                continue;
            if (cell.n_nodes > max_nodes)
                continue;
            const auto f7 = std::make_shared<hven::test_support::F7CollocationChain>(
                hven::corpus::detail::make_model(cell));
            const Vec x0 = hven::crossover::detail::start_point_for(cell, *f7);
            const auto declared =
                std::make_shared<hven::crossover::ModelAsNlpProblem>(f7, std::string(cell.id));
            const RowResult row =
                run_one(std::string(cell.id), declared, f7.get(), x0,
                        std::numeric_limits<double>::quiet_NaN(), max_iters, refinement,
                        acceptance);
            csv << row.csv;
            csv.flush();
            ++total;
            if (row.gate == "WRONG" || row.acc == "WRONG")
                ++wrong;
            fmt::print("{:36} {:16} gate={} acc={}\n", cell.id, row.status, row.gate, row.acc);
        }
    }

    fmt::print("battery done: {} problems, {} gate-wrong, {} f*-miss\n", total, wrong, miss);
    return 0;
}
