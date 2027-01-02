// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// Standalone install-tree smoke consumer for hven's install/export rules.
// Not part of hven's own build (see this directory's CMakeLists.txt) --
// built against an *installed* hven package via find_package(hven), the
// same way an external consumer would. Solves the canonical Ipopt HS071
// example (borrowed from tests/ipm/test_ipm_solver_entry.cpp) and checks
// the known optimum, so a green run proves both link-time (libhven.a's symbols
// actually resolve) and run-time (the sparse backend the installed package
// re-found is the real one) correctness -- not just "it configured".
//
// THE CONSUMER IS GENERIC AND COMPILES AGAINST BOTH ENGINES.
// `run_once` below is written once, against the SHARED SHAPE the two solvers
// share -- construction, `options()`/`set_options`, the solve family with
// and without a warm-start payload, `set_iteration_callback`, `attach_trace`,
// `attach_ledger`, and `warm_start` off the returned result -- and is
// instantiated for `IpmSolver` and for `SqpSolver`, both over ONE `Problem`
// (the one problem type both engines solve). A shape that has
// drifted apart on one engine fails to COMPILE here, against an installed
// prefix, which is the whole point of the exercise.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <hven/core/build_config.h>
#include <hven/core/ledger.h>
#include <hven/core/solver_status.h>
#include <hven/hven.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>
#include <hven/solver/options_reference.h>
#include <hven/solver/solve_result.h>
#include <hven/sqp/sqp_solver.h>
#include <hven/trace/json_lines_trace_sink.h>
#include <hven/warmstart/warm_start.h>

#ifdef HVEN_SMOKE_SPARSE_SOLVER
bool hven_smoke_sparse_solver(); // sparse_solver.cpp
#endif

namespace {
constexpr double kInf = std::numeric_limits<double>::infinity();

struct Hs071Problem : hven::Nlp {
    hven::NlpDimensions dimensions() const override {
        return {.n = 4, .m = 2, .jacobian_nonzeros = 8, .hessian_nonzeros = 10};
    }

    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl << 1.0, 1.0, 1.0, 1.0;
        xu << 5.0, 5.0, 5.0, 5.0;
        gl << 25.0, 40.0;
        gu << kInf, 40.0;
    }
    double eval_f(hven::ConstVecRef x) const override {
        return x[0] * x[3] * (x[0] + x[1] + x[2]) + x[2];
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = x[3] * (2.0 * x[0] + x[1] + x[2]);
        g[1] = x[0] * x[3];
        g[2] = x[0] * x[3] + 1.0;
        g[3] = x[0] * (x[0] + x[1] + x[2]);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = x[0] * x[1] * x[2] * x[3];
        g[1] = x[0] * x[0] + x[1] * x[1] + x[2] * x[2] + x[3] * x[3];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0, 0, 0, 1, 1, 1, 1;
        c << 0, 1, 2, 3, 0, 1, 2, 3;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1, 1, 2, 2, 2, 3, 3, 3, 3;
        c << 0, 0, 1, 0, 1, 2, 0, 1, 2, 3;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        v[0] = x[1] * x[2] * x[3];
        v[1] = x[0] * x[2] * x[3];
        v[2] = x[0] * x[1] * x[3];
        v[3] = x[0] * x[1] * x[2];
        v[4] = 2.0 * x[0];
        v[5] = 2.0 * x[1];
        v[6] = 2.0 * x[2];
        v[7] = 2.0 * x[3];
    }
    void eval_hessian(hven::ConstVecRef x, double obj_factor, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        const double x0 = x[0], x1 = x[1], x2 = x[2], x3 = x[3];
        v[0] = obj_factor * 2 * x3 + lambda[1] * 2;
        v[1] = obj_factor * x3 + lambda[0] * x2 * x3;
        v[2] = lambda[1] * 2;
        v[3] = obj_factor * x3 + lambda[0] * x1 * x3;
        v[4] = lambda[0] * x0 * x3;
        v[5] = lambda[1] * 2;
        v[6] = obj_factor * (2 * x0 + x1 + x2) + lambda[0] * x1 * x2;
        v[7] = obj_factor * x0 + lambda[0] * x0 * x2;
        v[8] = obj_factor * x0 + lambda[0] * x0 * x1;
        v[9] = lambda[1] * 2;
    }
    std::string name() const override { return "Hs071Problem"; }
};

