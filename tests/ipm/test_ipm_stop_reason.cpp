// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The LIVE pins on the engine's own phase stop (detail::IpmPhaseStop, read through
// IpmSolverAccess since M8 AP-5 G1 retired IpmSolver::last_stop_reason()): the two abnormal
// NOTCONVERGED doors and the stall-beats-cap tie. The mapping onto SolveStatus
// is pinned in tests/ipm/test_ipm_phase_status.cpp; the iteration-cap pin is in
// test_ipm_solver_entry.cpp, on HS071.

#include <cmath>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/core/errors.h>
#include <hven/core/stop.h>
#include <hven/detail/ipm/globalization/recovery_chain.h>
#include <hven/detail/ipm/ipm_phase_status.h>
#include <hven/detail/ipm/ipm_solver_impl.h>
#include <hven/detail/model/non_linear_program.h>
#include <hven/detail/model/problem_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>
#include <hven/solver/solve_result.h>
#include <hven/trace/json_lines_trace_sink.h>
#include <hven/trace/trace.h>

#include "ipm/support/declared_route.h"  // NOLINT(build/include_subdir)
#include "ipm/support/terminal_record.h" // NOLINT(build/include_subdir)
#include "support/console_capture.h"     // NOLINT(build/include_subdir)
#include "support/ipm_v020_search.h"     // NOLINT(build/include_subdir)

namespace stop_reason_test {
namespace {

using hven::IpmAcceptanceMode;
using hven::IpmBarrierGovernorMode;
using hven::IpmRestorationMode;
using hven::IpmSolver;

constexpr double kStopReasonInf = std::numeric_limits<double>::infinity();

// c(x) = 1 + eps*x0 + x0^10 = 0 has no real root, so the feasibility phase can
// never succeed; the near-flat Jacobian at the start throws the unlinesearched
// Newton step out to |x0| ~ 1/eps and the pure power then walks it back by a
// tenth per iteration. That long walk back is the SUSTAINED WORSENING the stall
// detector certifies -- a violation a full window of iterations above the
// phase's own best (detail/ipm/globalization/feasibility_stall.h).
struct PowerSpikeProblem final : hven::Nlp {
    hven::NlpDimensions dimensions() const override {
        return {num_vars(), num_cons(), num_jac_nonzeros(), num_hess_nonzeros()};
    }

    static constexpr double kEps = 1.0e-4;
    static constexpr int kPower = 10;

    int num_vars() const { return 2; }
    int num_cons() const { return 1; }
    int num_jac_nonzeros() const { return 2; }
    int num_hess_nonzeros() const { return 2; }

    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl << -kStopReasonInf, -kStopReasonInf;
        xu << kStopReasonInf, kStopReasonInf;
        gl << 0.0;
        gu << 0.0;
    }
    double eval_f(hven::ConstVecRef x) const override {
        double f = 0.0;
        f = x[1];
        return f;
    }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override { g << 0.0, 1.0; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = 1.0 + kEps * x[0] + std::pow(x[0], kPower);
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        v << kEps + kPower * std::pow(x[0], kPower - 1), 0.0;
    }
    void eval_hessian(hven::ConstVecRef x, double, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        v << lambda[0] * kPower * (kPower - 1) * std::pow(x[0], kPower - 2), 0.0;
    }
    std::string name() const override { return "PowerSpikeProblem"; }
};

// c(x) = x0^2 + x1^2 + 1 = 0 has no real solution and its violation has a
// STRICT stationary point at the origin: the shape a restoration phase converges
// to and then declares locally infeasible.
struct LocallyInfeasibleProblem final : hven::Nlp {
    hven::NlpDimensions dimensions() const override {
        return {num_vars(), num_cons(), num_jac_nonzeros(), num_hess_nonzeros()};
    }

    int num_vars() const { return 2; }
    int num_cons() const { return 1; }
    int num_jac_nonzeros() const { return 2; }
    int num_hess_nonzeros() const { return 2; }

    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl << -kStopReasonInf, -kStopReasonInf;
        xu << kStopReasonInf, kStopReasonInf;
        gl << 0.0;
        gu << 0.0;
    }
    double eval_f(hven::ConstVecRef x) const override {
        double f = 0.0;
        f = x[0] + x[1];
        return f;
    }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override { g << 1.0, 1.0; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = x[0] * x[0] + x[1] * x[1] + 1.0;
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        v << 2.0 * x[0], 2.0 * x[1];
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        v << 2.0 * lambda[0], 2.0 * lambda[0];
    }
    std::string name() const override { return "LocallyInfeasibleProblem"; }
};

Eigen::VectorXd two_var_start(double a, double b) {
    Eigen::VectorXd x0(2);
    x0 << a, b;
    return x0;
}

// The stall lever set. The stall branch lives in the feasibility phase, so the
// entry is solve(); restoration must be constructed and its entry budget must
// run out with the stage no better off than where its one episode left it. The
// loosened tolerances keep that episode's exit the near-feasible one rather than
// a local-infeasibility declaration, and the divergence thresholds are lifted
// past the spike this fixture is built around.
//
// lift_div_tols is the one lever the pair of pins below differ in: with it the
// stage runs long enough to stall, without it the same fixture is DIVERGING in a
// handful of iterations. See WithDefaultDivergenceThresholdsTheSameFixtureDiverges.
//
// M6 W5 T8.9: the retired wrapper used to own the program and the engine
// together, which is the only reason these builders return one object
// (declared_route.h's IpmCase). Each fixture's PHASE SEQUENCE is written on the
// options here rather than chosen by which entry point the test calls.
hven_ipm_tests::IpmCase make_stall_solver(int max_iters, bool lift_div_tols = true) {
    hven_ipm_tests::IpmCase c{hven::detail::make_nlp_program(std::make_shared<PowerSpikeProblem>()),
                              std::make_unique<IpmSolver>()};
    {
        // The v0.2.0 search: these fixtures are tuned to its trajectories (0.2.1 moved the
        // defaults); a test of the default builds its own solver.
        auto o = hven::test_support::ipm_v020_search(c.engine->options());
        o.phases = {hven::IpmPhase::kSolve}; // what solve() ran
        o.common.verbosity = hven::Verbosity::kSilent;
        o.common.threads = 1;
        // M7 W2 D1 (2026-09-18): THE PRE-EVENT GLOBALIZATION, PINNED, because
        // this fixture is a tuned instrument for one door and the tuning is
        // trajectory-specific. The comment above says what the tuning is for in
        // so many words -- "the loosened tolerances keep that episode's exit the
        // near-feasible one rather than a local-infeasibility declaration" --
        // and that balance is what lets the stage go on to run out of
        // iterations and leave through kStageStalled.
        //
        // Under the shipped default (filter over the monitored governor) it
        // does not hold: the restoration episode on this problem is classified
        // LOCALLY INFEASIBLE instead, so last_stop_reason() reads
        // kRestorationLocallyInfeasible and the stage-stalled door is never
        // reached here. The status still resolves to kStalled, so what moved is
        // WHICH LABELLED DOOR THIS FIXTURE TAKES, not whether the door works --
        // and re-tuning four tolerances to chase the new trajectory would be
        // re-deriving the instrument rather than the measurement. The old pair
        // is written instead, which is exactly the trajectory every pin in this
        // file was measured on. (Registered beside the IPM stall detector: the
        // flip is a datum about restoration's near-feasible test under the
        // monitored governor, recorded in
        // docs/notes/data/2026-09-m7-w2-d1-ipm-default/.)
        o.advanced.acceptance_mode = IpmAcceptanceMode::kClassicMerit;
        o.advanced.barrier_governor_mode = IpmBarrierGovernorMode::kClassicAdaptive;
        o.common.max_iterations = max_iters;
        o.common.optimality_tol = 1.0e-8;
        o.common.feasibility_tol = 0.02;
        o.common.feasibility_tol = 0.02;
        o.termination.complementarity_tol = 1.0e-8;
        o.termination.acceptable_stationarity_tol = 1.0e-6;
        o.termination.acceptable_equality_tol = 0.2;
        o.termination.acceptable_inequality_tol = 0.2;
        o.termination.acceptable_complementarity_tol = 1.0e-6;
        c.engine->set_options(std::move(o));
    }
    if (lift_div_tols) {
        auto o = c.engine->options();
        o.termination.divergence_stationarity_tol = 1.0e300;
        o.termination.divergence_equality_tol = 1.0e300;
        o.termination.divergence_inequality_tol = 1.0e300;
        o.termination.divergence_complementarity_tol = 1.0e300;
        c.engine->set_options(std::move(o));
    }
    {
        auto o = c.engine->options();
        o.advanced.restoration_mode = IpmRestorationMode::kL1Nested;
        c.engine->set_options(std::move(o));
    }
    {
        auto o = c.engine->options();
        o.advanced.max_restoration_entries = 1;
        c.engine->set_options(std::move(o));
    }
    return c;
}

