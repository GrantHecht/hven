// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// v0.2.1: the experimental `ipm.undamped_bound_multiplier_step`. Waechter & Biegler 2006
// (14a)-(14c): x and the equality multipliers move by the backtracked alpha_k, every bound
// multiplier z by its full fraction-to-the-boundary step alpha^z (Ipopt's PerformDualStep). Off
// the key hven damps the bound multipliers -- and its inequality multipliers, which are the
// slacks' bound multipliers -- by the backtracking factor as well.

#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/detail/model/nlp_adapter.h>
#include <hven/detail/model/problem_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>

#include "support/ipm_row_view.h"
#include "support/ipm_v020_search.h"

namespace {

using hven::IpmOptions;

// min 100 (x1 - x0^2)^2 + (1 - x0)^2 + (x2 - 1)^2
// s.t. x0^2 + x1^2 <= 4 (inequality), x0 + x2 = 1 (equality), -1.5 <= x0 <= 0.8, x2 >= -5.
// From (-1.2, 1, 2) the Rosenbrock valley makes the filter backtrack; every kind of multiplier
// (variable bound, inequality, equality) is live.
struct BoundedRosenbrock final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {3, 2, 4, 4}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -1.5, -inf, -5.0;
        xu << 0.8, inf, inf;
        gl << -inf, 1.0;
        gu << 4.0, 1.0;
    }
    double eval_f(hven::ConstVecRef x) const override {
        const double a = x[1] - x[0] * x[0];
        return 100.0 * a * a + (1.0 - x[0]) * (1.0 - x[0]) + (x[2] - 1.0) * (x[2] - 1.0);
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        const double a = x[1] - x[0] * x[0];
        g << -400.0 * a * x[0] - 2.0 * (1.0 - x[0]), 200.0 * a, 2.0 * (x[2] - 1.0);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g << x[0] * x[0] + x[1] * x[1], x[0] + x[2];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0, 1, 1;
        c << 0, 1, 0, 2;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        v << 2.0 * x[0], 2.0 * x[1], 1.0, 1.0;
    }
    // Lower triangle: (0,0), (1,0), (1,1), (2,2).
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1, 1, 2;
        c << 0, 0, 1, 2;
    }
    void eval_hessian(hven::ConstVecRef x, double s, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        v << s * (1200.0 * x[0] * x[0] - 400.0 * x[1] + 2.0) + 2.0 * lambda[0], s * (-400.0 * x[0]),
            s * 200.0 + 2.0 * lambda[0], s * 2.0;
    }
    std::string name() const override { return "BoundedRosenbrock"; }
};

const Eigen::Vector3d kRosenbrockStart(-1.2, 1.0, 2.0);

struct Event {
    Eigen::VectorXd x, lambda, z_lower, z_upper;
};

struct SolveRun {
    hven::IpmResult result;
    std::vector<Event> events;
    std::vector<hven::test::IpmRowView> rows;
};

class RowSink : public hven::test::IpmRowSink {
  public:
    void on_ipqp_iter(const hven::IpqpIterTraceEvent &) override {}
    void on_ipqp_reg(const hven::IpqpRegTraceEvent &) override {}
    void on_ipqp_restart(const hven::IpqpRestartTraceEvent &) override {}
    void on_ipqp_route(const hven::IpqpRouteTraceEvent &) override {}
    void on_ipqp_certify(const hven::IpqpCertifyTraceEvent &) override {}
    void on_ipqp_escape(const hven::IpqpEscapeTraceEvent &) override {}
    void on_qp_mode(const hven::QpModeTraceEvent &) override {}
    void on_fallback_verdict(const hven::SqpFallbackVerdictTraceEvent &) override {}
};

SolveRun run(IpmOptions o, const Eigen::Vector3d &x0) {
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.common.max_iterations = 60;
    o.phases = {hven::IpmPhase::kOptimize};
    const auto program = hven::detail::make_nlp_program(std::make_shared<BoundedRosenbrock>());
    hven::IpmSolver solver(o);
    SolveRun r;
    solver.set_iteration_callback(
        [&](const hven::IterationEvent &e) {
            r.events.push_back({e.x, e.lambda, e.z_lower, e.z_upper});
            return hven::CallbackAction::kContinue;
        },
        hven::IterationPayload::kAll);
    RowSink sink;
    solver.attach_trace(&sink);
    r.result = solver.solve(hven::detail::problem_ref(*program), x0);
    r.rows = sink.rows;
    return r;
}

double max_abs(const Eigen::VectorXd &v) { return v.size() ? v.cwiseAbs().maxCoeff() : 0.0; }

