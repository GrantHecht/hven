// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The SQP driver under
// SqpOptions::hessian_mode = kLbfgsDamped.
//
// What is pinned: the options' validation and dump; HS-scale NLPs converge with NO eval_hess
// call from the driver (the model is wrapped and counted: the only call is the bridge's
// lay-time pattern walk, one per laid model); every accepted step offers exactly one pair (the
// SOC-promoted step included); the update-on-reject ablation offers more; the restoration
// phase runs its own instance and the main window resets at its resume; the warm-start probe
// makes no Hessian call and its hash matches the QN solve's own; the consecutive-skip reset and
// what a reset of the matrix leaves; the curvature limits of an update; every QP mode; the scaled
// solve; and the bridge's own contracts (lift_variant is a fresh lift byte for byte,
// predicted_decrease reads B).

#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include <Eigen/Dense>
#include <fmt/format.h>
#include <gtest/gtest.h>

#include <hven/core/compiler.h>
#include <hven/core/ledger.h>
#include <hven/core/qp_second_order.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>
#include <hven/detail/sqp/quasi_newton/lbfgs_damped.h>
#include <hven/detail/sqp/quasi_newton/mixed_lift.h>
#include <hven/detail/sqp/quasi_newton/qn_lift_bridge.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/detail/warmstart/sqp_warm_access.h>
#include <hven/experimental/options.h>
#include <hven/solver/iteration_record.h>
#include <hven/sqp/sqp_solver_types.h>
#include <hven/trace/json_lines_trace_sink.h>

#include "model/support/hs_problems.h"
#include "qp/support/qp_as_nlp_model.h"
#include "support/sqp_walk.h"

using hven::test_support::with_sqp_walk;

using hven::detail::QpSolveOverrides;

namespace {
using hven::detail::SqpWarmAccess;
} // namespace

HVEN_SUPPRESS_DEPRECATED_BEGIN

namespace hven {
namespace {

using test_support::make_hs;

constexpr double kInfBound = 1e20;

SqpOptions qn_options() {
    SqpOptions o;
    o.hessian_mode = SqpHessianMode::kLbfgsDamped;
    o.common.max_iterations = 300;
    // The L-BFGS window and its lift, which these stage-3 tests pin; the shipped full-memory
    // default is the `shipped` row of the variant battery below.
    o.advanced.max_lbfgs_full_memory_dimension = 0;
    return o;
}

// Forwards everything and counts the Hessian calls the MODEL sees.
class HessCountingModel : public NlpModel {
  public:
    explicit HessCountingModel(std::unique_ptr<NlpModel> inner) : inner_(std::move(inner)) {}
    explicit HessCountingModel(NlpModel *borrowed) : borrowed_(borrowed) {}

    mutable Index n_hess = 0;

    Index n() const override { return in().n(); }
    Index me() const override { return in().me(); }
    Index mi() const override { return in().mi(); }
    double eval_f(const Vec &x) const override { return in().eval_f(x); }
    Vec eval_grad(const Vec &x) const override { return in().eval_grad(x); }
    Vec eval_ce(const Vec &x) const override { return in().eval_ce(x); }
    Vec eval_ci(const Vec &x) const override { return in().eval_ci(x); }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &le, const Vec &li) const override {
        ++n_hess;
        return in().eval_hess(x, s, le, li);
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &x) const override {
        return in().eval_jac_e(x);
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &x) const override {
        return in().eval_jac_i(x);
    }
    const Vec &lower() const override { return in().lower(); }
    const Vec &upper() const override { return in().upper(); }
    Vec start_point() const override { return in().start_point(); }

  private:
    const NlpModel &in() const { return borrowed_ != nullptr ? *borrowed_ : *inner_; }
    std::unique_ptr<NlpModel> inner_;
    NlpModel *borrowed_ = nullptr;
};

Index qn_offers(const SqpCounters &c) {
    return c.qn_updates + c.diagnostics.qn_skipped_nonfinite + c.diagnostics.qn_skipped_zero_step +
           c.diagnostics.qn_skipped_curvature + c.diagnostics.qn_skipped_conditioning;
}

// min x0 + x1 s.t. x0^2 + x1^2 = 1, x0 + x1 = 2: infeasible (test_sqp_restoration.cpp's
// fixture 1). The certified infeasible point is (1/sqrt 2, 1/sqrt 2).
class InfeasibleCircleLineModel : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 2; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return x(0) + x(1); }
    Vec eval_grad(const Vec &) const override { return Vec::Ones(2); }
    Vec eval_ce(const Vec &x) const override {
        Vec c(2);
        c << x(0) * x(0) + x(1) * x(1) - 1.0, x(0) + x(1) - 2.0;
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double, const Vec &lambda_e, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = 2.0 * lambda_e(0);
        h.insert(1, 1) = 2.0 * lambda_e(0);
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &x) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(2, 2);
        j.insert(0, 0) = 2.0 * x(0);
        j.insert(0, 1) = 2.0 * x(1);
        j.insert(1, 0) = 1.0;
        j.insert(1, 1) = 1.0;
        j.makeCompressed();
        return j;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -kInfBound);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, kInfBound);
        return u;
    }
    Vec start_point() const override { return Vec::Constant(2, 2.0); }
};

// The classic Maratos fixture (test_sqp_solver.cpp): min 2(x0^2 + x1^2 - 1) - x0 on the unit
// circle, from (cos 0.1, sin 0.1); x* = (1, 0), f* = -1.
class MaratosModel : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override {
        return 2.0 * (x(0) * x(0) + x(1) * x(1) - 1.0) - x(0);
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(2);
        g << 4.0 * x(0) - 1.0, 4.0 * x(1);
        return g;
    }
    Vec eval_ce(const Vec &x) const override {
        Vec c(1);
        c << x(0) * x(0) + x(1) * x(1) - 1.0;
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double s, const Vec &le, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = s * 4.0 + le(0) * 2.0;
        h.insert(1, 1) = s * 4.0 + le(0) * 2.0;
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &x) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 2);
        j.insert(0, 0) = 2.0 * x(0);
        j.insert(0, 1) = 2.0 * x(1);
        j.makeCompressed();
        return j;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -kInfBound);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, kInfBound);
        return u;
    }
    Vec start_point() const override {
        Vec x(2);
        x << std::cos(0.1), std::sin(0.1);
        return x;
    }
};

// ===========================================================================
// Options
// ===========================================================================

TEST(SqpQnOptions, DefaultsAreTheExactMode) {
    const SqpOptions o;
    EXPECT_EQ(o.hessian_mode, SqpHessianMode::kExact);
    EXPECT_EQ(o.lbfgs_memory, 10);
    EXPECT_FALSE(o.advanced.lbfgs_update_on_reject);
    EXPECT_FALSE(o.advanced.lbfgs_nonlinear_only);
    EXPECT_EQ(o.advanced.max_lbfgs_full_memory_dimension, 400);
}

TEST(SqpQnOptions, ValidationRefusesTheIllFormedSettings) {
    SqpOptions o = qn_options();
    EXPECT_NO_THROW(validate(o));
    o.hessian_mode = static_cast<SqpHessianMode>(2);
    EXPECT_THROW(validate(o), std::invalid_argument);
    o = qn_options();
    o.lbfgs_memory = 0;
    EXPECT_THROW(validate(o), std::invalid_argument);
    o.lbfgs_memory = -3;
    EXPECT_THROW(validate(o), std::invalid_argument);
    o = qn_options();
    o.advanced.max_lbfgs_full_memory_dimension = -1;
    EXPECT_THROW(validate(o), std::invalid_argument);
    o.advanced.max_lbfgs_full_memory_dimension = 0; // never
    EXPECT_NO_THROW(validate(o));
    EXPECT_THROW(SqpSolver(SqpOptions{qn_options()}).set_options([] {
        SqpOptions b = qn_options();
        b.lbfgs_memory = 0;
        return b;
    }()),
                 std::invalid_argument);
}

TEST(SqpQnOptions, DumpNamesTheFiveFields) {
    SqpOptions o = qn_options();
    o.lbfgs_memory = 7;
    o.advanced.lbfgs_update_on_reject = true;
    o.advanced.lbfgs_nonlinear_only = true;
    o.advanced.max_lbfgs_full_memory_dimension = 250;
    std::ostringstream os;
    dump_options(o, os);
    const std::string text = os.str();
    EXPECT_NE(text.find("\nhessian_mode = kLbfgsDamped\n"), std::string::npos) << text;
    EXPECT_NE(text.find("\nlbfgs_memory = 7\n"), std::string::npos) << text;
    EXPECT_NE(text.find("\nadvanced.lbfgs_update_on_reject = true\n"), std::string::npos) << text;
    EXPECT_NE(text.find("\nadvanced.lbfgs_nonlinear_only = true\n"), std::string::npos) << text;
    EXPECT_NE(text.find("\nadvanced.max_lbfgs_full_memory_dimension = 250\n"), std::string::npos)
        << text;
}