// The TERMINAL LOOP INDEX of the last phase that ran, recorded through the late
// callback. IpmIterate::iter IS alg_impl's own loop variable, while
// result().iterations is iters.size() -- and the restoration transitions pop
// history entries, so the two counts differ by the number of transitions. Only
// the loop index answers "was the last iteration the cap iteration?".
//
// Installing the callback moves no trajectory: both invocation sites discard its
// return value, and it is handed read-only views.
struct TerminalIter {
    int last = -1;
};

void record_terminal_iter(hven_ipm_tests::IpmCase &c, TerminalIter &rec) {
    // M6 W5 T8.6: the shared iteration callback in place of the late one. The
    // TERMINAL row's index is the same number either way -- one event per
    // `ipm.iter` row, and the last event is the last row.
    c.engine->set_iteration_callback([&rec](const hven::IterationEvent &ev) {
        rec.last = static_cast<int>(ev.iteration);
        return hven::CallbackAction::kContinue;
    });
}

// The restoration-locally-infeasible lever set, on the other fixture and the
// OPTIMIZE entry: the optimality phase's own switch enters restoration and the
// subproblem converges at a still-infeasible point. Default tolerances.
hven_ipm_tests::IpmCase make_locally_infeasible_solver(int max_iters) {
    hven_ipm_tests::IpmCase c{
        hven::detail::make_nlp_program(std::make_shared<LocallyInfeasibleProblem>()),
        std::make_unique<IpmSolver>()};
    {
        // The v0.2.0 search: these fixtures are tuned to its trajectories (0.2.1 moved the
        // defaults); a test of the default builds its own solver.
        auto o = hven::test_support::ipm_v020_search(c.engine->options());
        o.phases = {hven::IpmPhase::kOptimize}; // what optimize() ran
        o.common.verbosity = hven::Verbosity::kSilent;
        o.common.threads = 1;
        o.common.max_iterations = max_iters;
        c.engine->set_options(std::move(o));
    }
    {
        auto o = c.engine->options();
        o.advanced.restoration_mode = IpmRestorationMode::kL1Nested;
        c.engine->set_options(std::move(o));
    }
    {
        auto o = c.engine->options();
        o.advanced.max_restoration_entries = 1;
        c.engine->set_options(std::move(o));
    }
    return c;
}

// The SAME lever set on the PROXIMAL restoration strategy (M6 W6 T2). The
// engine's two restoration modes take two different arms of alg_impl's
// post-subproblem classification, and only the nested l1 arm had a test: the W6
// T0 coverage read found the proximal arm -- the 39-line
// `ipm_solver.cpp:2884-2975` block that decides whether a converged/stalled
// proximal subproblem is "near-feasible, resume the true objective" or "locally
// infeasible" -- entirely cold, the third-largest uncovered region in
// `src/ipm/`. One option value away from the arm above.
hven_ipm_tests::IpmCase make_proximal_locally_infeasible_solver(int max_iters) {
    hven_ipm_tests::IpmCase c = make_locally_infeasible_solver(max_iters);
    auto o = c.engine->options();
    o.advanced.restoration_mode = IpmRestorationMode::kProximalSwitch;
    c.engine->set_options(std::move(o));
    return c;
}

// THE UN-EVALUABLE LINE SEARCH'S OWN FIXTURE (M6 W6 T2). Evaluates at the first
// point it is ever asked about and REFUSES every other one, so the very first
// line search cannot evaluate a single trial -- the same device
// `WarmInfeasibleBoundedProblem` (test_ipm_warm_start.cpp) uses, kept local
// here rather than shared, since the two files' fixtures differ in what happens
// next. Nothing ever throws at a COMMITTED point: a rejected iteration commits
// alpha = 0, so the iterate never leaves the anchor.
struct AnchorOnlyProblem : hven::Nlp {
    hven::NlpDimensions dimensions() const override {
        return {num_vars(), num_cons(), num_jac_nonzeros(), num_hess_nonzeros()};
    }

    mutable Eigen::VectorXd anchor_;

    void require_anchor(hven::ConstVecRef x) const {
        if (this->anchor_.size() == 0) {
            this->anchor_ = x;
            return;
        }
        if (x != this->anchor_) {
            throw hven::EvaluationError("AnchorOnlyProblem: this problem evaluates only "
                                        "at the point it was first asked about");
        }
    }

    int num_vars() const { return 2; }
    int num_cons() const { return 2; }
    int num_jac_nonzeros() const { return 4; }
    int num_hess_nonzeros() const { return 2; }

    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl << -1.0, -1.0;
        xu << 1.0, 1.0;
        gl << 5.0, -kStopReasonInf;
        gu << 5.0, 10.0;
    }
    double eval_f(hven::ConstVecRef x) const override {
        double f = 0.0;
        this->require_anchor(x);
        f = 0.5 * (x[0] * x[0] + x[1] * x[1]);
        return f;
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = x[0];
        g[1] = x[1];
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        this->require_anchor(x);
        g[0] = x[0] + x[1];
        g[1] = x[0] - x[1];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0, 1, 1;
        c << 0, 1, 0, 1;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override {
        v[0] = 1.0;
        v[1] = 1.0;
        v[2] = 1.0;
        v[3] = -1.0;
    }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v.setConstant(obj_factor);
    }
    std::string name() const override { return "AnchorOnlyProblem"; }
};

/// The un-evaluable-step fixture. The FIRST lever is the one the two tests
/// below turn: whether the acceptable tier is wide enough to contain the
/// committed iterate. With restoration off (the default) that lever alone
/// decides between "exit at the acceptable level" and "abort", because the
/// bypass's middle branch cannot be taken; `restoration_on` turns it back on so
/// that middle branch can be reached, and `ls` selects which classic merit
/// variant absorbs the refused trials on the way there.
hven_ipm_tests::IpmCase
make_anchor_only_solver(bool acceptable_tier_contains_the_iterate, bool restoration_on = false,
                        hven::IpmLineSearchMode ls = hven::IpmLineSearchMode::kAugmentedLagrangian,
                        int max_iters = 20) {
    hven_ipm_tests::IpmCase c{hven::detail::make_nlp_program(std::make_shared<AnchorOnlyProblem>()),
                              std::make_unique<IpmSolver>()};
    // The v0.2.0 search: these fixtures are tuned to its trajectories (0.2.1 moved the
    // defaults); a test of the default builds its own solver.
    auto o = hven::test_support::ipm_v020_search(c.engine->options());
    o.phases = {hven::IpmPhase::kOptimize};
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.common.max_iterations = max_iters;
    // The acceptable tier is validated to sit between the convergence and the
    // divergence tolerances (kkt_tol <= acc_kkt_tol <= div_kkt_tol, and so per
    // family), so the two arms are the two ENDS of that legal range rather than
    // arbitrary numbers: wide open at 1e10, well inside the 1e15 divergence
    // thresholds; and pinched shut onto the convergence tolerances themselves,
    // where the fixture's ~5 constraint violation cannot fit.
    const double acc = acceptable_tier_contains_the_iterate ? 1.0e10 : 1.0e-6;
    o.termination.acceptable_stationarity_tol = acc;
    o.termination.acceptable_equality_tol = acc;
    o.termination.acceptable_inequality_tol = acc;
    o.termination.acceptable_complementarity_tol = acc;
    o.advanced.optimize_line_search_mode = ls;
    if (restoration_on) {
        o.advanced.restoration_mode = hven::IpmRestorationMode::kL1Nested;
    }
    c.engine->set_options(std::move(o));
    return c;
}

// A sink that counts `ipm.iter` lines and nothing else (M6 W5 T8.6 fix1).
class IterCountingSink : public hven::TraceSink {
  public:
    hven::Index rows = 0;
    void on_iter(const hven::IterTraceEvent &e) override {
        if (e.record.ipm) {
            ++rows;
        }
    }
    void on_ipqp_iter(const hven::IpqpIterTraceEvent &) override {}
    void on_ipqp_reg(const hven::IpqpRegTraceEvent &) override {}
    void on_ipqp_restart(const hven::IpqpRestartTraceEvent &) override {}
    void on_ipqp_route(const hven::IpqpRouteTraceEvent &) override {}
    void on_ipqp_certify(const hven::IpqpCertifyTraceEvent &) override {}
    void on_ipqp_escape(const hven::IpqpEscapeTraceEvent &) override {}
    void on_qp_mode(const hven::QpModeTraceEvent &) override {}
    void on_fallback_verdict(const hven::SqpFallbackVerdictTraceEvent &) override {}
};

