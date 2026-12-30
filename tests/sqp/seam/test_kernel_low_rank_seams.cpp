// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The low-rank Hessian's seams on the active-set kernel adapter: the hook on the input, a changed
// low-rank part that starts warm from the kept labels, and the whole reduced Hessian a damped
// Hessian asks for. Compiled only into hven_sqp_seam_tests.

#include <algorithm>
#include <cstddef>
#include <limits>
#include <span>
#include <utility>
#include <vector>

#include <Eigen/Dense>
#include <gtest/gtest.h>

#include <hven/detail/linear/fault_injection.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/qp/kernel/feasibility_kernel.h>
#include <hven/detail/qp/kernel/kernel_problem.h>
#include <hven/detail/sqp/kernel_qp_adapter.h>
#include <hven/detail/sqp/kernel_qp_adapter_seam.h>
#include <hven/detail/sqp/ladder_testing.h>
#include <hven/detail/sqp/quasi_newton/lbfgs_damped.h>
#include <hven/detail/sqp/quasi_newton/mixed_lift.h>
#include <hven/detail/sqp/quasi_newton/qn_lift_bridge.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/experimental/options.h>
#include <hven/solver/solve_result.h>
#include <hven/sqp/sqp_solver.h>
#include <hven/sqp/sqp_solver_types.h>

#include "model/support/hs_problems.h"
#include "sqp/support/two_variable_models.h"

namespace {

using namespace hven;
using namespace hven::detail;
using Seam = hven::detail::testing::KernelQpAdapterSeam;
using Ladder = hven::detail::testing::SqpLadderSeam;

constexpr Index kN = 3;

Eigen::MatrixXd S_from(const MixedLiftData &d, Index nb) {
    Eigen::MatrixXd s = Eigen::MatrixXd::Zero(nb, nb);
    s.diagonal().setConstant(d.sigma);
    return s;
}

LowRankHessian low_rank_of(const MixedLiftData &d, Index nb) {
    return LowRankHessian{nb, d.u_plus, d.theta_plus, d.v};
}

void set_hessian(QpProblem &qp, const Eigen::MatrixXd &b) {
    std::vector<Eigen::Triplet<double>> t;
    for (Index i = 0; i < b.rows(); ++i) {
        for (Index j = i; j < b.cols(); ++j) {
            if (b(i, j) != 0.0) {
                t.emplace_back(static_cast<int>(i), static_cast<int>(j), b(i, j));
            }
        }
    }
    qp.H = SpMatRM(qp.n(), qp.n());
    qp.H.setFromTriplets(t.begin(), t.end());
    qp.H.makeCompressed();
}

// Fixed lift data on three variables; the first p columns of u and the first q of v are used.
MixedLiftData fixed_lift(Index p, Index q) {
    Eigen::MatrixXd u(kN, 2);
    u << 0.4, -0.1, 0.3, 0.5, -0.2, 0.2;
    Eigen::VectorXd theta(2);
    theta << 2.0, 1.5;
    Eigen::MatrixXd v(kN, 2);
    v << 0.15, 0.05, -0.1, 0.1, 0.05, -0.15;
    MixedLiftData d;
    d.sigma = 3.0;
    d.u_plus = u.leftCols(p);
    d.theta_plus = theta.head(p);
    d.v = v.leftCols(q);
    d.kappa_plus.resize(p);
    for (Index k = 0; k < p; ++k) {
        d.kappa_plus(k) = 2.0 * d.u_plus.col(k).lpNorm<1>();
    }
    d.kappa_v.resize(q);
    for (Index k = 0; k < q; ++k) {
        d.kappa_v(k) = 2.0 * d.v.col(k).lpNorm<1>();
    }
    return d;
}

QpProblem base_qp() {
    QpProblem qp;
    qp.g = Vec(kN);
    qp.g << 1.0, -1.5, 0.5;
    qp.lower = Vec::Constant(kN, -2.0);
    qp.upper = Vec::Constant(kN, 2.0);
    qp.Ae = SpMatRM(1, kN);
    qp.Ae.insert(0, 0) = 1.0;
    qp.Ae.insert(0, 1) = -1.0;
    qp.Ae.insert(0, 2) = 0.5;
    qp.Ae.makeCompressed();
    qp.be = Vec::Zero(1);
    qp.Ai = SpMatRM(1, kN);
    qp.Ai.insert(0, 0) = 1.0;
    qp.Ai.insert(0, 1) = 1.0;
    qp.Ai.insert(0, 2) = 1.0;
    qp.Ai.makeCompressed();
    qp.bi = Vec::Constant(1, 1.0);
    return qp;
}

QpProblem scalar_qp(const MixedLiftData &d) {
    QpProblem qp = base_qp();
    set_hessian(qp, S_from(d, kN));
    return qp;
}

SqpOptions damped_options(Index full_memory_limit = 0) {
    SqpOptions o;
    o.hessian_mode = SqpHessianMode::kLbfgsDamped;
    o.common.max_iterations = 300;
    o.common.verbosity = Verbosity::kSilent;
    o.trust_region_initial = 10.0;
    o.advanced.max_lbfgs_full_memory_dimension = full_memory_limit;
    o.experimental.set<hven::experimental::SqpActiveSetKernel>(true);
    return o;
}

SqpOptions exact_options() {
    SqpOptions o;
    o.common.max_iterations = 300;
    o.common.verbosity = Verbosity::kSilent;
    o.trust_region_initial = 10.0;
    o.experimental.set<hven::experimental::SqpActiveSetKernel>(true);
    return o;
}

// A quasi-Newton model whose mixed-lift data the test edits directly.
class LiftDataModel final : public QnModel {
  public:
    LiftDataModel() {
        data_.sigma = 1.0;
        data_.u_plus = Eigen::MatrixXd::Zero(kN, 1);
        data_.u_plus(0, 0) = 1.0;
        data_.theta_plus = Vec::Constant(1, 1.0);
        data_.v = Eigen::MatrixXd::Zero(kN, 1);
        data_.v(0, 0) = 0.5;
    }

