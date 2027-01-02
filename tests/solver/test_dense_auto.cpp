// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// DensePolicy::kAuto at both engines: the SQP goes by the order of each analyzed pattern, the
// interior point by order and stored entries.

#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/detail/ipm/dense_selection.h>
#include <hven/detail/kkt/dense_selection.h>
#include <hven/detail/kkt/kkt_factor.h>
#include <hven/detail/qp/ipqp/ipqp_engine.h>
#include <hven/detail/qp/ssn/ssn_engine.h>
#include <hven/detail/qp/walk/walk_engine.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/ipm/ipm_solver_types.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>
#include <hven/sqp/sqp_solver.h>
#include <hven/sqp/sqp_solver_types.h>
#include <hven/trace/trace.h>

#include "model/support/hs071_problem.h"
#include "support/sqp_walk.h"

namespace {

using hven::Index;
using hven::linear::DensePolicy;
using hven::linear::FactorArm;

constexpr Index triangle_entries(Index n) { return n * (n + 1) / 2; }

// A strictly diagonally dominant quadratic centered at the all-ones vector.
class PatternQuadratic final : public hven::Nlp {
  public:
    PatternQuadratic(Index n, Index entries, bool fix_last = false)
        : hessian_(2.0 * Eigen::MatrixXd::Identity(n, n)), rows_(entries), cols_(entries),
          values_(entries), fix_last_(fix_last) {
        for (Index i = 0; i < n; ++i) {
            rows_[i] = cols_[i] = i;
            values_[i] = 2.0;
        }
        Index entry = n;
        for (Index row = 1; row < n && entry < entries; ++row) {
            for (Index col = 0; col < row && entry < entries; ++col, ++entry) {
                rows_[entry] = row;
                cols_[entry] = col;
                values_[entry] = 1.0 / static_cast<double>(n);
                hessian_(row, col) = hessian_(col, row) = values_[entry];
            }
        }
    }
    hven::NlpDimensions dimensions() const override {
        return {hessian_.rows(), 0, 0, values_.size()};
    }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef, hven::VecRef) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl.setConstant(-inf);
        xu.setConstant(inf);
        if (fix_last_) {
            xl[xl.size() - 1] = xu[xu.size() - 1] = 1.0;
        }
    }
    double eval_f(hven::ConstVecRef x) const override {
        const Eigen::VectorXd offset = x.array() - 1.0;
        return 0.5 * offset.dot(hessian_ * offset);
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g = hessian_ * (x.array() - 1.0).matrix();
    }
    void eval_g(hven::ConstVecRef, hven::VecRef) const override {}
    void jacobian_structure(hven::IndexVecRef, hven::IndexVecRef) const override {}
    void eval_jacobian(hven::ConstVecRef, hven::VecRef) const override {}
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r = rows_;
        c = cols_;
    }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v = obj_factor * values_;
    }

  private:
    Eigen::MatrixXd hessian_;
    hven::IndexVec rows_;
    hven::IndexVec cols_;
    Eigen::VectorXd values_;
    bool fix_last_;
};

struct KktAnalysisTrace final : hven::TraceSink {
    hven::IpmKktAnalysisTraceEvent last;

    void on_ipm_kkt_analysis(const hven::IpmKktAnalysisTraceEvent &event) override { last = event; }
};