/// Splits a JSON-lines stream and reads one raw key off a line (M6 W5 T8.7b).
/// The same two helpers `TheDoorsMarkerFollowsItsOwnIterLineOnALiveSolve`
/// builds inline; hoisted so the T8.7b pins below can share them.
std::vector<std::string> stream_lines(const std::string &stream) {
    std::vector<std::string> lines;
    std::size_t pos = 0;
    while (pos < stream.size()) {
        const std::size_t eol = stream.find('\n', pos);
        const std::size_t end = (eol == std::string::npos) ? stream.size() : eol;
        lines.push_back(stream.substr(pos, end - pos));
        if (eol == std::string::npos) {
            break;
        }
        pos = eol + 1;
    }
    return lines;
}

std::string key_value(const std::string &line, const std::string &key) {
    const std::size_t k = line.find("\"" + key + "\":");
    if (k == std::string::npos) {
        return std::string();
    }
    const std::size_t v = k + key.size() + 3;
    const std::size_t e = line.find_first_of(",}", v);
    return line.substr(v, e - v);
}

std::vector<std::string> lines_named(const std::string &stream, const std::string &ev) {
    std::vector<std::string> out;
    for (const std::string &l : stream_lines(stream)) {
        if (key_value(l, "ev") == "\"" + ev + "\"") {
            out.push_back(l);
        }
    }
    return out;
}

} // namespace
} // namespace stop_reason_test

TEST(IpmStopReason, NoSolveHasHappenedYet) {
    // kNone is not "we did not look": it is the engine saying no labelled door
    // was taken, so the verdict itself explains the exit.
    auto solver = stop_reason_test::make_locally_infeasible_solver(200);
    EXPECT_EQ(hven::detail::IpmSolverAccess::impl(*solver.engine).last_stop_reason(),
              hven::detail::IpmPhaseStop::kNone);
}

TEST(IpmStopReason, AStalledFeasibilityStageIsRecordedAsSuch) {
    auto solver = stop_reason_test::make_stall_solver(600);
    stop_reason_test::TerminalIter term;
    stop_reason_test::record_terminal_iter(solver, term);
    const hven::IpmResult result = solver.engine->solve(hven::detail::problem_ref(*solver.program),
                                                        stop_reason_test::two_var_start(0.0, 0.0));
    const hven::SolveStatus flag = result.status;
    // THE ENGINE RESOLVES THE SPLIT ITSELF NOW (M6 W5 T8.4): the phase's raw
    // "ran out of iterations with nothing better to say" verdict is reconciled
    // against the stop reason at the phase's own exit, so the reported status IS
    // kStalled rather than a kIterationLimit a caller has to reinterpret.
    EXPECT_EQ(flag, hven::SolveStatus::kStalled);
    EXPECT_EQ(hven::detail::IpmSolverAccess::impl(*solver.engine).last_stop_reason(),
              hven::detail::IpmPhaseStop::kStageStalled);
    // Well inside the iteration budget, asserted on the LOOP INDEX: the phase's
    // last iteration was not the cap iteration, so this is not the cap wearing
    // another label. result().iterations would not answer that question -- it
    // counts history entries, which the restoration transitions pop.
    EXPECT_LT(term.last, 600 - 1);
    // And the resolution is IDEMPOTENT: applying it again to an already-resolved
    // status returns it unchanged.
    EXPECT_EQ(hven::detail::resolve_ipm_phase_status(
                  flag, hven::detail::IpmSolverAccess::impl(*solver.engine).last_stop_reason()),
              hven::SolveStatus::kStalled);
}

TEST(IpmStopReason, WithDefaultDivergenceThresholdsTheSameFixtureDiverges) {
    // The IDENTICAL lever set minus set_div_tols. At the defaults
    // (div_*_tol_ = 1e15, three consecutive iterates) the 1e40 spike this
    // fixture is built around is read as divergence within a few iterations --
    // far short of the fifty-iteration window the stall detector needs. So the
    // stall exit is demonstrated reachable ONLY with divergence detection
    // lifted, and whether any problem reaches it at the default thresholds is
    // undemonstrated. This also pins the DIVERGING row of "the reason never
    // contradicts the verdict": a verdict-carrying exit records no reason.
    auto solver = stop_reason_test::make_stall_solver(600, /*lift_div_tols=*/false);
    stop_reason_test::TerminalIter term;
    stop_reason_test::record_terminal_iter(solver, term);
    const hven::IpmResult result = solver.engine->solve(hven::detail::problem_ref(*solver.program),
                                                        stop_reason_test::two_var_start(0.0, 0.0));
    const hven::SolveStatus flag = result.status;
    EXPECT_EQ(flag, hven::SolveStatus::kDiverging);
    EXPECT_EQ(hven::detail::IpmSolverAccess::impl(*solver.engine).last_stop_reason(),
              hven::detail::IpmPhaseStop::kNone);
    // Inside the detector's own window (kFeasStallWindow = 50), which is what
    // makes this the reason the stall is out of reach here.
    EXPECT_LT(term.last, 50);
    EXPECT_EQ(hven::detail::resolve_ipm_phase_status(
                  flag, hven::detail::IpmSolverAccess::impl(*solver.engine).last_stop_reason()),
              hven::SolveStatus::kDiverging);
}

TEST(IpmStopReason, ARestorationLocalInfeasibilityIsRecordedAsSuch) {
    auto solver = stop_reason_test::make_locally_infeasible_solver(200);
    const hven::IpmResult result = solver.engine->solve(hven::detail::problem_ref(*solver.program),
                                                        stop_reason_test::two_var_start(1.0, 1.0));
    const hven::SolveStatus flag = result.status;
    // Resolved by the engine at the phase's exit (M6 W5 T8.4), like the stall
    // above: the locally-infeasible restoration return is the OTHER exit the
    // old vocabulary could not tell from the cap.
    EXPECT_EQ(flag, hven::SolveStatus::kInfeasible);
    EXPECT_EQ(hven::detail::IpmSolverAccess::impl(*solver.engine).last_stop_reason(),
              hven::detail::IpmPhaseStop::kRestorationLocallyInfeasible);
    EXPECT_LT(result.iterations, 200);
    // And the resolution is IDEMPOTENT: applying it again to an already-resolved
    // status returns it unchanged.
    EXPECT_EQ(hven::detail::resolve_ipm_phase_status(
                  flag, hven::detail::IpmSolverAccess::impl(*solver.engine).last_stop_reason()),
              hven::SolveStatus::kInfeasible);
}

// THE LOCALLY-INFEASIBLE DOOR IS ON BOTH STREAMS (M6 W5 T8.6 fix1, the SQP
// lane's I2). The twin of `Callback.IpmTerminalRowStillFires`, on the exit that
// pin's HS071 fixture never takes.
//
// This door KEEPS the record pushed at the top of its iteration -- it neither
// pops it nor continues -- so `result.iterations` counts it. Until fix1 it
// emitted no `ipm.iter` line for that row and fired no iteration event, so the
// trace was one row short of the iterations the result reported and a caller
// could not observe, let alone stop at, the point the phase actually returns.
// The leg's own counting instrument is what found it:
// `infeas2_stationary/MakeParameter/resto_infeasible` read `events=24` beside
// `iter_num=25`, alone among the 41 rows.
TEST(IpmStopReason, TheLocallyInfeasibleDoorFiresItsRowOnBothStreams) {
    auto solver = stop_reason_test::make_locally_infeasible_solver(200);

    stop_reason_test::IterCountingSink sink;
    solver.engine->attach_trace(&sink);
    std::vector<Eigen::VectorXd> points;
    hven::Index events = 0;
    solver.engine->set_iteration_callback([&](const hven::IterationEvent &ev) {
        ++events;
        points.emplace_back(ev.x);
        return hven::CallbackAction::kContinue;
    });

    const hven::IpmResult result = solver.engine->solve(hven::detail::problem_ref(*solver.program),
                                                        stop_reason_test::two_var_start(1.0, 1.0));
    const hven::SolveStatus flag = result.status;
    ASSERT_EQ(flag, hven::SolveStatus::kInfeasible);
    ASSERT_EQ(hven::detail::IpmSolverAccess::impl(*solver.engine).last_stop_reason(),
              hven::detail::IpmPhaseStop::kRestorationLocallyInfeasible)
        << "fixture premise: the solve must leave through the locally-infeasible door";

    const hven::IpmResult &r = result;
    ASSERT_GT(r.iterations, 1);
    // ONE EVENT PER `ipm.iter` ROW PER COUNTED ITERATION, all three equal.
    EXPECT_EQ(events, sink.rows);
    EXPECT_EQ(events, r.iterations);

    // AND THE LAST EVENT DESCRIBES THE POINT THE PHASE RETURNS, bit for bit --
    // the door fires its terminal dispatch below the return_best substitution,
    // so this holds whichever iterate the solve chose to hand back.
    ASSERT_FALSE(points.empty());
    ASSERT_EQ(points.back().size(), r.x.size());
    for (Eigen::Index i = 0; i < r.x.size(); ++i) {
        EXPECT_EQ(points.back()[i], r.x[i]) << "at coordinate " << i;
    }
}