// ===========================================================================
// HS-scale convergence with no driver eval_hess
// ===========================================================================

struct HsCase {
    int number;
    const char *why;
};

// One with active bounds at the optimum (HS3: x2 >= 0), equality-constrained (HS6, HS28, HS39),
// nonconvex (HS6's curved equality, HS39's, HS45's product objective with every upper bound
// active), and inequality rows with bounds (HS76).
const HsCase kHsCases[] = {{3, "active bound"},       {6, "curved equality"},
                           {28, "linear equalities"}, {39, "nonconvex equalities"},
                           {45, "nonconvex, bounds"}, {76, "inequalities + bounds"}};

class SqpQnHs : public ::testing::TestWithParam<HsCase> {};

TEST_P(SqpQnHs, ConvergesWithoutAHessianCall) {
    const HsCase hc = GetParam();
    test_support::HsProblem p = make_hs(hc.number);
    HessCountingModel model(p.model.get());
    SqpSolver driver(with_sqp_walk(qn_options()));
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
    SCOPED_TRACE(fmt::format("HS{} ({}): status {} majors {} f {:.12g} f* {:.12g}", hc.number,
                             hc.why, to_string(sol.status), sol.counters.major_iters, sol.f,
                             p.f_star));
    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_NEAR(sol.f, p.f_star, 1e-5 * std::max(1.0, std::abs(p.f_star)));
    EXPECT_EQ(sol.counters.diagnostics.eval_hess_calls, 0);
    // The model's only Hessian call is the bridge's lay-time pattern walk.
    EXPECT_EQ(model.n_hess, 1);
    EXPECT_EQ(qn_offers(sol.counters), sol.counters.steps_accepted)
        << "accepted-only: one offer per accepted step";
    EXPECT_GE(sol.counters.diagnostics.qn_pairs_peak, sol.counters.qn_updates > 0 ? 1 : 0);
    EXPECT_LE(sol.counters.diagnostics.qn_pairs_peak, 10);
    EXPECT_EQ(sol.counters.diagnostics.qn_kwrong_seen, 0) << "a PD B never reads a wrong inertia";
    EXPECT_EQ(sol.counters.diagnostics.qn_nonpd_seen, 0)
        << "B reads positive definite at every lift";
    ::testing::Test::RecordProperty("qn",
                                    fmt::format("HS{} majors={} updates={} damped={}", hc.number,
                                                sol.counters.major_iters, sol.counters.qn_updates,
                                                sol.counters.diagnostics.qn_damped));
}

INSTANTIATE_TEST_SUITE_P(Battery, SqpQnHs, ::testing::ValuesIn(kHsCases),
                         [](const ::testing::TestParamInfo<HsCase> &i) {
                             return fmt::format("HS{}", i.param.number);
                         });

// THE MODEL VARIANTS: the nonlinear-variables-only restriction, the full-memory
// BFGS, and both, on the same battery. The stock HS6 model declares a structural zero at
// (x2, x2), so the restriction is a no-op on this battery (the live case is
// Hs6LinearX2Model below). Full memory carries no lift (rank 0) and keeps every pair.
struct QnVariant {
    const char *name;
    bool nonlinear_only;
    Index full_memory_max;
};
const QnVariant kQnVariants[] = {
    {"nl", true, 0}, {"full", false, 1000}, {"nl_full", true, 1000}, {"shipped", false, 400}};

class SqpQnVariantHs : public ::testing::TestWithParam<std::tuple<HsCase, QnVariant>> {};

TEST_P(SqpQnVariantHs, ConvergesWithoutAHessianCall) {
    const auto [hc, v] = GetParam();
    test_support::HsProblem p = make_hs(hc.number);
    HessCountingModel model(p.model.get());
    SqpOptions o = qn_options();
    o.advanced.lbfgs_nonlinear_only = v.nonlinear_only;
    o.advanced.max_lbfgs_full_memory_dimension = v.full_memory_max;
    SqpSolver driver(with_sqp_walk(o));
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
    SCOPED_TRACE(fmt::format("HS{} {}: status {} majors {} f {:.12g} f* {:.12g}", hc.number, v.name,
                             to_string(sol.status), sol.counters.major_iters, sol.f, p.f_star));
    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_NEAR(sol.f, p.f_star, 1e-5 * std::max(1.0, std::abs(p.f_star)));
    EXPECT_EQ(sol.counters.diagnostics.eval_hess_calls, 0);
    EXPECT_EQ(model.n_hess, 1);
    EXPECT_EQ(sol.counters.diagnostics.qn_kwrong_seen, 0);
    EXPECT_EQ(sol.counters.diagnostics.qn_nonpd_seen, 0);
    EXPECT_EQ(qn_offers(sol.counters), sol.counters.steps_accepted);
    if (v.full_memory_max > 0) {
        EXPECT_EQ(sol.counters.diagnostics.qn_lift_rank_peak, 0)
            << "a full-memory B rides in H, unlifted";
        EXPECT_EQ(sol.counters.diagnostics.qn_pairs_peak, sol.counters.qn_updates) << "no window";
    }
}

INSTANTIATE_TEST_SUITE_P(Battery, SqpQnVariantHs,
                         ::testing::Combine(::testing::ValuesIn(kHsCases),
                                            ::testing::ValuesIn(kQnVariants)),
                         [](const auto &i) {
                             return fmt::format("HS{}_{}", std::get<0>(i.param).number,
                                                std::get<1>(i.param).name);
                         });

// R3: the masked carrier is pinned at the driver. The fixture is HS6 with a Hessian that declares
// only the (x1, x1) entry (x2 enters linearly, so the pattern is exact; the stock HS6 model
// declares a structural zero at (x2, x2), which puts x2 in the pattern and leaves the
// restriction a no-op there). lbfgs_nonlinear_only then builds MaskedQnModel over x1 alone
// (carried dimension 1); the default carries both. kExact reports 0.
class Hs6LinearX2Model : public HessCountingModel {
  public:
    explicit Hs6LinearX2Model(NlpModel *hs6) : HessCountingModel(hs6) {}
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &lambda_e,
                      const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale * 2.0 + lambda_e(0) * -20.0;
        h.makeCompressed();
        return h;
    }
};

TEST(SqpQnVariants, TheNonlinearOnlyRestrictionBuildsTheMaskedCarrierAtTheExpectedDimension) {
    auto run = [](bool nonlinear_only, Index full_memory_max) {
        test_support::HsProblem p = make_hs(6);
        Hs6LinearX2Model model(p.model.get());
        SqpOptions o = qn_options();
        o.advanced.lbfgs_nonlinear_only = nonlinear_only;
        o.advanced.max_lbfgs_full_memory_dimension = full_memory_max;
        SqpSolver driver(o);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
        EXPECT_EQ(sol.status, SolveStatus::kOptimal);
        EXPECT_NEAR(sol.f, p.f_star, 1e-5);
        return sol.counters.diagnostics.qn_dimension;
    };
    EXPECT_EQ(run(false, 400), 2) << "default: every structural variable";
    EXPECT_EQ(run(true, 400), 1) << "nonlinear only, dense carrier: x1";
    EXPECT_EQ(run(true, 0), 1) << "nonlinear only, L-BFGS window inside the mask: x1";
    test_support::HsProblem p = make_hs(6);
    Hs6LinearX2Model model(p.model.get());
    SqpSolver exact{SqpOptions{}};
    EXPECT_EQ(exact.solve(hven::detail::problem_ref(model), (model).start_point())
                  .counters.diagnostics.qn_dimension,
              0)
        << "kExact";
}