/// @brief The known optimum's objective value.
constexpr double kHs071Optimum = 17.0140172;

/// @brief The whole shared shape, exercised once, on whichever engine.
///
/// Written against the SHAPE and not against either engine: every call below is
/// spelled the same way on `IpmSolver` and on `SqpSolver`, which is
/// what the unified solver interface sets out to make true and what this instantiation pair checks
/// from
/// outside the project.
///
/// @param solver The engine, already constructed with its own options type.
/// @param problem The problem both engines solve.
/// @param x0     The start point.
/// @param label  Names the arm in the diagnostics this prints.
/// @return true when the arm converged to the known optimum.
template <class Solver>
bool run_once(Solver &solver, hven::Problem &problem, const Eigen::VectorXd &x0,
              const char *label) {
    // (1) options() / set_options: read the value in force, edit it, hand it
    //     back. Print level 10 is silent under the convention both engines now
    //     share.
    auto opts = solver.options();
    opts.common.verbosity = hven::Verbosity::kSilent;
    solver.set_options(std::move(opts));

    // (2) the per-iteration callback, on both engines, with the same event type
    //     and the same continue/stop verdict.
    long long iterations_seen = 0;
    solver.set_iteration_callback([&iterations_seen](const hven::IterationEvent &) {
        ++iterations_seen;
        return hven::CallbackAction::kContinue;
    });

    // (3) attach_trace and attach_ledger, both public, both the same call.
    std::ostringstream trace;
    hven::JsonLinesTraceSink sink(trace);
    solver.attach_trace(&sink);
    hven::Ledger ledger;
    solver.attach_ledger(&ledger, std::string(label));

    // (4) the COLD solve, and its result by value.
    const auto cold = solver.solve(problem, x0);
    if (cold.status != hven::SolveStatus::kOptimal) {
        std::fprintf(stderr, "install smoke: %s did not converge (status %s)\n", label,
                     hven::to_string(cold.status));
        return false;
    }
    if (iterations_seen <= 0) {
        std::fprintf(stderr, "install smoke: %s installed a callback that never fired\n", label);
        return false;
    }
    if (trace.str().empty()) {
        std::fprintf(stderr, "install smoke: %s wrote no trace\n", label);
        return false;
    }

    // (5) warm_start off the result, and the solve that takes it back -- one
    //     currency, one entry, on both engines.
    const hven::WarmStart &payload = cold.warm_start;
    if (payload.empty()) {
        std::fprintf(stderr, "install smoke: %s exported no warm start\n", label);
        return false;
    }
    solver.clear_iteration_callback();
    solver.attach_trace(nullptr);
    const auto warm = solver.solve(problem, x0, payload);
    if (warm.status != hven::SolveStatus::kOptimal) {
        std::fprintf(stderr, "install smoke: %s did not converge from its own warm start\n", label);
        return false;
    }

    // (6) the ANSWER, checked against the known optimum on both arms.
    const double f_actual = Hs071Problem{}.eval_f(warm.x);
    if (std::abs(f_actual - kHs071Optimum) > 1e-5) {
        std::fprintf(stderr,
                     "install smoke: %s objective %.7f does not match the known optimum %.7f\n",
                     label, f_actual, kHs071Optimum);
        return false;
    }
    std::printf("install smoke: %s converged, objective = %.7f (OK)\n", label, f_actual);
    return true;
}
/// min (x0 - 1)^2 + (x1 - 2)^2  s.t.  x0 + x1 = 1, as one objective piece applied
/// twice and one linear constraint piece. Optimum (0, 1).
struct ShiftedSquare {
    double ref;
    static constexpr hven::Index kInputs = 1;
    double value(hven::ConstVecRef v) const { return (v[0] - ref) * (v[0] - ref); }
    void gradient(hven::ConstVecRef v, hven::VecRef g) const { g[0] = 2.0 * (v[0] - ref); }
    void hessian(hven::ConstVecRef, hven::MatRef H) const { H(0, 0) = 2.0; }
};
struct SumIsOne {
    static constexpr hven::Index kInputs = 2, kOutputs = 1;
    static constexpr auto kHessianPattern = hven::kNoHessian;
    void value(hven::ConstVecRef v, hven::VecRef out) const { out[0] = v[0] + v[1] - 1.0; }
    void jacobian(hven::ConstVecRef, hven::MatRef J) const { J << 1.0, 1.0; }
};