// min sum_i (x_i - c_i)^2 + 0.5 sum_i x_i x_{i+1}  s.t.  for each row r: the sum of x over the
// r-th of m interleaved blocks = r + 1. H = 2I + 0.5 (super + sub diagonal) is positive definite
// and A has full row rank, so the KKT system is nonsingular at every iterate.
class EqualityQuadratic final : public hven::Nlp {
  public:
    EqualityQuadratic(Index n, Index m) : n_(n), m_(m) {}
    hven::NlpDimensions dimensions() const override { return {n_, m_, n_, 2 * n_ - 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl.setConstant(-inf);
        xu.setConstant(inf);
        for (Index r = 0; r < m_; ++r) {
            gl[r] = gu[r] = static_cast<double>(r + 1);
        }
    }
    double eval_f(hven::ConstVecRef x) const override {
        double f = 0.0;
        for (Index i = 0; i < n_; ++i) {
            f += (x[i] - c(i)) * (x[i] - c(i));
        }
        for (Index i = 0; i + 1 < n_; ++i) {
            f += 0.5 * x[i] * x[i + 1];
        }
        return f;
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        for (Index i = 0; i < n_; ++i) {
            g[i] = 2.0 * (x[i] - c(i));
            if (i > 0) {
                g[i] += 0.5 * x[i - 1];
            }
            if (i + 1 < n_) {
                g[i] += 0.5 * x[i + 1];
            }
        }
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g.setZero();
        for (Index i = 0; i < n_; ++i) {
            g[i % m_] += x[i];
        }
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef col) const override {
        for (Index i = 0; i < n_; ++i) {
            r[i] = i % m_;
            col[i] = i;
        }
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef col) const override {
        for (Index i = 0; i < n_; ++i) {
            r[i] = i;
            col[i] = i;
        }
        for (Index i = 0; i + 1 < n_; ++i) {
            r[n_ + i] = i + 1;
            col[n_ + i] = i;
        }
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v.setOnes(); }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v.head(n_).setConstant(2.0 * obj_factor);
        v.tail(n_ - 1).setConstant(0.5 * obj_factor);
    }
    std::string name() const override { return "EqualityQuadratic"; }

  private:
    static double c(Index i) { return std::sin(static_cast<double>(i + 1)); }
    Index n_;
    Index m_;
};

hven::IpmResult ipm_solve(DensePolicy policy, std::shared_ptr<hven::Nlp> nlp,
                          const Eigen::VectorXd &x0) {
    hven::IpmOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.linear.dense_policy = policy;
    hven::IpmSolver solver(o);
    hven::Problem problem(std::move(nlp));
    return solver.solve(problem, x0);
}

hven::SqpResult sqp_solve(DensePolicy policy, std::shared_ptr<hven::Nlp> nlp,
                          const Eigen::VectorXd &x0) {
    hven::SqpOptions o = hven::test_support::with_sqp_walk();
    o.common.verbosity = hven::Verbosity::kSilent;
    o.linear.dense_policy = policy;
    hven::SqpSolver solver(o);
    hven::Problem problem(std::move(nlp));
    return solver.solve(problem, x0);
}

bool success(hven::SolveStatus s) {
    return s == hven::SolveStatus::kOptimal || s == hven::SolveStatus::kAcceptable;
}

void expect_same_ipm_work(const hven::IpmResult &a, const hven::IpmResult &b) {
    EXPECT_EQ(a.status, b.status);
    EXPECT_EQ(a.iterations, b.iterations);
    EXPECT_EQ(a.work.factorizations, b.work.factorizations);
    EXPECT_EQ(a.counters.dense_factorizations, b.counters.dense_factorizations);
    EXPECT_EQ(a.counters.dense_solve_residual_refusals, b.counters.dense_solve_residual_refusals);
}

void expect_same_ipm(const hven::IpmResult &a, const hven::IpmResult &b) {
    expect_same_ipm_work(a, b);
    EXPECT_EQ(a.f, b.f);
    EXPECT_EQ(a.x, b.x);
    EXPECT_EQ(a.kkt_factor_counters.factorize_count, b.kkt_factor_counters.factorize_count);
    EXPECT_EQ(a.kkt_factor_counters.dense_factorize_count,
              b.kkt_factor_counters.dense_factorize_count);
}

void expect_same_sqp(const hven::SqpResult &a, const hven::SqpResult &b) {
    EXPECT_EQ(a.status, b.status);
    EXPECT_EQ(a.iterations, b.iterations);
    EXPECT_EQ(a.f, b.f);
    EXPECT_EQ(a.x, b.x);
    EXPECT_EQ(a.counters.factorizations, b.counters.factorizations);
    EXPECT_EQ(a.counters.qp_minor_iters, b.counters.qp_minor_iters);
    EXPECT_EQ(a.counters.dense_factorizations, b.counters.dense_factorizations);
    EXPECT_EQ(a.counters.diagnostics.dense_flagged_factorizations,
              b.counters.diagnostics.dense_flagged_factorizations);
}

Eigen::VectorXd zeros(Index n) { return Eigen::VectorXd::Zero(n); }

} // namespace