// THE DOOR'S MARKER, DRIVEN BY THE SOLVER (M6 W5 T8.7 fix1, astra's Minor).
//
// `JsonLinesTraceSink.TheRestorationExitRowIsAdjacentToItsOwnIterLine` calls
// the two writer methods BY HAND, in the order the solver is supposed to use;
// it therefore pins the writer and says nothing about the solver. Removing the
// marker emit, or moving it above its row, leaves that test green. This one
// runs the solve that actually opens the door and reads the stream it produced:
// exactly one `ipm.restoration_exit_row` line, immediately after an `ipm.iter`
// line, with the same `iter` and `phase` on both, and the two numbers that
// decided the exit on the marker.
TEST(IpmStopReason, TheDoorsMarkerFollowsItsOwnIterLineOnALiveSolve) {
    auto solver = stop_reason_test::make_locally_infeasible_solver(200);
    std::ostringstream os;
    hven::JsonLinesTraceSink sink(os);
    solver.engine->attach_trace(&sink);

    const hven::IpmResult result = solver.engine->solve(hven::detail::problem_ref(*solver.program),
                                                        stop_reason_test::two_var_start(1.0, 1.0));
    const hven::SolveStatus flag = result.status;
    ASSERT_EQ(flag, hven::SolveStatus::kInfeasible);
    ASSERT_EQ(hven::detail::IpmSolverAccess::impl(*solver.engine).last_stop_reason(),
              hven::detail::IpmPhaseStop::kRestorationLocallyInfeasible)
        << "fixture premise: the solve must leave through the locally-infeasible door";

    std::vector<std::string> lines;
    {
        const std::string stream = os.str();
        std::size_t pos = 0;
        while (pos < stream.size()) {
            const std::size_t eol = stream.find('\n', pos);
            const std::size_t end = (eol == std::string::npos) ? stream.size() : eol;
            lines.push_back(stream.substr(pos, end - pos));
            if (eol == std::string::npos) {
                break;
            }
            pos = eol + 1;
        }
    }
    auto key_of = [](const std::string &line, const std::string &key) {
        const std::size_t k = line.find("\"" + key + "\":");
        if (k == std::string::npos) {
            return std::string();
        }
        const std::size_t v = k + key.size() + 3;
        const std::size_t e = line.find_first_of(",}", v);
        return line.substr(v, e - v);
    };

    std::vector<std::size_t> markers;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (key_of(lines[i], "ev") == "\"message\"" &&
            key_of(lines[i], "kind") == "\"restoration_exited\"") {
            markers.push_back(i);
        }
    }
    ASSERT_EQ(markers.size(), 1u) << "the door is taken once, and marks its row once";
    const std::size_t m = markers.front();
    ASSERT_GT(m, 0u) << "the marker cannot be the stream's first line";
    EXPECT_EQ(key_of(lines[m - 1], "ev"), "\"iter\"")
        << "the marker must FOLLOW the row it refers to: " << lines[m - 1];
    EXPECT_EQ(key_of(lines[m], "iteration"), key_of(lines[m - 1], "iteration"));
    // The two numbers the door decided on are real readings, not defaults.
    EXPECT_GT(std::stod(key_of(lines[m], "a")), 0.0);
    EXPECT_GT(std::stod(key_of(lines[m], "b")), 0.0);
    // ... and the marker is the LAST `ipm.iter`-bearing row of the stream: the
    // door returns from the phase there.
    for (std::size_t i = m + 1; i < lines.size(); ++i) {
        EXPECT_NE(key_of(lines[i], "ev"), "\"iter\"")
            << "a row after the door's marker: " << lines[i];
    }
}

TEST(IpmStopReason, AStallOnTheCapIterationKeepsTheStallLabel) {
    // The tie's cap is derived, not hard-coded: raise the cap one at a time from
    // the reported iteration count until the phase reaches the stall again. That
    // first cap is the one whose last loop iteration is BOTH the stall iteration
    // and the cap iteration, so both disjuncts of the terminal conjunction hold.
    //
    // The search is bounded: 21 candidate caps, so at most 22 solves counting
    // the uncapped pilot. The window is safe because result().iterations is the
    // history size and the stall iteration's LOOP INDEX is that plus one entry
    // per restoration transition (at most two, with max_feas_rest = 1).
    //
    // And the tie is pinned on the LOOP INDEX, not merely on the label: an
    // implementation that let the cap win the tie would report kIterationLimit at
    // the real tie cap, and the search would then find kStageStalled one cap
    // LATER, where the stall fires strictly before the cap. The
    // terminal-index == cap - 1 assertion is what refuses that: it requires both
    // disjuncts to hold on ONE iteration.
    auto unbounded = stop_reason_test::make_stall_solver(600);
    const hven::IpmResult unbounded_result = unbounded.engine->solve(
        hven::detail::problem_ref(*unbounded.program), stop_reason_test::two_var_start(0.0, 0.0));
    ASSERT_EQ(hven::detail::IpmSolverAccess::impl(*unbounded.engine).last_stop_reason(),
              hven::detail::IpmPhaseStop::kStageStalled);
    const int reported = unbounded_result.iterations;

    int tie_cap = -1;
    int tie_terminal_iter = -1;
    for (int cap = reported; cap <= reported + 20 && tie_cap < 0; ++cap) {
        auto solver = stop_reason_test::make_stall_solver(cap);
        stop_reason_test::TerminalIter term;
        stop_reason_test::record_terminal_iter(solver, term);
        (void)solver.engine->solve(hven::detail::problem_ref(*solver.program),
                                   stop_reason_test::two_var_start(0.0, 0.0));
        const hven::detail::IpmPhaseStop reason =
            hven::detail::IpmSolverAccess::impl(*solver.engine).last_stop_reason();
        if (reason == hven::detail::IpmPhaseStop::kStageStalled) {
            tie_cap = cap;
            tie_terminal_iter = term.last;
        } else {
            EXPECT_EQ(reason, hven::detail::IpmPhaseStop::kIterationLimit) << "cap " << cap;
        }
    }
    ASSERT_GT(tie_cap, 0) << "no cap in [" << reported << ", " << reported + 20
                          << "] made the stall iteration the cap iteration";
    EXPECT_EQ(tie_terminal_iter, tie_cap - 1)
        << "the stall was labelled at cap " << tie_cap << ", but its last loop iteration was "
        << tie_terminal_iter << ", not the cap iteration " << tie_cap - 1;
}

// ===========================================================================
// M6 W5 T8.7b -- THE THREE DOORS' VERDICT LINE, AND THEIR MESSAGES.
//
// The exit VERDICT the console prints used to key on `alg_impl`'s RAW exit
// code, taken before `resolve_ipm_phase_status` ran; `ipm.phase.exit` carries
// the RESOLVED status instead. Resolution only ever rewrites kIterationLimit -- into
// kStalled or kInterrupted -- and the console prints `No Solution Found` for
// all three, so the bytes do not move. These pin that on the doors where the
// two keys actually differ, which is the only place the change is observable.
// ===========================================================================