// The two runs agree until the first step the line search shortened (alpha_t < 1; off the alpha_min
// key the default also takes the last rung of an exhausted ladder). That step moves x and the
// equality multiplier identically; the bound and inequality multipliers move
// 1/alpha_t as far on the key (the same direction, undamped), and the trace's alpha_dual is the
// step the multipliers took.
void expect_undamped_first_backtrack(const IpmOptions &base,
                                     const Eigen::Vector3d &x0 = kRosenbrockStart) {
    IpmOptions on = base;
    on.experimental.set("ipm.undamped_bound_multiplier_step", "true");
    IpmOptions off_options = base; // written: the key is on by default since 0.2.1
    off_options.experimental.set("ipm.undamped_bound_multiplier_step", "false");
    const SolveRun off = run(off_options, x0);
    const SolveRun onr = run(on, x0);
    ASSERT_EQ(off.rows.size(), off.events.size());
    ASSERT_EQ(onr.rows.size(), onr.events.size());

    std::size_t k = 0;
    for (std::size_t i = 1; i < off.rows.size(); i++) {
        if (off.rows[i].alpha_t < 1.0 && off.rows[i].alpha_t > 0.0) {
            k = i;
            break;
        }
    }
    ASSERT_GT(k, 0u) << "vacuous: no backtracked step";
    ASSERT_GT(onr.events.size(), k);
    for (std::size_t i = 0; i < k; i++) {
        SCOPED_TRACE(i);
        ASSERT_EQ(onr.events[i].x, off.events[i].x);
        ASSERT_EQ(onr.events[i].lambda, off.events[i].lambda);
        ASSERT_EQ(onr.events[i].z_lower, off.events[i].z_lower);
        ASSERT_EQ(onr.events[i].z_upper, off.events[i].z_upper);
    }
    const double t = off.rows[k].alpha_t;
    ASSERT_EQ(onr.rows[k].alpha_t, t);
    const Event &prev = off.events[k - 1];
    // The event's multipliers on this route (an Nlp program, no Problem row map) are [equality;
    // inequality]: lambda[0] is the equality row's, lambda[1] the inequality row's.
    // The primal step and the equality multiplier are damped by alpha_t on both.
    EXPECT_EQ(onr.events[k].x, off.events[k].x);
    EXPECT_EQ(onr.events[k].lambda[0], off.events[k].lambda[0]);
    // The inequality multiplier and the bound multipliers: undamped on the key.
    auto expect_scaled = [&](const Eigen::VectorXd &a_on, const Eigen::VectorXd &a_off,
                             const Eigen::VectorXd &a_prev, const char *what) {
        const Eigen::VectorXd d_off = a_off - a_prev;
        const Eigen::VectorXd d_on = a_on - a_prev;
        ASSERT_GT(max_abs(d_off), 0.0) << "vacuous: " << what << " did not move";
        EXPECT_LE(max_abs(d_on - d_off / t), 1e-9 * (1.0 + max_abs(d_off / t)))
            << what << " moved " << d_on.transpose() << " vs damped " << d_off.transpose()
            << " alpha_t " << t;
    };
    expect_scaled(onr.events[k].lambda.tail(1), off.events[k].lambda.tail(1), prev.lambda.tail(1),
                  "inequality multiplier");
    Eigen::VectorXd zon(6), zoff(6), zprev(6);
    zon << onr.events[k].z_lower, onr.events[k].z_upper;
    zoff << off.events[k].z_lower, off.events[k].z_upper;
    zprev << prev.z_lower, prev.z_upper;
    expect_scaled(zon, zoff, zprev, "bound multipliers");
    // The reported dual step is the one taken: alpha_t * alpha_d off the key, alpha_d on it.
    EXPECT_DOUBLE_EQ(onr.rows[k].alpha_d * onr.rows[k].alpha_t, off.rows[k].alpha_d);
}

// From (-1.2, 1, 2) the default search (its unit multiplier start included) never shortens a
// step; from (-1.4, 1, 2) its fourth step is backtracked.
TEST(UndampedBoundMultiplierStep, TheDefaultSearchMovesBoundMultipliersByTheFullDualStep) {
    expect_undamped_first_backtrack(IpmOptions{}, Eigen::Vector3d(-1.4, 1.0, 2.0));
}

TEST(UndampedBoundMultiplierStep, TheV020SearchMovesBoundMultipliersByTheFullDualStep) {
    expect_undamped_first_backtrack(hven::test_support::ipm_v020_search());
}

// The four-key arm of v0.2.1 E1 on the v0.2.0 keys.
TEST(UndampedBoundMultiplierStep, TheNewSearchMovesBoundMultipliersByTheFullDualStep) {
    IpmOptions o = hven::test_support::ipm_v020_keys(IpmOptions{});
    o.advanced.restoration_mode = hven::IpmRestorationMode::kL1Nested;
    for (const char *k : {"ipm.line_search_alpha_min", "ipm.barrier_model_slope",
                          "ipm.acceptance_reset_on_free_mu", "ipm.perturbed_pivot_curvature_test"})
        o.experimental.set(k, "true");
    expect_undamped_first_backtrack(o);
}

TEST(UndampedBoundMultiplierStep, OnTheKeyTheSolveStillConverges) {
    IpmOptions on;
    on.experimental.set("ipm.undamped_bound_multiplier_step", "true");
    const SolveRun r = run(on, kRosenbrockStart);
    EXPECT_EQ(r.result.status, hven::SolveStatus::kOptimal) << r.result.message;
}

} // namespace