    int dimension() const override { return kN; }
    int pairs() const override { return 1; }
    double sigma() const override { return data_.sigma; }
    const LbfgsDampedCounters &counters() const override { return counters_; }
    UpdateOutcome update(const Eigen::VectorXd &, const Eigen::VectorXd &, double) override {
        return UpdateOutcome::kUpdated;
    }
    Eigen::VectorXd apply(const Eigen::VectorXd &v) const override { return v; }
    void reset(ResetReason) override {}
    bool positive_definite() const override { return true; }
    const MixedLiftData &mixed_lift() const override { return data_; }
    MixedLiftData &data() { return data_; }

  private:
    MixedLiftData data_;
    LbfgsDampedCounters counters_;
};

HVEN_SUPPRESS_DEPRECATED_BEGIN

// A separable strictly convex quadratic whose minimizer is known: variables below `interior`
// are strictly between the bounds at target(i), the rest at target 0. Weights alternate so a
// first pair is not parallel to its step.
class SeparableBox final : public NlpModel {
  public:
    SeparableBox(Index n, Index interior, double lower, double upper)
        : n_(n), interior_(interior), lower_(Vec::Constant(n, lower)),
          upper_(Vec::Constant(n, upper)) {}

    Index n() const override { return n_; }
    Index me() const override { return 0; }
    Index mi() const override { return 0; }
    bool has_hessian() const override { return false; }

    double eval_f(const Vec &x) const override {
        double f = 0.0;
        for (Index i = 0; i < n_; ++i) {
            const double d = x(i) - target(i);
            f += 0.5 * weight(i) * d * d;
        }
        return f;
    }

    Vec eval_grad(const Vec &x) const override {
        Vec g(n_);
        for (Index i = 0; i < n_; ++i) {
            g(i) = weight(i) * (x(i) - target(i));
        }
        return g;
    }

    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }

    SpMatRM eval_hess(const Vec &, double, const Vec &, const Vec &) const override {
        return SpMatRM(n_, n_);
    }

    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, n_);
    }

    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, n_);
    }

    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return Vec::Zero(n_); }

    Vec solution() const {
        Vec x = Vec::Zero(n_);
        for (Index i = 0; i < interior_; ++i) {
            x(i) = target(i);
        }
        return x;
    }

  private:
    double target(Index i) const {
        return i < interior_
                   ? 0.1 + 0.1 * static_cast<double>(i + 1) / static_cast<double>(interior_)
                   : 0.0;
    }
    double weight(Index i) const { return i % 2 == 0 ? 1.0 : 2.0; }

    Index n_;
    Index interior_;
    Vec lower_;
    Vec upper_;
};

HVEN_SUPPRESS_DEPRECATED_END

class KernelLowRankSeams : public ::testing::Test {
  protected:
    void SetUp() override { reset(); }
    void TearDown() override { reset(); }
    static void reset() {
        Seam::reset();
        Ladder::reset();
    }
};