TEST(IpmStopReason, TheStalledDoorStillPrintsNoSolutionFoundAndCarriesItsMessage) {
    auto solver = stop_reason_test::make_stall_solver(200);
    {
        auto o = solver.engine->options();
        o.common.verbosity = hven::Verbosity::kIterations;
        solver.engine->set_options(std::move(o));
    }
    std::ostringstream os;
    hven::JsonLinesTraceSink sink(os);
    solver.engine->attach_trace(&sink);

    std::string printed;
    {
        hven::testing::StdoutCapture capture;
        EXPECT_TRUE(capture.active());
        const hven::IpmResult result = solver.engine->solve(
            hven::detail::problem_ref(*solver.program), stop_reason_test::two_var_start(0.0, 0.0));
        const hven::SolveStatus flag = result.status;
        ASSERT_EQ(flag, hven::SolveStatus::kStalled)
            << "fixture premise: this cell must leave through the stall door";
        printed = capture.text();
    }
    ASSERT_EQ(hven::detail::IpmSolverAccess::impl(*solver.engine).last_stop_reason(),
              hven::detail::IpmPhaseStop::kStageStalled);

    // THE VERDICT LINE IS UNCHANGED. The raw code at this door is kIterationLimit and
    // the resolved status is kStalled; both take the `No Solution Found`
    // branch, which is what makes the key change byte-neutral.
    EXPECT_NE(printed.find("exit        "), std::string::npos) << printed;
    EXPECT_EQ(printed.find("exit        Optimal"), std::string::npos);
    EXPECT_EQ(printed.find("exit        Acceptable"), std::string::npos);

    // ... and the event carries the resolved status, which is the ONE key.
    const std::vector<std::string> exits =
        stop_reason_test::lines_named(os.str(), "ipm.phase.exit");
    ASSERT_FALSE(exits.empty());
    EXPECT_EQ(stop_reason_test::key_value(exits.back(), "status"), "\"stalled\"");
    EXPECT_EQ(stop_reason_test::key_value(exits.back(), "stop_reason"), "\"stage_stalled\"");

    // THE STALL WARNING IS AN EVENT NOW, with its two infeasibilities on it,
    // and the console still prints its sentence.
    const std::vector<std::string> messages = stop_reason_test::lines_named(os.str(), "message");
    hven::Index stalls = 0;
    for (const std::string &m : messages) {
        if (stop_reason_test::key_value(m, "kind") == "\"feasibility_stall\"") {
            ++stalls;
            EXPECT_GT(std::stod(stop_reason_test::key_value(m, "a")), 0.0);
            EXPECT_NE(stop_reason_test::key_value(m, "b"), "null");
            // The slots this kind does not use are absences, not zeros.
            EXPECT_EQ(stop_reason_test::key_value(m, "k"), "null");
            EXPECT_EQ(stop_reason_test::key_value(m, "p"), "null");
        }
    }
    EXPECT_GT(stalls, 0) << "premise: the stall door writes its message";
    EXPECT_NE(printed.find("feasibility stalled"), std::string::npos);
}

TEST(IpmStopReason, TheLocallyInfeasibleDoorStillPrintsNoSolutionFoundAndCarriesItsMessage) {
    auto solver = stop_reason_test::make_locally_infeasible_solver(200);
    {
        auto o = solver.engine->options();
        o.common.verbosity = hven::Verbosity::kIterations;
        solver.engine->set_options(std::move(o));
    }
    std::ostringstream os;
    hven::JsonLinesTraceSink sink(os);
    solver.engine->attach_trace(&sink);

    std::string printed;
    {
        hven::testing::StdoutCapture capture;
        EXPECT_TRUE(capture.active());
        const hven::IpmResult result = solver.engine->solve(
            hven::detail::problem_ref(*solver.program), stop_reason_test::two_var_start(1.0, 1.0));
        const hven::SolveStatus flag = result.status;
        ASSERT_EQ(flag, hven::SolveStatus::kInfeasible);
        printed = capture.text();
    }
    ASSERT_EQ(hven::detail::IpmSolverAccess::impl(*solver.engine).last_stop_reason(),
              hven::detail::IpmPhaseStop::kRestorationLocallyInfeasible);

    EXPECT_NE(printed.find("exit        "), std::string::npos) << printed;
    const std::vector<std::string> exits =
        stop_reason_test::lines_named(os.str(), "ipm.phase.exit");
    ASSERT_FALSE(exits.empty());
    EXPECT_EQ(stop_reason_test::key_value(exits.back(), "status"), "\"infeasible\"");
    EXPECT_EQ(stop_reason_test::key_value(exits.back(), "stop_reason"),
              "\"restoration_locally_infeasible\"");

    // THE DOOR IS ONE `restoration_exited` MESSAGE (s = locally_infeasible) carrying the two
    // numbers.
    std::vector<std::string> door_messages;
    for (const std::string &m : stop_reason_test::lines_named(os.str(), "message")) {
        if (stop_reason_test::key_value(m, "kind") == "\"restoration_exited\"") {
            door_messages.push_back(m);
        }
    }
    ASSERT_EQ(door_messages.size(), 1u);
    EXPECT_EQ(stop_reason_test::key_value(door_messages[0], "s"), "\"locally_infeasible\"");
    EXPECT_NE(stop_reason_test::key_value(door_messages[0], "a"), "null");
    EXPECT_NE(stop_reason_test::key_value(door_messages[0], "b"), "null");
    EXPECT_NE(printed.find("locally infeasible"), std::string::npos);
}

TEST(IpmStopReason, TheInterruptDoorStillPrintsNoSolutionFoundAndCarriesItsMessage) {
    auto solver = stop_reason_test::make_locally_infeasible_solver(200);
    {
        auto o = solver.engine->options();
        o.common.verbosity = hven::Verbosity::kIterations;
        solver.engine->set_options(std::move(o));
    }
    std::ostringstream os;
    hven::JsonLinesTraceSink sink(os);
    solver.engine->attach_trace(&sink);
    hven::Index seen = 0;
    solver.engine->set_iteration_callback([&seen](const hven::IterationEvent &) {
        ++seen;
        return (seen >= 3) ? hven::CallbackAction::kStop : hven::CallbackAction::kContinue;
    });

    std::string printed;
    {
        hven::testing::StdoutCapture capture;
        EXPECT_TRUE(capture.active());
        const hven::IpmResult result = solver.engine->solve(
            hven::detail::problem_ref(*solver.program), stop_reason_test::two_var_start(1.0, 1.0));
        const hven::SolveStatus flag = result.status;
        ASSERT_EQ(flag, hven::SolveStatus::kInterrupted);
        printed = capture.text();
    }
    EXPECT_NE(printed.find("exit        "), std::string::npos) << printed;
    const std::vector<std::string> exits =
        stop_reason_test::lines_named(os.str(), "ipm.phase.exit");
    ASSERT_FALSE(exits.empty());
    EXPECT_EQ(stop_reason_test::key_value(exits.back(), "status"), "\"interrupted\"");
    EXPECT_EQ(stop_reason_test::key_value(exits.back(), "stop_reason"), "\"callback_stop\"");

    // The interrupt's own message, with the row it stopped on.
    std::vector<std::string> stops;
    for (const std::string &m : stop_reason_test::lines_named(os.str(), "message")) {
        if (stop_reason_test::key_value(m, "kind") == "\"stop_at_iteration\"") {
            stops.push_back(m);
        }
    }
    ASSERT_EQ(stops.size(), 1u);
    EXPECT_EQ(stop_reason_test::key_value(stops[0], "iteration"),
              stop_reason_test::key_value(exits.back(), "iteration"));
    EXPECT_EQ(stop_reason_test::key_value(stops[0], "a"), "null");
    EXPECT_NE(printed.find("stop at iter "), std::string::npos);
}

TEST(IpmStopReason, OnlyResolutionEverProducesStalledOrInterrupted) {
    // THE INVERSE OF THE VERDICT ARGUMENT, and what makes it sound: the console
    // may print `No Solution Found` for kStalled and kInterrupted only because
    // `converge_check` never returns either -- resolution is their sole source,
    // and it fires only from kIterationLimit with a labelled stop reason. A phase that
    // reported one of the two with `stop_reason == none` would falsify that.
    auto run = [](int which) {
        std::ostringstream os;
        hven::JsonLinesTraceSink sink(os);
        if (which == 0) {
            auto solver = stop_reason_test::make_stall_solver(200);
            solver.engine->attach_trace(&sink);
            solver.engine->solve(hven::detail::problem_ref(*solver.program),
                                 stop_reason_test::two_var_start(0.0, 0.0));
        } else {
            auto solver = stop_reason_test::make_locally_infeasible_solver(200);
            solver.engine->attach_trace(&sink);
            solver.engine->solve(hven::detail::problem_ref(*solver.program),
                                 stop_reason_test::two_var_start(1.0, 1.0));
        }
        return os.str();
    };
    for (int which = 0; which < 2; ++which) {
        const std::string stream = run(which);
        const std::vector<std::string> exits =
            stop_reason_test::lines_named(stream, "ipm.phase.exit");
        ASSERT_FALSE(exits.empty()) << "arm " << which;
        for (const std::string &e : exits) {
            const std::string status = stop_reason_test::key_value(e, "status");
            if (status == "\"stalled\"" || status == "\"interrupted\"") {
                EXPECT_NE(stop_reason_test::key_value(e, "stop_reason"), "\"none\"")
                    << "a resolution-only status with no stop reason: " << e;
            }
        }
    }
}