TEST(DenseAuto, SqpUsesItsOwnThreshold) {
    using hven::detail::dense_selection_threshold;
    EXPECT_EQ(hven::detail::kSqpDenseSelectionThreshold, 105);
    EXPECT_EQ(dense_selection_threshold(DensePolicy::kAuto, 7), 7);
    EXPECT_FALSE(dense_selection_threshold(DensePolicy::kNever, 7).has_value());
    EXPECT_FALSE(dense_selection_threshold(DensePolicy::kAlways, 7).has_value());
    // The SQP's single options factory carries its threshold under kAuto only.
    EXPECT_EQ(hven::detail::sqp_kkt_options(0, DensePolicy::kAuto).max_dense_dimension,
              hven::detail::kSqpDenseSelectionThreshold);
    EXPECT_FALSE(
        hven::detail::sqp_kkt_options(0, DensePolicy::kAlways).max_dense_dimension.has_value());
    EXPECT_FALSE(
        hven::detail::sqp_kkt_options(0, DensePolicy::kNever).max_dense_dimension.has_value());
}

// A KKT factor configured under kAuto selects per analyzed pattern, by that pattern's own order.
TEST(DenseAuto, AKktFactorSelectsEachPatternByItsOwnOrder) {
    const auto spd = [](Index n) {
        Eigen::MatrixXd D = 4.0 * Eigen::MatrixXd::Identity(n, n);
        for (Index i = 0; i + 1 < n; ++i) {
            D(i, i + 1) = 1.0;
        }
        hven::SpMatRM K = D.sparseView();
        K.makeCompressed();
        return K;
    };
    const Index t = hven::detail::kSqpDenseSelectionThreshold;
    hven::detail::KktFactor k(0, DensePolicy::kAuto);
    Index dense = 0;
    Index flagged = 0;
    Index refactors = 0;
    Index retakes = 0;
    {
        const hven::detail::DenseTallyScope tally(k, dense, flagged, refactors, retakes);
        const auto at = hven::detail::factorize_checked(k, spd(t), hven::detail::DenseShiftSite{t});
        EXPECT_EQ(at.arm, hven::linear::FactorArm::kDense);
    }
    EXPECT_EQ(dense, 1);
    {
        const hven::detail::DenseTallyScope tally(k, dense, flagged, refactors, retakes);
        const auto above =
            hven::detail::factorize_checked(k, spd(t + 1), hven::detail::DenseShiftSite{t + 1});
        EXPECT_EQ(above.arm, hven::linear::FactorArm::kSparse);
    }
    EXPECT_EQ(dense, 1);
    EXPECT_EQ(flagged, 0);
    EXPECT_EQ(retakes, 0);
}

// THE WALK'S HOT-HANDLE KEY: kNever's is options_fingerprint's and kAlways' is DN-1's, both
// unmoved; kAuto's differs from both.
TEST(DenseAuto, TheWalkKeySeparatesThePolicies) {
    using hven::detail::QpEngine;
    const hven::QpOptions o;
    const std::uint64_t never =
        QpEngine::engine_fingerprint(o, hven::detail::QpExperimental{}, 0, DensePolicy::kNever);
    const std::uint64_t always =
        QpEngine::engine_fingerprint(o, hven::detail::QpExperimental{}, 0, DensePolicy::kAlways);
    const std::uint64_t automatic =
        QpEngine::engine_fingerprint(o, hven::detail::QpExperimental{}, 0, DensePolicy::kAuto);
    EXPECT_EQ(never, hven::detail::options_fingerprint(o, hven::detail::QpExperimental{}, 0));
    EXPECT_EQ(always, never ^ (0x9E3779B97F4A7C15ULL * 2ULL));
    EXPECT_NE(automatic, never);
    EXPECT_NE(automatic, always);
    EXPECT_NE(automatic, never ^ (0x9E3779B97F4A7C15ULL * 3ULL)); // the threshold is in it
}

// ---------------------------------------------------------------------------------------------
// The IPM chooses from the assembled pattern.
// ---------------------------------------------------------------------------------------------