// A changed low-rank part starts warm from the kept labels, and gives the answer of a fresh
// adapter.
TEST_F(KernelLowRankSeams, AChangedLowRankPartStartsWarmAndAgreesWithAFreshAdapter) {
    const MixedLiftData d1 = fixed_lift(1, 1);
    const MixedLiftData d2 = fixed_lift(2, 2);
    const QpProblem qp1 = scalar_qp(d1);
    const QpProblem qp2 = scalar_qp(d2);
    const LowRankHessian lr1 = low_rank_of(d1, kN);
    const LowRankHessian lr2 = low_rank_of(d2, kN);

    KernelQpAdapter adapter{QpOptions{}};
    const KernelQpAnswer first = adapter.solve({.qp = qp1, .low_rank = &lr1});
    ASSERT_TRUE(first.usable()) << to_string(first.refusal);
    const Index warm = adapter.counters().warm;
    const KernelQpAnswer second =
        adapter.solve({.qp = qp2, .seed = &first.solution, .low_rank = &lr2});
    ASSERT_TRUE(second.usable()) << to_string(second.refusal);
    EXPECT_EQ(second.start, kernel::StartKind::kWarm);
    EXPECT_EQ(adapter.counters().warm, warm + 1);

    KernelQpAdapter fresh{QpOptions{}};
    const KernelQpAnswer answer = fresh.solve({.qp = qp2, .low_rank = &lr2});
    ASSERT_TRUE(answer.usable()) << to_string(answer.refusal);
    ASSERT_EQ(second.solution.x.size(), answer.solution.x.size());
    ASSERT_EQ(second.solution.x.size(), kN);
    EXPECT_LE((second.solution.x - answer.solution.x).cwiseAbs().maxCoeff(), 1e-9);
}

// What goes wrong without the adapter passing the low-rank part: every input would have n columns
// and no input would carry a low-rank part.
TEST_F(KernelLowRankSeams, TheKernelGetsTheLowRankPart) {
    const test_support::HsProblem p = test_support::make_hs(26);
    const Index n = p.model->n();
    struct Record {
        Index columns;
        Index low_vars;
        Index low_p;
        Index low_q;
    };
    std::vector<Record> inputs;
    Seam::on_input = [&](const kernel::KernelInput &in) {
        const cert::LowRankView &lr = in.hessian.low_rank;
        inputs.push_back({in.a.cols, lr.vars, lr.p, lr.q});
    };

    SqpSolver driver(damped_options());
    const SqpResult sol = driver.solve(detail::problem_ref(*p.model), p.model->start_point());
    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    ASSERT_GT(sol.counters.qn_updates, 0);
    ASSERT_FALSE(inputs.empty());
    bool low_seen = false;
    for (const Record &r : inputs) {
        EXPECT_EQ(r.columns, n);
        low_seen = low_seen || r.low_p + r.low_q > 0;
        EXPECT_GE(r.low_vars, 0);
        EXPECT_LE(r.low_vars, n);
    }
    EXPECT_TRUE(low_seen);

    inputs.clear();
    SqpSolver full(damped_options(n));
    const SqpResult full_sol = full.solve(detail::problem_ref(*p.model), p.model->start_point());
    ASSERT_EQ(full_sol.status, SolveStatus::kOptimal);
    ASSERT_FALSE(inputs.empty());
    for (const Record &r : inputs) {
        EXPECT_EQ(r.columns, n);
    }
}

