// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// A history row outside restoration describes its own point in the original problem's measure, the
// row of the iteration that ENTERS a nested restoration included.
//
// That row was filled a second time at the end of its iteration, after the entry had changed the
// measure of the rows, the multipliers and the barrier parameter: it carried the restoration
// problem's residuals and multiplier norms although it is not marked `recovering`, and its trace
// line with it. Every expected value is computed here from the model's own formulas at the point
// and the multipliers the iteration callback reports.

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>
#include <hven/trace/trace.h>

namespace {

using hven::ConstVecRef;
using hven::Index;
using hven::VecRef;
using Vec = Eigen::VectorXd;
using Mat = Eigen::MatrixXd;

// f = 3 + sum(q x^2 / 2 + c x), two rows a x + d x^2 = b, and a box; the first row is multiplied
// by `row_factor`. The solve enters restoration from its second iterate.
struct TwoEqualities final : hven::Nlp {
    double row_factor = 1.0;
    Vec q = Vec{{1.4, 1.0}};
    Vec c = Vec{{-0.6, 0.5}};
    Mat a = Mat{{0.1, -0.2}, {-0.4, -0.6}};
    Mat d = Mat{{0.7, 0.5}, {0.5, -0.3}};
    Vec b = Vec{{-0.8, -0.6}};
    Vec x0 = Vec{{-2.3, 0.8}};
    Vec xl = Vec{{-1.0, -0.6}};
    Vec xu = Vec{{1.4, 2.5}};

    Vec rows(ConstVecRef x) const {
        Vec r = a * x + d * Vec(x.array().square()) - b;
        r[0] *= row_factor;
        return r;
    }
    Mat jacobian(ConstVecRef x) const {
        Mat j = a + 2.0 * d * x.asDiagonal();
        j.row(0) *= row_factor;
        return j;
    }
    // The largest product of a bound's multiplier and its distance.
    double complementarity(ConstVecRef x, ConstVecRef z_lower, ConstVecRef z_upper) const {
        return std::max(z_lower.cwiseProduct(x - xl).maxCoeff(),
                        z_upper.cwiseProduct(xu - x).maxCoeff());
    }
    double violation(ConstVecRef x) const { return rows(x).cwiseAbs().maxCoeff(); }
    double stationarity(ConstVecRef x, ConstVecRef lambda, ConstVecRef z) const {
        return (q.cwiseProduct(x) + c + jacobian(x).transpose() * lambda - z).cwiseAbs().maxCoeff();
    }

    hven::NlpDimensions dimensions() const override { return {2, 2, 4, 2}; }
    void bounds(VecRef lo, VecRef hi, VecRef row_lo, VecRef row_hi) const override {
        lo = xl;
        hi = xu;
        row_lo.setZero();
        row_hi.setZero();
    }
    double eval_f(ConstVecRef x) const override {
        return 3.0 + (0.5 * q.array() * x.array().square() + c.array() * x.array()).sum();
    }
    void eval_grad_f(ConstVecRef x, VecRef out) const override { out = q.cwiseProduct(x) + c; }
    void eval_g(ConstVecRef x, VecRef out) const override { out = rows(x); }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef col) const override {
        r << 0, 0, 1, 1;
        col << 0, 1, 0, 1;
    }
    void eval_jacobian(ConstVecRef x, VecRef out) const override {
        const Mat j = jacobian(x);
        out << j(0, 0), j(0, 1), j(1, 0), j(1, 1);
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef col) const override {
        r << 0, 1;
        col << 0, 1;
    }
    void eval_hessian(ConstVecRef, double obj_factor, ConstVecRef lambda,
                      VecRef out) const override {
        out = obj_factor * q + 2.0 * d.transpose() * Vec{{row_factor * lambda[0], lambda[1]}};
    }
    std::string name() const override { return "TwoEqualities"; }
};

struct Rows : hven::TraceSink {
    std::vector<hven::IterationRecord> rows;
    std::vector<hven::IpmIterate> exits;
    void on_iter(const hven::IterTraceEvent &e) override { rows.push_back(e.record); }
    void on_ipm_phase_exit(const hven::IpmPhaseExitTraceEvent &e) override {
        exits.push_back(e.iterate);
    }
};