TEST(DenseAuto, IpmSelectionBoundaries) {
    using hven::detail::ipm_auto_factor_arm;
    constexpr auto huge = std::numeric_limits<std::int64_t>::max();
#ifdef USE_ACCELERATE_SPARSE
    EXPECT_EQ(ipm_auto_factor_arm(31, 31), FactorArm::kDense);
    EXPECT_EQ(ipm_auto_factor_arm(32, 6), FactorArm::kSparse);
    EXPECT_EQ(ipm_auto_factor_arm(32, 7), FactorArm::kDense);
    EXPECT_EQ(ipm_auto_factor_arm(120, 1689), FactorArm::kSparse);
    EXPECT_EQ(ipm_auto_factor_arm(120, 1690), FactorArm::kDense);
    EXPECT_EQ(ipm_auto_factor_arm(2000, 500124), FactorArm::kSparse);
    EXPECT_EQ(ipm_auto_factor_arm(2000, 500125), FactorArm::kDense);
    EXPECT_EQ(ipm_auto_factor_arm(2001, triangle_entries(2001)), FactorArm::kSparse);
#else
    EXPECT_EQ(ipm_auto_factor_arm(220, triangle_entries(220)), FactorArm::kDense);
    EXPECT_EQ(ipm_auto_factor_arm(221, triangle_entries(221)), FactorArm::kSparse);
    EXPECT_EQ(ipm_auto_factor_arm(120, 1319), FactorArm::kSparse);
    EXPECT_EQ(ipm_auto_factor_arm(120, 1320), FactorArm::kDense);
#endif
    EXPECT_EQ(ipm_auto_factor_arm(1, 1), FactorArm::kDense);
    EXPECT_EQ(ipm_auto_factor_arm(huge, huge), FactorArm::kSparse);
    EXPECT_EQ(ipm_auto_factor_arm(120, huge), FactorArm::kDense);
}

TEST(DenseAuto, IpmChoosesBySparsityAtOrder120) {
    // The upper triangle has 339 entries including the diagonal.
    constexpr auto policy = DensePolicy::kNever;
    const auto forced = ipm_solve(policy, std::make_shared<EqualityQuadratic>(110, 10), zeros(110));
    const auto automatic =
        ipm_solve(DensePolicy::kAuto, std::make_shared<EqualityQuadratic>(110, 10), zeros(110));
    ASSERT_TRUE(success(forced.status));
    EXPECT_GT(forced.work.factorizations, 0);
    expect_same_ipm_work(automatic, forced);
    EXPECT_TRUE(automatic.x.isApprox(forced.x, 1e-9));
    EXPECT_NEAR(automatic.f, forced.f, 1e-12);
}

TEST(DenseAuto, IpmMatchesForcedPoliciesAndReusesAnalysis) {
    struct Case {
        Index n;
        Index entries;
        bool dense_on_mkl;
        bool dense_on_accelerate;
    };
    const Case cases[] = {{120, 1319, false, false},
                          {120, triangle_entries(120), true, true},
                          {120, 1320, true, false},
                          {220, triangle_entries(220), true, true},
                          {221, triangle_entries(221), false, true},
                          {120, 1319, false, false},
                          {120, 1689, true, false},
                          {120, 1690, true, true}};
    hven::IpmOptions options;
    options.common.verbosity = hven::Verbosity::kSilent;
    KktAnalysisTrace trace;
    hven::IpmSolver solver(options);
    solver.attach_trace(&trace);
    for (const Case &c : cases) {
        SCOPED_TRACE(::testing::Message() << c.n << " variables, " << c.entries << " entries");
#ifdef USE_ACCELERATE_SPARSE
        const bool dense = c.dense_on_accelerate;
#else
        const bool dense = c.dense_on_mkl;
#endif
        auto model = std::make_shared<PatternQuadratic>(c.n, c.entries);
        const Eigen::VectorXd x0 = zeros(c.n);
        const hven::IpmResult forced =
            ipm_solve(dense ? DensePolicy::kAlways : DensePolicy::kNever, model, x0);
        ASSERT_TRUE(success(forced.status)) << forced.message;
        ASSERT_GT(forced.work.factorizations, 0);
        hven::Problem problem(model);
        for (const bool fresh : {true, false}) {
            SCOPED_TRACE(fresh);
            trace.last = {};
            const hven::IpmResult automatic = solver.solve(problem, x0);
            expect_same_ipm_work(automatic, forced);
            EXPECT_TRUE(automatic.x.isApprox(forced.x, 1e-9));
            EXPECT_TRUE(automatic.x.isApprox(Eigen::VectorXd::Ones(c.n), 1e-7));
            EXPECT_NEAR(automatic.f, forced.f, 1e-12);
            EXPECT_EQ(automatic.counters.dense_factorizations,
                      dense ? automatic.work.factorizations : 0);
            EXPECT_EQ(automatic.counters.symbolic_analyses, fresh ? 1 : 0);
            EXPECT_EQ(automatic.kkt_factor_counters.analyze_count, 1);
            EXPECT_EQ(trace.last.kkt_dimension, c.n);
            EXPECT_EQ(trace.last.kkt_nonzeros, c.entries);
            EXPECT_EQ(trace.last.docompute, fresh);
        }
    }
}