// ===========================================================================
// The PROXIMAL restoration arm's own classification (M6 W6 T2).
// ===========================================================================

// The engine's two restoration modes take two DIFFERENT arms of alg_impl's
// post-subproblem classification, and only the nested l1 arm had a test: the W6
// T0 coverage read found the proximal arm -- the 39-line
// `ipm_solver.cpp:2884-2975` block that decides whether a converged or stalled
// proximal subproblem is near-feasible enough to leave restoration for, or a
// local-infeasibility declaration -- entirely cold, the third-largest uncovered
// region in `src/ipm/`.
//
// Both tests below assert what the arm DECIDED, not that it ran.

// On the very fixture the l1 arm declares locally infeasible, the proximal arm
// reaches the OTHER verdict: it enters restoration, its classification chooses
// to LEAVE, and the phase runs on in optimality mode until the iteration cap.
// The l1 control arm is run beside it on the same problem and the same start, so
// the difference is the classification and nothing else.
TEST(IpmStopReason, TheProximalArmLeavesRestorationWhereTheL1ArmDeclaresInfeasibility) {
    auto proximal = stop_reason_test::make_proximal_locally_infeasible_solver(40);
    const hven::IpmResult prox_result = proximal.engine->solve(
        hven::detail::problem_ref(*proximal.program), stop_reason_test::two_var_start(1.0, 1.0));

    // NON-VACUOUS: the proximal strategy really was constructed and really did
    // enter restoration, so the classification ran on a proximal subproblem.
    ASSERT_GT(last_ran_phase(prox_result)->restoration_entries, 0)
        << "restoration was never entered, so the proximal classification never ran";
    ASSERT_GE(last_ran_phase(prox_result)->restoration_iters, 1);
    // One phase: the whole-solve counters are the phase's own values.
    EXPECT_EQ(prox_result.counters.restoration_entries,
              *last_ran_phase(prox_result)->restoration_entries);
    EXPECT_EQ(prox_result.counters.restoration_iters,
              *last_ran_phase(prox_result)->restoration_iters);
    EXPECT_GT(prox_result.counters.restoration_iters, 0);

    // AND IT LEFT: the iterations spent in restoration are a small part of the
    // phase, so the classification took a leave door rather than staying in
    // mode until the budget ran out.
    EXPECT_LT(last_ran_phase(prox_result)->restoration_iters, prox_result.iterations)
        << "the phase never left restoration, so no leave door was taken";
    EXPECT_EQ(prox_result.status, hven::SolveStatus::kIterationLimit);
    EXPECT_EQ(hven::detail::IpmSolverAccess::impl(*proximal.engine).last_stop_reason(),
              hven::detail::IpmPhaseStop::kIterationLimit);

    // THE CONTROL: the same problem, the same start, the l1 strategy -- a
    // locally-infeasible declaration, which is the door the proximal arm did
    // not take.
    auto nested = stop_reason_test::make_locally_infeasible_solver(40);
    const hven::IpmResult l1_result = nested.engine->solve(
        hven::detail::problem_ref(*nested.program), stop_reason_test::two_var_start(1.0, 1.0));
    EXPECT_EQ(l1_result.status, hven::SolveStatus::kInfeasible);
    EXPECT_EQ(hven::detail::IpmSolverAccess::impl(*nested.engine).last_stop_reason(),
              hven::detail::IpmPhaseStop::kRestorationLocallyInfeasible);
    EXPECT_NE(hven::detail::IpmSolverAccess::impl(*proximal.engine).last_stop_reason(),
              hven::detail::IpmSolverAccess::impl(*nested.engine).last_stop_reason())
        << "the two restoration strategies reached the same door, so this fixture does not "
           "separate their classifications";
}

// A SECOND ENTRY IS ONLY POSSIBLE AFTER A LEAVE (entry_permitted refuses while
// the strategy is active), so an entry count above one is direct evidence that
// the proximal classification's leave door fired and fired repeatedly -- here
// until the per-phase entry budget is spent and the stage is declared stalled.
TEST(IpmStopReason, TheProximalArmReEntersRestorationOnlyAfterLeavingIt) {
    auto solver = stop_reason_test::make_stall_solver(600);
    {
        auto o = solver.engine->options();
        o.advanced.restoration_mode = hven::IpmRestorationMode::kProximalSwitch;
        o.advanced.max_restoration_entries = 5;
        solver.engine->set_options(std::move(o));
    }

    const hven::IpmResult result = solver.engine->solve(hven::detail::problem_ref(*solver.program),
                                                        stop_reason_test::two_var_start(0.0, 0.0));

    EXPECT_GE(last_ran_phase(result)->restoration_entries, 2)
        << "the proximal classification never chose to leave: a re-entry is the only way the "
           "entry count can pass one";
    EXPECT_GE(last_ran_phase(result)->restoration_iters,
              last_ran_phase(result)->restoration_entries)
        << "every episode spends at least one iteration in mode";
    EXPECT_EQ(result.status, hven::SolveStatus::kStalled);
    EXPECT_EQ(hven::detail::IpmSolverAccess::impl(*solver.engine).last_stop_reason(),
              hven::detail::IpmPhaseStop::kStageStalled);
}

// ===========================================================================
// The un-evaluable-line-search bypass (M6 W6 T2).
// ===========================================================================
//
// When no trial step can be evaluated at all, alg_impl does not turn a
// transient evaluation excursion into a fatal error. Its first answer is: if
// the CURRENT committed iterate already satisfies the acceptable tier, stop
// here and report that level rather than aborting -- the failed step is
// discarded (alpha = 0) and the iterate stays un-accepted. Only when the
// iterate is NOT acceptable, and restoration cannot be entered, does the phase
// end -- kNumericalError, IpmStopReason::kEvaluationFailure, with the latched
// evaluation error in the stop detail (M8 B5: a status, no longer a thrown
// std::runtime_error).
//
// The W6 T0 coverage read found that first branch cold (`ipm_solver.cpp
// :3828-3858`, the fourth-largest uncovered region in `src/ipm/`). The two
// tests below are the SAME fixture at the SAME start, differing only in whether
// the acceptable tier contains the committed iterate -- so what is asserted is
// the branch's own decision and not the fixture's arithmetic.

TEST(IpmStopReason, AnUnevaluableStepAtAnAcceptableIterateExitsAtTheAcceptableLevel) {
    auto solver = stop_reason_test::make_anchor_only_solver(
        /*acceptable_tier_contains_the_iterate=*/true);
    Eigen::VectorXd x0(2);
    x0 << 0.0, 0.0;
    const hven::IpmResult result =
        solver.engine->solve(hven::detail::problem_ref(*solver.program), x0);

    // THE EXIT: the acceptable level, not the iteration cap and not an abort.
    EXPECT_EQ(result.status, hven::SolveStatus::kAcceptable);
    // NON-VACUOUS: an evaluation really was refused and absorbed, which is what
    // put the solve on this path at all.
    EXPECT_FALSE(result.evaluation_errors.last_message.empty())
        << "no trial evaluation was refused, so the bypass never ran";
    // And it stopped THERE rather than burning the budget: the bypass exits the
    // loop on the iteration the failure landed on.
    EXPECT_LT(result.iterations, 20);
}

