// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// v0.2.1: the experimental `ipm.slack_reset_rule`. How an inequality row's slack is completed
// after g(x) <= 0 is evaluated, at every trial point and at every iteration top alike.
//   0 (default, v0.2.0): g < 0 -> s = max(-g, floor), residual 0 (lowers s when -g < s);
//   1 grow-only (Waltz-Morales-Nocedal-Orban 2006 Sec. 3.3): s = max(s, -g), residual g + s;
//   2 none (Waechter-Biegler 2006): s as stepped, residual g + s.
// The kernel is tested on its own; the solver is observed through the KKT hook, which sees the
// committed point (XSL) and its completed residual (RHS) after the iteration top's completion.

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include <Eigen/Core>
#include <Eigen/Sparse>
#include <gtest/gtest.h>

#include <hven/detail/barrier/barrier_math.h>
#include <hven/detail/model/nlp_adapter.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/solver/result_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>

#include "support/ipm_v020_search.h"

namespace {

using hven::IpmOptions;
using hven::detail::SlackResetRule;

// ---- the kernel ---------------------------------------------------------------------------

TEST(SlackResetRule, TheKernelsThreeRules) {
    const double floor = 1e-12;
    // Rows: g < 0 with s > -g (reset would shrink s), g < 0 with s < -g (reset grows s),
    // g > 0 (violated), g < 0 with s below the floor and -g below it too.
    const Eigen::Vector4d g(-1.0, -3.0, 0.5, -1e-14);
    const Eigen::Vector4d s0(2.0, 1.0, 0.25, 1e-15);

    Eigen::VectorXd s = s0, r = g;
    hven::detail::complete_slack_residuals(s, r, 4, floor, SlackResetRule::kReset);
    Eigen::VectorXd s_ref = s0, r_ref = g;
    hven::detail::apply_reset_slacks(s_ref, r_ref, 4, floor);
    EXPECT_EQ(s, s_ref);
    EXPECT_EQ(r, r_ref);
    EXPECT_EQ(s[0], 1.0); // shrunk: the v0.2.0 rule
    EXPECT_EQ(r[0], 0.0);

    s = s0;
    r = g;
    hven::detail::complete_slack_residuals(s, r, 4, floor, SlackResetRule::kGrowOnly);
    EXPECT_EQ(s, Eigen::Vector4d(2.0, 3.0, 0.25, 1e-14));
    EXPECT_EQ(r, Eigen::Vector4d(1.0, 0.0, 0.75, 0.0));
    for (int i = 0; i < 4; i++)
        EXPECT_GE(s[i], s0[i]) << i; // a slack only grows

    s = s0;
    r = g;
    hven::detail::complete_slack_residuals(s, r, 4, floor, SlackResetRule::kNone);
    EXPECT_EQ(s, s0);
    EXPECT_EQ(r, g + s0);
}

TEST(SlackResetRule, GrowOnlyReadsTheWholePhaseRowThroughTheOffset) {
    // Inside a nested phase the row is g + s + (n - p): the reset compares s with -(g + offset)
    // and leaves the offset for the caller to add, as the trial evaluators do.
    const Eigen::Vector2d g(-1.0, -1.0);
    const Eigen::Vector2d off(0.5, -0.5);
    Eigen::VectorXd s = Eigen::Vector2d(0.25, 0.25), r = g;
    hven::detail::complete_slack_residuals(s, r, 2, 1e-12, SlackResetRule::kGrowOnly, off.data());
    EXPECT_EQ(s, Eigen::Vector2d(0.5, 1.5));
    EXPECT_EQ(r + off, Eigen::Vector2d(0.0, 0.0)); // the whole row's violation is zero
    // Without the offset the second row would grow to 1 only and its phase row stay at -0.5.
    s = Eigen::Vector2d(0.25, 0.25);
    r = g;
    hven::detail::complete_slack_residuals(s, r, 2, 1e-12, SlackResetRule::kGrowOnly);
    EXPECT_EQ(s, Eigen::Vector2d(1.0, 1.0));
}

// ---- the solver ---------------------------------------------------------------------------

// min (x0 - 2)^2 + (x1 - 1)^2 + c * (x0^2 + x1^2) s.t. a row r(x) = x0^2 + x1^2 that is either
// <= 1 (convex row, from inside) or >= 1 (concave row as hven's g <= 0, from outside). The
// solution lies on the circle in both. A convex row's linearization under-estimates g, so a
// Newton trial lands with s + alpha ds above -g; a concave row's lands below it.
struct CircleRow final : hven::Nlp {
    explicit CircleRow(bool outside) : outside_(outside) {}
    hven::NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -inf, -inf;
        xu << inf, inf;
        gl << (outside_ ? 1.0 : -inf);
        gu << (outside_ ? inf : 1.0);
    }
    double eval_f(hven::ConstVecRef x) const override {
        if (outside_)
            return 0.1 * (x[0] - 0.5) * (x[0] - 0.5) + x[1] * x[1];
        return (x[0] - 2.0) * (x[0] - 2.0) + (x[1] - 1.0) * (x[1] - 1.0);
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        if (outside_)
            g << 0.2 * (x[0] - 0.5), 2.0 * x[1];
        else
            g << 2.0 * (x[0] - 2.0), 2.0 * (x[1] - 1.0);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g << x[0] * x[0] + x[1] * x[1];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        v << 2.0 * x[0], 2.0 * x[1];
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(hven::ConstVecRef, double s, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        if (outside_)
            v << s * 0.2 + 2.0 * lambda[0], s * 2.0 + 2.0 * lambda[0];
        else
            v << s * 2.0 + 2.0 * lambda[0], s * 2.0 + 2.0 * lambda[0];
    }
    std::string name() const override { return outside_ ? "CircleOutside" : "CircleInside"; }
    bool outside_;
};

struct Top {
    double s;
    double r; // the completed residual g + s of the one inequality row
};

struct Run {
    hven::IpmResult result;
    std::vector<Top> tops;
};

// XSL = [x0, x1, s, lambda], RHS = [grad (2), slack row (1), inequality residual (1)].
Run run(IpmOptions o, bool outside, int rule) {
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.common.max_iterations = 100;
    o.phases = {hven::IpmPhase::kOptimize};
    // Always written: the default is 2 since 0.2.1, so rule 0 must be set to be read.
    o.experimental.set("ipm.slack_reset_rule", std::to_string(rule));
    const auto program = hven::detail::make_nlp_program(std::make_shared<CircleRow>(outside));
    hven::IpmSolver solver(o);
    Run out;
    solver.set_kkt_hook([&out](int, double, hven::detail::ConstEigenRef<Eigen::VectorXd> xsl,
                               double, hven::detail::ConstEigenRef<Eigen::VectorXd>,
                               hven::detail::ConstEigenRef<Eigen::VectorXd> rhs,
                               Eigen::SparseMatrix<double, Eigen::RowMajor> &) {
        out.tops.push_back({xsl[2], rhs[3]});
        return 0;
    });
    const Eigen::Vector2d x0 = outside ? Eigen::Vector2d(2.0, 1.5) : Eigen::Vector2d(0.0, 0.1);
    out.result = solver.solve(hven::detail::problem_ref(*program), x0);
    return out;
}

// The five-key arm of v0.2.1 on the v0.2.0 keys (not the 0.2.1 default).
IpmOptions new_search() {
    IpmOptions o = hven::test_support::ipm_v020_keys(IpmOptions{});
    o.advanced.restoration_mode = hven::IpmRestorationMode::kL1Nested;
    for (const char *k :
         {"ipm.line_search_alpha_min", "ipm.barrier_model_slope", "ipm.acceptance_reset_on_free_mu",
          "ipm.perturbed_pivot_curvature_test", "ipm.primal_divergence_test"})
        o.experimental.set(k, "true");
    return o;
}

// Rows the reset would have lowered: a committed slack above -g on a strictly feasible row
// (s > g + s > 0). The v0.2.0 rule makes that impossible (its residual there is 0).
int kept_above(const Run &r) {
    int n = 0;
    for (const Top &t : r.tops)
        n += (t.r > 0.0 && t.s > t.r) ? 1 : 0;
    return n;
}

int below(const Run &r) {
    int n = 0;
    for (const Top &t : r.tops)
        n += t.r < 0.0 ? 1 : 0;
    return n;
}

void expect_rules(const IpmOptions &base) {
    // Convex row: the trial slack lands above -g. The v0.2.0 rule lowers it to -g; grow-only and
    // none keep it, and the committed point carries the residual g + s > 0.
    const Run c0 = run(base, false, 0);
    const Run c1 = run(base, false, 1);
    const Run c2 = run(base, false, 2);
    EXPECT_EQ(kept_above(c0), 0);
    EXPECT_GT(kept_above(c1), 0);
    EXPECT_GT(kept_above(c2), 0);
    EXPECT_EQ(below(c1), 0);
    for (const Run *r : {&c0, &c1, &c2})
        EXPECT_EQ(r->result.status, hven::SolveStatus::kOptimal) << r->result.message;

    // Concave row: the trial slack lands below -g. Grow-only raises it to -g at the iteration top
    // (the committed residual is never negative); none keeps it (negative residual).
    const Run v1 = run(base, true, 1);
    const Run v2 = run(base, true, 2);
    EXPECT_EQ(below(v1), 0);
    EXPECT_GT(below(v2), 0);
    for (const Run *r : {&v1, &v2})
        EXPECT_EQ(r->result.status, hven::SolveStatus::kOptimal) << r->result.message;
}

TEST(SlackResetRule, TheDefaultSearchCompletesTheCommittedSlackByTheRule) {
    expect_rules(IpmOptions{});
}

TEST(SlackResetRule, TheV020SearchCompletesTheCommittedSlackByTheRule) {
    expect_rules(hven::test_support::ipm_v020_search());
}

TEST(SlackResetRule, TheNewSearchCompletesTheCommittedSlackByTheRule) {
    expect_rules(new_search());
}

// Under rule 2 only the fraction to the boundary keeps s > 0. In floating point that does not
// keep s out of the subnormal range or off 0: a step that overshoots the boundary (ds = -2 s) takes
// s to (1 - tau) s up to rounding, and at tau = 1 - 1e-12 (WB06 (8) at mu = 1e-12) a slack of 1
// reaches the subnormal range and then exactly 0 through the solver's own kernel and commit
// arithmetic (s + alpha_max ds).
TEST(SlackResetRule, TheFractionToTheBoundaryAloneLetsASlackReachZero) {
    double s = 1.0;
    int k = 0;
    bool subnormal = false;
    for (; k < 200 && s > 0.0; ++k) {
        Eigen::VectorXd sv(1), dv(1);
        sv << s;
        dv << -2.0 * s;
        const double a = hven::detail::max_step_to_boundary(sv, dv, 1.0 - 1e-12, 1);
        s = s + a * dv[0];
        subnormal = subnormal || (s > 0.0 && s < std::numeric_limits<double>::min());
    }
    EXPECT_TRUE(subnormal);
    EXPECT_EQ(s, 0.0) << "after " << k << " steps";
}

// WB06 Sec. 3.5 (end) / Ipopt CalculateSafeSlack: a slack below eps min(1, mu) is raised to
// min(max(mu / lambda, s_min), max(s, 0) + eps^(3/4)); the raise is the bound's relaxation, so the
// completed residual g + s - relax does not move. Slacks at or above s_min are untouched.
TEST(SlackResetRule, ATinySlacksBoundIsRelaxedAndItsResidualKept) {
    const double mu = 1e-9;
    const double eps = std::numeric_limits<double>::epsilon();
    const double s_min = eps * mu;
    Eigen::VectorXd s(4), lam(4), relax = Eigen::VectorXd::Zero(4), g(4);
    s << 1e-300, 0.0, s_min, 1e-3;
    lam << 1.0, 1e10, 1.0, 1.0;
    g << -1e-300, 1e-12, -s_min, -1e-3;
    Eigen::VectorXd r0 = g;
    hven::detail::complete_slack_residuals(s, r0, 4, 1e-12, SlackResetRule::kNone);
    const int n = hven::detail::relax_tiny_slacks(s, lam, mu, relax);
    EXPECT_EQ(n, 2);
    // Row 0: mu / lambda = 1e-9 > 1e-300 + eps^(3/4): capped by the move.
    EXPECT_EQ(s[0], 1e-300 + hven::detail::kSlackMove);
    // Row 1: mu / lambda = 1e-19 < eps^(3/4): to mu / lambda.
    EXPECT_EQ(s[1], mu / 1e10);
    EXPECT_EQ(s[2], s_min);
    EXPECT_EQ(s[3], 1e-3);
    EXPECT_EQ(relax[2], 0.0);
    EXPECT_EQ(relax[3], 0.0);
    Eigen::VectorXd r1 = g;
    hven::detail::complete_slack_residuals(s, r1, 4, 1e-12, SlackResetRule::kNone, nullptr,
                                           relax.data());
    for (int i = 0; i < 4; ++i)
        EXPECT_NEAR(r1[i], r0[i], 4.0 * eps * hven::detail::kSlackMove) << i;
    EXPECT_GT(relax[0], 0.0);
    EXPECT_GT(relax[1], 0.0);
}

// The commit site of that relaxation (the solver, under the 0.2.1 default's rule 2). min -K x
// s.t. x <= 1: the row's multiplier tends to K, so the barrier's slack target mu / K lies below
// eps_mach min(1, mu) for K = 1e17, and the fraction to the boundary takes the slack there in a
// few steps. Every iteration top must carry a slack of at least eps_mach min(1, mu): the site
// relaxes the bound of a slack the step left below it.
struct LinearPullToBound final : hven::Nlp {
    static constexpr double kPull = 1.0e17;
    hven::NlpDimensions dimensions() const override { return {1, 1, 1, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -inf;
        xu << inf;
        gl << -inf;
        gu << 1.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return -kPull * x[0]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override { g << -kPull; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g << x[0]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v << 1.0; }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef, hven::VecRef v) const override {
        v << 0.0;
    }
    std::string name() const override { return "LinearPullToBound"; }
};

// min -kPull x s.t. kRow (x - 1) <= 0: gradient scaling shrinks the row by 100 / kRow = 1e-8,
// and the large pull takes the slack below the relaxation threshold.
struct ScaledPullToBound final : hven::Nlp {
    static constexpr double kPull = 1.0e28;
    static constexpr double kRow = 1.0e10;
    hven::NlpDimensions dimensions() const override { return {1, 1, 1, 0}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -inf;
        xu << inf;
        gl << -inf;
        gu << 0.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return -kPull * x[0]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override { g << -kPull; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g << kRow * (x[0] - 1.0); }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v << kRow; }
    void hessian_structure(hven::IndexVecRef, hven::IndexVecRef) const override {}
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef, hven::VecRef) const override {}
    std::string name() const override { return "ScaledPullToBound"; }
};

// The reported row value is the model's own at the returned x, to rounding: the reconstruction
// takes the slack out and adds the slack-bound relaxation back. The row factor 1e-8 makes a
// missing relaxation visible in the caller's units.
TEST(SlackResetRule, TheReportedRowValueKeepsTheSlackRelaxation) {
    IpmOptions o; // the 0.2.1 default: rule 2
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.common.max_iterations = 120;
    o.phases = {hven::IpmPhase::kOptimize};
    o.experimental.set("ipm.gradient_scaling", "true");
    const auto model = std::make_shared<ScaledPullToBound>();
    const auto program = hven::detail::make_nlp_program(model);
    hven::IpmSolver solver(o);
    const double factor = 100.0 / ScaledPullToBound::kRow;
    bool stop_ready = false;
    double missing = 0.0;
    solver.set_kkt_hook([&](int, double, hven::detail::ConstEigenRef<Eigen::VectorXd> xsl, double,
                            hven::detail::ConstEigenRef<Eigen::VectorXd>,
                            hven::detail::ConstEigenRef<Eigen::VectorXd> rhs,
                            Eigen::SparseMatrix<double, Eigen::RowMajor> &) {
        const double g = ScaledPullToBound::kRow * (xsl[0] - 1.0);
        const double s = xsl[1];
        const double residual = rhs[rhs.size() - 1];
        const double relax = factor * g + s - residual;
        if (!(relax > 1e-9 * (std::abs(factor * g) + s) + 1e-300))
            return 0;
        if (relax / factor > 1e-3 * std::abs(g)) {
            stop_ready = true;
            missing = relax / factor;
        }
        return 0;
    });
    solver.set_iteration_callback([&](const hven::IterationEvent &) {
        return stop_ready ? hven::CallbackAction::kStop : hven::CallbackAction::kContinue;
    });
    const hven::IpmResult r =
        solver.solve(hven::detail::problem_ref(*program), Eigen::VectorXd::Zero(1));
    ASSERT_TRUE(stop_ready) << "non-vacuous: a tiny slack was relaxed" << r.message;
    ASSERT_EQ(r.status, hven::SolveStatus::kInterrupted) << r.message;
    const double model_g = ScaledPullToBound::kRow * (r.x[0] - 1.0);
    const auto &rows = hven::detail::engine_rows(r);
    ASSERT_EQ(rows.ci.size(), 1);
    const double eps = std::numeric_limits<double>::epsilon();
    EXPECT_LE(std::abs(rows.ci[0] - model_g), 32.0 * eps * (std::abs(model_g) + missing))
        << "reported " << rows.ci[0] << ", model " << model_g << ", missing " << missing;
}

// The best iterate is returned with ITS own shift, not the last point's. Near x = 1 a later slack
// move leaves the point tied in objective and row violation, so the best iterate predates the
// move; its row value must still be the model's value at its own x.
TEST(SlackResetRule, TheReturnedBestIterateKeepsItsOwnSlackRelaxation) {
    IpmOptions o; // the 0.2.1 default: rule 2
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.common.max_iterations = 120;
    o.common.return_best = hven::ReturnBest::kOnAnyNonOptimal;
    o.phases = {hven::IpmPhase::kOptimize};
    o.experimental.set("ipm.gradient_scaling", "true");
    const auto model = std::make_shared<ScaledPullToBound>();
    const auto program = hven::detail::make_nlp_program(model);
    hven::IpmSolver solver(o);
    const double factor = 100.0 / ScaledPullToBound::kRow;
    const double tol = o.common.feasibility_tol;
    bool stop_ready = false;
    bool have_previous = false;
    double previous_relax = 0.0;
    double previous_residual = 0.0;
    double previous_x = 0.0;
    double stop_relax = 0.0;
    double last_x = 0.0;
    solver.set_kkt_hook([&](int, double, hven::detail::ConstEigenRef<Eigen::VectorXd> xsl, double,
                            hven::detail::ConstEigenRef<Eigen::VectorXd>,
                            hven::detail::ConstEigenRef<Eigen::VectorXd> rhs,
                            Eigen::SparseMatrix<double, Eigen::RowMajor> &) {
        const double g = ScaledPullToBound::kRow * (xsl[0] - 1.0);
        const double s = xsl[1];
        const double residual = rhs[rhs.size() - 1];
        const double relax = factor * g + s - residual;
        if (!stop_ready && have_previous && relax > previous_relax && xsl[0] <= previous_x &&
            std::abs(previous_residual) <= tol && std::abs(residual) <= tol) {
            stop_ready = true;
            stop_relax = relax;
            last_x = xsl[0];
        }
        if (!stop_ready) {
            previous_relax = relax;
            previous_residual = residual;
            previous_x = xsl[0];
            have_previous = true;
        }
        return 0;
    });
    solver.set_iteration_callback([&](const hven::IterationEvent &) {
        return stop_ready ? hven::CallbackAction::kStopReturnBest : hven::CallbackAction::kContinue;
    });
    const hven::IpmResult r =
        solver.solve(hven::detail::problem_ref(*program), Eigen::VectorXd::Zero(1));
    ASSERT_TRUE(stop_ready) << "non-vacuous: a later slack-bound relaxation occurred" << r.message;
    ASSERT_EQ(r.status, hven::SolveStatus::kInterrupted) << r.message;
    ASSERT_TRUE(r.returned_best_iterate) << r.message;
    const double model_g = ScaledPullToBound::kRow * (r.x[0] - 1.0);
    const auto &rows = hven::detail::engine_rows(r);
    ASSERT_EQ(rows.ci.size(), 1);
    const double eps = std::numeric_limits<double>::epsilon();
    const double missing = stop_relax / factor;
    ASSERT_GT((stop_relax - previous_relax) / factor, 64.0 * eps * (std::abs(model_g) + missing))
        << "non-vacuous: live relaxation " << stop_relax << ", previous " << previous_relax
        << ", returned x " << r.x[0] << ", last x " << last_x;
    EXPECT_LE(std::abs(rows.ci[0] - model_g), 32.0 * eps * (std::abs(model_g) + missing))
        << "reported " << rows.ci[0] << ", model " << model_g << ", missing " << missing;
}

TEST(SlackResetRule, TheCommittedPointCarriesNoSlackBelowTheRelaxationThreshold) {
    IpmOptions o; // the 0.2.1 default: rule 2
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.common.max_iterations = 60;
    o.phases = {hven::IpmPhase::kOptimize};
    const auto program = hven::detail::make_nlp_program(std::make_shared<LinearPullToBound>());
    hven::IpmSolver solver(o);
    // XSL = [x, s, lambda]; the hook sees each iteration's point, after the commit.
    std::vector<double> slacks;
    solver.set_kkt_hook([&](int, double, hven::detail::ConstEigenRef<Eigen::VectorXd> xsl, double,
                            hven::detail::ConstEigenRef<Eigen::VectorXd>,
                            hven::detail::ConstEigenRef<Eigen::VectorXd>,
                            Eigen::SparseMatrix<double, Eigen::RowMajor> &) {
        slacks.push_back(xsl[1]);
        return 0;
    });
    const hven::IpmResult r =
        solver.solve(hven::detail::problem_ref(*program), Eigen::VectorXd::Zero(1));
    ASSERT_GT(slacks.size(), 3u) << r.message;
    EXPECT_TRUE(r.x.allFinite());
    // The relaxation threshold of a commit is eps_mach min(1, mu) at the step's barrier parameter;
    // the smallest barrier parameter of the solve bounds every one of them from below.
    double mu_min = std::numeric_limits<double>::infinity();
    for (const hven::IterationRecord &row : r.history)
        if (row.ipm)
            mu_min = std::min(mu_min, row.ipm->mu);
    ASSERT_TRUE(std::isfinite(mu_min) && mu_min > 0.0);
    const double s_min = std::numeric_limits<double>::epsilon() * std::min(1.0, mu_min);
    const double smallest = *std::min_element(slacks.begin(), slacks.end());
    EXPECT_LT(smallest, std::numeric_limits<double>::epsilon())
        << "non-vacuous: the slack reached the relaxation range";
    EXPECT_GE(smallest, s_min) << "a committed slack lies below eps_mach mu: the bound was not "
                                  "relaxed";
}

// LinearPullToBound whose Hessian is NaN at its @p poison-th evaluation (1-based; 0: never). The
// adapter evaluates the Hessian afresh at every iteration top (the other callbacks are cached on
// x, which this problem holds fixed at its last iterates), so the count names one iteration top.
struct PullWithNonFiniteHessian final : hven::Nlp {
    explicit PullWithNonFiniteHessian(long poison) : poison_(poison) {}
    hven::NlpDimensions dimensions() const override { return inner_.dimensions(); }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        inner_.bounds(xl, xu, gl, gu);
    }
    double eval_f(hven::ConstVecRef x) const override { return inner_.eval_f(x); }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        inner_.eval_grad_f(x, g);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { inner_.eval_g(x, g); }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        inner_.jacobian_structure(r, c);
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        inner_.eval_jacobian(x, v);
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        inner_.hessian_structure(r, c);
    }
    void eval_hessian(hven::ConstVecRef x, double o, hven::ConstVecRef l,
                      hven::VecRef v) const override {
        inner_.eval_hessian(x, o, l, v);
        if (++hessian_evals_ == poison_)
            v[0] = std::numeric_limits<double>::quiet_NaN();
    }
    std::string name() const override { return "PullWithNonFiniteHessian"; }

    mutable long hessian_evals_ = 0;

  private:
    LinearPullToBound inner_;
    long poison_;
};