TEST(DenseAuto, IpmReselectsOnRelayout) {
    // The last variable is fixed. kMakeConstraint keeps it and adds a row, kMakeParameter drops
    // it; the first KKT pattern is sparse under the rule and the second dense.
#ifdef USE_ACCELERATE_SPARSE
    // The stored entries decide: both dimensions, 121 and 119, are far below 2000.
    constexpr Index n = 120;
    constexpr Index entries = 1690;
#else
    // The dimension decides: 222 is above 220, 220 is not.
    constexpr Index n = 221;
    constexpr Index entries = triangle_entries(n);
#endif
    using hven::detail::ipm_auto_factor_arm;
    const auto model = std::make_shared<PatternQuadratic>(n, entries, true);
    hven::Problem problem(model);
    hven::IpmOptions options;
    options.common.verbosity = hven::Verbosity::kSilent;
    options.fixed_variable_treatment = hven::IpmFixedVariableTreatment::kMakeConstraint;
    KktAnalysisTrace trace;
    hven::IpmSolver solver(options);
    solver.attach_trace(&trace);
    const auto full = solver.solve(problem, zeros(n));
    ASSERT_TRUE(success(full.status)) << full.message;
    ASSERT_GT(full.work.factorizations, 0);
    EXPECT_EQ(full.counters.dense_factorizations, 0);
    EXPECT_EQ(trace.last.kkt_dimension, n + 1);
    EXPECT_EQ(ipm_auto_factor_arm(trace.last.kkt_dimension, trace.last.kkt_nonzeros),
              FactorArm::kSparse)
        << trace.last.kkt_nonzeros << " entries";

    options.fixed_variable_treatment = hven::IpmFixedVariableTreatment::kMakeParameter;
    solver.set_options(options);
    trace.last = {};
    const auto reduced = solver.solve(problem, zeros(n));
    ASSERT_TRUE(success(reduced.status)) << reduced.message;
    ASSERT_GT(reduced.work.factorizations, 0);
    EXPECT_EQ(reduced.counters.dense_factorizations, reduced.work.factorizations);
    EXPECT_EQ(reduced.kkt_factor_counters.analyze_count, 1);
    EXPECT_EQ(trace.last.kkt_dimension, n - 1);
    EXPECT_EQ(ipm_auto_factor_arm(trace.last.kkt_dimension, trace.last.kkt_nonzeros),
              FactorArm::kDense)
        << trace.last.kkt_nonzeros << " entries";

    // Back again: the entry lays the reduced pattern first, then the full one.
    options.fixed_variable_treatment = hven::IpmFixedVariableTreatment::kMakeConstraint;
    solver.set_options(options);
    const auto restored = solver.solve(problem, zeros(n));
    expect_same_ipm_work(restored, full);
    EXPECT_EQ(restored.kkt_factor_counters.analyze_count, 1);
}

TEST(DenseAuto, IpmUsesTheSparseArmForALargerSparsePattern) {
    const hven::IpmResult never =
        ipm_solve(DensePolicy::kNever, std::make_shared<EqualityQuadratic>(190, 10), zeros(190));
    const hven::IpmResult automatic =
        ipm_solve(DensePolicy::kAuto, std::make_shared<EqualityQuadratic>(190, 10), zeros(190));
    ASSERT_TRUE(success(never.status));
    expect_same_ipm(automatic, never);
    EXPECT_EQ(automatic.counters.dense_factorizations, 0);
    EXPECT_EQ(automatic.kkt_factor_counters.dense_factorize_count, 0);
    EXPECT_GT(automatic.work.factorizations, 0);
}

TEST(DenseAuto, IpmCountsTheDenseArmsFactorizations) {
    const Eigen::VectorXd x0 = hven_model_tests::hs071_start();
    const hven::IpmResult never =
        ipm_solve(DensePolicy::kNever, std::make_shared<hven_model_tests::Hs071Problem>(), x0);
    const hven::IpmResult always =
        ipm_solve(DensePolicy::kAlways, std::make_shared<hven_model_tests::Hs071Problem>(), x0);
    const hven::IpmResult automatic =
        ipm_solve(DensePolicy::kAuto, std::make_shared<hven_model_tests::Hs071Problem>(), x0);
    EXPECT_EQ(never.counters.dense_factorizations, 0);
    EXPECT_GT(always.counters.dense_factorizations, 0);
    EXPECT_EQ(always.counters.dense_factorizations, always.work.factorizations);
    expect_same_ipm(automatic, always);
}

