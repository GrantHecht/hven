// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_tiny_jacobian_rows.cpp -- a constraint row whose derivatives are finite but tiny, down to
// the subnormal range, ends a solve with a status. The equilibration of the dense arm's shift
// response scales a row by the inverse of its size; for such a row that scale, or the product of
// two such scales, leaves the double range (kRuizScaleCap, detail/linear/dense_session.h).

#include <cmath>
#include <limits>

#include <Eigen/Dense>
#include <gtest/gtest.h>

#include <hven/detail/model/nlp_model.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/sqp/sqp_solver.h>
#include <hven/sqp/sqp_solver_types.h>

#include "support/sqp_walk.h"

using namespace hven;
using hven::detail::NlpModel;

namespace {

using hven::test_support::with_sqp_walk;

SpMatRM sparse(const Eigen::MatrixXd &a, bool upper) {
    SpMatRM s(a.rows(), a.cols());
    for (Index i = 0; i < a.rows(); ++i) {
        for (Index j = upper ? i : 0; j < a.cols(); ++j) {
            s.insert(i, j) = a(i, j);
        }
    }
    s.makeCompressed();
    return s;
}

// PROBLEM 90 of W. Hock and K. Schittkowski, "Test Examples for Nonlinear Programming Codes"
// (1981), written from its published formula: min sum x_i^2 over four free variables with one
// inequality, a boundary control problem of the heat equation expanded in the 30 first roots of
// mu tan mu = 1. With P_k = x_k^2 + ... + x_4^2 and c = (1, -2, 2, -2), the control enters by
// u_j = 1 + sum_k c_k exp(-mu_j^2 P_k). Far from the start every exponential underflows and the
// row's derivatives reach the subnormal range.
class HeatControl final : public NlpModel {
  public:
    HeatControl() {
        const double pi = std::acos(-1.0);
        for (int k = 0; k < kTerms; ++k) {
            double a = k * pi;
            double b = k * pi + 0.5 * pi;
            for (int i = 0; i < 200; ++i) {
                const double m = 0.5 * (a + b);
                const double f = (m * std::sin(m) - std::cos(m)) * (k % 2 != 0 ? -1.0 : 1.0);
                (f > 0.0 ? b : a) = m;
            }
            const double m = 0.5 * (a + b);
            const double amp = 2.0 * std::sin(m) / (m + std::sin(m) * std::cos(m));
            mu_(k) = m;
            s_(k) = 2.0 * amp * (std::cos(m) - std::sin(m) / m);
            w_(k) = amp * m * m;
        }
        for (int i = 0; i < kTerms; ++i) {
            for (int j = 0; j < kTerms; ++j) {
                const double a = mu_(i);
                const double b = mu_(j);
                const double inner = i == j ? 1.0 + std::sin(2.0 * a) / (2.0 * a)
                                            : std::sin(a + b) / (a + b) + std::sin(a - b) / (a - b);
                r_(i, j) = 0.5 * inner * w_(i) * w_(j);
            }
        }
    }

