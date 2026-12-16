// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// v0.2.1: the experimental `ipm.slack_reset_rule`. How an inequality row's slack is completed
// after g(x) <= 0 is evaluated, at every trial point and at every iteration top alike.
//   0 (default, v0.2.0): g < 0 -> s = max(-g, floor), residual 0 (lowers s when -g < s);
//   1 grow-only (Waltz-Morales-Nocedal-Orban 2006 Sec. 3.3): s = max(s, -g), residual g + s;
//   2 none (Waechter-Biegler 2006): s as stepped, residual g + s.
// The kernel is tested on its own; the solver is observed through the KKT hook, which sees the
// committed point (XSL) and its completed residual (RHS) after the iteration top's completion.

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
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>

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
    if (rule != 0)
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

IpmOptions new_search() {
    IpmOptions o;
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

TEST(SlackResetRule, TheNewSearchCompletesTheCommittedSlackByTheRule) {
    expect_rules(new_search());
}

} // namespace