// The count is this call's, not the solver's lifetime's.
TEST(DenseAuto, IpmCountsPerCall) {
    hven::IpmOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.linear.dense_policy = DensePolicy::kAuto;
    hven::IpmSolver solver(o);
    hven::Problem problem(std::make_shared<hven_model_tests::Hs071Problem>());
    const hven::IpmResult first = solver.solve(problem, hven_model_tests::hs071_start());
    const hven::IpmResult second = solver.solve(problem, hven_model_tests::hs071_start());
    EXPECT_GT(first.counters.dense_factorizations, 0);
    EXPECT_EQ(second.counters.dense_factorizations, second.work.factorizations);
    EXPECT_EQ(first.counters.dense_factorizations, first.work.factorizations);
}

// ---------------------------------------------------------------------------------------------
// The SQP: every factor selects by its own pattern.
// ---------------------------------------------------------------------------------------------

TEST(DenseAuto, SqpBelowItsThresholdIsTheDenseArm) {
    const Eigen::VectorXd x0 = hven_model_tests::hs071_start();
    const hven::SqpResult never =
        sqp_solve(DensePolicy::kNever, std::make_shared<hven_model_tests::Hs071Problem>(), x0);
    const hven::SqpResult always =
        sqp_solve(DensePolicy::kAlways, std::make_shared<hven_model_tests::Hs071Problem>(), x0);
    const hven::SqpResult automatic =
        sqp_solve(DensePolicy::kAuto, std::make_shared<hven_model_tests::Hs071Problem>(), x0);
    ASSERT_TRUE(success(always.status));
    EXPECT_EQ(never.counters.dense_factorizations, 0);
    EXPECT_GT(always.counters.dense_factorizations, 0);
    expect_same_sqp(automatic, always);
}

TEST(DenseAuto, SqpAboveItsThresholdIsThePlatformSession) {
    // Every KKT pattern of this solve has order 120 (no bounds: every face is the full one).
    const hven::SqpResult never =
        sqp_solve(DensePolicy::kNever, std::make_shared<EqualityQuadratic>(110, 10), zeros(110));
    const hven::SqpResult always =
        sqp_solve(DensePolicy::kAlways, std::make_shared<EqualityQuadratic>(110, 10), zeros(110));
    const hven::SqpResult automatic =
        sqp_solve(DensePolicy::kAuto, std::make_shared<EqualityQuadratic>(110, 10), zeros(110));
    ASSERT_TRUE(success(never.status));
    expect_same_sqp(automatic, never);
    EXPECT_EQ(automatic.counters.dense_factorizations, 0);
    EXPECT_GT(automatic.counters.factorizations, 0);
    EXPECT_GT(always.counters.dense_factorizations, 0); // the premise: kAlways takes them
}

// ---------------------------------------------------------------------------------------------
// The QP tiers the SQP builds, each with the policy and the SQP's threshold.
// ---------------------------------------------------------------------------------------------

namespace {

// min 0.5 x'x + g'x  s.t.  the sum of x over each of m interleaved blocks = 1, -10 <= x <= 10.
hven::detail::QpProblem block_qp(Index n, Index m) {
    hven::detail::QpProblem qp;
    Eigen::MatrixXd H = Eigen::MatrixXd::Identity(n, n);
    qp.H = H.sparseView();
    qp.g = Eigen::VectorXd(n);
    for (Index i = 0; i < n; ++i) {
        qp.g(i) = 0.1 * std::sin(static_cast<double>(i + 1));
    }
    Eigen::MatrixXd A = Eigen::MatrixXd::Zero(m, n);
    for (Index i = 0; i < n; ++i) {
        A(i % m, i) = 1.0;
    }
    qp.Ae = A.sparseView();
    qp.be = Eigen::VectorXd::Ones(m);
    qp.Ai.resize(0, n);
    qp.bi = Eigen::VectorXd(0);
    qp.lower = Eigen::VectorXd::Constant(n, -10.0);
    qp.upper = Eigen::VectorXd::Constant(n, 10.0);
    return qp;
}

hven::QpOptions tier_opts() {
    hven::QpOptions o;
    o.trust_region_radius = std::numeric_limits<double>::infinity();
    return o;
}

} // namespace