// What the callback reports of an iterate of the original problem.
struct Point {
    Vec x, lambda, z, z_lower, z_upper;
    double mu = 0.0;
};

struct SolveRun {
    hven::IpmResult result;
    Rows trace;
    std::map<Index, Point> points;
    Index entry = -1; // the last iteration before the first restoration row
};

SolveRun solve(const std::shared_ptr<TwoEqualities> &p, bool scaled, int limit) {
    hven::IpmOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.common.max_iterations = limit;
    o.advanced.restoration_mode = hven::IpmRestorationMode::kL1Nested;
    o.experimental.set("ipm.gradient_scaling", scaled ? "true" : "false");
    SolveRun run;
    hven::IpmSolver solver(o);
    solver.attach_trace(&run.trace);
    solver.set_iteration_callback(
        [&](const hven::IterationEvent &e) {
            if (!e.recovering)
                run.points[e.iteration] = {e.x, e.lambda, e.z, e.z_lower, e.z_upper, e.ipm->mu};
            return hven::CallbackAction::kContinue;
        },
        hven::IterationPayload::kAll);
    hven::Problem problem(p);
    run.result = solver.solve(problem, p->x0);
    for (const hven::IterationRecord &row : run.result.history) {
        if (row.recovering)
            break;
        run.entry = row.iteration;
    }
    return run;
}

void expect_measured_at_its_point(const TwoEqualities &p, const hven::IterationRecord &row,
                                  const Point &at) {
    SCOPED_TRACE("iteration " + std::to_string(row.iteration));
    const double violation = p.violation(at.x);
    const double stationarity = p.stationarity(at.x, at.lambda, at.z);
    const double price = at.lambda.cwiseAbs().maxCoeff();
    EXPECT_NEAR(row.f.value_or(1e300), p.eval_f(at.x), 1e-9 * (1.0 + std::fabs(p.eval_f(at.x))));
    EXPECT_NEAR(row.feasibility_caller, violation, 1e-9 * (1.0 + violation));
    EXPECT_NEAR(row.stationarity_caller, stationarity, 1e-9 * (1.0 + stationarity + price));
    // The engine measures the distances to its slightly relaxed bounds.
    const double product = p.complementarity(at.x, at.z_lower, at.z_upper);
    EXPECT_NEAR(row.complementarity_caller, product, 1e-6 * (1.0 + product));
}

class IpmHistoryRow : public testing::TestWithParam<bool> {};

// With and without `ipm.gradient_scaling`, whose measures in the caller's units are kept beside the
// row: the first row's gradients are above its threshold.
TEST_P(IpmHistoryRow, EveryRowOutsideRestorationIsTheOriginalProblems) {
    const auto p = std::make_shared<TwoEqualities>();
    p->row_factor = 1000.0;
    const SolveRun run = solve(p, GetParam(), 60);
    ASSERT_GE(run.result.counters.restoration_entries, 1);
    ASSERT_GE(run.entry, 1);
    int checked = 0;
    for (const hven::IterationRecord &row : run.result.history) {
        if (row.recovering)
            continue;
        const auto at = run.points.find(row.iteration);
        ASSERT_NE(at, run.points.end());
        expect_measured_at_its_point(*p, row, at->second);
        ++checked;
    }
    EXPECT_GE(checked, run.entry + 1);
}

TEST_P(IpmHistoryRow, TheTraceLineIsTheHistoryRow) {
    const auto p = std::make_shared<TwoEqualities>();
    p->row_factor = 1000.0;
    const SolveRun run = solve(p, GetParam(), 60);
    ASSERT_GE(run.entry, 1);
    ASSERT_EQ(run.trace.rows.size(), run.result.history.size());
    for (std::size_t k = 0; k < run.trace.rows.size(); ++k) {
        const hven::IterationRecord &line = run.trace.rows[k], &row = run.result.history[k];
        SCOPED_TRACE(k);
        EXPECT_EQ(line.iteration, row.iteration);
        EXPECT_EQ(line.stationarity, row.stationarity);
        EXPECT_EQ(line.feasibility, row.feasibility);
        EXPECT_EQ(line.feasibility_caller, row.feasibility_caller);
        EXPECT_EQ(line.complementarity, row.complementarity);
        EXPECT_EQ(line.diagnostics.ipm->max_multiplier_eq, row.diagnostics.ipm->max_multiplier_eq);
    }
    const hven::IterationRecord &entry = run.trace.rows[static_cast<std::size_t>(run.entry)];
    ASSERT_EQ(entry.iteration, run.entry);
    ASSERT_FALSE(entry.recovering);
    if (GetParam()) {
        ASSERT_LT(entry.feasibility, 0.5 * entry.feasibility_caller) << "premise: rows are scaled";
    }
    expect_measured_at_its_point(*p, entry, run.points.at(run.entry));
}