// One iteration top as the KKT hook sees it: the point XSL = [x, s, lambda], the inequality row's
// completed residual (the tail of RHS; g + s - relax under rule 2, g = x - 1), and the number of
// Hessian evaluations made so far (the last of them is this iteration top's).
struct HookRow {
    Eigen::VectorXd xsl;
    double residual;
    long hessian_evals;
};

std::vector<HookRow> pull_rows(long poison, hven::IpmResult &r) {
    IpmOptions o; // the 0.2.1 default: rule 2
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.common.max_iterations = 60;
    o.phases = {hven::IpmPhase::kOptimize};
    const auto nlp = std::make_shared<PullWithNonFiniteHessian>(poison);
    const auto program = hven::detail::make_nlp_program(nlp);
    hven::IpmSolver solver(o);
    std::vector<HookRow> rows;
    solver.set_kkt_hook([&](int, double, hven::detail::ConstEigenRef<Eigen::VectorXd> xsl, double,
                            hven::detail::ConstEigenRef<Eigen::VectorXd>,
                            hven::detail::ConstEigenRef<Eigen::VectorXd> rhs,
                            Eigen::SparseMatrix<double, Eigen::RowMajor> &) {
        rows.push_back({xsl, rhs[rhs.size() - 1], nlp->hessian_evals_});
        return 0;
    });
    r = solver.solve(hven::detail::problem_ref(*program), Eigen::VectorXd::Zero(1));
    return rows;
}

