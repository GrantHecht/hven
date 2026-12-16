// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// v0.2.1: the nested l1 restoration phase inside the solver (Waechter & Biegler 2006 Sec. 3.3;
// Ipopt's IpRestoConvCheck). The presets filter_l1, soc_recovery_l1 and merit_l1 configure it.
//
// The program is Waechter & Biegler's 2000 example ("Failure of global convergence for a class
// of interior point methods for nonlinear programming", Math. Program. 88): a line-search
// interior-point method without restoration can stall at an infeasible point; the solution is
// (1, 0, 0.5). The solver's acceptance strategy is wrapped (test access)
// so the tests read what the restoration phase hands it:
//   - (d) the current value of the phase's ladder is its tested function at alpha = 0, at the
//     barrier parameter the trials use (the iteration's evaluation mu, not the governor's
//     updated one);
//   - (e) the return test compares the ORIGINAL problem's measures -- the l1 violation and the
//     original objective -- with the entry reference, not the phase's own;
//   - (f) in free mode the filter is reset every phase iteration (Ipopt's adaptive mu update
//     resets the line search whenever it computes a new mu).

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/detail/ipm/barrier_governor.h>
#include <hven/detail/ipm/globalization/acceptance_mode.h>
#include <hven/detail/ipm/globalization/filter_acceptance.h>
#include <hven/detail/ipm/globalization/restoration.h>
#include <hven/detail/ipm/ipm_solver_impl.h>
#include <hven/detail/model/nlp_adapter.h>
#include <hven/detail/model/problem_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>

using hven::detail::AcceptanceStrategy;
using hven::detail::IpmSolverImpl;
using hven::detail::ProgressMeasures;

// min x0  s.t.  x0^2 - x1 - 1 = 0,  x0 - x2 - 1/2 = 0,  x1, x2 >= 0.
struct WaechterBieglerExample final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {3, 2, 4, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -inf, 0.0, 0.0;
        xu.setConstant(inf);
        gl << 1.0, 0.5;
        gu << 1.0, 0.5;
    }
    double eval_f(hven::ConstVecRef x) const override { return x[0]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override { g << 1.0, 0.0, 0.0; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g << x[0] * x[0] - x[1], x[0] - x[2];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0, 1, 1;
        c << 0, 1, 0, 2;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        v << 2.0 * x[0], -1.0, 1.0, -1.0;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        v << 2.0 * lambda[0];
    }
    std::string name() const override { return "WaechterBieglerExample"; }
};

// From the paper's start (-2, 1, 1) filter_l1 does not finish: its restoration phase settles at
// (-1, 0, 0), a local minimizer of the l1 violation (1.5), and runs to the iteration limit
// without converging there (pre-existing; recorded, not pinned). From (-0.5, 0.1, 0.1) each
// nested preset enters the phase, returns and solves.
const Eigen::Vector3d kStart(-0.5, 0.1, 0.1);

// Test access to the solver's globalization members (befriended by IpmSolverImpl).
struct NestedRestorationProbe {
    static std::unique_ptr<AcceptanceStrategy> &acceptance(IpmSolverImpl &s) {
        return s.acceptance_;
    }
    static bool nested_active(const IpmSolverImpl &s) {
        return s.restoration_ && s.restoration_->is_active() && s.restoration_->is_nested();
    }
    static bool monotone(const IpmSolverImpl &s) { return s.governor_->in_monotone_mode(); }
};

namespace {

// Delegates every call to the solver's own strategy and records what the nested phase hands it.
// `reject_nested_ladder`: every trial of that nested ladder (1-based) is refused, so the ladder
// runs down to its minimum step and the trials approach the current point.
class RecordingWrapper final : public AcceptanceStrategy {
  public:
    struct Trial {
        double alpha, phi, theta, slope;
    };
    struct Ladder {
        double phi0 = 0.0, theta0 = 0.0;
        std::vector<Trial> trials;
    };

    RecordingWrapper(std::unique_ptr<AcceptanceStrategy> inner, const IpmSolverImpl &impl,
                     int reject_nested_ladder)
        : inner_(std::move(inner)), impl_(impl), reject_(reject_nested_ladder) {}