// A quasi-Newton solve of a large separable problem must keep the Hessian sparse and low-rank; a
// dense Hessian would bring n by n entries through the adapter.
TEST_F(KernelLowRankSeams, TheQuasiNewtonHessianHasSparseAndLowRankParts) {
    constexpr Index n = 5000;
    const SeparableBox model(n, 2, 0.0, 1.0);
    struct Record {
        Index columns;
        Index sparse_entries;
        Index low_vars;
        Index low_p;
        Index low_q;
    };
    std::vector<Record> inputs;
    Seam::on_input = [&](const kernel::KernelInput &in) {
        Index entries = 0;
        if (in.hessian.outer != nullptr) {
            for (Index i = 0; i < in.hessian.n; ++i) {
                entries += in.hessian.outer[i + 1] - in.hessian.outer[i];
            }
        }
        const cert::LowRankView &lr = in.hessian.low_rank;
        inputs.push_back({in.a.cols, entries, lr.vars, lr.p, lr.q});
    };

    SqpOptions o;
    o.hessian_mode = SqpHessianMode::kLbfgsDamped;
    o.common.max_iterations = 50;
    o.common.verbosity = Verbosity::kSilent;
    o.trust_region_initial = 10.0;
    o.experimental.set<hven::experimental::SqpActiveSetKernel>(true);
    SqpSolver driver(o);
    const SqpResult sol = driver.solve(detail::problem_ref(model), model.start_point());
    ASSERT_EQ(sol.status, SolveStatus::kOptimal) << to_string(sol.status);
    EXPECT_LE(sol.iterations, 20);
    ASSERT_EQ(sol.x.size(), n);
    EXPECT_LE((sol.x - model.solution()).lpNorm<Eigen::Infinity>(), 1e-6);
    ASSERT_FALSE(inputs.empty());
    bool low = false;
    for (const Record &r : inputs) {
        EXPECT_EQ(r.columns, n);
        EXPECT_LE(r.sparse_entries, n);
        const Index low_entries = r.low_vars * (r.low_p + r.low_q);
        if (low_entries > 0) {
            low = true;
        }
        EXPECT_LE(low_entries, n * (r.low_p + r.low_q));
    }
    EXPECT_TRUE(low);
}

// 50 variables strictly between their bounds at the solution with a superbasic limit of 40: more
// superbasics than the limit. The kernel ends kSizeLimit, and the SQP solve reports
// numerical_error without calling the point optimal. Its failed-subproblem step is off.
TEST_F(KernelLowRankSeams, MoreSuperbasicsThanTheLimitAreNotOptimal) {
    constexpr Index n = 50;
    const SeparableBox model(n, n, -10.0, 10.0);
    Seam::on_options = [](kernel::KernelOptions &o) { o.superbasic_limit = 40; };
    SqpOptions o;
    o.hessian_mode = SqpHessianMode::kLbfgsDamped;
    o.common.max_iterations = 10;
    o.common.verbosity = Verbosity::kSilent;
    o.trust_region_initial = 10.0;
    o.advanced.qp_failure_step = false;
    o.experimental.set<hven::experimental::SqpActiveSetKernel>(true);
    SqpSolver driver(o);
    const SqpResult sol = driver.solve(detail::problem_ref(model), model.start_point());
    EXPECT_EQ(sol.status, SolveStatus::kNumericalError) << to_string(sol.status);
    EXPECT_NE(sol.status, SolveStatus::kOptimal);
    EXPECT_LE(sol.iterations, 10);
}

// 1100 variables strictly between their bounds at the solution, with the default superbasic limit
// (3000): kOptimal at the known solution, and every subproblem asked got an answer.
TEST_F(KernelLowRankSeams, MoreThanOneThousandSuperbasicsAreOptimal) {
    constexpr Index n = 1100;
    const SeparableBox model(n, n, -10.0, 10.0);
    SqpSolver driver(damped_options());
    const SqpResult sol = driver.solve(detail::problem_ref(model), model.start_point());
    ASSERT_EQ(sol.status, SolveStatus::kOptimal) << to_string(sol.status);
    ASSERT_EQ(sol.x.size(), n);
    EXPECT_LE((sol.x - model.solution()).lpNorm<Eigen::Infinity>(), 1e-6);
    const MainKernelCounts &k = SqpSolverAccess::impl(driver).kernel_counts();
    EXPECT_GT(k.asked, 0);
    EXPECT_EQ(k.asked, k.optimal);
}

// What goes wrong without expect_definite following the damped Hessian: the reduced Hessian would
// not be tried whole at once, and if exact second derivatives asked too their starts_whole would
// not be 0.
TEST_F(KernelLowRankSeams, ADampedHessianIsFactoredWhole) {
    const test_support::HsProblem p = test_support::make_hs(26);
    Index whole = 0;
    Index refused = 0;
    Seam::on_result = [&](int, kernel::KernelResult &r) {
        whole += r.reduced.starts_whole;
        refused += r.reduced.starts_whole_refused;
    };
    SqpSolver driver(damped_options());
    const SqpResult damped = driver.solve(detail::problem_ref(*p.model), p.model->start_point());
    ASSERT_EQ(damped.status, SolveStatus::kOptimal);
    EXPECT_GT(whole, 0);
    EXPECT_EQ(refused, 0);

    whole = 0;
    refused = 0;
    SqpSolver exact(exact_options());
    const SqpResult exact_sol = exact.solve(detail::problem_ref(*p.model), p.model->start_point());
    ASSERT_EQ(exact_sol.status, SolveStatus::kOptimal);
    EXPECT_EQ(whole, 0);
}

