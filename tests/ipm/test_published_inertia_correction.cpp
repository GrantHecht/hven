// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// v0.2.1: the experimental `ipm.published_inertia_correction`. Waechter & Biegler 2006 Sec. 3.1,
// Algorithm IC, with Ipopt's constants: IC-1 factorizes the unshifted matrix in every iteration;
// IC-2 tries delta_w^0 = 1e-4 while no step has used a shift, else max(1e-20, delta_w^last / 3);
// IC-4 grows a failed trial by 100 (no earlier shift, or past 1e5 delta_w^last) or by 8. Off the
// key the first shift is at least advanced.inertia_correction_initial (1e-5), the growth is 8 then
// 64, and advanced.skip_unperturbed_attempts skips the unshifted attempt in 3 of 4 iterations
// after four shifted ones.

#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/detail/kkt/inertia_regularization.h>
#include <hven/detail/model/nlp_adapter.h>
#include <hven/detail/model/problem_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>

#include "step_residual_fixture.h"
#include "support/ipm_row_view.h"
#include "support/ipm_v020_search.h"

namespace {

using hven::IpmOptions;

// min -sum x_i^2  s.t.  sum x_i = 1,  -10 <= x_i <= 10, from a point of the plane that is not
// stationary. The reduced Hessian is -2 I until the bound barrier terms dominate, so
// the inertia correction runs in a long stretch of consecutive iterations.
struct ConcaveOnAPlane final : hven::Nlp {
    static constexpr int kN = 6;
    hven::NlpDimensions dimensions() const override { return {kN, 1, kN, kN}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl.setConstant(-10.0);
        xu.setConstant(10.0);
        gl << 1.0;
        gu << 1.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return -x.squaredNorm(); }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override { g = -2.0 * x; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g << x.sum(); }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        for (int i = 0; i < kN; i++) {
            r[i] = 0;
            c[i] = i;
        }
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v.setOnes(); }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        for (int i = 0; i < kN; i++) {
            r[i] = i;
            c[i] = i;
        }
    }
    void eval_hessian(hven::ConstVecRef, double s, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v.setConstant(-2.0 * s);
    }
    std::string name() const override { return "ConcaveOnAPlane"; }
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

struct SolveRun {
    hven::IpmResult result;
    std::vector<hven::test::IpmRowView> rows;
};

SolveRun run(IpmOptions o) {
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.common.max_iterations = 100;
    o.phases = {hven::IpmPhase::kOptimize};
    const auto program = hven::detail::make_nlp_program(std::make_shared<ConcaveOnAPlane>());
    hven::IpmSolver solver(o);
    RowSink sink;
    solver.attach_trace(&sink);
    SolveRun r;
    Eigen::VectorXd x0(ConcaveOnAPlane::kN);
    x0 << 0.4, 0.3, 0.2, 0.1, 0.0, 0.0;
    r.result = solver.solve(hven::detail::problem_ref(*program), x0);
    r.rows = sink.rows;
    return r;
}

IpmOptions with_key(IpmOptions o) {
    o.experimental.set("ipm.published_inertia_correction", "true");
    return o;
}

// The shifts a run's rows report, checked against Algorithm IC: each shifted row's total shift is
// the trial sequence from the last shifted row's total (0 before the first), and its number of
// trials is the row's correction count.
void expect_algorithm_ic_shifts(const SolveRun &r) {
    double last = 0.0;
    int shifted = 0;
    for (const auto &row : r.rows) {
        if (row.h_facs <= 0)
            continue;
        SCOPED_TRACE(row.iter);
        ++shifted;
        double trial = hven::detail::ic_first_trial(last);
        for (int k = 1; k < row.h_facs; k++)
            trial = hven::detail::ic_next_trial(trial, last);
        EXPECT_EQ(row.h_pert_cum, trial) << "last " << last << " trials " << row.h_facs;
        last = row.h_pert_cum;
    }
    ASSERT_GE(shifted, 2) << "vacuous: fewer than two shifted iterations";
}

TEST(PublishedInertiaCorrection, EveryShiftFollowsAlgorithmIcUnderTheDefaultSearch) {
    expect_algorithm_ic_shifts(run(with_key(IpmOptions{})));
}