    bool is_iterate_acceptable(const ProgressMeasures &current, const ProgressMeasures &trial,
                               const ProgressMeasures &pred, double objective_multiplier,
                               double step_length) override {
        if (NestedRestorationProbe::nested_active(impl_)) {
            // A ladder is the trials against one current point (second-order corrections
            // included: they test against the same current values).
            const double phi0 = current.objective + current.auxiliary;
            if (ladders_.empty() || ladders_.back().phi0 != phi0 ||
                ladders_.back().theta0 != current.infeasibility)
                ladders_.push_back({phi0, current.infeasibility, {}});
            ladders_.back().trials.push_back({step_length, trial.objective + trial.auxiliary,
                                              trial.infeasibility, -pred.objective / step_length});
            if (static_cast<int>(ladders_.size()) == reject_)
                return false;
        }
        return inner_->is_iterate_acceptable(current, trial, pred, objective_multiplier,
                                             step_length);
    }
    bool is_infeasibility_sufficiently_reduced(const ProgressMeasures &reference,
                                               const ProgressMeasures &trial) const override {
        if (NestedRestorationProbe::nested_active(impl_))
            exits_.push_back({reference, trial});
        return inner_->is_infeasibility_sufficiently_reduced(reference, trial);
    }
    void reset() override { inner_->reset(); }
    bool reset_barrier_history() override { return inner_->reset_barrier_history(); }
    bool drives_classic_path() const override { return inner_->drives_classic_path(); }
    void notify_switch_to_feasibility(const ProgressMeasures &c) override {
        inner_->notify_switch_to_feasibility(c);
    }
    void notify_switch_to_optimality(const ProgressMeasures &c) override {
        inner_->notify_switch_to_optimality(c);
    }
    void append_diagnostics(hven::IpmPhaseReport &r) const override {
        inner_->append_diagnostics(r);
    }
    void retract_last_acceptance() override { inner_->retract_last_acceptance(); }
    void notify_unchecked_step() override { inner_->notify_unchecked_step(); }
    void prepare_restoration_start(const ProgressMeasures &c) override {
        inner_->prepare_restoration_start(c);
    }
    void set_roundoff_relaxation(bool on) override { inner_->set_roundoff_relaxation(on); }
    double minimum_step_length(const ProgressMeasures &c, double slope) const override {
        // With a ladder to refuse, phase ladders run down to 2^-30 so their trials approach 0.
        if (reject_ > 0 && NestedRestorationProbe::nested_active(impl_))
            return 1e-9;
        return inner_->minimum_step_length(c, slope);
    }
    double classic_line_search(hven::IpmLineSearchMode lsmode, double obj_scale, double mu,
                               double prim_obj, double barr_obj, Eigen::VectorXd &XSL,
                               Eigen::VectorXd &DXSL, Eigen::VectorXd &XSL2, Eigen::VectorXd &RHS,
                               Eigen::VectorXd &RHS2, hven::IpmIterate &Citer,
                               const std::vector<hven::IpmIterate> &iters) override {
        return inner_->classic_line_search(lsmode, obj_scale, mu, prim_obj, barr_obj, XSL, DXSL,
                                           XSL2, RHS, RHS2, Citer, iters);
    }

    const AcceptanceStrategy &inner() const { return *inner_; }

    std::vector<Ladder> ladders_;
    struct Exit {
        ProgressMeasures reference, trial;
    };
    mutable std::vector<Exit> exits_;