// The bridge answers the model's own verdict, and the hook can force it false for a solve whose
// model does not read positive definite.
TEST_F(KernelLowRankSeams, TheDeclarationFollowsTheModelAndTheHookCanForceItFalse) {
    LbfgsDamped qn(4, 1e-8);
    Eigen::VectorXd e1 = Eigen::VectorXd::Zero(4);
    Eigen::VectorXd e2 = Eigen::VectorXd::Zero(4);
    Eigen::VectorXd e3 = Eigen::VectorXd::Zero(4);
    Eigen::VectorXd e4 = Eigen::VectorXd::Zero(4);
    e1(0) = 1.0;
    e2(1) = 1.0;
    e3(2) = 1.0;
    e4(3) = 1.0;
    ASSERT_EQ(qn.update(e1, 1e-8 * (e1 + e3), 1.0), UpdateOutcome::kUpdated);
    ASSERT_EQ(qn.update(e2, 4e7 * (e2 + e4), 1.0), UpdateOutcome::kUpdated);
    QnLiftBridge bridge(qn, 4);
    EXPECT_EQ(bridge.declares_convex_hessian(), qn.positive_definite());
    Ladder::force_hessian_declared = -1;
    EXPECT_FALSE(bridge.declares_convex_hessian());
    Ladder::force_hessian_declared = 0;
    EXPECT_EQ(bridge.declares_convex_hessian(), qn.positive_definite());
}

// A model whose smallest eigenvalue stays positive but at most 2^-46 sigma is not declared convex;
// a well-conditioned model is. The kernel's end reads the declaration it was given.
TEST_F(KernelLowRankSeams, OnlyAPositiveDefiniteByItsMarginModelIsDeclaredConvex) {
    LbfgsDamped ill(3, 0x1p-26);
    Eigen::VectorXd s = Eigen::VectorXd::Zero(3);
    Eigen::VectorXd y = Eigen::VectorXd::Zero(3);
    s(0) = 1.0;
    y(0) = 0x1p-26;
    y(1) = 0x1p-3;
    ASSERT_EQ(ill.update(s, y, 1.0), UpdateOutcome::kUpdated);
    ASSERT_FALSE(ill.positive_definite());

    LbfgsDamped good(3, 1.0);
    s.setZero();
    y.setZero();
    s(0) = 1.0;
    y(0) = 1.0;
    y(1) = 1.0;
    ASSERT_EQ(good.update(s, y, 1.0), UpdateOutcome::kUpdated);
    ASSERT_TRUE(good.positive_definite());

    QpProblem qp;
    qp.g = Vec::Zero(3);
    qp.g(2) = -1.0;
    qp.lower = Vec(3);
    qp.lower << 0.0, 0.0, -1.0;
    qp.upper = Vec(3);
    qp.upper << 0.0, 0.0, 1.0;
    qp.Ae = SpMatRM(0, 3);
    qp.be.resize(0);
    qp.Ai = SpMatRM(0, 3);
    qp.bi.resize(0);

    const auto report = [&](LbfgsDamped &qn) {
        QnLiftBridge bridge(qn, 3);
        QpOptions qopts;
        qopts.hessian_known_convex = true;
        KernelQpAdapter adapter{qopts, {.certify = false, .expect_definite = true}};
        const QpProblem &scalar = bridge.with_scalar_hessian(qp);
        const KernelQpAnswer a = adapter.solve({.qp = scalar,
                                                .use_declaration = bridge.declares_convex_hessian(),
                                                .low_rank = bridge.low_rank()});
        EXPECT_TRUE(a.usable()) << to_string(a.refusal);
        return a.report;
    };
    EXPECT_NE(report(ill), cert::SecondOrder::kDeclared);
    EXPECT_EQ(report(good), cert::SecondOrder::kDeclared);
}

TEST_F(KernelLowRankSeams, AKernelQuasiNewtonSolveBuildsNoLiftAndStillTalliesItsRank) {
    const test_support::HsProblem p = test_support::make_hs(26);
    SqpSolver driver(damped_options());
    const SqpResult sol = driver.solve(detail::problem_ref(*p.model), p.model->start_point());
    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_EQ(Ladder::lift_builds, 0);
    EXPECT_GT(sol.counters.diagnostics.qn_lift_rank_peak, 0);
}