// Under kExact the counter is exactly the driver's share of the model's calls.
TEST(SqpQnExact, TheCounterIsTheDriversShareOfTheModelsCalls) {
    for (const int number : {6, 39, 76}) {
        SCOPED_TRACE(number);
        test_support::HsProblem p = make_hs(number);
        HessCountingModel model(p.model.get());
        SqpSolver driver(with_sqp_walk());
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
        ASSERT_EQ(sol.status, SolveStatus::kOptimal);
        EXPECT_GT(sol.counters.diagnostics.eval_hess_calls, 0);
        EXPECT_EQ(model.n_hess, 1 + sol.counters.diagnostics.eval_hess_calls)
            << "1 = the lay-time walk";
        EXPECT_EQ(qn_offers(sol.counters), 0);
        EXPECT_EQ(sol.counters.diagnostics.qn_resets_consecutive_skips +
                      sol.counters.diagnostics.qn_resets_radius_floor +
                      sol.counters.diagnostics.qn_resets_restoration_resume +
                      sol.counters.diagnostics.qn_pairs_peak +
                      sol.counters.diagnostics.qn_lift_rank_peak +
                      sol.counters.diagnostics.qn_kwrong_seen +
                      sol.counters.diagnostics.qn_nonpd_seen,
                  0);
    }
}

// Every QP kernel runs the lifted subproblems.
TEST(SqpQnModes, EveryQpModeConvergesWithoutAHessianCall) {
    for (const QpMode mode : {QpMode::kWalk, QpMode::kSsn, QpMode::kIpqp}) {
        for (const int number : {6, 45, 76}) {
            SCOPED_TRACE(fmt::format("mode {} HS{}", static_cast<int>(mode), number));
            test_support::HsProblem p = make_hs(number);
            HessCountingModel model(p.model.get());
            SqpOptions o = qn_options();
            o.qp_mode = mode;
            SqpSolver driver(with_sqp_walk(o));
            const SqpResult sol =
                driver.solve(hven::detail::problem_ref(model), (model).start_point());
            ASSERT_EQ(sol.status, SolveStatus::kOptimal);
            EXPECT_NEAR(sol.f, p.f_star, 1e-5 * std::max(1.0, std::abs(p.f_star)));
            EXPECT_EQ(sol.counters.diagnostics.eval_hess_calls, 0);
            EXPECT_EQ(model.n_hess, 1);
            // THE TIER ACTUALLY RAN on the lifted subproblems (review LOW-4): a mode that
            // silently fell back to the walk would pass every line above.
            if (mode == QpMode::kSsn) {
                EXPECT_GT(sol.counters.diagnostics.ssn.ssn_iters, 0);
            } else if (mode == QpMode::kIpqp) {
                EXPECT_GT(sol.counters.diagnostics.ipqp.ipqp_iters, 0);
            }
        }
    }
}

// min x0 + x1 s.t. x0^2 + x1^2 = 1 from (0.1, 0): the first linearization asks for a step of
// 4.95 along x0 inside a radius of 1, so the first QP is infeasible and the ELASTIC tier opens
// (review LOW-4). x* = -(1, 1)/sqrt 2, f* = -sqrt 2.
class CircleFromInsideModel : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return x(0) + x(1); }
    Vec eval_grad(const Vec &) const override { return Vec::Ones(2); }
    Vec eval_ce(const Vec &x) const override {
        Vec c(1);
        c << x(0) * x(0) + x(1) * x(1) - 1.0;
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double, const Vec &le, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = 2.0 * le(0);
        h.insert(1, 1) = 2.0 * le(0);
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &x) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 2);
        j.insert(0, 0) = 2.0 * x(0);
        j.insert(0, 1) = 2.0 * x(1);
        j.makeCompressed();
        return j;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -kInfBound);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, kInfBound);
        return u;
    }
    Vec start_point() const override {
        Vec x(2);
        x << 0.1, 0.0;
        return x;
    }
};

TEST(SqpQnModes, AnElasticActivatingSolveConvergesWithoutAHessianCall) {
    CircleFromInsideModel inner;
    HessCountingModel model(&inner);
    SqpSolver driver(qn_options());
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_GE(sol.counters.elastic_activations, 1);
    ASSERT_GE(sol.history.size(), 2u); // 12b-2: the first attempt is on record 1
    EXPECT_TRUE(sol.history[1].sqp->elastic.value_or(false));
    EXPECT_NEAR(sol.f, -std::sqrt(2.0), 1e-6);
    EXPECT_EQ(sol.counters.diagnostics.eval_hess_calls, 0);
    EXPECT_EQ(sol.counters.diagnostics.qn_kwrong_seen, 0);
    EXPECT_EQ(sol.counters.diagnostics.qn_nonpd_seen, 0);
}

TEST(SqpQnModes, BothWorkingSetAlgebrasAndTheScaledSolveConverge) {
    for (const auto algebra :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        for (const bool scaled : {false, true}) {
            SCOPED_TRACE(fmt::format("algebra {} scaled {}", static_cast<int>(algebra), scaled));
            test_support::HsProblem p = make_hs(39);
            SqpOptions o = with_sqp_walk(qn_options());
            o.qp.working_set_algebra = algebra;
            o.row_scaling = scaled;
            SqpSolver driver(o);
            const SqpResult sol =
                driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
            ASSERT_EQ(sol.status, SolveStatus::kOptimal);
            EXPECT_NEAR(sol.f, p.f_star, 1e-5 * std::max(1.0, std::abs(p.f_star)));
            EXPECT_EQ(sol.counters.diagnostics.eval_hess_calls, 0);
        }
    }
}

// ===========================================================================
// The pair rule
// ===========================================================================

// THE SOC PAIR IS THE ACCEPTED STEP: on the Maratos fixture the rescue is promoted, and the
// accepted-only rule still offers exactly one pair per accepted step -- the SOC-corrected one.
TEST(SqpQnPairs, TheSocPromotedStepIsTheOfferedPair) {
    MaratosModel model;
    SqpOptions o = qn_options();
    o.common.optimality_tol = 1e-8;
    o.common.feasibility_tol = 1e-8;
    SqpSolver driver(o);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_NEAR(sol.f, -1.0, 1e-7);
    EXPECT_GE(sol.counters.diagnostics.soc_applied, 1)
        << "the fixture must promote a correction under QN";
    EXPECT_EQ(qn_offers(sol.counters), sol.counters.steps_accepted);
    EXPECT_EQ(sol.counters.diagnostics.eval_hess_calls, 0);
}

// THE ABLATION offers the rejected trials too, at one derivative query each.
TEST(SqpQnPairs, UpdateOnRejectOffersTheRejectedTrials) {
    MaratosModel model;
    SqpOptions o = qn_options();
    o.common.optimality_tol = 1e-8;
    o.common.feasibility_tol = 1e-8;
    o.advanced.second_order_correction = false; // rejections stay rejections
    const SqpResult base =
        SqpSolver(o).solve(hven::detail::problem_ref(model), (model).start_point());
    o.advanced.lbfgs_update_on_reject = true;
    const SqpResult abl =
        SqpSolver(o).solve(hven::detail::problem_ref(model), (model).start_point());
    ASSERT_EQ(base.status, SolveStatus::kOptimal);
    ASSERT_EQ(abl.status, SolveStatus::kOptimal);
    EXPECT_EQ(qn_offers(base.counters), base.counters.steps_accepted);
    ASSERT_GT(abl.counters.rejected_steps, 0) << "the fixture must reject under QN";
    EXPECT_EQ(qn_offers(abl.counters), abl.counters.steps_accepted + abl.counters.rejected_steps);
    EXPECT_EQ(abl.counters.diagnostics.eval_hess_calls, 0);
}

// THE CONSECUTIVE-SKIP RESET, on the policy itself: a skip counts whatever its reason.
TEST(SqpQnPairs, FiveSkipsOfAnyKindResetTheMatrix) {
    detail::LbfgsDamped qn(3, 1.0);
    Index streak = 0;
    const Vec s = (Vec(3) << 1.0, -0.5, 0.25).finished();
    const Vec y = (Vec(3) << 2.0, -0.4, 0.5).finished();
    ASSERT_EQ(detail::offer_pair_with_skip_reset(qn, streak, s, y, 1.0),
              detail::UpdateOutcome::kUpdated);
    ASSERT_EQ(qn.pairs(), 1);
    Vec nan_y = y;
    nan_y(1) = std::numeric_limits<double>::quiet_NaN();
    const Vec zero_s = Vec::Constant(3, 1e-30);
    for (int k = 0; k < 2; ++k) {
        EXPECT_EQ(detail::offer_pair_with_skip_reset(qn, streak, s, nan_y, 1.0),
                  detail::UpdateOutcome::kSkippedNonFinite);
        EXPECT_EQ(detail::offer_pair_with_skip_reset(qn, streak, zero_s, y, 1.0),
                  detail::UpdateOutcome::kSkippedZeroStep);
    }
    const auto reset_index = static_cast<std::size_t>(detail::ResetReason::kConsecutiveSkips);
    EXPECT_EQ(streak, 4);
    EXPECT_EQ(qn.pairs(), 1);
    EXPECT_EQ(qn.counters().resets[reset_index], 0);
    (void)detail::offer_pair_with_skip_reset(qn, streak, zero_s, y, 1.0);
    EXPECT_EQ(qn.counters().resets[reset_index], 1);
    EXPECT_EQ(qn.pairs(), 0);
    EXPECT_EQ(streak, 0);
    // An accepted pair clears a partial streak.
    (void)detail::offer_pair_with_skip_reset(qn, streak, s, nan_y, 1.0);
    EXPECT_EQ(streak, 1);
    (void)detail::offer_pair_with_skip_reset(qn, streak, s, y, 1.0);
    EXPECT_EQ(streak, 0);
}