// The non-finite step rollback restores everything the rejected step's commit wrote, the
// slack-bound relaxation of rule 2 included: a commit that relaxed a slack and is then rolled
// back leaves the restored point with the relaxation it was accepted with, so its completed
// residual -- its theta -- is the one it had. Each iteration top k >= 1 of the clean solve is made
// un-evaluable in turn; the restored iterate k - 1 is evaluated again and its residual must equal
// its first evaluation's, bit for bit. Non-vacuous: one of those commits relaxed a bound (its
// iterate's residual is not g + s). Before the fix the rollback of that commit kept the
// relaxation, and the restored residual moved by it.
TEST(SlackResetRule, ARolledBackStepTakesItsSlackRelaxationBackWithIt) {
    hven::IpmResult clean;
    const std::vector<HookRow> rows = pull_rows(0, clean);
    ASSERT_GT(rows.size(), 3u) << clean.message;
    int relaxed = 0;
    for (std::size_t k = 1; k < rows.size(); ++k) {
        if (rows[k].residual != (rows[k].xsl[0] - 1.0) + rows[k].xsl[1])
            ++relaxed;
        hven::IpmResult r;
        const std::vector<HookRow> rb = pull_rows(rows[k].hessian_evals, r);
        ASSERT_EQ(r.counters.nonfinite_step_rollbacks, 1) << "k " << k << ": " << r.message;
        ASSERT_GT(rb.size(), k) << r.message;
        // rb[0..k-1] are rows[0..k-1]; rb[k] is the restored iterate k - 1, evaluated again.
        ASSERT_EQ(rb[k].xsl, rows[k - 1].xsl) << "k " << k;
        EXPECT_EQ(rb[k].residual, rows[k - 1].residual)
            << "k " << k << ": the restored point's residual moved by "
            << rb[k].residual - rows[k - 1].residual;
    }
    EXPECT_GE(relaxed, 1) << "non-vacuous: a commit of the clean solve relaxed a slack's bound";
}