TEST(PublishedInertiaCorrection, EveryShiftFollowsAlgorithmIcUnderTheNewSearch) {
    IpmOptions o = hven::test_support::ipm_v020_keys(IpmOptions{});
    o.advanced.restoration_mode = hven::IpmRestorationMode::kL1Nested;
    for (const char *k : {"ipm.line_search_alpha_min", "ipm.barrier_model_slope",
                          "ipm.acceptance_reset_on_free_mu", "ipm.perturbed_pivot_curvature_test"})
        o.experimental.set(k, "true");
    expect_algorithm_ic_shifts(run(with_key(o)));
}

// The perturbed-pivot curvature guard's re-runs under the key take Algorithm IC's next trial, not
// the v0.2.0 ladder's (max(initial, 8 x) then 64 x): on the duplicated circle rows (singular KKT,
// perturbed pivots on the sparse arm) the guard fails the curvature test, and every shifted row's
// total is still the IC sequence.
TEST(PublishedInertiaCorrection, TheCurvatureGuardsShiftsFollowAlgorithmIc) {
    IpmOptions o; // the 0.2.1 default: both keys on
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.phases = {hven::IpmPhase::kOptimize};
    o.linear.dense_policy = hven::linear::DensePolicy::kNever;
    hven::IpmSolver solver(o);
    RowSink sink;
    solver.attach_trace(&sink);
    hven::Problem problem(std::make_shared<hven_test_step_residual::CircleRows>(2));
    SolveRun r;
    r.result = solver.solve(problem, (Eigen::VectorXd(2) << 1.5, 0.5).finished());
    r.rows = sink.rows;
    ASSERT_GT(hven_test_step_residual::counter(r.result, "ipm.curvature_test_failures"), 0)
        << "vacuous: the guard never re-ran the factorization";
    expect_algorithm_ic_shifts(r);
}

// IC-1: every iteration factorizes the unshifted matrix before any trial, so an iteration takes
// one factorization more than it has trials. Off the key the skip sampler starts the ladder at
// the first trial on this problem (the scenario check below), which the key must not do.
TEST(PublishedInertiaCorrection, EveryIterationFactorizesTheUnshiftedMatrixFirst) {
    auto skipped = [](const SolveRun &r) {
        int n = 0;
        for (std::size_t i = 1; i < r.rows.size(); i++)
            if (r.rows[i].h_facs > 0 &&
                r.rows[i].factorizations - r.rows[i - 1].factorizations == r.rows[i].h_facs)
                ++n;
        return n;
    };
    // Off and on the key over the v0.2.0 search (the key is on by default since 0.2.1).
    const SolveRun off = run(hven::test_support::ipm_v020_search());
    ASSERT_GT(skipped(off), 0) << "vacuous: v0.2.0 never skipped the unshifted attempt here";
    const SolveRun on = run(with_key(hven::test_support::ipm_v020_search()));
    int shifted = 0;
    for (std::size_t i = 1; i < on.rows.size(); i++) {
        SCOPED_TRACE(on.rows[i].iter);
        if (on.rows[i].h_facs > 0)
            ++shifted;
        EXPECT_EQ(on.rows[i].factorizations - on.rows[i - 1].factorizations, on.rows[i].h_facs + 1);
    }
    ASSERT_GT(shifted, 4) << "vacuous: too few shifted iterations";
}

// With the key off the solve is the v0.2.0 one: the key set false last, after a true, over the
// v0.2.0 search gives its rows (the key is on by default since 0.2.1).
TEST(PublishedInertiaCorrection, TheKeySetFalseIsTheDefault) {
    IpmOptions f = with_key(hven::test_support::ipm_v020_search());
    f.experimental.set("ipm.published_inertia_correction", "false");
    const SolveRun a = run(hven::test_support::ipm_v020_search());
    const SolveRun b = run(f);
    ASSERT_EQ(a.rows.size(), b.rows.size());
    for (std::size_t i = 0; i < a.rows.size(); i++) {
        EXPECT_EQ(a.rows[i].prim_obj, b.rows[i].prim_obj);
        EXPECT_EQ(a.rows[i].h_pert_cum, b.rows[i].h_pert_cum);
        EXPECT_EQ(a.rows[i].factorizations, b.rows[i].factorizations);
    }
}

} // namespace
