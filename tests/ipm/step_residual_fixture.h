// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The fixture of the experimental key ipm.step_residual_test's tests (test_step_residual_test.cpp
// and seam/test_ipm_step_residual_seams.cpp):
//
//   min x0 + x1  s.t.  x0^2 + x1^2 = 2 (the row `copies` times),  -5 <= x0, x1 <= 5,
//
// from (1.5, 0.5); the solution is x = (-1, -1). With copies = 2 the equality rows are
// identical, so the Jacobian has rank 1 everywhere and the KKT matrix is singular (consistent:
// the duplicated row's residual equals the first's).

#pragma once

#include <memory>
#include <string>

#include <Eigen/Core>

#include <hven/ipm/ipm_solver.h>
#include <hven/linear/dense_policy.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>

namespace hven_test_step_residual {

class CircleRows final : public hven::Nlp {
  public:
    explicit CircleRows(int copies) : copies_(copies) {}
    hven::NlpDimensions dimensions() const override { return {2, copies_, 2 * copies_, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl.setConstant(-5.0);
        xu.setConstant(5.0);
        gl.setConstant(2.0);
        gu.setConstant(2.0);
    }
    double eval_f(hven::ConstVecRef x) const override { return x[0] + x[1]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override { g.setOnes(); }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g.setConstant(x[0] * x[0] + x[1] * x[1]);
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        for (int i = 0; i < copies_; ++i) {
            r[2 * i] = i;
            c[2 * i] = 0;
            r[2 * i + 1] = i;
            c[2 * i + 1] = 1;
        }
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        for (int i = 0; i < copies_; ++i) {
            v[2 * i] = 2.0 * x[0];
            v[2 * i + 1] = 2.0 * x[1];
        }
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        const double s = 2.0 * lambda.sum();
        v << s, s;
    }
    std::string name() const override { return "CircleRows"; }

  private:
    int copies_;
};

// `search`: the v0.2.1 search's keys (the evidence rounds' arm C3) as well.
inline hven::IpmResult solve_circle(int copies, bool key, bool search = false,
                                    const char *drop = nullptr) {
    hven::IpmOptions o;
    if (search) {
        o.advanced.restoration_mode = hven::IpmRestorationMode::kL1Nested;
        o.advanced.max_second_order_corrections = 4;
        o.barrier_initial = 0.1;
        for (const char *k : {"ipm.barrier_model_slope", "ipm.line_search_alpha_min",
                              "ipm.perturbed_pivot_curvature_test", "ipm.primal_divergence_test",
                              "ipm.undamped_bound_multiplier_step", "ipm.slack_multiplier_clamp",
                              "ipm.monotone_barrier", "ipm.published_inertia_correction"})
            if (drop == nullptr || std::string(drop) != k)
                o.experimental.set(k, "true");
        o.experimental.set("ipm.slack_reset_rule", "2");
    }
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.linear.dense_policy = hven::linear::DensePolicy::kNever; // the sparse arm's solves
    if (key)
        o.experimental.set("ipm.step_residual_test", "true");
    hven::IpmSolver solver(o);
    hven::Problem problem(std::make_shared<CircleRows>(copies));
    return solver.solve(problem, (Eigen::VectorXd(2) << 1.5, 0.5).finished());
}

inline hven::Index counter(const hven::IpmResult &r, const char *name) {
    return r.counters.diagnostics.experimental.get(name);
}

} // namespace hven_test_step_residual