// ===========================================================================
// Solves whose matrix refuses updates
// ===========================================================================

// An unconstrained problem given by its value and gradient.
class SmoothModel : public NlpModel {
  public:
    SmoothModel(Vec x0, std::function<double(const Vec &)> f, std::function<Vec(const Vec &)> g)
        : x0_(std::move(x0)), l_(Vec::Constant(x0_.size(), -kInfBound)),
          u_(Vec::Constant(x0_.size(), kInfBound)), f_(std::move(f)), g_(std::move(g)) {}
    Index n() const override { return x0_.size(); }
    Index me() const override { return 0; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return f_(x); }
    Vec eval_grad(const Vec &x) const override { return g_(x); }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double, const Vec &, const Vec &) const override {
        return SpMatRM(n(), n());
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, n());
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, n());
    }
    const Vec &lower() const override { return l_; }
    const Vec &upper() const override { return u_; }
    Vec start_point() const override { return x0_; }

  private:
    Vec x0_, l_, u_;
    std::function<double(const Vec &)> f_;
    std::function<Vec(const Vec &)> g_;
};

SqpResult solve_qn(const SmoothModel &model) {
    SqpOptions o;
    o.hessian_mode = SqpHessianMode::kLbfgsDamped;
    return SqpSolver(o).solve(hven::detail::problem_ref(model), model.start_point());
}

// ---------------------------------------------------------------------------
// The curvature limits of an update are measured from the matrix's start value
// ---------------------------------------------------------------------------

// Curvatures 1e10, 3e10 and 5e9, from (1, 1, 1): the start value is 3e10. Under limits of 1e8
// outright every pair is refused, and the solve ends stalled far from tolerance.
TEST(SqpQnLimits, AProblemStiffInEveryVariableTakesItsUpdates) {
    const Vec k = (Vec(3) << 1e10, 3e10, 5e9).finished();
    const SmoothModel model(
        Vec::Ones(3), [k](const Vec &x) { return 0.5 * x.dot(k.cwiseProduct(x)); },
        [k](const Vec &x) { return Vec(k.cwiseProduct(x)); });
    const SqpResult sol = solve_qn(model);
    EXPECT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
    EXPECT_GE(sol.counters.qn_updates, 3);
    EXPECT_EQ(sol.counters.diagnostics.qn_skipped_conditioning, 0);
    EXPECT_LT(sol.counters.major_iters, 40);
}

// A start value of 1e302: 1e8 times it is beyond the largest double, and the limits stay finite,
// which the matrix requires. For both forms.
TEST(SqpQnLimits, AVeryLargeFirstGradientIsTaken) {
    const SmoothModel model(
        Vec::Constant(1, 2.0), [](const Vec &x) { return 0.5e302 * (x(0) - 1) * (x(0) - 1); },
        [](const Vec &x) { return Vec(Vec::Constant(1, 1e302 * (x(0) - 1))); });
    for (const Index full_memory : {Index(400), Index(0)}) {
        SqpOptions o;
        o.hessian_mode = SqpHessianMode::kLbfgsDamped;
        o.advanced.max_lbfgs_full_memory_dimension = full_memory;
        SqpResult sol;
        ASSERT_NO_THROW(
            sol = SqpSolver(o).solve(hven::detail::problem_ref(model), model.start_point()));
        EXPECT_NEAR(sol.x(0), 1.0, 1e-9) << sol.message;
    }
}

// A gradient of 1.5e308 over a radius of 0.5 is beyond the largest double: the start value is
// kept finite too. Only that nothing is thrown is asked of such a problem, for both forms.
TEST(SqpQnLimits, AStartValueBeyondTheLargestDoubleIsNotThrown) {
    const SmoothModel model(
        Vec::Constant(1, 2.0), [](const Vec &x) { return 0.75e308 * (x(0) - 1) * (x(0) - 1); },
        [](const Vec &x) { return Vec(Vec::Constant(1, 1.5e308 * (x(0) - 1))); });
    for (const Index full_memory : {Index(400), Index(0)}) {
        SCOPED_TRACE(full_memory);
        SqpOptions o;
        o.hessian_mode = SqpHessianMode::kLbfgsDamped;
        o.advanced.max_lbfgs_full_memory_dimension = full_memory;
        o.trust_region_initial = 0.5;
        SqpResult sol;
        ASSERT_NO_THROW(
            sol = SqpSolver(o).solve(hven::detail::problem_ref(model), model.start_point()));
        EXPECT_TRUE(sol.x.allFinite()) << sol.message;
    }
}

// The diagonal that a reset keeps may hold a curvature that is no longer there. One variable,
// u = x - 1000: the first two steps cross a stretch of curvature 1e7 and end where the curvature
// is 1 and the gradient 1e-3, so that the steps of the matrix are 1e-10, too short to measure. It
// is reset to its diagonal, which changes nothing, and then to sigma0 I, whose step converges.
// f falls at every call, so that the two long steps are accepted.
TEST(SqpQnResets, AStiffDiagonalIsSetBackAtTheSecondReset) {
    int calls = 0;
    const SmoothModel model(
        Vec::Constant(1, 1000.0), [&calls](const Vec &) { return -1e8 * ++calls; },
        [](const Vec &x) {
            const double u = x(0) - 1000.0;
            return Vec(Vec::Constant(1, u == 0.0 ? -0.5 : u > 0.25 ? 1e7 * u - 0.5 : u - 1e-3));
        });
    const SqpResult sol = solve_qn(model);
    EXPECT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
    EXPECT_NEAR(sol.x(0) - 1000.0, 1e-3, 1e-6);
    EXPECT_GE(sol.counters.diagnostics.qn_resets_consecutive_skips, 2);
    EXPECT_GE(sol.counters.diagnostics.qn_skipped_zero_step, 2 * detail::kQnSkipResetStreak);
}

// A refused update of a rejected trial (lbfgs_update_on_reject) counts too. f = 500 s^2 - 1e-5 s,
// s = x - 1e6: from the radius 5e-7 five trials are rejected, all too short to measure at that x.
TEST(SqpQnResets, RefusedUpdatesOfRejectedTrialsCount) {
    const auto s = [](const Vec &x) { return x(0) - 1e6; };
    const SmoothModel model(
        Vec::Constant(1, 1e6), [s](const Vec &x) { return 500.0 * s(x) * s(x) - 1e-5 * s(x); },
        [s](const Vec &x) { return Vec(Vec::Constant(1, 1000.0 * s(x) - 1e-5)); });
    SqpOptions o;
    o.hessian_mode = SqpHessianMode::kLbfgsDamped;
    o.advanced.lbfgs_update_on_reject = true;
    o.trust_region_initial = 5e-7;
    const SqpResult sol = SqpSolver(o).solve(hven::detail::problem_ref(model), model.start_point());
    EXPECT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
    // The first five majors alone: five rejected trials, whose offers reset the matrix.
    o.common.max_iterations = detail::kQnSkipResetStreak;
    const SqpResult five =
        SqpSolver(o).solve(hven::detail::problem_ref(model), model.start_point());
    EXPECT_EQ(five.counters.steps_accepted, 0);
    EXPECT_EQ(five.counters.rejected_steps, detail::kQnSkipResetStreak);
    EXPECT_EQ(five.counters.diagnostics.qn_resets_consecutive_skips, 1);
}

// ===========================================================================
// Restoration
// ===========================================================================