  private:
    std::unique_ptr<AcceptanceStrategy> inner_;
    const IpmSolverImpl &impl_;
    int reject_;
};

struct SolveRecord {
    hven::IpmResult result;
    RecordingWrapper *wrapper = nullptr;
    std::vector<Eigen::Vector3d> xs;
    std::vector<std::size_t> nested_free_filter_sizes;
    std::unique_ptr<hven::IpmSolver> solver;
};

SolveRecord run(const char *preset, int reject_nested_ladder = 0,
                const Eigen::Vector3d &start = kStart, bool alpha_min_ladder = false) {
    hven::IpmOptions o = hven::ipm_preset(preset);
    if (alpha_min_ladder) {
        o.experimental.set("ipm.line_search_alpha_min", "true");
        o.experimental.set("ipm.barrier_model_slope", "true");
    }
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.phases = {hven::IpmPhase::kOptimize};
    SolveRecord r;
    r.solver = std::make_unique<hven::IpmSolver>(o);
    IpmSolverImpl &impl = hven::detail::IpmSolverAccess::impl(*r.solver);
    r.solver->set_iteration_callback(
        [&](const hven::IterationEvent &e) {
            auto &acc = NestedRestorationProbe::acceptance(impl);
            if (r.wrapper == nullptr) {
                auto w =
                    std::make_unique<RecordingWrapper>(std::move(acc), impl, reject_nested_ladder);
                r.wrapper = w.get();
                acc = std::move(w);
            }
            r.xs.emplace_back(e.x);
            const auto *filter =
                dynamic_cast<const hven::detail::FilterAcceptance *>(&r.wrapper->inner());
            if (filter != nullptr && NestedRestorationProbe::nested_active(impl) &&
                !NestedRestorationProbe::monotone(impl))
                r.nested_free_filter_sizes.push_back(filter->filter_size());
            return hven::CallbackAction::kContinue;
        },
        hven::IterationPayload::kVectors);
    const auto program = hven::detail::make_nlp_program(std::make_shared<WaechterBieglerExample>());
    r.result = r.solver->solve(hven::detail::problem_ref(*program), start);
    return r;
}

double l1_violation(const Eigen::Vector3d &x) {
    return std::abs(x[0] * x[0] - x[1] - 1.0) + std::abs(x[0] - x[2] - 0.5);
}

// End to end: each nested preset enters the phase on this program, returns, and solves it.
TEST(NestedRestorationSolver, TheNestedPresetsSolveTheWaechterBieglerExample) {
    for (const char *preset : {"filter_l1", "soc_recovery_l1", "merit_l1"}) {
        SCOPED_TRACE(preset);
        const SolveRecord r = run(preset);
        EXPECT_EQ(r.result.status, hven::SolveStatus::kOptimal)
            << r.result.message << " entries " << r.result.counters.restoration_entries
            << " iterations " << r.result.iterations << " x " << r.result.x.transpose()
            << " nested ladders " << r.wrapper->ladders_.size() << " exits "
            << r.wrapper->exits_.size();
        EXPECT_GE(r.result.counters.restoration_entries, 1);
        EXPECT_NEAR(r.result.x[0], 1.0, 1e-5);
        EXPECT_NEAR(r.result.x[2], 0.5, 1e-5);
    }
}

// (e) The return test reads the original problem: its infeasibility is the l1 violation of an
// iterate of the solve, its objective that iterate's objective (scale 1 on this program) -- not
// the infinity norm, and not the restoration objective rho sum(n + p) + proximal term.
TEST(NestedRestorationSolver, TheReturnTestComparesTheOriginalProblemsMeasures) {
    for (const char *preset : {"filter_l1", "merit_l1"}) {
        SCOPED_TRACE(preset);
        const SolveRecord r = run(preset);
        ASSERT_NE(r.wrapper, nullptr);
        ASSERT_FALSE(r.wrapper->exits_.empty()) << "the phase must reach its return test";
        for (const auto &ex : r.wrapper->exits_) {
            bool matched = false;
            for (const Eigen::Vector3d &x : r.xs) {
                if (std::abs(l1_violation(x) - ex.trial.infeasibility) <=
                        1e-12 * std::max(1.0, l1_violation(x)) &&
                    std::abs(x[0] - ex.trial.objective) <= 1e-12 * std::max(1.0, std::abs(x[0])))
                    matched = true;
            }
            EXPECT_TRUE(matched) << "theta " << ex.trial.infeasibility << " objective "
                                 << ex.trial.objective;
            // The reference is the entry point's, on the same measure.
            EXPECT_GT(ex.reference.infeasibility, 0.0);
        }
    }
}

// (f) Free mode inside the phase (the monitored governor of filter_l1): the filter is reset every
// iteration, so after an iteration it holds at most the one entry that iteration's step added.
TEST(NestedRestorationSolver, FreeModeResetsTheFilterEveryPhaseIteration) {
    const SolveRecord r = run("filter_l1");
    ASSERT_GE(r.nested_free_filter_sizes.size(), 2U) << "free-mode phase iterations must run";
    for (const std::size_t n : r.nested_free_filter_sizes)
        EXPECT_LE(n, 1U);
}

// (d) The ladder's current value is the tested function at alpha = 0 at the trials' mu: every
// trial of a phase ladder refused down to the minimum step, the trials extrapolate to it. Ladder
// 2 is the first after a free-mode mu update inside the phase; a current value taken at the
// updated mu is off by the mu change times the log-barrier sum.
TEST(NestedRestorationSolver, TheLadderCurrentValueIsTheTrialFunctionAtZero) {
    // The minimum-step ladder (ipm.line_search_alpha_min) runs a refused ladder down to the
    // acceptance test's minimum step, which the wrapper sets near 0.
    const SolveRecord r = run("filter_l1", 2, kStart, true);
    ASSERT_NE(r.wrapper, nullptr);
    ASSERT_GE(r.wrapper->ladders_.size(), 2U);
    const auto &ladder = r.wrapper->ladders_[1];
    ASSERT_GE(ladder.trials.size(), 20U);
    auto trials = ladder.trials;
    std::sort(trials.begin(), trials.end(),
              [](const auto &a, const auto &b) { return a.alpha < b.alpha; });
    const auto &t1 = trials[0];
    const auto &t2 = trials[1];
    ASSERT_LT(t1.alpha, t2.alpha);
    ASSERT_LT(t1.alpha, 1e-3);
    // Every term of the phase's tested function is convex along the step (linear elastic and
    // objective terms, the convex proximal term, log-barriers of affine arguments), so phi(0)
    // is bracketed: above the secant through the two smallest rungs extrapolated to 0, below
    // phi(alpha_1) - alpha_1 phi'(0), phi'(0) the barrier model slope the ladder was handed
    // (ipm.barrier_model_slope). A current value at another mu falls outside the bracket.
    const double secant = t1.phi - t1.alpha * (t2.phi - t1.phi) / (t2.alpha - t1.alpha);
    const double tangent = t1.phi - t1.alpha * t1.slope;
    const double tol = 1e-10 * std::max(1.0, std::abs(ladder.phi0));
    EXPECT_GE(ladder.phi0, secant - tol);
    EXPECT_LE(ladder.phi0, tangent + tol);
    // (b) on the same ladder: the infeasibility the trials approach is the current one.
    EXPECT_NEAR(t1.theta, ladder.theta0, 1e-6 * std::max(1.0, ladder.theta0));
}

} // namespace