TEST(IpmStopReason, AnUnevaluableStepAtAnUnacceptableIterateAbortsWithTheLatchedError) {
    auto solver = stop_reason_test::make_anchor_only_solver(
        /*acceptable_tier_contains_the_iterate=*/false);
    Eigen::VectorXd x0(2);
    x0 << 0.0, 0.0;

    // The SAME fixture, the SAME start: only the acceptable tier moved, and the
    // bypass's first branch no longer holds. With restoration off, the third
    // branch is all that is left -- and it ends the phase kNumericalError,
    // labelled kEvaluationFailure (M8 B5: an evaluation failure is reported as a
    // status, never thrown as a std::runtime_error).
    hven::IpmResult result;
    ASSERT_NO_THROW(result = solver.engine->solve(hven::detail::problem_ref(*solver.program), x0));
    EXPECT_EQ(result.status, hven::SolveStatus::kNumericalError);
    EXPECT_EQ(hven::detail::IpmSolverAccess::impl(*solver.engine).last_stop_reason(),
              hven::detail::IpmPhaseStop::kEvaluationFailure);
    const std::string &detail = result.message;
    EXPECT_NE(detail.find("could not be evaluated at any trial step of iteration"),
              std::string::npos)
        << detail;
    // The latched message is folded in, which is the half that makes the exit
    // diagnosable.
    EXPECT_NE(detail.find("AnchorOnlyProblem"), std::string::npos) << detail;
    EXPECT_GE(result.evaluation_errors.count, 1);
}

// THE TERMINAL RECORD (12b-3) on both arms of the un-evaluable dispatch: the attempt whose every
// trial evaluation failed ended the solve -- at the acceptable level, or kNumericalError -- and
// sits on one more record at the point it was made from, carrying its own facts (the trials it
// ran, the evaluation failures it absorbed, the zero length taken), never the step before it.
TEST(IpmStopReason, AnUnevaluableAttemptThatEndsTheSolveIsOnTheLastRecord) {
    for (const bool acceptable : {true, false}) {
        SCOPED_TRACE(acceptable ? "acceptable exit" : "evaluation abort");
        Eigen::VectorXd x0(2);
        x0 << 0.0, 0.0;
        const auto solve = [&x0](const hven_ipm_tests::IpmCase &c) {
            return [&x0, &c](hven::IpmSolver &engine) {
                return engine.solve(hven::detail::problem_ref(*c.program), x0);
            };
        };
        auto bare_case = stop_reason_test::make_anchor_only_solver(acceptable);
        const hven::IpmResult bare = solve(bare_case)(*bare_case.engine);
        auto c = stop_reason_test::make_anchor_only_solver(acceptable);
        const hven::test::TerminalCarriers run =
            hven::test::solve_with_carriers(*c.engine, solve(c));
        const hven::IpmResult &r = run.result;
        EXPECT_EQ(r.status,
                  acceptable ? hven::SolveStatus::kAcceptable : hven::SolveStatus::kNumericalError);
        hven::test::expect_terminal_record(run, bare);
        const hven::IterationRecord &last = r.history.back();
        const hven::IterationRecord &before = r.history[r.history.size() - 2];
        ASSERT_TRUE(last.diagnostics.ipm.has_value());
        ASSERT_TRUE(last.diagnostics.ipm->eval_exceptions.has_value());
        EXPECT_GE(*last.diagnostics.ipm->eval_exceptions, 1) << "the failing attempt's own";
        // Not the step that reached the point (absent on a phase's first record).
        EXPECT_NE(before.diagnostics.ipm->eval_exceptions, last.diagnostics.ipm->eval_exceptions);
        EXPECT_TRUE(last.ipm->line_search_trials.has_value());
        EXPECT_EQ(last.step_norm, std::optional<double>(0.0));
        EXPECT_EQ(last.accepted, std::optional<bool>(false));
    }
}

// The terminal record's callback action is IGNORED. A two-phase sequence whose first phase stops
// at the acceptable level on an un-evaluable attempt goes on to its second phase; a kStop returned
// on the first phase's terminal event must not skip it (the exit was decided before the event).
TEST(IpmStopReason, AStopOnTheTerminalEventDoesNotSkipTheNextPhase) {
    Eigen::VectorXd x0(2);
    x0 << 0.0, 0.0;
    const auto two_phases = [] {
        auto c = stop_reason_test::make_anchor_only_solver(/*acceptable=*/true);
        auto o = c.engine->options();
        o.phases = {hven::IpmPhase::kOptimize, hven::IpmPhase::kOptimize};
        c.engine->set_options(std::move(o));
        return c;
    };
    auto bare_case = two_phases();
    const hven::IpmResult bare =
        bare_case.engine->solve(hven::detail::problem_ref(*bare_case.program), x0);
    ASSERT_EQ(bare.phases.size(), 2U);
    ASSERT_TRUE(bare.phases[1].ran) << "premise: the acceptable first phase is followed";
    auto c = two_phases();
    const hven::test::TerminalCarriers run =
        hven::test::solve_with_carriers(*c.engine, [&x0, &c](hven::IpmSolver &engine) {
            return engine.solve(hven::detail::problem_ref(*c.program), x0);
        });
    EXPECT_TRUE(run.result.phases[1].ran) << "the terminal event's kStop was honoured";
    EXPECT_EQ(run.result.status, bare.status);
    EXPECT_EQ(run.result.iterations, bare.iterations);
    ASSERT_EQ(run.result.history.size(), bare.history.size());
    for (std::size_t k = 0; k < bare.history.size(); ++k) {
        EXPECT_TRUE(hven::test::same_record(run.result.history[k], bare.history[k])) << k;
    }
}

// RESTORATION IS ENTERED THROUGH THE RECOVERY CHAIN, NOT THROUGH THE BYPASS.
// With the acceptable tier pinched shut and restoration AVAILABLE, the
// un-evaluable line search neither exits nor aborts: the solve enters
// feasibility restoration and the iteration is attributed to the restoration
// recovery bucket. The same fixture and the same start as the two tests above;
// restoration is the only thing added.
//
// WHAT ACTUALLY RUNS, and it is NOT the bypass's middle branch (M6 W6 T2 fix
// round 1 -- this test was named and commented for that branch, and the close
// read's retained `llvm-cov show` dump proves the branch never executed:
// ipm_solver.cpp:3834-3838 at count 0). The route is the chain's own:
// FeasibilitySwitchRecovery wraps the whole chain whenever restoration_mode is
// not off, and intercepts an UNRESOLVED ladder-exhausted kAcceptAsIs under
// exactly the conditions the bypass's middle branch tests -- a strategy
// configured, inactive, and entry_permitted. On this l1_nested fixture it
// stamps resolved_depth = kRecoveryDepthRestoration and returns
// kSoftFeasibilityStep; the soft pre-stage's own trial is the very step that
// could not be evaluated, so try_soft_feasibility_step fails and alg_impl's
// kSoftFeasibilityStep case escalates straight to dispatch_restoration_entry.
// By the time any later iteration reaches the un-evaluable bypass, restoration
// is ACTIVE and the middle branch's !is_active() guard is false.
//
// So the middle branch is unreachable from a fixture the chain diverts, which
// every restoration-configured fixture in this tree is. The one route left to
// it is a WATCHDOG-resolved kAcceptAsIs -- whose stamped resolved_depth makes
// the switch link pass it through untouched -- landing in an iteration that
// ALSO logged an evaluation failure, at an iterate outside the acceptable
// tier. No fixture in the tree composes those, which is why the close artifact
// carries it as CLASSIFIED rather than covered: see
// docs/notes/data/2026-09-m6-w6-coverage-close/delta.txt, the
// "ipm_solver.cpp:3828-3858 (the un-evaluable-step bypass)" entry.
TEST(IpmStopReason, AnUnevaluableStepWithRestorationAvailableEntersItThroughTheRecoveryChain) {
    // max_iters = 2 is the fixture's own bound, not a tuning knob: the entry
    // happens on the first un-evaluable line search, and a LATER one on the same
    // fixture finds restoration ALREADY ACTIVE and aborts (the chain recovers
    // once, and this problem never becomes evaluable). Two iterations is what it
    // takes to see the entry and stop on the cap rather than on the second
    // failure.
    auto solver = stop_reason_test::make_anchor_only_solver(
        /*acceptable_tier_contains_the_iterate=*/false, /*restoration_on=*/true,
        hven::IpmLineSearchMode::kAugmentedLagrangian, /*max_iters=*/2);
    Eigen::VectorXd x0(2);
    x0 << 0.0, 0.0;

    // It does not abort -- which is the whole difference from the arm above.
    hven::IpmResult result;
    ASSERT_NO_THROW(result = solver.engine->solve(hven::detail::problem_ref(*solver.program), x0));

    EXPECT_FALSE(result.evaluation_errors.last_message.empty())
        << "no trial evaluation was refused, so this path never ran";
    EXPECT_GT(last_ran_phase(result)->restoration_entries, 0) << "restoration was not entered";
    // And the iteration is ATTRIBUTED to restoration in the recovery-depth
    // histogram -- FeasibilitySwitchRecovery's own stamp, which is what marks
    // the entry as the chain's rather than the bypass's.
    EXPECT_GT(result.counters.recovery_depth_histogram[hven::detail::kRecoveryDepthRestoration], 0);
}