TEST_F(KernelLowRankSeams, AModelWithANonFiniteNumberIsRefusedByTheScreen) {
    LiftDataModel model;
    {
        QnLiftBridge bridge(model, kN);
        EXPECT_TRUE(bridge.hessian_data_finite());
    }
    const auto refused = [](auto poison) {
        LiftDataModel bad;
        poison(bad.data());
        QnLiftBridge bridge(bad, kN);
        EXPECT_FALSE(bridge.hessian_data_finite());
    };
    refused([](MixedLiftData &d) { d.sigma = std::numeric_limits<double>::quiet_NaN(); });
    refused([](MixedLiftData &d) {
        d.diag = Vec::Constant(kN, std::numeric_limits<double>::infinity());
    });
    refused([](MixedLiftData &d) {
        d.base = SpMatRM(kN, kN);
        d.base.insert(0, 0) = std::numeric_limits<double>::infinity();
        d.base.makeCompressed();
    });
    refused([](MixedLiftData &d) { d.u_plus(0, 0) = std::numeric_limits<double>::quiet_NaN(); });
    refused([](MixedLiftData &d) { d.theta_plus(0) = std::numeric_limits<double>::infinity(); });
    refused([](MixedLiftData &d) { d.v(0, 0) = std::numeric_limits<double>::quiet_NaN(); });
}

// With the function forced false, main steps, the correction and the rungs all give inputs with
// convex_declared false; without it they are all true.
TEST_F(KernelLowRankSeams, OnlyADefiniteModelDeclaresItsQuasiNewtonHessianConvex) {
    const test_support::HsProblem p = test_support::make_hs(26);
    const test_support::LineProblem line(0.0, 0.0);
    SqpOptions hs = damped_options(400);
    hs.trust_region_initial = 1.0;
    SqpOptions rung = damped_options(400);
    rung.trust_region_initial = 0.5;
    const auto run = [&](const NlpModel &model, const Vec &x0, const SqpOptions &o, int force) {
        Ladder::force_hessian_declared = force;
        std::vector<bool> declared;
        Seam::on_input = [&](const kernel::KernelInput &in) {
            declared.push_back(in.convex_declared);
        };
        SqpSolver driver(o);
        SqpResult result = driver.solve(detail::problem_ref(model), x0);
        Ladder::force_hessian_declared = 0;
        EXPECT_FALSE(declared.empty());
        for (const bool value : declared) {
            EXPECT_EQ(value, force >= 0);
        }
        return std::pair(std::move(result), std::move(declared));
    };
    for (const int force : {0, -1}) {
        SCOPED_TRACE(force);
        const auto out = run(*p.model, p.model->start_point(), hs, force);
        ASSERT_EQ(out.first.status, SolveStatus::kOptimal);
        EXPECT_GE(out.first.counters.major_iters, 1);
        EXPECT_GE(out.first.counters.soc_steps, 1);
    }
    for (const int force : {0, -1}) {
        SCOPED_TRACE(force);
        const auto out = run(line, line.start_point(), rung, force);
        ASSERT_EQ(out.first.status, SolveStatus::kOptimal);
        EXPECT_GE(out.first.counters.major_iters, 1);
        EXPECT_GE(out.first.counters.elastic_activations, 1);
    }
}

// common.threads reaches dense_cholesky: each solve hands the reduced factor the count it was
// configured with.
TEST_F(KernelLowRankSeams, TheThreadCountReachesTheReducedFactorCall) {
    using DenseObserver = hven::linear::detail::testing::DenseCholeskyObserver;
    const test_support::HsProblem p = test_support::make_hs(26);
    SqpOptions o = damped_options();
    o.common.threads = 3;
    DenseObserver::reset();
    SqpSolver driver(o);
    const SqpResult sol = driver.solve(detail::problem_ref(*p.model), p.model->start_point());
    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    ASSERT_TRUE(DenseObserver::recorded);
    EXPECT_EQ(DenseObserver::last_threads, 3);

    o.common.threads = 1;
    DenseObserver::reset();
    SqpSolver second(o);
    const SqpResult second_sol =
        second.solve(detail::problem_ref(*p.model), p.model->start_point());
    ASSERT_EQ(second_sol.status, SolveStatus::kOptimal);
    ASSERT_TRUE(DenseObserver::recorded);
    EXPECT_EQ(DenseObserver::last_threads, 1);
}

} // namespace