bool solve_pieces_problem() {
    hven::AssemblyDeclaration d(2);
    d.add_objective(ShiftedSquare{1.0}, (Eigen::MatrixXi(1, 1) << 0).finished());
    d.add_objective(ShiftedSquare{2.0}, (Eigen::MatrixXi(1, 1) << 1).finished());
    d.add_equality(SumIsOne{}, (Eigen::MatrixXi(2, 1) << 0, 1).finished(),
                   (Eigen::MatrixXi(1, 1) << 0).finished());
    hven::Problem problem(std::move(d));
    hven::IpmSolver ipm;
    const hven::IpmResult r = ipm.solve(problem, Eigen::VectorXd::Zero(2));
    if (r.status != hven::SolveStatus::kOptimal || std::abs(r.x[0]) > 1e-6 ||
        std::abs(r.x[1] - 1.0) > 1e-6) {
        std::fprintf(stderr, "install smoke: the pieces problem did not reach (0, 1)\n");
        return false;
    }
    hven::SqpSolver sqp;
    try {
        (void)sqp.solve(problem, Eigen::VectorXd::Zero(2));
    } catch (const std::invalid_argument &) {
        return true;
    }
    std::fprintf(stderr, "install smoke: the SQP engine did not refuse the pieces problem\n");
    return false;
}
} // namespace

// THE OPTIONS REGISTRY'S PUBLIC SURFACE, through the installed header alone: the two
// metadata functions and the reference writer must resolve at link time and agree with the options
// dump on the one line every consumer reads (the thread count).
bool check_options_reference() {
    const std::vector<hven::OptionInfo> &ipm = hven::ipm_option_info();
    const std::vector<hven::OptionInfo> &sqp = hven::sqp_option_info();
    if (ipm.empty() || sqp.empty() || ipm.front().name != "common.optimality_tol") {
        std::fprintf(stderr, "install smoke: the options metadata is empty or misordered\n");
        return false;
    }
    std::ostringstream dump;
    hven::dump_options(hven::IpmOptions{}, dump);
    std::ostringstream reference;
    hven::write_options_reference(reference);
    const std::string threads = "common.threads = 0";
    if (dump.str().find(threads) == std::string::npos ||
        reference.str().find("`advanced.ipqp.barrier_min`") == std::string::npos) {
        std::fprintf(stderr, "install smoke: the options dump or reference is wrong\n");
        return false;
    }
    return true;
}

// A consumer reads the alignment the installed library was built with straight from its headers.
HVEN_STATIC_ASSERT_EIGEN_ALIGNMENT();

int main() {
    if (!check_options_reference()) {
        return 1;
    }

    Eigen::VectorXd x0(4);
    x0 << 1.0, 5.0, 5.0, 1.0;

    // ONE PROBLEM, TWO ENGINES. Both solvers take the same Problem; everything
    // after that is `run_once`, written once.
    hven::Problem problem(std::make_shared<Hs071Problem>());
    hven::IpmSolver ipm;
    if (!run_once(ipm, problem, x0, "IpmSolver")) {
        return 1;
    }

    hven::SqpSolver sqp;
    if (!run_once(sqp, problem, x0, "SqpSolver")) {
        return 1;
    }

    // A PROBLEM BUILT FROM PIECES, through the installed headers alone: the
    // local-block layer and the declaration builder, solved by the interior-point
    // engine; the SQP engine refuses it by name.
    if (!solve_pieces_problem()) {
        return 1;
    }

#ifdef HVEN_SMOKE_SPARSE_SOLVER
    if (!hven_smoke_sparse_solver()) {
        return 1;
    }
#endif

    std::printf("install smoke: both solvers converged through one generic consumer; a pieces "
                "problem solved\n");
    return 0;
}