TEST(SqpQnRestoration, TheSubSolveRunsItsOwnInstanceWithoutAHessianCall) {
    for (const auto algebra :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        SCOPED_TRACE(algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize");
        InfeasibleCircleLineModel inner;
        HessCountingModel model(&inner);
        SqpOptions o = with_sqp_walk(qn_options());
        o.qp.working_set_algebra = algebra;
        // The phase on the solve's OWN curvature source (restoration's kModel); the
        // regularized curvature (the kModelThenRegularized restart) is test_sqp_restoration.cpp's.
        o.advanced.restoration_curvature = SqpRestorationCurvature::kModel;
        SqpSolver driver(o);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
        ASSERT_GE(sol.counters.restoration_entries, 1);
        EXPECT_GE(sol.counters.restoration_iters, 1);
        EXPECT_EQ(sol.status, SolveStatus::kInfeasible);
        EXPECT_EQ(sol.counters.diagnostics.eval_hess_calls, 0);
        // One lay walk for the caller's model, one for each restoration wrapper's.
        EXPECT_EQ(model.n_hess, 1 + sol.counters.restoration_entries);
        EXPECT_GE(sol.counters.qn_updates, 1) << "the sub-solve's own pairs fold in";
        const double t = 1.0 / std::sqrt(2.0);
        EXPECT_NEAR(sol.x(0), t, 1e-5);
        EXPECT_NEAR(sol.x(1), t, 1e-5);
    }
}

// The exact mode's restoration counts its sub-solve's Hessian calls too.
TEST(SqpQnRestoration, TheExactModeFoldsTheSubSolvesHessianCalls) {
    InfeasibleCircleLineModel inner;
    HessCountingModel model(&inner);
    SqpOptions o;
    o.common.max_iterations = 200;
    o.advanced.restoration_curvature = SqpRestorationCurvature::kModel;
    SqpSolver driver(o);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
    ASSERT_GE(sol.counters.restoration_entries, 1);
    EXPECT_EQ(model.n_hess,
              1 + sol.counters.restoration_entries + sol.counters.diagnostics.eval_hess_calls);
}

// ===========================================================================
// On the active-set kernel
// ===========================================================================

#if defined(HVEN_HAS_QP_KERNEL)

// A solve with the kernel switched on, and what the kernel and the walk did in it.
struct KernelRun {
    SqpResult r;
    detail::MainKernelCounts main;
    detail::ElasticKernelCounts rungs;
    detail::SideKernelCounts corrections;
    std::vector<detail::RestorationRunKernelCounts> runs;
};

KernelRun run_on(const NlpModel &model, const SqpOptions &o, bool kernel,
                 TraceSink *trace = nullptr) {
    SqpSolver s(o);
    detail::SqpSolverImpl &impl = detail::SqpSolverAccess::impl(s);
    impl.use_active_set_kernel(kernel);
    if (trace != nullptr) {
        s.attach_trace(trace);
    }
    KernelRun out;
    out.r = s.solve(detail::problem_ref(model), model.start_point());
    out.main = impl.kernel_counts();
    out.rungs = impl.elastic_kernel_counts();
    out.corrections = impl.correction_kernel_counts();
    out.runs = impl.restoration_kernel_counts();
    return out;
}

// Each subproblem has one minimizer where the matrix is positive definite, so the two engines take
// the same steps. Not where the first radius is smaller than the largest entry of the gradient: the
// first matrix is scaled to a step of just that length, and the engines differ on whether a step
// that ends on the edge of the region without pressing on it is limited by it.
void expect_the_same_way(const KernelRun &kernel, const SqpResult &walk) {
    EXPECT_EQ(kernel.r.status, walk.status);
    EXPECT_EQ(kernel.r.history.size(), walk.history.size());
    EXPECT_EQ(kernel.r.counters.qn_updates, walk.counters.qn_updates);
    for (std::size_t k = 0; k < std::min(kernel.r.history.size(), walk.history.size()); ++k) {
        const double f = walk.history[k].f.value_or(0.0);
        EXPECT_NEAR(kernel.r.history[k].f.value_or(0.0), f, 1e-7 * std::max(1.0, std::abs(f))) << k;
    }
    ASSERT_EQ(kernel.r.x.size(), walk.x.size());
    EXPECT_LE((kernel.r.x - walk.x).lpNorm<Eigen::Infinity>(), 1e-6);
}

SqpOptions full_memory_options() {
    SqpOptions o = qn_options();
    o.advanced.max_lbfgs_full_memory_dimension = 400;
    return o;
}

// The kernel is given the Hessian as a matrix up to the number of variables for which it is kept
// as one. One variable more, and it is given a sparse and a low-rank part.
TEST(SqpQnKernel, TakesTheMatrixUpToTheSizeLimit) {
    test_support::HsProblem p = make_hs(43);
    const Index n = p.model->n();
    for (const bool nonlinear_only : {false, true}) {
        SCOPED_TRACE(nonlinear_only);
        SqpOptions o = qn_options();
        o.advanced.lbfgs_nonlinear_only = nonlinear_only;
        o.advanced.max_lbfgs_full_memory_dimension = n;
        o.trust_region_initial = 10.0;
        o.qp.hessian_known_convex = true; // the quasi-Newton declaration reaches the answer
        const KernelRun at = run_on(*p.model, o, true);
        expect_the_same_way(at, run_on(*p.model, o, false).r);
        EXPECT_EQ(at.r.status, SolveStatus::kOptimal);
        EXPECT_GT(at.main.asked, 1);
        for (const IterationRecord &row : at.r.history) {
            if (row.sqp->qp_second_order) {
                const auto &d = *row.diagnostics.sqp->qp_second_order_diagnostics;
                EXPECT_EQ(d.formulation, QpFormulation::kQuasiNewtonMixedLift);
                EXPECT_TRUE(d.hessian_declared_convex);
            }
        }

        o.advanced.max_lbfgs_full_memory_dimension = n - 1;
        const KernelRun above = run_on(*p.model, o, true);
        const KernelRun walk = run_on(*p.model, o, false);
        EXPECT_EQ(above.r.status, SolveStatus::kOptimal);
        EXPECT_GT(above.main.asked, 0);
        EXPECT_EQ(walk.r.status, SolveStatus::kOptimal);
        ASSERT_EQ(above.r.x.size(), walk.r.x.size());
        EXPECT_LE((above.r.x - walk.r.x).lpNorm<Eigen::Infinity>(), 1e-6);
    }
}

// The quasi-Newton dimension, and not the number of problem variables, decides whether the
// Hessian is kept as a matrix: x1 alone is within a limit of 1.
TEST(SqpQnKernel, TheLimitReadsTheQuasiNewtonDimension) {
    test_support::HsProblem p = make_hs(6);
    Hs6LinearX2Model model(p.model.get());
    SqpOptions o = qn_options();
    o.advanced.lbfgs_nonlinear_only = true;
    o.advanced.max_lbfgs_full_memory_dimension = 1; // the matrix is of x1 alone
    const KernelRun one = run_on(model, o, true);
    EXPECT_EQ(one.r.counters.diagnostics.qn_dimension, 1);
    EXPECT_GT(one.main.asked, 0);
    EXPECT_EQ(one.r.status, SolveStatus::kOptimal);
    EXPECT_NEAR(one.r.f, p.f_star, 1e-5);
    EXPECT_EQ(run_on(model, o, false).r.counters.diagnostics.qn_dimension, 1);
    // Here the masked matrix has a zero line for x2: semidefinite, and declared to be.
    o.advanced.max_lbfgs_full_memory_dimension = 2;
    const KernelRun two = run_on(model, o, true);
    EXPECT_EQ(two.r.counters.diagnostics.qn_dimension, 1);
    EXPECT_GT(two.main.asked, 0);
    EXPECT_EQ(two.r.status, SolveStatus::kOptimal);
    EXPECT_NEAR(two.r.f, p.f_star, 1e-5);
}

TEST(SqpQnKernel, ACorrectionHasTheMatrix) {
    test_support::HsProblem p = make_hs(26);
    const SqpOptions o = full_memory_options();
    const KernelRun k = run_on(*p.model, o, true);
    EXPECT_GE(k.corrections.asked, 2); // also after an update
    EXPECT_EQ(k.r.status, SolveStatus::kOptimal);
    expect_the_same_way(k, run_on(*p.model, o, false).r);
}

// The row is out of reach for several steps. A rung takes x0 to the edge of the region, and what x1
// then is depends on the matrix alone.
TEST(SqpQnKernel, ARungHasTheMatrix) {
    QpProblem q;
    q.H = SpMatRM(2, 2);
    q.H.insert(0, 0) = 2.0;
    q.H.insert(0, 1) = 1.0;
    q.H.insert(1, 1) = 3.0;
    q.g = (Vec(2) << 0.0, -0.3).finished();
    q.Ae = SpMatRM(0, 2);
    q.be = Vec(0);
    q.Ai = SpMatRM(1, 2);
    q.Ai.insert(0, 0) = -1.0; // x0 >= 6
    q.bi = Vec::Constant(1, -6.0);
    q.lower = Vec::Constant(2, -100.0);
    q.upper = Vec::Constant(2, 100.0);
    const test_support::QpAsNlpModel model(std::move(q), Vec::Zero(2));
    SqpOptions o = full_memory_options();
    o.trust_region_initial = 1.0;
    o.trust_region_max = 1.0;
    const KernelRun k = run_on(model, o, true);
    EXPECT_GE(k.rungs.asked, 3);
    EXPECT_EQ(k.r.status, SolveStatus::kOptimal);
    EXPECT_NEAR(k.r.x(0), 6.0, 1e-6);
    EXPECT_NEAR(k.r.x(1), -1.9, 1e-5);
    bool convex_rung = false;
    for (const IterationRecord &row : k.r.history) {
        if (!row.sqp->qp_second_order) {
            continue;
        }
        const QpSecondOrderDiagnostics &d = *row.diagnostics.sqp->qp_second_order_diagnostics;
        EXPECT_EQ(d.formulation, QpFormulation::kQuasiNewtonMixedLift);
        EXPECT_TRUE(d.hessian_declared_convex);
        if (*row.sqp->qp_second_order == QpSecondOrder::kConvex) {
            EXPECT_EQ(d.convexity_basis, std::optional(QpConvexityBasis::kStructural));
            convex_rung = true;
        }
    }
    EXPECT_TRUE(convex_rung);
    expect_the_same_way(k, run_on(model, o, false).r);
}

TEST(SqpQnKernel, APhaseIsTheKernelsToo) {
    InfeasibleCircleLineModel model;
    SqpOptions o = full_memory_options();
    o.advanced.restoration_curvature = SqpRestorationCurvature::kModel;
    const KernelRun k = run_on(model, o, true);
    EXPECT_EQ(k.r.status, SolveStatus::kInfeasible);
    ASSERT_FALSE(k.runs.empty());
    for (const auto &run : k.runs) {
        EXPECT_GE(run.main.asked, 1);
    }
    const double t = 1.0 / std::sqrt(2.0);
    EXPECT_NEAR(k.r.x(0), t, 1e-5);
    EXPECT_NEAR(k.r.x(1), t, 1e-5);
}

struct RestorationSecondOrderRows final : TraceSink {
    std::vector<IterationRecord> rows;
    void on_iter(const IterTraceEvent &e) override {
        if (e.record.sqp && e.record.sqp->depth > 0 && e.record.sqp->qp_second_order) {
            rows.push_back(e.record);
        }
    }
};

// A quasi-Newton answer on the kernel is declared convex and still labelled unverified: the
// declaration is not a proof, and its entries do not show it.
TEST(SqpQnKernel, QuasiNewtonAnswersAreDeclaredAndUnverified) {
    test_support::HsProblem p = make_hs(26);
    const Index n = p.model->n();
    for (const Index limit : {Index{0}, n}) {
        SCOPED_TRACE(limit);
        SqpOptions o = qn_options();
        o.advanced.max_lbfgs_full_memory_dimension = limit;
        const KernelRun k = run_on(*p.model, o, true);
        EXPECT_EQ(k.r.status, SolveStatus::kOptimal);
        EXPECT_GT(k.main.asked, 0);
        Index reported = 0;
        Index unverified = 0;
        for (const IterationRecord &row : k.r.history) {
            if (!row.sqp || !row.sqp->qp_second_order) {
                continue;
            }
            ++reported;
            const auto &d = *row.diagnostics.sqp->qp_second_order_diagnostics;
            EXPECT_TRUE(d.hessian_declared_convex);
            // A diagonal matrix without a negative entry is structurally convex at the start or
            // after a reset; one with off-diagonal entries has no structural basis and is
            // unverified. The declaration is separate and is true in both cases.
            switch (*row.sqp->qp_second_order) {
            case QpSecondOrder::kUnverified:
                ++unverified;
                break;
            case QpSecondOrder::kConvex:
                ASSERT_TRUE(d.convexity_basis.has_value());
                EXPECT_EQ(*d.convexity_basis, QpConvexityBasis::kStructural);
                break;
            case QpSecondOrder::kIndicated:
            case QpSecondOrder::kCertified:
                ADD_FAILURE() << "a declaration cannot indicate or certify convexity";
                break;
            }
        }
        EXPECT_GT(reported, 0);
        EXPECT_GT(unverified, 0);
    }
}

// Exact second derivatives keep the caller's word out of the kernel's declaration: without the
// word, and in a restoration phase even with it.
TEST(SqpQnKernel, ExactAnswersAreNotDeclared) {
    test_support::HsProblem p = make_hs(10);
    SqpOptions plain;
    plain.trust_region_initial = 10.0;
    const KernelRun exact = run_on(*p.model, plain, true);
    EXPECT_EQ(exact.r.status, SolveStatus::kOptimal);
    Index reported = 0;
    for (const IterationRecord &row : exact.r.history) {
        if (!row.sqp || !row.sqp->qp_second_order) {
            continue;
        }
        ++reported;
        EXPECT_FALSE(row.diagnostics.sqp->qp_second_order_diagnostics->hessian_declared_convex);
    }
    EXPECT_GT(reported, 0);

    InfeasibleCircleLineModel model;
    SqpOptions declared;
    declared.hessian_mode = SqpHessianMode::kExact;
    declared.qp.hessian_known_convex = true;
    declared.advanced.restoration_curvature = SqpRestorationCurvature::kModel;
    RestorationSecondOrderRows phase_rows;
    const KernelRun phase = run_on(model, declared, true, &phase_rows);
    EXPECT_EQ(phase.r.status, SolveStatus::kInfeasible);
    ASSERT_FALSE(phase.runs.empty());
    Index outer_reports = 0;
    for (const IterationRecord &row : phase.r.history) {
        if (!row.sqp || !row.sqp->qp_second_order) {
            continue;
        }
        ++outer_reports;
        EXPECT_TRUE(row.diagnostics.sqp->qp_second_order_diagnostics->hessian_declared_convex);
    }
    EXPECT_GT(outer_reports, 0);
    ASSERT_FALSE(phase_rows.rows.empty());
    for (const IterationRecord &row : phase_rows.rows) {
        EXPECT_FALSE(row.diagnostics.sqp->qp_second_order_diagnostics->hessian_declared_convex);
    }
}

#endif // HVEN_HAS_QP_KERNEL

// ===========================================================================
// The warm-start probe
// ===========================================================================

TEST(SqpQnWarmStart, TheProbeMakesNoHessianCallAndMatchesTheQnStructure) {
    test_support::HsProblem p = make_hs(76);
    HessCountingModel model(p.model.get());
    SqpSolver driver(with_sqp_walk(qn_options()));
    const SqpResult first = driver.solve(hven::detail::problem_ref(model), (model).start_point());
    ASSERT_EQ(first.status, SolveStatus::kOptimal);
    ASSERT_TRUE(SqpWarmAccess::state(first.sqp_warm_start).valid);
    ASSERT_NE(SqpWarmAccess::state(first.sqp_warm_start).structure_hash, 0u);
    const Index calls_before = model.n_hess;
    const SqpResult second =
        driver.solve(hven::detail::problem_ref(model), model.start_point(), first.sqp_warm_start);
    ASSERT_EQ(second.status, SolveStatus::kOptimal);
    EXPECT_EQ(model.n_hess - calls_before, 1) << "only the lay walk: the probe made no call";
    EXPECT_EQ(second.counters.diagnostics.eval_hess_calls, 0);
    EXPECT_GE(static_cast<int>(second.counters.start_level_used),
              static_cast<int>(StartLevel::kWarm))
        << "the probe's hash is the QN solve's own structure";
    // An exact-mode warm start describes a different structure: degraded, never thrown.
    SqpSolver exact(with_sqp_walk());
    const SqpResult ex = exact.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    ASSERT_EQ(ex.status, SolveStatus::kOptimal);
    const SqpResult cross = driver.solve(hven::detail::problem_ref(*p.model),
                                         p.model->start_point(), ex.sqp_warm_start);
    EXPECT_EQ(cross.status, SolveStatus::kOptimal);
    EXPECT_EQ(cross.counters.start_level_used, StartLevel::kSeeded);
}

// ===========================================================================
// The bridge
// ===========================================================================

detail::LbfgsDamped trained_qn(int n, std::mt19937 &g) {
    detail::LbfgsDamped qn(n, 1.5);
    std::normal_distribution<double> nd;
    Eigen::MatrixXd A = Eigen::MatrixXd::Random(n, n);
    const Eigen::MatrixXd Hs = A * A.transpose() + Eigen::MatrixXd::Identity(n, n);
    for (int k = 0; k < 6; ++k) {
        Vec s(n);
        for (int i = 0; i < n; ++i) {
            s(i) = nd(g);
        }
        (void)qn.update(s, Hs * s, 1.0);
    }
    return qn;
}

QpProblem small_qp(int n) {
    QpProblem qp;
    qp.H = SpMatRM(n, n);
    qp.g = Vec::LinSpaced(n, -1.0, 1.0);
    qp.lower = Vec::Constant(n, -2.0);
    qp.upper = Vec::Constant(n, 2.0);
    qp.lower(0) = 0.25; // p_ref != 0 on one coordinate
    qp.upper(0) = 1.0;
    std::vector<Eigen::Triplet<double>> t;
    for (int j = 0; j < n; ++j) {
        t.emplace_back(0, j, 1.0);
    }
    qp.Ae = SpMatRM(1, n);
    qp.Ae.setFromTriplets(t.begin(), t.end());
    qp.Ae.makeCompressed();
    qp.be = Vec::Constant(1, 0.5);
    t.clear();
    t.emplace_back(0, 1, 1.0);
    t.emplace_back(0, 2, -1.0);
    qp.Ai = SpMatRM(1, n);
    qp.Ai.setFromTriplets(t.begin(), t.end());
    qp.Ai.makeCompressed();
    qp.bi = Vec::Constant(1, 0.7);
    return qp;
}

bool same_bytes(const Vec &a, const Vec &b) {
    return a.size() == b.size() &&
           std::memcmp(a.data(), b.data(), static_cast<std::size_t>(a.size()) * sizeof(double)) ==
               0;
}

bool same_sparse(const SpMatRM &a, const SpMatRM &b) {
    return a.nonZeros() == b.nonZeros() && a.rows() == b.rows() && a.cols() == b.cols() &&
           std::memcmp(a.valuePtr(), b.valuePtr(),
                       static_cast<std::size_t>(a.nonZeros()) * sizeof(double)) == 0 &&
           std::equal(a.innerIndexPtr(), a.innerIndexPtr() + a.nonZeros(), b.innerIndexPtr());
}

TEST(SqpQnBridge, AVariantIsAFreshLiftByteForByte) {
    std::mt19937 g(7);
    const int n = 6;
    const detail::LbfgsDamped qn = trained_qn(n, g);
    ASSERT_GT(qn.pairs(), 0);
    const QpProblem qp = small_qp(n);
    const detail::MixedLift base(qp, n, qn.mixed_lift());
    QpProblem variant = qp;
    variant.g(2) += 0.375;
    variant.be(0) = -0.125;
    variant.bi(0) = 0.0625;
    const QpProblem a = base.lift_variant(variant);
    const QpProblem b = detail::MixedLift(variant, n, qn.mixed_lift()).problem();
    EXPECT_TRUE(same_bytes(a.g, b.g));
    EXPECT_TRUE(same_bytes(a.be, b.be));
    EXPECT_TRUE(same_bytes(a.bi, b.bi));
    EXPECT_TRUE(same_bytes(a.lower, b.lower));
    EXPECT_TRUE(same_bytes(a.upper, b.upper));
    EXPECT_TRUE(same_sparse(a.H, b.H));
    EXPECT_TRUE(same_sparse(a.Ae, b.Ae));
    EXPECT_TRUE(same_sparse(a.Ai, b.Ai));
    QpProblem wrong = qp;
    wrong.be = Vec::Zero(2);
    EXPECT_THROW((void)base.lift_variant(wrong), std::invalid_argument);
}

TEST(SqpQnBridge, TheCacheServesTheSameLiftAndPredictedDecreaseReadsB) {
    std::mt19937 g(11);
    const int n = 6;
    const detail::LbfgsDamped qn = trained_qn(n, g);
    detail::QnLiftBridge bridge(qn, n);
    const QpProblem qp = small_qp(n);
    const QpProblem first = bridge.lift_of(qp);
    const QpProblem again = bridge.lift_of(qp);
    EXPECT_TRUE(same_bytes(first.g, again.g));
    EXPECT_TRUE(same_sparse(first.H, again.H));
    const detail::QnLiftBridge::Tally t = bridge.take_tally();
    EXPECT_EQ(t.lift_rank_peak, qn.mixed_lift().u_plus.cols() + qn.mixed_lift().v.cols());
    // -(g^T p + 1/2 p^T B p) with the dense B.
    Eigen::MatrixXd B(n, n);
    for (int j = 0; j < n; ++j) {
        B.col(j) = qn.apply(Vec::Unit(n, j));
    }
    const Vec p = Vec::LinSpaced(n, 0.3, -0.2);
    EXPECT_NEAR(bridge.predicted_decrease(qp, p), -(qp.g.dot(p) + 0.5 * p.dot(B * p)), 1e-12);
    // A walk solve through the bridge returns the unlifted sizes.
    const QpEngine engine(QpOptions{}, 0, hven::linear::DensePolicy::kNever,
                          hven::detail::QpExperimental{});
    QpSolveOverrides ov;
    ov.trust_region_radius = 1.0;
    const QpSolution qs = bridge.solve(engine, qp, ov);
    ASSERT_EQ(qs.status, QpStatus::kOptimal);
    EXPECT_EQ(qs.x.size(), n);
    EXPECT_EQ(qs.z.size(), n);
    EXPECT_EQ(qs.lambda_e.size(), qp.me());
    EXPECT_EQ(qs.bound_state.size(), static_cast<std::size_t>(n));
    EXPECT_EQ(qs.tr_active.size(), static_cast<std::size_t>(n));
}

// A limited-memory model has no dense scalar block; its scalar Hessian is the diagonal alone.
TEST(SqpQnBridge, ALimitedMemoryScalarHessianHasOneEntryPerVariable) {
    constexpr Index n = 5000;
    detail::LbfgsDamped qn(n, 1.5);
    Vec s = Vec::Zero(n);
    Vec y = Vec::Zero(n);
    s(0) = 1.0;
    s(1) = 0.5;
    y(0) = 2.0;
    y(1) = 3.0;
    ASSERT_EQ(qn.update(s, y, 1.0), detail::UpdateOutcome::kUpdated);
    detail::QnLiftBridge bridge(qn, n);
    const QpProblem qp = small_qp(n);
    const QpProblem &scalar = bridge.with_scalar_hessian(qp);
    EXPECT_EQ(scalar.H.rows(), n);
    EXPECT_EQ(scalar.H.cols(), n);
    EXPECT_EQ(scalar.H.nonZeros(), n);
}

// The second-order report (spec r6 6.6): the bridge marks every engine's report with
// the lifted formulation (the matrix and the structural test are the LIFTED QP's), and the
// engine's own ledger record reads kAsPosed (an engine cannot know that its caller lifted the
// problem). The SSN tier's deferred certification keeps the mark through finish.
TEST(SqpQnBridge, EveryBridgedReportIsMarkedLiftedAndTheEnginesLedgerReadsAsPosed) {
    std::mt19937 g(11);
    const int n = 6;
    const detail::LbfgsDamped qn = trained_qn(n, g);
    detail::QnLiftBridge bridge(qn, n);
    const QpProblem qp = small_qp(n);
    QpOptions qo;
    qo.hessian_known_convex = true; // as the driver sets it under kLbfgsDamped
    QpSolveOverrides ov;
    ov.trust_region_radius = 1.0;

    // The walk, then face refinement on its answer.
    QpEngine engine(qo, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{});
    Ledger walk_ledger;
    engine.attach_ledger(&walk_ledger, "s0-walk");
    const QpSolution qs = bridge.solve(engine, qp, ov);
    ASSERT_EQ(qs.status, QpStatus::kOptimal);
    EXPECT_EQ(qs.second_order.diagnostics.formulation, QpFormulation::kQuasiNewtonMixedLift);
    EXPECT_TRUE(qs.second_order.diagnostics.hessian_declared_convex);
    EXPECT_NE(qs.second_order.value, QpSecondOrder::kCertified);
    ASSERT_EQ(walk_ledger.records().size(), 1U);
    const SolveRecord &wrec = walk_ledger.records().back();
    ASSERT_TRUE(wrec.second_order_diagnostics.has_value());
    EXPECT_EQ(wrec.second_order, std::optional<QpSecondOrder>(qs.second_order.value));
    EXPECT_EQ(wrec.second_order_diagnostics->formulation, QpFormulation::kAsPosed);
    QpSolution refined;
    (void)bridge.refine_on_face(engine, qp, qs, ov, refined);
    EXPECT_EQ(refined.second_order.diagnostics.formulation, QpFormulation::kQuasiNewtonMixedLift);

    // The SSN tier, deferred then finished: the mark survives finish (both outcomes keep it).
    detail::SsnEngine ssn(qo, 0, hven::linear::DensePolicy::kNever);
    detail::SsnOptions sopts;
    sopts.safeguards = detail::SsnSafeguards::kFull;
    sopts.defer_certification = true;
    detail::SsnResult sr;
    bridge.solve(ssn, qp, detail::SsnStart{}, sopts, ov, &sr);
    ASSERT_EQ(sr.status, QpStatus::kOptimal);
    ASSERT_TRUE(sr.certification_deferred);
    EXPECT_EQ(sr.second_order.diagnostics.formulation, QpFormulation::kQuasiNewtonMixedLift);
    (void)ssn.finish_deferred_certification(&sr);
    EXPECT_EQ(sr.second_order.diagnostics.formulation, QpFormulation::kQuasiNewtonMixedLift);
    EXPECT_TRUE(sr.second_order.diagnostics.hessian_declared_convex);

    // The interior tier: the engine's ledger record reads kAsPosed, the bridged result is lifted.
    detail::IpqpEngine ipqp(qo);
    Ledger ipqp_ledger;
    ipqp.attach_ledger(&ipqp_ledger, "s0-ipqp");
    const detail::IpqpResult ir = bridge.solve(ipqp, qp, nullptr, IpqpOptions{}, ov);
    EXPECT_EQ(ir.second_order.diagnostics.formulation, QpFormulation::kQuasiNewtonMixedLift);
    ASSERT_EQ(ir.status, QpStatus::kOptimal); // MEASURED (MKL, Release)
    ASSERT_EQ(ipqp_ledger.records().size(), 1U);
    const SolveRecord &irec = ipqp_ledger.records().back();
    ASSERT_TRUE(irec.second_order_diagnostics.has_value());
    EXPECT_EQ(irec.second_order, std::optional<QpSecondOrder>(ir.second_order.value));
    EXPECT_EQ(irec.second_order_diagnostics->formulation, QpFormulation::kAsPosed);
}

// ===========================================================================
// The second-order report on SQP records (spec r6 6.7, 6.8)
// ===========================================================================

std::array<Index, 4> counted_labels(const SqpCounters &c) {
    return {c.diagnostics.qp_second_order_certified, c.diagnostics.qp_second_order_convex,
            c.diagnostics.qp_second_order_indicated, c.diagnostics.qp_second_order_unverified};
}

std::array<Index, 4> history_labels(const std::vector<IterationRecord> &h) {
    std::array<Index, 4> n{};
    for (const IterationRecord &r : h) {
        if (r.sqp && r.sqp->qp_second_order) {
            ++n[static_cast<std::size_t>(*r.sqp->qp_second_order)];
        }
    }
    return n;
}

// Every `iter` line of a JSON-lines trace, at every depth, counted by its label's spelling.
std::array<Index, 4> trace_labels(const std::string &trace) {
    static const char *const kSpelled[4] = {"certified", "convex", "indicated", "unverified"};
    std::array<Index, 4> n{};
    std::istringstream in(trace);
    std::string line;
    while (std::getline(in, line)) {
        if (line.find("\"ev\":\"iter\"") == std::string::npos) {
            continue;
        }
        for (std::size_t k = 0; k < 4; ++k) {
            if (line.find(std::string("\"qp_second_order\":\"") + kSpelled[k] + "\"") !=
                std::string::npos) {
                ++n[k];
            }
        }
    }
    return n;
}

// Identity 7 and the next-record placement on every record of one solve's history.
void expect_records_carry_the_report(const SqpResult &sol) {
    ASSERT_FALSE(sol.history.empty());
    EXPECT_FALSE(sol.history.front().sqp->qp_second_order.has_value()) << "a first record";
    for (std::size_t k = 0; k < sol.history.size(); ++k) {
        SCOPED_TRACE("record " + std::to_string(k));
        const IterationRecord &r = sol.history[k];
        ASSERT_TRUE(r.sqp.has_value());
        ASSERT_TRUE(r.diagnostics.sqp.has_value());
        EXPECT_TRUE(detail::qp_second_order_row_identities_hold(
            r.sqp->qp_solved, r.sqp->qp_inexact_reason, r.sqp->qp_second_order,
            r.diagnostics.sqp->qp_second_order_diagnostics));
        if (r.sqp->qp_second_order) {
            EXPECT_TRUE(r.sqp->qp_status.has_value());
        }
    }
}

// (I-own) before any fold and (I-folded) after it: the depth-0 counters equal the label counts
// of the trace's `iter` lines at both depths (the sub-driver writes to the parent's sink), and a
// solve's own history is part of that count. The fixture enters restoration (premise asserted).
// In quasi-Newton mode every report is about the lifted QP and declared convex; kConvex
// occurs only on the structural basis. The exact mode reads kAsPosed, not declared.
TEST(SqpQpSecondOrder, RestorationFoldsTheCountersAndTheTraceCountsBothDepths) {
    for (const bool qn : {false, true}) {
        SCOPED_TRACE(qn ? "kLbfgsDamped" : "exact");
        InfeasibleCircleLineModel model;
        SqpOptions o = qn ? qn_options() : SqpOptions{};
        o.common.max_iterations = 200;
        o.advanced.restoration_curvature = SqpRestorationCurvature::kModel;
        SqpSolver driver(o);
        std::ostringstream os;
        JsonLinesTraceSink sink(os);
        driver.attach_trace(&sink);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), model.start_point());
        ASSERT_GE(sol.counters.restoration_entries, 1) << "fixture premise";
        expect_records_carry_the_report(sol);
        EXPECT_EQ(counted_labels(sol.counters), trace_labels(os.str()));
        const std::array<Index, 4> own = history_labels(sol.history);
        for (std::size_t k = 0; k < 4; ++k) {
            EXPECT_LE(own[k], counted_labels(sol.counters)[k]);
        }
        EXPECT_EQ(sol.counters.diagnostics.qp_second_order_certified, 0);
        for (const IterationRecord &r : sol.history) {
            if (!r.diagnostics.sqp->qp_second_order_diagnostics) {
                continue;
            }
            const QpSecondOrderDiagnostics &d = *r.diagnostics.sqp->qp_second_order_diagnostics;
            EXPECT_EQ(d.formulation,
                      qn ? QpFormulation::kQuasiNewtonMixedLift : QpFormulation::kAsPosed);
            EXPECT_EQ(d.hessian_declared_convex, qn);
            if (*r.sqp->qp_second_order == QpSecondOrder::kConvex) {
                EXPECT_EQ(d.convexity_basis, std::optional(QpConvexityBasis::kStructural));
            }
        }
    }
}