TEST(DenseAuto, TheWalkSelectsByTheSqpThreshold) {
    for (const Index n : {Index{20}, Index{110}}) {
        SCOPED_TRACE(n);
        const hven::detail::QpProblem qp = block_qp(n, 5);
        const hven::detail::QpEngine automatic(tier_opts(), 0, DensePolicy::kAuto,
                                               hven::detail::QpExperimental{});
        const hven::detail::QpEngine twin(tier_opts(), 0,
                                          n + 5 <= hven::detail::kSqpDenseSelectionThreshold
                                              ? DensePolicy::kAlways
                                              : DensePolicy::kNever,
                                          hven::detail::QpExperimental{});
        const hven::detail::QpSolution a = automatic.solve(qp);
        const hven::detail::QpSolution t = twin.solve(qp);
        EXPECT_EQ(a.status, t.status);
        EXPECT_EQ(a.x, t.x);
        EXPECT_EQ(a.counters.factorizations, t.counters.factorizations);
        EXPECT_EQ(a.counters.dense_factorizations, t.counters.dense_factorizations);
        if (n + 5 <= hven::detail::kSqpDenseSelectionThreshold) {
            EXPECT_GT(a.counters.dense_factorizations, 0);
        } else {
            EXPECT_EQ(a.counters.dense_factorizations, 0);
            EXPECT_GT(a.counters.factorizations, 0);
        }
    }
}

TEST(DenseAuto, TheSsnTierSelectsByTheSqpThreshold) {
    for (const Index n : {Index{20}, Index{110}}) {
        SCOPED_TRACE(n);
        const hven::detail::QpProblem qp = block_qp(n, 5);
        const bool below = n + 5 <= hven::detail::kSqpDenseSelectionThreshold;
        hven::detail::SsnEngine automatic(tier_opts(), 0, DensePolicy::kAuto);
        hven::detail::SsnEngine twin(tier_opts(), 0,
                                     below ? DensePolicy::kAlways : DensePolicy::kNever);
        hven::detail::SsnResult a;
        hven::detail::SsnResult t;
        automatic.solve(qp, hven::detail::SsnStart{}, hven::detail::SsnOptions{}, &a);
        twin.solve(qp, hven::detail::SsnStart{}, hven::detail::SsnOptions{}, &t);
        EXPECT_EQ(a.x, t.x);
        EXPECT_EQ(a.factorizations, t.factorizations);
        EXPECT_EQ(a.dense_factorizations, t.dense_factorizations);
        if (below) {
            EXPECT_GT(a.dense_factorizations, 0);
            EXPECT_EQ(a.dense_factorizations, a.factorizations);
        } else {
            EXPECT_EQ(a.dense_factorizations, 0);
        }
    }
}

TEST(DenseAuto, TheIpqpTierSelectsByTheSqpThreshold) {
    for (const Index n : {Index{20}, Index{110}}) {
        SCOPED_TRACE(n);
        const hven::detail::QpProblem qp = block_qp(n, 5);
        const bool below = n + 5 <= hven::detail::kSqpDenseSelectionThreshold;
        hven::detail::IpqpEngine automatic(tier_opts(), 0, DensePolicy::kAuto);
        hven::detail::IpqpEngine twin(tier_opts(), 0,
                                      below ? DensePolicy::kAlways : DensePolicy::kNever);
        const hven::detail::IpqpResult a =
            automatic.solve(qp, nullptr, hven::IpqpOptions{}, hven::detail::QpSolveOverrides{});
        const hven::detail::IpqpResult t =
            twin.solve(qp, nullptr, hven::IpqpOptions{}, hven::detail::QpSolveOverrides{});
        EXPECT_EQ(a.status, t.status);
        EXPECT_EQ(a.x, t.x);
        EXPECT_EQ(a.counters.ipqp_factorizations, t.counters.ipqp_factorizations);
        EXPECT_EQ(a.dense_factorizations, t.dense_factorizations);
        if (below) {
            EXPECT_GT(a.dense_factorizations, 0);
        } else {
            EXPECT_EQ(a.dense_factorizations, 0);
            EXPECT_GT(a.counters.ipqp_factorizations, 0);
        }
    }
}