// LinearPullToBound whose objective VALUE climbs toward the bound (+K x) while its gradient still
// pulls to it (-K): every Newton step heads for the bound and every trial point's objective is
// worse, so the line search rejects every trial. With the watchdog on (restoration refuses the
// near-feasible point) the rejections arm it, its window takes the rejected steps, and the window
// reverts for lack of progress; the slack meanwhile reaches eps_mach mu, where the commits inside
// a window relax its bound.
struct PullAgainstItsValue final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return inner_.dimensions(); }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        inner_.bounds(xl, xu, gl, gu);
    }
    double eval_f(hven::ConstVecRef x) const override { return LinearPullToBound::kPull * x[0]; }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        inner_.eval_grad_f(x, g);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { inner_.eval_g(x, g); }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        inner_.jacobian_structure(r, c);
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        inner_.eval_jacobian(x, v);
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        inner_.hessian_structure(r, c);
    }
    void eval_hessian(hven::ConstVecRef x, double o, hven::ConstVecRef l,
                      hven::VecRef v) const override {
        inner_.eval_hessian(x, o, l, v);
    }
    std::string name() const override { return "PullAgainstItsValue"; }

  private:
    LinearPullToBound inner_;
};

// The watchdog's revert restores everything its window wrote, the slack-bound relaxations of
// rule 2 included: the reference point comes back with the relaxations it was saved with, so its
// completed residual -- its theta -- is the one it had. A window armed at iteration a takes the
// rejected steps of iterations a and a + 1 and reverts at a + 2, so the top of iteration a + 3 is
// the reference point (the top of a) again, bit for bit. Non-vacuous: a reverted window relaxed a
// bound. Before the fix the relaxations made inside the window survived the revert, and the
// reference point's residual moved by them at every revert.
TEST(SlackResetRule, AWatchdogRevertTakesItsWindowsSlackRelaxationsBackWithIt) {
    IpmOptions o; // the 0.2.1 default (rule 2) with the watchdog on
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.common.max_iterations = 60;
    o.phases = {hven::IpmPhase::kOptimize};
    o.advanced.watchdog = true;
    // The v0.2.0 fixed-count ladder, one trial: each rejected step the window takes is half the
    // direction, so the slack reaches the relaxation range within a few windows.
    o.experimental.set("ipm.line_search_alpha_min", "false");
    o.advanced.max_line_search_backtracks = 0;
    // The pre-0.2.2 window: with 15 iterates the acceptable exit ends the solve after the first
    // watchdog window, before the second this test reads.
    o.termination.acceptable_iterations = 50;
    const auto program = hven::detail::make_nlp_program(std::make_shared<PullAgainstItsValue>());
    hven::IpmSolver solver(o);
    std::vector<HookRow> rows;
    solver.set_kkt_hook([&](int, double, hven::detail::ConstEigenRef<Eigen::VectorXd> xsl, double,
                            hven::detail::ConstEigenRef<Eigen::VectorXd>,
                            hven::detail::ConstEigenRef<Eigen::VectorXd> rhs,
                            Eigen::SparseMatrix<double, Eigen::RowMajor> &) {
        rows.push_back({xsl, rhs[rhs.size() - 1], 0});
        return 0;
    });
    const hven::IpmResult r =
        solver.solve(hven::detail::problem_ref(*program), Eigen::VectorXd::Zero(1));
    ASSERT_GE(r.counters.watchdog_activations, 2) << r.message;
    int reverted = 0, relaxed = 0;
    for (std::size_t a = 0; a < r.history.size() && a + 3 < rows.size(); ++a) {
        if (!r.history[a].watchdog.value_or(false))
            continue;
        ++reverted;
        if (rows[a + 1].residual != rows[a].residual || rows[a + 2].residual != rows[a].residual)
            ++relaxed;
        ASSERT_EQ(rows[a + 3].xsl, rows[a].xsl) << "armed at " << a << ": not reverted";
        EXPECT_EQ(rows[a + 3].residual, rows[a].residual)
            << "armed at " << a << ": the reference point's residual moved by "
            << rows[a + 3].residual - rows[a].residual;
    }
    EXPECT_GE(reverted, 2);
    EXPECT_GE(relaxed, 1) << "non-vacuous: a reverted window relaxed a slack's bound";
}

} // namespace