    Index n() const override { return 4; }
    Index me() const override { return 0; }
    Index mi() const override { return 1; }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return Vec{{0.5, -0.5, 0.5, -0.5}}; }
    double eval_f(const Vec &x) const override { return x.squaredNorm(); }
    Vec eval_grad(const Vec &x) const override { return 2.0 * x; }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override { return Vec::Constant(1, terms(x).value - 1e-4); }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 4); }
    SpMatRM eval_jac_i(const Vec &x) const override {
        return sparse((tails(x).transpose() * terms(x).grad).transpose(), false);
    }
    SpMatRM eval_hess(const Vec &x, double obj_scale, const Vec &, const Vec &li) const override {
        const Terms t = terms(x);
        const Eigen::Matrix4d d = tails(x);
        Eigen::MatrixXd h = 2.0 * obj_scale * Eigen::MatrixXd::Identity(4, 4) +
                            li(0) * (d.transpose() * t.hess * d);
        for (int k = 0; k < 4; ++k) {
            for (int m = k; m < 4; ++m) {
                h(m, m) += 2.0 * li(0) * t.grad(k);
            }
        }
        return sparse(h, true);
    }

  private:
    static constexpr int kTerms = 30;

    // The row's value and its derivatives with respect to P.
    struct Terms {
        double value;
        Eigen::Vector4d grad;
        Eigen::Matrix4d hess;
    };
    Terms terms(const Vec &x) const {
        const Eigen::Vector4d c(1.0, -2.0, 2.0, -2.0);
        Eigen::Vector4d p;
        double tail = 0.0;
        for (int k = 3; k >= 0; --k) {
            tail += x(k) * x(k);
            p(k) = tail;
        }
        Eigen::Matrix<double, kTerms, 4> d1;
        Eigen::Matrix<double, kTerms, 4> d2;
        Eigen::Matrix<double, kTerms, 1> r;
        for (int j = 0; j < kTerms; ++j) {
            const double m2 = mu_(j) * mu_(j);
            for (int k = 0; k < 4; ++k) {
                d1(j, k) = c(k) * std::exp(-m2 * p(k));
                d2(j, k) = -m2 * d1(j, k);
            }
            r(j) = -(1.0 + d1.row(j).sum()) / m2;
        }
        const Eigen::Matrix<double, kTerms, 1> rr = r_ * r;
        const Eigen::Matrix<double, kTerms, 1> w = s_ + 2.0 * rr;
        Terms out{2.0 / 15.0 + s_.dot(r) + r.dot(rr), d1.transpose() * w,
                  2.0 * d1.transpose() * r_ * d1};
        out.hess.diagonal() += d2.transpose() * w;
        return out;
    }
    // dP_k / dx_m = 2 x_m for m >= k.
    static Eigen::Matrix4d tails(const Vec &x) {
        Eigen::Matrix4d d = Eigen::Matrix4d::Zero();
        for (int k = 0; k < 4; ++k) {
            for (int m = k; m < 4; ++m) {
                d(k, m) = 2.0 * x(m);
            }
        }
        return d;
    }

    Eigen::Matrix<double, kTerms, 1> mu_;
    Eigen::Matrix<double, kTerms, 1> s_;
    Eigen::Matrix<double, kTerms, 1> w_;
    Eigen::Matrix<double, kTerms, kTerms> r_;
    Vec lower_ = Vec::Constant(4, -1e30);
    Vec upper_ = Vec::Constant(4, 1e30);
};

SqpResult solve(const NlpModel &model, const Vec &x0) {
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    SqpSolver solver(o);
    return solver.solve(hven::detail::problem_ref(model), x0);
}

// The model's derivatives against central differences at the published start.
TEST(TinyJacobianRows, TheHeatControlDerivativesAreConsistent) {
    const HeatControl m;
    const Vec x = m.start_point();
    const Eigen::MatrixXd jac(m.eval_jac_i(x));
    const Vec li = Vec::Constant(1, 3.0);
    const Eigen::MatrixXd hess =
        Eigen::MatrixXd(m.eval_hess(x, 1.0, Vec(0), li)).selfadjointView<Eigen::Upper>();
    const double h = 1e-5;
    for (Index j = 0; j < 4; ++j) {
        Vec up = x;
        Vec dn = x;
        up(j) += h;
        dn(j) -= h;
        EXPECT_NEAR(jac(0, j), (m.eval_ci(up)(0) - m.eval_ci(dn)(0)) / (2.0 * h), 1e-8);
        const Vec gu = m.eval_grad(up) + 3.0 * Eigen::MatrixXd(m.eval_jac_i(up)).row(0).transpose();
        const Vec gd = m.eval_grad(dn) + 3.0 * Eigen::MatrixXd(m.eval_jac_i(dn)).row(0).transpose();
        EXPECT_LE((hess.col(j) - (gu - gd) / (2.0 * h)).lpNorm<Eigen::Infinity>(), 1e-6);
    }
}

// A start near the published one from which the solve steps to a point whose row has the largest
// derivative 2.28e-312: std::invalid_argument for the library's own scale used to leave solve().
// And that far point as the start itself.
TEST(TinyJacobianRows, TheHeatControlProblemEndsWithAStatus) {
    const HeatControl m;
    const Vec near{
        {0x1.0290a80ed4763p-1, -0x1.f6e6f7089e824p-2, 0x1.02f6b6d2820d5p-1, -0x1.fc34251b504f2p-2}};
    const Vec far{{9.79774, 0.0, 29.6215, 0.0}};
    const double largest = Eigen::MatrixXd(m.eval_jac_i(far)).cwiseAbs().maxCoeff();
    EXPECT_LT(largest, std::numeric_limits<double>::min());
    for (const Vec &x0 : {near, far, m.start_point()}) {
        SCOPED_TRACE(x0.transpose());
        SqpResult r;
        ASSERT_NO_THROW(r = solve(m, x0));
        EXPECT_NE(r.status, SolveStatus::kInterrupted);
        EXPECT_TRUE(r.x.allFinite());
    }
}