// Across the three QP modes on an HS problem: the same rules, and a depth-0-only solve's
// counters equal its own history's counts (I-own).
TEST(SqpQpSecondOrder, QuasiNewtonReportsAreLiftedAndDeclaredUnderEveryQpMode) {
    for (const QpMode mode : {QpMode::kWalk, QpMode::kSsn, QpMode::kIpqp}) {
        for (const bool qn : {false, true}) {
            SCOPED_TRACE(std::to_string(static_cast<int>(mode)) + (qn ? " qn" : " exact"));
            test_support::HsProblem hs = make_hs(43);
            SqpOptions o = qn ? qn_options() : SqpOptions{};
            o.qp_mode = mode;
            SqpSolver driver(with_sqp_walk(o));
            const SqpResult sol =
                driver.solve(hven::detail::problem_ref(*hs.model), hs.model->start_point());
            expect_records_carry_the_report(sol);
            Index reported = 0;
            for (const IterationRecord &r : sol.history) {
                if (!r.sqp->qp_second_order) {
                    continue;
                }
                ++reported;
                const QpSecondOrderDiagnostics &d = *r.diagnostics.sqp->qp_second_order_diagnostics;
                EXPECT_EQ(d.formulation,
                          qn ? QpFormulation::kQuasiNewtonMixedLift : QpFormulation::kAsPosed);
                EXPECT_EQ(d.hessian_declared_convex, qn);
                EXPECT_NE(*r.sqp->qp_second_order, QpSecondOrder::kCertified);
            }
            EXPECT_GT(reported, 0);
            if (sol.counters.restoration_entries == 0) {
                EXPECT_EQ(counted_labels(sol.counters), history_labels(sol.history));
            }
        }
    }
}

} // namespace
} // namespace hven

HVEN_SUPPRESS_DEPRECATED_END