INSTANTIATE_TEST_SUITE_P(GradientScaling, IpmHistoryRow, testing::Bool(),
                         [](const auto &info) { return info.param ? "On" : "Off"; });

// The entry resets the equality multipliers; the row's norm is the one of the multipliers its
// stationarity was measured with.
TEST(IpmHistoryRow, TheEntryRowsMultiplierNormIsTheIteratesOwn) {
    const auto p = std::make_shared<TwoEqualities>();
    const SolveRun run = solve(p, false, 60);
    ASSERT_GE(run.entry, 1);
    const hven::IterationRecord &row = run.result.history[static_cast<std::size_t>(run.entry)];
    const double price = run.points.at(run.entry).lambda.cwiseAbs().maxCoeff();
    ASSERT_GT(price, 1e-3);
    EXPECT_NEAR(row.diagnostics.ipm->max_multiplier_eq, price, 1e-12 * (1.0 + price));
}

// So is its barrier parameter: the entry gives the phase another one, which the next row shows.
TEST(IpmHistoryRow, TheEntryRowsBarrierParameterIsTheOneBeforeTheEntry) {
    const auto p = std::make_shared<TwoEqualities>();
    const SolveRun run = solve(p, false, 60);
    ASSERT_GE(run.entry, 1);
    const auto entry = static_cast<std::size_t>(run.entry);
    ASSERT_LT(entry + 1, run.result.history.size());
    const double before = run.points.at(run.entry).mu;
    ASSERT_TRUE(run.result.history[entry + 1].recovering);
    ASSERT_NE(run.result.history[entry + 1].ipm->mu, before) << "premise: the entry changes it";
    EXPECT_EQ(run.result.history[entry].ipm->mu, before);
    EXPECT_EQ(run.trace.rows[entry].ipm->mu, before);
}

// An entry in the last allowed iteration: nothing of the restoration's was evaluated, and the
// engine's convergence block and the phase's exit event describe the returned point.
TEST(IpmHistoryRow, AnEntryInTheLastIterationReportsTheReturnedPoint) {
    const int entry = static_cast<int>(solve(std::make_shared<TwoEqualities>(), false, 60).entry);
    ASSERT_GE(entry, 1);
    const auto p = std::make_shared<TwoEqualities>();
    const SolveRun run = solve(p, false, entry + 1);
    const hven::IpmResult &r = run.result;
    ASSERT_EQ(r.status, hven::SolveStatus::kIterationLimit);
    ASSERT_EQ(r.counters.restoration_entries, 1);
    ASSERT_FALSE(r.history.back().recovering);
    const Point &at = run.points.at(entry);
    ASSERT_EQ(r.x, at.x);
    const double violation = p->violation(r.x);
    ASSERT_GT(violation, 1e-3);
    EXPECT_NEAR(r.convergence.equality, violation, 1e-12 * (1.0 + violation));
    EXPECT_EQ(r.convergence.feasibility, r.convergence.equality);
    const double stationarity = p->stationarity(at.x, at.lambda, at.z);
    EXPECT_NEAR(r.convergence.stationarity, stationarity, 1e-9 * (1.0 + stationarity));
    ASSERT_EQ(run.trace.exits.size(), 1u);
    EXPECT_EQ(run.trace.exits[0].econ_inf, r.convergence.equality);
    EXPECT_EQ(run.trace.exits[0].kkt_inf, r.convergence.stationarity);
    // The barrier parameter of its own step, not the restoration's.
    EXPECT_EQ(run.trace.exits[0].mu, at.mu);
    EXPECT_EQ(run.trace.exits[0].mu_at_point, at.mu);
}

} // namespace