// min 1/2 |x|^2 - x1 s.t. x0 + x1 = 1 and t x2 = 0: the answer is (0, 1, 0) for every t.
class TinyRow final : public NlpModel {
  public:
    explicit TinyRow(double t) : t_(t) {}
    Index n() const override { return 3; }
    Index me() const override { return 2; }
    Index mi() const override { return 0; }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return Vec::Constant(3, 0.25); }
    double eval_f(const Vec &x) const override { return 0.5 * x.squaredNorm() - x(1); }
    Vec eval_grad(const Vec &x) const override { return Vec{{x(0), x(1) - 1.0, x(2)}}; }
    Vec eval_ce(const Vec &x) const override { return Vec{{x(0) + x(1) - 1.0, t_ * x(2)}}; }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_jac_e(const Vec &) const override {
        return sparse((Eigen::MatrixXd(2, 3) << 1.0, 1.0, 0.0, 0.0, 0.0, t_).finished(), false);
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 3); }
    SpMatRM eval_hess(const Vec &, double s, const Vec &, const Vec &) const override {
        return sparse(s * Eigen::MatrixXd::Identity(3, 3), true);
    }

  private:
    double t_;
    Vec lower_ = Vec::Constant(3, -10.0);
    Vec upper_ = Vec::Constant(3, 10.0);
};

// A row of one tiny derivative, and an all-zero row, under every subproblem solver: a status and a
// finite point, never an exception. With the variables unscaled the answer is found; the default
// column scaling takes the tiny row's column to its largest factor, and what it makes of the
// solve is not this test's subject.
TEST(TinyJacobianRows, ATinyOrZeroRowEndsWithAStatus) {
    for (const double t : {1e-160, 1e-300, 2.28e-312, 0x1p-1074, 0.0}) {
        for (const QpMode mode : {QpMode::kWalk, QpMode::kSsn, QpMode::kIpqp}) {
            for (const SqpColumnScaling columns :
                 {SqpColumnScaling::kAuto, SqpColumnScaling::kOff}) {
                SCOPED_TRACE(::testing::Message() << t << " mode " << static_cast<int>(mode)
                                                  << " columns " << static_cast<int>(columns));
                const TinyRow m(t);
                SqpOptions o = with_sqp_walk();
                o.common.verbosity = Verbosity::kSilent;
                o.qp_mode = mode;
                o.column_scaling = columns;
                SqpSolver solver(o);
                SqpResult r;
                ASSERT_NO_THROW(r = solver.solve(hven::detail::problem_ref(m), m.start_point()));
                EXPECT_TRUE(r.x.allFinite());
                if (columns == SqpColumnScaling::kOff) {
                    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
                    EXPECT_LE((r.x - Vec{{0.0, 1.0, 0.0}}).lpNorm<Eigen::Infinity>(), 1e-6);
                }
            }
        }
    }
}

#if defined(HVEN_HAS_QP_KERNEL)
// The same with the active-set kernel for the main subproblems; the walk still answers
// what the kernel does not, and restoration.
SqpResult solve_with_kernel(const NlpModel &m, const Vec &x0, SqpColumnScaling columns,
                            Index &answers) {
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    o.column_scaling = columns;
    SqpSolver solver(o);
    hven::detail::SqpSolverAccess::impl(solver).use_active_set_kernel(true);
    const SqpResult r = solver.solve(hven::detail::problem_ref(m), x0);
    const hven::detail::MainKernelCounts &k =
        hven::detail::SqpSolverAccess::impl(solver).kernel_counts();
    EXPECT_GT(k.asked, 0) << "the premise: the kernel is asked";
    answers += k.optimal + k.inexact + k.infeasible;
    return r;
}

TEST(TinyJacobianRows, WithTheKernelATinyOrZeroRowEndsWithAStatus) {
    Index answers = 0;
    for (const double t : {1e-160, 1e-300, 2.28e-312, 0x1p-1074, 0.0}) {
        for (const SqpColumnScaling columns : {SqpColumnScaling::kAuto, SqpColumnScaling::kOff}) {
            SCOPED_TRACE(::testing::Message() << t << " columns " << static_cast<int>(columns));
            const TinyRow m(t);
            SqpResult r;
            ASSERT_NO_THROW(r = solve_with_kernel(m, m.start_point(), columns, answers));
            EXPECT_TRUE(r.x.allFinite());
            if (columns == SqpColumnScaling::kOff && t == 0x1p-1074) {
                // The kernel finds no basis with the smallest subnormal number.
                EXPECT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
            } else if (columns == SqpColumnScaling::kOff) {
                EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
                EXPECT_LE((r.x - Vec{{0.0, 1.0, 0.0}}).lpNorm<Eigen::Infinity>(), 1e-6);
            }
        }
    }
    EXPECT_GT(answers, 0);
}
#endif

} // namespace