// The classic merit variants' OWN un-evaluable-trial arms. `ls_lang` and
// `ls_l1` each wrap their trial evaluation in the same two catch arms
// `ls_auglang` has, and treat a refused trial as a merit rejection that
// continues down the alpha ladder with the infeasibility signal left at its
// sentinel. The W6 T0 read found both variants cold as one run; selecting each
// on a model that refuses every trial reaches those arms, and the acceptable
// tier is left WIDE so what is observed is the absorb-and-continue, not an
// abort.
//
// The variant is read ONLY under acceptance_mode kClassicMerit: under the
// default kFilter (and kFunnel, kMerit) all three named variants run the same
// backtracking search judged by the acceptance strategy, and ls_lang / ls_l1
// are never called. These two tests once ran on the default and so reached
// neither arm, passing whatever those arms did (truth-pass audit F2: an
// abort() planted in both arms left them green). They now pin kClassicMerit
// beside the variant, which is the one change needed for the variant to be
// read.
void expect_variant_absorbs_unevaluable_trials(hven::IpmLineSearchMode ls, const char *what) {
    auto solver = stop_reason_test::make_anchor_only_solver(
        /*acceptable_tier_contains_the_iterate=*/true, /*restoration_on=*/false, ls);
    {
        auto o = solver.engine->options();
        o.advanced.acceptance_mode = hven::IpmAcceptanceMode::kClassicMerit;
        solver.engine->set_options(std::move(o));
    }
    Eigen::VectorXd x0(2);
    x0 << 0.0, 0.0;
    const hven::IpmResult result =
        solver.engine->solve(hven::detail::problem_ref(*solver.program), x0);

    EXPECT_EQ(result.status, hven::SolveStatus::kAcceptable) << what;
    EXPECT_FALSE(result.evaluation_errors.last_message.empty())
        << what << ": no trial evaluation was refused, so the variant's catch arms never ran";
    EXPECT_LT(result.iterations, 20) << what;
}

TEST(IpmStopReason, TheLagrangianMeritVariantAbsorbsUnevaluableTrials) {
    expect_variant_absorbs_unevaluable_trials(hven::IpmLineSearchMode::kLagrangian, "kLagrangian");
}

TEST(IpmStopReason, TheL1MeritVariantAbsorbsUnevaluableTrials) {
    expect_variant_absorbs_unevaluable_trials(hven::IpmLineSearchMode::kL1, "kL1");
}

// ===========================================================================
// M8 AP-5 G2 (T5, the two restoration-entry doors the driver-level fixtures do
// not reach). A TOKEN stop inside restoration returns the point restoration was
// ENTERED from. Entry takes no step (alpha = 0), so the first recovering event's
// primals are the entry point's: that is the oracle for a door whose entry
// iterate no earlier event described.
// ===========================================================================

namespace {

struct StopInRestoration {
    hven::IpmResult result;
    std::vector<Eigen::VectorXd> recovering_x; // x of every recovering event, in order
    Eigen::VectorXd last_plain_lambda;         // lambda of the last non-recovering event
    int events = 0;
};

// Runs `c` with a token requested at the `stop_at`-th recovering event.
StopInRestoration token_stop_at_recovering_event(hven_ipm_tests::IpmCase &c,
                                                 const Eigen::VectorXd &x0, std::size_t stop_at) {
    StopInRestoration out;
    hven::StopSource source;
    hven::SolveBudget budget;
    budget.stop = source.token();
    c.engine->set_iteration_callback(
        [&](const hven::IterationEvent &e) {
            ++out.events;
            if (!e.recovering) {
                out.last_plain_lambda = e.lambda;
            }
            if (e.recovering) {
                out.recovering_x.push_back(e.x);
                if (out.recovering_x.size() == stop_at) {
                    source.request_stop();
                }
            }
            return hven::CallbackAction::kContinue;
        },
        hven::IterationPayload::kAll);
    out.result = c.engine->solve(hven::detail::problem_ref(*c.program), x0, {}, budget);
    return out;
}

} // namespace

// THE FEASIBILITY-STALL DOOR: the stall fixture's one restoration episode is
// entered from the pre-factorization stall check (the mu-form right-hand side is
// NOT installed there, which the stash must not "undo"). The episode lasts one
// recovering iteration here, so the stop is requested on that first recovering
// event, whose primals are the entry iterate's (the entry takes no step); the
// stash exit is identified by its message, which only that exit writes.
TEST(IpmStopReason, G2ATokenStopInsideAStallDoorRestorationReturnsTheEntryPoint) {
    auto probe = stop_reason_test::make_stall_solver(600);
    const StopInRestoration unstopped = token_stop_at_recovering_event(
        probe, stop_reason_test::two_var_start(0.0, 0.0), std::size_t{1} << 30);
    ASSERT_GE(unstopped.recovering_x.size(), 1u)
        << "premise: the stall fixture enters restoration and delivers its rows";

    auto solver = stop_reason_test::make_stall_solver(600);
    const StopInRestoration r =
        token_stop_at_recovering_event(solver, stop_reason_test::two_var_start(0.0, 0.0), 1);
    ASSERT_EQ(r.recovering_x.size(), 1u);
    EXPECT_EQ(r.result.status, hven::SolveStatus::kInterrupted) << r.result.message;
    EXPECT_EQ(r.result.stop_reason, hven::StopReason::kStopRequested);
    EXPECT_TRUE(r.result.returned_pre_restoration_point) << r.result.message;
    EXPECT_NE(r.result.message.find("; returned the point before feasibility restoration"),
              std::string::npos)
        << r.result.message;
    EXPECT_TRUE((r.result.x.array() == r.recovering_x.front().array()).all())
        << "returned " << r.result.x.transpose() << ", entry "
        << r.recovering_x.front().transpose();
    // The stash point's declared blocks survive: the unstashed exit empties the
    // constraint block and leaves the diagnostics NaN.
    EXPECT_GT(r.result.g.size(), 0) << "the stash point's constraint values were emptied";
    EXPECT_FALSE(std::isnan(r.result.feasibility));
}

// THE SOFT-STEP ESCALATION DOOR (nested l1): an un-evaluable line search with
// restoration available enters restoration through the recovery chain's
// soft-feasibility-step escalation, after the factorization.
TEST(IpmStopReason, G2ATokenStopInsideASoftStepEscalatedRestorationReturnsTheEntryPoint) {
    auto make = [] {
        return stop_reason_test::make_anchor_only_solver(
            /*acceptable_tier_contains_the_iterate=*/false, /*restoration_on=*/true,
            hven::IpmLineSearchMode::kAugmentedLagrangian, /*max_iters=*/3);
    };
    Eigen::VectorXd x0(2);
    x0 << 0.0, 0.0;
    auto probe = make();
    const StopInRestoration unstopped =
        token_stop_at_recovering_event(probe, x0, std::size_t{1} << 30);
    ASSERT_GE(unstopped.recovering_x.size(), 1u)
        << "premise: restoration is entered and delivers rows";

    auto solver = make();
    const StopInRestoration r = token_stop_at_recovering_event(solver, x0, 1);
    ASSERT_EQ(r.recovering_x.size(), 1u);
    EXPECT_EQ(r.result.status, hven::SolveStatus::kInterrupted) << r.result.message;
    EXPECT_EQ(r.result.stop_reason, hven::StopReason::kStopRequested);
    EXPECT_TRUE(r.result.returned_pre_restoration_point) << r.result.message;
    EXPECT_TRUE((r.result.x.array() == r.recovering_x.front().array()).all());
    EXPECT_GT(r.result.g.size(), 0) << "the stash point's constraint values were emptied";
    EXPECT_FALSE(std::isnan(r.result.feasibility));
    // The multipliers are the entry iterate's, not the nested arm's re-initialised
    // ones: the last event before restoration showed them.
    ASSERT_GT(r.last_plain_lambda.size(), 0);
    ASSERT_EQ(r.result.lambda.size(), r.last_plain_lambda.size());
    EXPECT_TRUE((r.result.lambda.array() == r.last_plain_lambda.array()).all())
        << "returned " << r.result.lambda.transpose() << ", entry "
        << r.last_plain_lambda.transpose();
}
