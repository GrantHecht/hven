// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// hven_sqp_tau_bar_sweep_probe -- reproducible artifact for
// docs/notes/2026-08-01-tuning-elastic-tau.md §4.4 (Phase-5 Task 10, fix
// round 1, finding I-5).
//
// PLACEMENT (fix round 1). This lives here, as a normal CMake target linked
// against `hven::hven` and BUILT IN BOTH CONFIGURATIONS, rather than in
// `prototypes/` (that directory's own carve-out is Python/NumPy/SciPy only --
// CLAUDE.md -- and this has to drive the real `SqpSolver` engine to be a
// reproduction rather than a re-implementation) or as a loose file under
// `docs/notes/`. `hven_sqp_f7_cold`'s own banner (this directory's
// CMakeLists.txt) states the reason exactly: "BUILT in both configurations...
// an uncompiled probe rots silently." Like that probe and `hven_sqp_bench`,
// this one is deliberately NOT ctest-registered (add_test /
// gtest_discover_tests) -- it is a measurement instrument for this note, not
// a per-commit correctness assertion.
//
// WHAT THIS IS. The funnel's Eq. (9) floor is the experimental option
// `sqp.first_violation_limit` (funnel.h; the shipped default is
// `kFunnelTauBar` = 100.0). The program takes an optional tau_bar argument,
// sets that option on every solve, and prints the value it used, so a diff
// between two invocations' stdout is the sweep. With no argument it uses the
// shipped default (100.0).
//
// SWEEPING. The sweep is a loop of ordinary invocations of this target, e.g.
//
//   cmake --build build --target hven_sqp_tau_bar_sweep_probe
//   for TAU in 1 10 100 1e3 1e5; do
//     echo "=== tau_bar = ${TAU} ==="
//     MKL_NUM_THREADS=1 ./build/bench/hven_sqp_tau_bar_sweep_probe "$TAU"
//   done
//
// The value travels through the option, so no header patch or scratch
// recompile is involved; the option and the funnel constructor refuse a
// non-positive or non-finite value.
//
// WHAT IT MEASURES: the COLD ARM of all six `tests/model/support/hs_sweeps.h`
// corpus problems (the same vehicle `tests/sqp/test_hs_sweeps.cpp`'s
// `run_cold_grid`/`spec_grid` use, at the same default options
// `sweep_options(StartLevel::kCold, /*full_step=*/false, /*enable_soc=*/false,
// spec.max_iter)` builds -- KD and SOC both off, the simplest baseline) --
// and prints, per problem, majors/minors/factorizations summed over the whole
// p-grid plus the objective at the last grid point, so a diff between two
// tau_bar values is a diff of this program's stdout.

#include <cstdio>
#include <cstdlib>

#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/experimental/options.h>

#include "model/support/hs_sweeps.h"
#include "support/sqp_walk.h"

using namespace hven;
using namespace hven::detail;
using hven::Index;
using hven::Vec;
using namespace hven::test_support;

namespace {

SqpOptions cold_options(Index max_iter, double tau_bar) {
    SqpOptions opts = hven::test_support::with_sqp_walk();
    opts.common.optimality_tol = 1e-6;
    opts.common.feasibility_tol = 1e-6;
    opts.common.max_iterations = max_iter;
    opts.advanced.adaptive_dual_regularization = false;
    opts.common.start_level = StartLevel::kCold;
    opts.advanced.warm_full_step = false;
    opts.advanced.second_order_correction = false;
    opts.experimental.set<hven::experimental::SqpFirstViolationLimit>(tau_bar);
    return opts;
}

std::vector<double> spec_grid(const HsSweepSpec &spec) {
    std::vector<double> g;
    for (double v = spec.p0; v <= spec.p1 + 1e-12; v += spec.dp) {
        g.push_back(v);
    }
    return g;
}

} // namespace

int main(int argc, char **argv) {
    double tau_bar = kFunnelTauBar;
    if (argc > 1) {
        char *end = nullptr;
        tau_bar = std::strtod(argv[1], &end);
        if (end == argv[1] || *end != '\0') {
            std::fprintf(stderr, "usage: %s [tau_bar]\n", argv[0]);
            return 2;
        }
    }
    std::printf("tau_bar=%.6g\n", tau_bar);
    Index grand_majors = 0, grand_minors = 0, grand_fact = 0;
    for (const HsSweepSpec &spec : hs_sweep_specs()) {
        auto model = make_hs_sweep(spec.number);
        const std::vector<double> grid = spec_grid(spec);
        Index majors = 0, minors = 0, fact = 0, rejects = 0;
        bool all_optimal = true;
        double f_last = 0.0;
        for (double p : grid) {
            SqpSolver driver(cold_options(spec.max_iter, tau_bar));
            model->set_parameters(Vec::Constant(1, p));
            const SqpResult sol =
                driver.solve(hven::detail::problem_ref(*model), model->start_point());
            all_optimal = all_optimal && sol.status == SolveStatus::kOptimal;
            majors += sol.counters.major_iters;
            minors += sol.counters.qp_minor_iters;
            fact += sol.counters.factorizations;
            rejects += sol.counters.rejected_steps;
            f_last = sol.f;
        }
        std::printf("  HS%-3d majors=%4lld minors=%5lld fact=%4lld rejects=%3lld all_optimal=%d "
                    "f(p1)=%.10g\n",
                    spec.number, (long long)majors, (long long)minors, (long long)fact,
                    (long long)rejects, all_optimal ? 1 : 0, f_last);
        grand_majors += majors;
        grand_minors += minors;
        grand_fact += fact;
    }
    std::printf("  TOTAL   majors=%4lld minors=%5lld fact=%4lld\n", (long long)grand_majors,
                (long long)grand_minors, (long long)grand_fact);
    return 0;
}
