// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_restoration_second_order.cpp -- the restoration certificate's second-order check, design
// v2 (detail/sqp/globalization/second_order_certificate.h and
// docs/notes/2026-12-ainf-second-order-certificate.md).
//
//   SecondOrderCheck.*          the check alone at hand-derived points and prices, exact second
//                               derivatives and differences: refutations (a saddle, a maximum, a
//                               ridge on an unpriced bound, both weak-face branches, both endpoint
//                               orientations of equality and inequality kinks), passes (a convex
//                               and a flat minimum, priced and fixed bounds), LIMITED (a nonsmooth
//                               genuine minimum), the review's three counterexamples, column-scaled
//                               copies, difference noise, the large tier, and the limits.
//   SqpSecondOrderCertificate.* the driver: the false-infeasibility shapes now solve, controls stay
//                               certified (passed or limited, said so), the refuted exit and its
//                               stop reason, three completed escapes, the counterexamples end to
//                               end, work / time / stop limits inside the check, and the counting
//                               model (counters == the model's own callback tallies).
//
// The verdicts are properties of the problems (hand-derived in each fixture's note) and are
// asserted tightly; iteration and evaluation counts are observations and are not pinned.

#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <thread>
#include <vector>

#include <Eigen/SparseCore>
#include <gtest/gtest.h>

#include <hven/core/compiler.h>
#include <hven/core/stop.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/globalization/second_order_certificate.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>
#include <hven/sqp/sqp_solver.h>
#include <hven/sqp/sqp_solver_types.h>
#include <hven/trace/trace.h>

// by-value model callbacks, as every analytic fixture in this directory
HVEN_SUPPRESS_DEPRECATED_BEGIN

namespace hven {
namespace {

using detail::check_restoration_second_order;
using detail::NlpModel;
using detail::SecondOrderCheckInput;
using detail::SecondOrderCheckResult;
using detail::SecondOrderLimit;
using detail::SecondOrderLimitedReason;
using detail::SecondOrderOutcome;
using detail::SecondOrderTier;

constexpr double kInf = std::numeric_limits<double>::infinity();

/// Every entry stored, zeros included: a model's pattern must not depend on the point.
SpMatRM dense_to_sparse(const Mat &A) {
    SpMatRM S(A.rows(), A.cols());
    for (Index r = 0; r < A.rows(); ++r) {
        for (Index c = 0; c < A.cols(); ++c) {
            S.insert(r, c) = A(r, c);
        }
    }
    S.makeCompressed();
    return S;
}
SpMatRM upper_of(const Mat &A) {
    SpMatRM S(A.rows(), A.cols());
    for (Index r = 0; r < A.rows(); ++r) {
        for (Index c = r; c < A.cols(); ++c) {
            S.insert(r, c) = A(r, c);
        }
    }
    S.makeCompressed();
    return S;
}

/// A model from callables (dense derivatives, every entry stored).
struct FnModel final : NlpModel {
    Index n_ = 0, me_ = 0, mi_ = 0;
    Vec lo_, up_, x0_;
    std::function<double(const Vec &)> f = [](const Vec &) { return 0.0; };
    std::function<Vec(const Vec &)> grad, ce, ci;
    std::function<Mat(const Vec &)> je, ji;
    std::function<Mat(const Vec &, double, const Vec &, const Vec &)> hess;

    FnModel(Index n, Index me, Index mi)
        : n_(n), me_(me), mi_(mi), lo_(Vec::Constant(n, -kInf)), up_(Vec::Constant(n, kInf)),
          x0_(Vec::Zero(n)) {
        grad = [n](const Vec &) { return Vec(Vec::Zero(n)); };
        ce = [](const Vec &) { return Vec(0); };
        ci = [](const Vec &) { return Vec(0); };
        je = [n](const Vec &) { return Mat(0, n); };
        ji = [n](const Vec &) { return Mat(0, n); };
    }
    Index n() const override { return n_; }
    Index me() const override { return me_; }
    Index mi() const override { return mi_; }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return x0_; }
    double eval_f(const Vec &x) const override { return f(x); }
    Vec eval_grad(const Vec &x) const override { return grad(x); }
    Vec eval_ce(const Vec &x) const override { return ce(x); }
    Vec eval_ci(const Vec &x) const override { return ci(x); }
    SpMatRM eval_jac_e(const Vec &x) const override { return dense_to_sparse(je(x)); }
    SpMatRM eval_jac_i(const Vec &x) const override { return dense_to_sparse(ji(x)); }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &le, const Vec &li) const override {
        return upper_of(hess(x, s, le, li));
    }
};

/// The column-scaled copy x = D x~ of @p m: c~(x~) = c(D x~), J~ = J D, H~ = D H D.
FnModel scaled(const FnModel &m, const Vec &D) {
    FnModel s(m.n_, m.me_, m.mi_);
    s.lo_ = m.lo_.cwiseQuotient(D);
    s.up_ = m.up_.cwiseQuotient(D);
    s.x0_ = m.x0_.cwiseQuotient(D);
    s.f = [m, D](const Vec &x) { return m.f(D.cwiseProduct(x)); };
    s.grad = [m, D](const Vec &x) { return Vec(D.cwiseProduct(m.grad(D.cwiseProduct(x)))); };
    s.ce = [m, D](const Vec &x) { return m.ce(D.cwiseProduct(x)); };
    s.ci = [m, D](const Vec &x) { return m.ci(D.cwiseProduct(x)); };
    s.je = [m, D](const Vec &x) { return Mat(m.je(D.cwiseProduct(x)) * D.asDiagonal()); };
    s.ji = [m, D](const Vec &x) { return Mat(m.ji(D.cwiseProduct(x)) * D.asDiagonal()); };
    s.hess = [m, D](const Vec &x, double o, const Vec &le, const Vec &li) {
        return Mat(D.asDiagonal() * m.hess(D.cwiseProduct(x), o, le, li) * D.asDiagonal());
    };
    return s;
}

// ---------------------------------------------------------------------------------------------
// Fixtures. Each note gives the point, the prices and what h does there.
// ---------------------------------------------------------------------------------------------

// FLETCHER-LIKE. cE = 1 - x1^2 at (0, 3): violated, zero gradient, h = 1 - t^2 along x1 (a strict
// local maximum). f = (x2 - 3)^2. Optimum (+-1, 3).
FnModel fletcher() {
    FnModel m(2, 1, 0);
    m.f = [](const Vec &x) { return (x(1) - 3) * (x(1) - 3); };
    m.grad = [](const Vec &x) { return Vec{{0.0, 2 * (x(1) - 3)}}; };
    m.ce = [](const Vec &x) { return Vec{{1 - x(0) * x(0)}}; };
    m.je = [](const Vec &x) { return Mat{{-2 * x(0), 0.0}}; };
    m.hess = [](const Vec &, double s, const Vec &le, const Vec &) {
        return Mat{{-2 * le(0), 0.0}, {0.0, 2 * s}};
    };
    return m;
}

// HS88-LIKE. cI = 1 + x1^2 - x2^2 <= 0 at the origin: violated, zero gradient, a saddle of h.
FnModel saddle() {
    FnModel m(2, 0, 1);
    m.f = [](const Vec &x) { return x.squaredNorm(); };
    m.grad = [](const Vec &x) { return Vec(2 * x); };
    m.ci = [](const Vec &x) { return Vec{{1 + x(0) * x(0) - x(1) * x(1)}}; };
    m.ji = [](const Vec &x) { return Mat{{2 * x(0), -2 * x(1)}}; };
    m.hess = [](const Vec &, double s, const Vec &, const Vec &li) {
        return Mat{{2 * s + 2 * li(0), 0.0}, {0.0, 2 * s - 2 * li(0)}};
    };
    return m;
}

// LOOTSMA-LIKE. cE = 1 - x1^2, x1 in [0, 10], at (0, 1): the bound carries no price (weak,
// d1 >= 0) and h falls into the box. f = (x2 - 1)^2. Optimum (1, 1).
FnModel ridge() {
    FnModel m = fletcher();
    m.lo_(0) = 0.0;
    m.up_(0) = 10.0;
    m.x0_ << -1.0, 0.0;
    m.f = [](const Vec &x) { return (x(1) - 1) * (x(1) - 1); };
    m.grad = [](const Vec &x) { return Vec{{0.0, 2 * (x(1) - 1)}}; };
    return m;
}

// CONTROL, CONVEX. x1 + x2 = 1 and x1 + x2 = 2: h >= 1, H = 0.
FnModel convex_pair() {
    FnModel m(2, 2, 0);
    m.f = [](const Vec &x) { return x.squaredNorm(); };
    m.grad = [](const Vec &x) { return Vec(2 * x); };
    m.ce = [](const Vec &x) { return Vec{{x(0) + x(1) - 1, x(0) + x(1) - 2}}; };
    m.je = [](const Vec &) { return Mat{{1.0, 1.0}, {1.0, 1.0}}; };
    m.hess = [](const Vec &, double s, const Vec &, const Vec &) {
        return Mat{{2 * s, 0.0}, {0.0, 2 * s}};
    };
    return m;
}

// CONTROL, FLAT (BURKEHAN-like). cI1 = 1 - r^2, cI2 = r^2 - 1/4: h = 3/4 on the annulus, H = 0.
FnModel annulus() {
    FnModel m(2, 0, 2);
    m.x0_ << 2.0, 0.0;
    m.f = [](const Vec &x) { return x(0); };
    m.grad = [](const Vec &) { return Vec{{1.0, 0.0}}; };
    m.ci = [](const Vec &x) {
        const double r2 = x.squaredNorm();
        return Vec{{1 - r2, r2 - 0.25}};
    };
    m.ji = [](const Vec &x) { return Mat{{-2 * x(0), -2 * x(1)}, {2 * x(0), 2 * x(1)}}; };
    m.hess = [](const Vec &, double, const Vec &, const Vec &li) {
        const double c = 2 * (li(1) - li(0));
        return Mat{{c, 0.0}, {0.0, c}};
    };
    return m;
}

// CONTROL, NONSMOOTH GENUINE MINIMUM (LEWISPOL-like). cE1 = x2 - x1^2 (kink, price 1/2: strong,
// cone d2 = 0), cE2 = (x2 - 1)/2 violated. Single-multiplier curvature -1 along e1, but the
// composite h'' = |q1| + 0 = 2 > 0: h = 1/2 + t^2 along it, a strict local minimum.
FnModel lewispol() {
    FnModel m(2, 2, 0);
    m.f = [](const Vec &x) { return x(1); };
    m.grad = [](const Vec &) { return Vec{{0.0, 1.0}}; };
    m.ce = [](const Vec &x) { return Vec{{x(1) - x(0) * x(0), 0.5 * (x(1) - 1)}}; };
    m.je = [](const Vec &x) { return Mat{{-2 * x(0), 1.0}, {0.0, 0.5}}; };
    m.hess = [](const Vec &, double, const Vec &le, const Vec &) {
        return Mat{{-2 * le(0), 0.0}, {0.0, 0.0}};
    };
    return m;
}

// REVIEW COUNTEREXAMPLE (a). Kink rows c1 = x1, c2 = -x1 (prices 1/2, 1/2: two strong rows of
// rank ONE), violated c3 = 1 - x2^2. The cone is span{e2}, along which h = 1 - t^2: a strict
// maximum. v1 counted rows, read face dimension 0 and passed. f = x1^2 + (x2 - 2)^2.
FnModel dup_kinks() {
    FnModel m(2, 3, 0);
    m.f = [](const Vec &x) { return x(0) * x(0) + (x(1) - 2) * (x(1) - 2); };
    m.grad = [](const Vec &x) { return Vec{{2 * x(0), 2 * (x(1) - 2)}}; };
    m.ce = [](const Vec &x) { return Vec{{x(0), -x(0), 1 - x(1) * x(1)}}; };
    m.je = [](const Vec &x) { return Mat{{1.0, 0.0}, {-1.0, 0.0}, {0.0, -2 * x(1)}}; };
    m.hess = [](const Vec &, double s, const Vec &le, const Vec &) {
        return Mat{{2 * s, 0.0}, {0.0, 2 * s - 2 * le(2)}};
    };
    return m;
}

// REVIEW COUNTEREXAMPLE (b). Kink row -x^2 (price 1/2), violated M - 1e-4 x^4, M = 1e12:
// h = M + x^2 - 1e-4 x^4, a STRICT local minimizer whose single-multiplier curvature is -1 and
// whose decrease lies beyond t = 70. v1 probed at t = 141 and escaped. Genuinely infeasible.
FnModel remote_decrease() {
    constexpr double kM = 1e12;
    FnModel m(1, 2, 0);
    m.f = [](const Vec &x) { return x(0) * x(0); };
    m.grad = [](const Vec &x) { return Vec{{2 * x(0)}}; };
    m.ce = [](const Vec &x) {
        const double t = x(0);
        return Vec{{-t * t, kM - 1e-4 * t * t * t * t}};
    };
    m.je = [](const Vec &x) {
        const double t = x(0);
        return Mat{{-2 * t}, {-4e-4 * t * t * t}};
    };
    m.hess = [](const Vec &x, double s, const Vec &le, const Vec &) {
        const double t = x(0);
        return Mat{{2 * s - 2 * le(0) - 12e-4 * t * t * le(1)}};
    };
    return m;
}

// splitmix64, as the certificate's own generator (v1's CG starts were built from it).
double hash_uniform(std::uint64_t i, std::uint64_t j) {
    std::uint64_t z = i * 0x9E3779B97F4A7C15ULL + j + 0x632BE59BD9B4E019ULL;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    z ^= z >> 31;
    return static_cast<double>(z >> 11) * (2.0 / 9007199254740992.0) - 1.0;
}

/// A unit vector of R^4 orthogonal to v1's three deterministic CG right-hand sides.
Vec hidden_u() {
    std::vector<Vec> b;
    for (unsigned s = 0; s < 3; ++s) {
        Vec v(4);
        for (Index i = 0; i < 4; ++i) {
            v(i) = hash_uniform(static_cast<std::uint64_t>(i), 0xA1F0ULL + s);
        }
        for (const Vec &w : b) {
            v -= w.dot(v) * w;
        }
        b.push_back(v.normalized());
    }
    Vec u{{1.0, 2.0, 3.0, 4.0}};
    for (int pass = 0; pass < 2; ++pass) {
        for (const Vec &w : b) {
            u -= w.dot(u) * w;
        }
    }
    return u.normalized();
}

// REVIEW COUNTEREXAMPLE (c). n = 4, violated cE = 1 - (u'x)^2 / 2 with u orthogonal to v1's
// fixed starts: H = -u u', a strict maximum of h along u that v1's CG never saw. f = |x|^2 / 2;
// optimum x = +-sqrt(2) u.
FnModel hidden_curvature() {
    const Vec u = hidden_u();
    FnModel m(4, 1, 0);
    m.f = [](const Vec &x) { return 0.5 * x.squaredNorm(); };
    m.grad = [](const Vec &x) { return x; };
    m.ce = [u](const Vec &x) {
        const double p = u.dot(x);
        return Vec{{1 - 0.5 * p * p}};
    };
    m.je = [u](const Vec &x) { return Mat(-(u.dot(x)) * u.transpose()); };
    m.hess = [u](const Vec &, double s, const Vec &le, const Vec &) {
        return Mat(s * Mat::Identity(4, 4) - le(0) * u * u.transpose());
    };
    return m;
}

// BOTH WEAK-FACE BRANCHES. Kink inequalities b1 = x1 - 2 x2, b2 = -x1 - 2 x2 at prices 0 (weak:
// b.d <= 0), violated cI3 = 1 - x1^2/2 + x2^2/2. H = diag(-1, 1); its negative eigenvector +-e1
// leaves the cone {x2 >= |x1| / 2} on both signs, and the negative curvature lives on the two
// child faces only: along (+-2, 1)/sqrt(5), d'Hd = -3/5 and h decreases.
FnModel two_weak_faces() {
    FnModel m(2, 0, 3);
    m.ci = [](const Vec &x) {
        return Vec{{x(0) - 2 * x(1), -x(0) - 2 * x(1), 1 - 0.5 * x(0) * x(0) + 0.5 * x(1) * x(1)}};
    };
    m.ji = [](const Vec &x) { return Mat{{1.0, -2.0}, {-1.0, -2.0}, {-x(0), x(1)}}; };
    m.hess = [](const Vec &, double, const Vec &, const Vec &li) {
        return Mat{{-li(2), 0.0}, {0.0, li(2)}};
    };
    return m;
}

// ENDPOINT ORIENTATIONS. A kink row at an interval end and a violated row balancing it, h falling
// only on the allowed side: equality c1 = x1 at lambda = s (s = +-1; allowed s d1 >= 0) with
// c2 = 1 - s x1 - x1^2/2 + x2^2/2; inequality c1 = x1 <= 0 at mu = 1 (allowed d1 >= 0) with
// c2 = 1 - x1 - ..., or at mu = 0 (allowed d1 <= 0) with c2 = 1 - x1^2/2 + x2^2/2.
FnModel equality_end(double s) {
    FnModel m(2, 2, 0);
    m.ce = [s](const Vec &x) {
        return Vec{{x(0), 1 - s * x(0) - 0.5 * x(0) * x(0) + 0.5 * x(1) * x(1)}};
    };
    m.je = [s](const Vec &x) { return Mat{{1.0, 0.0}, {-s - x(0), x(1)}}; };
    m.hess = [](const Vec &, double, const Vec &le, const Vec &) {
        return Mat{{-le(1), 0.0}, {0.0, le(1)}};
    };
    return m;
}
FnModel inequality_end(bool mu_one) {
    const double lin = mu_one ? 1.0 : 0.0;
    FnModel m(2, 0, 2);
    m.ci = [lin](const Vec &x) {
        return Vec{{x(0), 1 - lin * x(0) - 0.5 * x(0) * x(0) + 0.5 * x(1) * x(1)}};
    };
    m.ji = [lin](const Vec &x) { return Mat{{1.0, 0.0}, {-lin - x(0), x(1)}}; };
    m.hess = [](const Vec &, double, const Vec &, const Vec &li) {
        return Mat{{-li(1), 0.0}, {0.0, li(1)}};
    };
    return m;
}

// PRICED / FIXED BOUND. c = 1 + x1 - x1^2/2 + x2^2/2, x1 >= 0 (or fixed at 0), at the origin:
// g = J'm = e1 > 0 prices the bound (strong, d1 = 0) and the cone is span{e2}, where h curves
// up. h = 1 + t - t^2/2 into the box: first-order increase, a genuine local minimum.
FnModel priced_bound(bool fixed) {
    FnModel m(2, 1, 0);
    m.lo_(0) = 0.0;
    m.up_(0) = fixed ? 0.0 : 5.0;
    m.ce = [](const Vec &x) { return Vec{{1 + x(0) - 0.5 * x(0) * x(0) + 0.5 * x(1) * x(1)}}; };
    m.je = [](const Vec &x) { return Mat{{1 - x(0), x(1)}}; };
    m.hess = [](const Vec &, double, const Vec &le, const Vec &) {
        return Mat{{-le(0), 0.0}, {0.0, le(0)}};
    };
    return m;
}

// DIFFERENCE NOISE. c = 1 + x2^2/2, but the Jacobian's x1 entry carries a deterministic
// 1e-9 sin(1e9 x1) wobble (zero at x1 = 0): h is flat in x1, a difference of the Jacobian along e1
// reads a curvature of either sign far above its rounding bound. Never a refutation.
FnModel noisy() {
    FnModel m(2, 1, 0);
    m.ce = [](const Vec &x) { return Vec{{1 + 0.5 * x(1) * x(1)}}; };
    m.je = [](const Vec &x) { return Mat{{1e-9 * std::sin(1e9 * x(0)), x(1)}}; };
    m.hess = [](const Vec &, double, const Vec &le, const Vec &) {
        return Mat{{0.0, 0.0}, {0.0, le(0)}};
    };
    return m;
}

// LARGE TIER (n = 120 > the dense threshold): c = 1 - k x1^2/2 + sum_{i>=2} x_i^2/2 at 0 (k = 1:
// a saddle, refuted; k = -1: convex, passes under exact derivatives); and a LEWISPOL-like large
// problem whose single-multiplier negative curvature the composite refuses (LIMITED).
constexpr Index kLargeN = 120;
FnModel large_quadratic(double k) {
    FnModel m(kLargeN, 1, 0);
    m.ce = [k](const Vec &x) {
        return Vec{{1 - 0.5 * k * x(0) * x(0) + 0.5 * x.tail(kLargeN - 1).squaredNorm()}};
    };
    m.je = [k](const Vec &x) {
        Mat J(1, kLargeN);
        J(0, 0) = -k * x(0);
        J.rightCols(kLargeN - 1) = x.tail(kLargeN - 1).transpose();
        return J;
    };
    m.hess = [k](const Vec &, double, const Vec &le, const Vec &) {
        Mat H = le(0) * Mat::Identity(kLargeN, kLargeN);
        H(0, 0) = -k * le(0);
        return H;
    };
    return m;
}
FnModel large_lewispol() {
    FnModel m(kLargeN, 2, 0);
    m.ce = [](const Vec &x) {
        return Vec{
            {x(1) - x(0) * x(0), 0.5 * (x(1) - 1) - 0.5 * x.tail(kLargeN - 2).squaredNorm()}};
    };
    m.je = [](const Vec &x) {
        Mat J = Mat::Zero(2, kLargeN);
        J(0, 0) = -2 * x(0);
        J(0, 1) = 1.0;
        J(1, 1) = 0.5;
        J.row(1).tail(kLargeN - 2) = -x.tail(kLargeN - 2).transpose();
        return J;
    };
    m.hess = [](const Vec &, double, const Vec &le, const Vec &) {
        Mat H = Mat::Zero(kLargeN, kLargeN);
        H(0, 0) = -2 * le(0);
        H.bottomRightCorner(kLargeN - 2, kLargeN - 2) =
            -le(1) * Mat::Identity(kLargeN - 2, kLargeN - 2);
        return H;
    };
    return m;
}

SecondOrderCheckInput input_at(const NlpModel &m, const Vec &x, const Vec &le, const Vec &li,
                               bool exact) {
    SecondOrderCheckInput in;
    in.model = &m;
    in.x = x;
    in.lambda_e = le;
    in.lambda_i = li;
    in.feas_tol = 1e-6;
    in.stationarity_tol = 1e-8;
    in.exact_hessian = exact;
    return in;
}

class SecondOrderCheck : public ::testing::TestWithParam<bool> {};

TEST_P(SecondOrderCheck, AZeroGradientMaximumIsRefuted) {
    const FnModel m = fletcher();
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec{{0.0, 3.0}}, Vec{{1.0}}, Vec(0), GetParam()));
    ASSERT_EQ(r.outcome, SecondOrderOutcome::kRefuted);
    EXPECT_EQ(r.tier, SecondOrderTier::kDense);
    EXPECT_DOUBLE_EQ(r.h0, 1.0);
    EXPECT_LT(r.h_escape, r.h0);
    EXPECT_EQ(r.cone_dim, 2);
    EXPECT_NEAR(r.composite_curvature, -2.0, 1e-5) << "sigma q = -2 along e1";
    EXPECT_GT(r.probe_step, 0.0);
    EXPECT_EQ(r.hessian_evals, GetParam() ? 1 : 0);
    EXPECT_GE(r.jacobian_evals, 1) << "the composite's one directional difference";
}

TEST_P(SecondOrderCheck, AnOriginSaddleIsRefuted) {
    const FnModel m = saddle();
    const SecondOrderCheckResult r =
        check_restoration_second_order(input_at(m, Vec::Zero(2), Vec(0), Vec{{1.0}}, GetParam()));
    ASSERT_EQ(r.outcome, SecondOrderOutcome::kRefuted);
    EXPECT_NEAR(r.composite_curvature, -2.0, 1e-5);
    EXPECT_NEAR(r.x_escape(0), 0.0, 1e-12) << "along e2";
}

TEST_P(SecondOrderCheck, ARidgeOnAnUnpricedBoundIsRefutedIntoTheBox) {
    const FnModel m = ridge();
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec{{0.0, 1.0}}, Vec{{1.0}}, Vec(0), GetParam()));
    ASSERT_EQ(r.outcome, SecondOrderOutcome::kRefuted);
    EXPECT_GT(r.x_escape(0), 0.0) << "into the box, the weak bound's allowed side";
}

TEST_P(SecondOrderCheck, AConvexMinimumPasses) {
    const FnModel m = convex_pair();
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec{{0.75, 0.75}}, Vec{{1.0, -1.0}}, Vec(0), GetParam()));
    EXPECT_EQ(r.outcome, SecondOrderOutcome::kPassed);
    EXPECT_EQ(r.x_escape.size(), 0);
}

TEST_P(SecondOrderCheck, AFlatMinimumPassesZeroCurvatureNeverRefutes) {
    const FnModel m = annulus();
    const double c = std::sqrt(0.25);
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec{{c, c}}, Vec(0), Vec{{1.0, 1.0}}, GetParam()));
    EXPECT_EQ(r.outcome, SecondOrderOutcome::kPassed);
}

TEST_P(SecondOrderCheck, ANonsmoothGenuineMinimumIsLimitedNeverRefuted) {
    const FnModel m = lewispol();
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec::Zero(2), Vec{{0.5, -1.0}}, Vec(0), GetParam()));
    EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited)
        << "the single multiplier shows -1 on the cone, the composite +2: neither proven";
    EXPECT_EQ(r.limited_reason, SecondOrderLimitedReason::kUnconfirmed);
    EXPECT_NEAR(r.generator_curvature, -1.0, 1e-5);
    EXPECT_NEAR(r.composite_curvature, 2.0, 1e-5);
    EXPECT_EQ(r.cone_dim, 1);
}

TEST_P(SecondOrderCheck, ReviewA_DuplicateKinkRowsAreRankRevealedAndTheMaximumRefuted) {
    const FnModel m = dup_kinks();
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec::Zero(2), Vec{{0.5, 0.5, 1.0}}, Vec(0), GetParam()));
    EXPECT_EQ(r.cone_dim, 1) << "rank(A) = 1, not the row count 2";
    ASSERT_EQ(r.outcome, SecondOrderOutcome::kRefuted);
    EXPECT_NEAR(r.x_escape(0), 0.0, 1e-12) << "along e2, inside the cone";
    EXPECT_NEAR(r.composite_curvature, -2.0, 1e-5);
}

TEST_P(SecondOrderCheck, ReviewB_AStrictLocalMinimizerWithARemoteDecreaseIsNeverRefuted) {
    const FnModel m = remote_decrease();
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec::Zero(1), Vec{{0.5, 1.0}}, Vec(0), GetParam()));
    EXPECT_NE(r.outcome, SecondOrderOutcome::kRefuted);
    EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
    EXPECT_NEAR(r.generator_curvature, -1.0, 1e-4) << "the generator still proposes e1";
    EXPECT_NEAR(r.composite_curvature, 2.0, 1e-4) << "|q1| + q2 = 2 + 0 decides";
    EXPECT_EQ(r.value_evals, 0) << "no probe is even taken";
}

TEST_P(SecondOrderCheck, ReviewC_CurvatureOrthogonalToAnyFixedStartIsFoundInTheSmallTier) {
    const FnModel m = hidden_curvature();
    const SecondOrderCheckResult r =
        check_restoration_second_order(input_at(m, Vec::Zero(4), Vec{{1.0}}, Vec(0), GetParam()));
    ASSERT_EQ(r.outcome, SecondOrderOutcome::kRefuted);
    const Vec u = hidden_u();
    const Vec d = r.x_escape.normalized();
    EXPECT_NEAR(std::abs(d.dot(u)), 1.0, 1e-6) << "the escape is along u";
}

TEST_P(SecondOrderCheck, BothWeakFaceBranchesAreEnumerated) {
    const FnModel m = two_weak_faces();
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec::Zero(2), Vec(0), Vec{{0.0, 0.0, 1.0}}, GetParam()));
    ASSERT_EQ(r.outcome, SecondOrderOutcome::kRefuted);
    EXPECT_GE(r.faces, 2) << "the whole-span face, then a child";
    EXPECT_NEAR(r.composite_curvature, -0.6, 1e-5);
    EXPECT_NEAR(std::abs(r.x_escape(0)), 2.0 * r.x_escape(1), 1e-9) << "on a boundary ray";
    EXPECT_GT(r.x_escape(1), 0.0);
}

TEST_P(SecondOrderCheck, EqualityEndpointOrientationsEscapeOnTheAllowedSideOnly) {
    for (const double s : {1.0, -1.0}) {
        const FnModel m = equality_end(s);
        const SecondOrderCheckResult r = check_restoration_second_order(
            input_at(m, Vec::Zero(2), Vec{{s, 1.0}}, Vec(0), GetParam()));
        ASSERT_EQ(r.outcome, SecondOrderOutcome::kRefuted) << s;
        EXPECT_GT(s * r.x_escape(0), 0.0) << s;
        EXPECT_NEAR(r.composite_curvature, -1.0, 1e-5) << s << ": sign(a.d) q1 + q2 = 0 - 1";
    }
}

TEST_P(SecondOrderCheck, InequalityEndpointOrientationsEscapeOnTheAllowedSideOnly) {
    for (const bool mu_one : {true, false}) {
        const FnModel m = inequality_end(mu_one);
        const SecondOrderCheckResult r = check_restoration_second_order(
            input_at(m, Vec::Zero(2), Vec(0), Vec{{mu_one ? 1.0 : 0.0, 1.0}}, GetParam()));
        ASSERT_EQ(r.outcome, SecondOrderOutcome::kRefuted) << mu_one;
        EXPECT_GT((mu_one ? 1.0 : -1.0) * r.x_escape(0), 0.0) << mu_one;
    }
}

TEST_P(SecondOrderCheck, PricedAndFixedBoundsHoldTheirCoordinateAndPass) {
    for (const bool fixed : {false, true}) {
        const FnModel m = priced_bound(fixed);
        const SecondOrderCheckResult r = check_restoration_second_order(
            input_at(m, Vec::Zero(2), Vec{{1.0}}, Vec(0), GetParam()));
        EXPECT_EQ(r.outcome, SecondOrderOutcome::kPassed) << fixed;
        EXPECT_EQ(r.cone_dim, 1) << fixed;
    }
}

TEST_P(SecondOrderCheck, AStationarityFloorKeepsARoundoffBoundPriceFromHoldingTheCoordinate) {
    // The ridge with a roundoff-level positive gradient at the bound: g1 = J'm = +1e-17 is a
    // "price" of the right sign, but below the stationarity floor, so the bound stays WEAK and the
    // decrease into the box is found (v1's purely relative test held the coordinate: review 7).
    FnModel m = ridge();
    m.je = [](const Vec &x) { return Mat{{-2 * x(0) + 1e-17, 0.0}}; };
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec{{0.0, 1.0}}, Vec{{1.0}}, Vec(0), GetParam()));
    ASSERT_EQ(r.outcome, SecondOrderOutcome::kRefuted);
    EXPECT_GT(r.x_escape(0), 0.0);
}

TEST_P(SecondOrderCheck, ColumnScaledCopiesGiveTheSameVerdict) {
    const Vec D2{{1e4, 1.0}};
    const Vec D2b{{1.0, 1e-3}};
    struct Case {
        FnModel m;
        Vec x, le, li;
    };
    const std::vector<Case> cases = {
        {fletcher(), Vec{{0.0, 3.0}}, Vec{{1.0}}, Vec(0)},
        {saddle(), Vec::Zero(2), Vec(0), Vec{{1.0}}},
        {ridge(), Vec{{0.0, 1.0}}, Vec{{1.0}}, Vec(0)},
        {convex_pair(), Vec{{0.75, 0.75}}, Vec{{1.0, -1.0}}, Vec(0)},
        {lewispol(), Vec::Zero(2), Vec{{0.5, -1.0}}, Vec(0)},
        {dup_kinks(), Vec::Zero(2), Vec{{0.5, 0.5, 1.0}}, Vec(0)},
        {two_weak_faces(), Vec::Zero(2), Vec(0), Vec{{0.0, 0.0, 1.0}}},
        {priced_bound(false), Vec::Zero(2), Vec{{1.0}}, Vec(0)},
    };
    for (std::size_t k = 0; k < cases.size(); ++k) {
        const Case &c = cases[k];
        const SecondOrderCheckResult base =
            check_restoration_second_order(input_at(c.m, c.x, c.le, c.li, GetParam()));
        for (const Vec &D : {D2, D2b}) {
            const FnModel s = scaled(c.m, D);
            const SecondOrderCheckResult r = check_restoration_second_order(
                input_at(s, c.x.cwiseQuotient(D), c.le, c.li, GetParam()));
            EXPECT_EQ(r.outcome, base.outcome)
                << "case " << k << " D " << D.transpose() << " reason "
                << static_cast<int>(r.limited_reason) << " vs "
                << static_cast<int>(base.limited_reason) << " h'' " << r.composite_curvature
                << " vs " << base.composite_curvature;
            if (base.outcome == SecondOrderOutcome::kRefuted) {
                // h'' of a unit direction scales with the direction's length in the new metric;
                // its sign is the physical direction's.
                EXPECT_LT(r.composite_curvature, 0.0) << "case " << k;
            }
        }
    }
}

TEST_P(SecondOrderCheck, DifferenceNoiseNearTheThresholdNeverRefutes) {
    const FnModel m = noisy();
    const SecondOrderCheckResult r =
        check_restoration_second_order(input_at(m, Vec::Zero(2), Vec{{1.0}}, Vec(0), GetParam()));
    EXPECT_NE(r.outcome, SecondOrderOutcome::kRefuted)
        << "a noisy curvature reading is only a candidate; the probes see h flat";
}

TEST_P(SecondOrderCheck, LargeTierRefutesASaddleWithAVerifiedDirection) {
    const FnModel m = large_quadratic(1.0);
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec::Zero(kLargeN), Vec{{1.0}}, Vec(0), GetParam()));
    EXPECT_EQ(r.tier, SecondOrderTier::kLarge);
    ASSERT_EQ(r.outcome, SecondOrderOutcome::kRefuted);
    EXPECT_NEAR(std::abs(r.x_escape.normalized()(0)), 1.0, 1e-6) << "along e1";
}

TEST_P(SecondOrderCheck, LargeTierPassesOnlyOnACleanInertiaProof) {
    const FnModel m = large_quadratic(-1.0);
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec::Zero(kLargeN), Vec{{1.0}}, Vec(0), GetParam()));
    EXPECT_EQ(r.tier, SecondOrderTier::kLarge);
    if (GetParam()) {
        EXPECT_EQ(r.outcome, SecondOrderOutcome::kPassed) << "exact: Sylvester on the span";
    } else {
        EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited) << "differences never pass here";
        EXPECT_EQ(r.limited_reason, SecondOrderLimitedReason::kNotExhaustive);
    }
}

TEST_P(SecondOrderCheck, LargeTierIsLimitedWhenTheCompositeRefusesTheGenerator) {
    const FnModel m = large_lewispol();
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec::Zero(kLargeN), Vec{{0.5, -1.0}}, Vec(0), GetParam()));
    EXPECT_EQ(r.tier, SecondOrderTier::kLarge);
    EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
    EXPECT_GE(r.candidates, 1) << static_cast<int>(r.limited_reason) << " faces " << r.faces;
    EXPECT_NEAR(r.composite_curvature, 2.0, 1e-4);
}

TEST_P(SecondOrderCheck, LimitsInsideTheCheckStopItWithoutAVerdict) {
    const FnModel m = fletcher();
    // A work budget of zero decompositions.
    SecondOrderCheckInput in = input_at(m, Vec{{0.0, 3.0}}, Vec{{1.0}}, Vec(0), GetParam());
    in.factorizations_left = 0;
    SecondOrderCheckResult r = check_restoration_second_order(in);
    EXPECT_EQ(r.outcome, SecondOrderOutcome::kStopped);
    EXPECT_EQ(r.stopped_by, SecondOrderLimit::kWork);
    EXPECT_EQ(r.factorizations, 0);
    EXPECT_EQ(r.x_escape.size(), 0);
    // A time limit and a stop request landing at the k-th poll, for every k the check reaches.
    for (const SecondOrderLimit which : {SecondOrderLimit::kTime, SecondOrderLimit::kStop}) {
        SecondOrderCheckInput full = input_at(m, Vec{{0.0, 3.0}}, Vec{{1.0}}, Vec(0), GetParam());
        int polls = 0;
        full.poll = [&polls] {
            ++polls;
            return SecondOrderLimit::kNone;
        };
        ASSERT_EQ(check_restoration_second_order(full).outcome, SecondOrderOutcome::kRefuted);
        const int total = polls;
        ASSERT_GE(total, 3);
        for (int k = 1; k <= total; ++k) {
            SecondOrderCheckInput lim = full;
            int seen = 0;
            lim.poll = [&seen, k, which] { return ++seen >= k ? which : SecondOrderLimit::kNone; };
            r = check_restoration_second_order(lim);
            EXPECT_EQ(r.outcome, SecondOrderOutcome::kStopped) << k;
            EXPECT_EQ(r.stopped_by, which) << k;
        }
    }
}

INSTANTIATE_TEST_SUITE_P(ExactAndDifferenced, SecondOrderCheck, ::testing::Bool(),
                         [](const ::testing::TestParamInfo<bool> &p) {
                             return p.param ? std::string("Exact") : std::string("Differenced");
                         });

// ---------------------------------------------------------------------------------------------
// The driver.
// ---------------------------------------------------------------------------------------------

struct SecondOrderMessages final : TraceSink {
    std::vector<std::string> verdicts;
    void on_message(const MessageTraceEvent &e) override {
        if (e.kind == MessageKind::kRestorationSecondOrder && e.s) {
            verdicts.emplace_back(*e.s);
        }
    }
};

SqpOptions options(bool qn) {
    SqpOptions o;
    o.common.max_iterations = 200;
    if (qn) {
        o.hessian_mode = SqpHessianMode::kLbfgsDamped;
    }
    return o;
}

SqpResult solve(const NlpModel &m, const SqpOptions &o, TraceSink *sink = nullptr) {
    SqpSolver s(o);
    if (sink != nullptr) {
        s.attach_trace(sink);
    }
    return s.solve(detail::problem_ref(m), m.start_point());
}

/// The counters' invariant: every check ends in exactly one outcome.
void expect_partition(const SqpCounters &c) {
    EXPECT_EQ(c.restoration_second_order_checks,
              c.restoration_second_order_passed + c.restoration_second_order_limited +
                  c.restoration_second_order_escapes + c.restoration_second_order_refuted_stops +
                  c.restoration_second_order_limit_stops);
    EXPECT_LE(c.restoration_second_order_factorizations, c.factorizations);
}

class SqpSecondOrderCertificate : public ::testing::TestWithParam<bool> {};

TEST_P(SqpSecondOrderCertificate, FletcherLikeZeroGradientMaximumSolves) {
    const FnModel m = fletcher();
    SecondOrderMessages msgs;
    const SqpResult r = solve(m, options(GetParam()), &msgs);
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_NEAR(std::abs(r.x(0)), 1.0, 1e-5);
    EXPECT_NEAR(r.x(1), 3.0, 1e-5);
    EXPECT_GE(r.counters.restoration_second_order_escapes, 1);
    EXPECT_EQ(r.counters.restoration_second_order_checks, static_cast<Index>(msgs.verdicts.size()));
    EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kNotRun);
    expect_partition(r.counters);
}

TEST_P(SqpSecondOrderCertificate, Hs88LikeOriginSaddleSolves) {
    const FnModel m = saddle();
    const SqpResult r = solve(m, options(GetParam()));
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_NEAR(r.x(0), 0.0, 1e-5);
    EXPECT_NEAR(std::abs(r.x(1)), 1.0, 1e-5);
}

TEST_P(SqpSecondOrderCertificate, LootsmaLikeRidgeOnABoundSolves) {
    const FnModel m = ridge();
    const SqpResult r = solve(m, options(GetParam()));
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_NEAR(r.x(0), 1.0, 1e-5);
    EXPECT_NEAR(r.x(1), 1.0, 1e-5);
}

TEST_P(SqpSecondOrderCertificate, AConvexInconsistentPairStaysCertifiedAndPasses) {
    const FnModel m = convex_pair();
    for (bool basis : {false, true}) {
        SqpOptions o = options(GetParam());
        o.advanced.equality_basis = basis;
        const SqpResult r = solve(m, o);
        ASSERT_EQ(r.status, SolveStatus::kInfeasible) << basis;
        EXPECT_TRUE(r.infeasibility_certified) << basis;
        EXPECT_EQ(r.stop_reason, StopReason::kNone) << basis;
        EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kPassed) << basis;
        EXPECT_EQ(r.counters.restoration_second_order_escapes, 0) << basis;
        EXPECT_NE(r.message.find("passed the second-order check"), std::string::npos) << basis;
        expect_partition(r.counters);
    }
}

TEST_P(SqpSecondOrderCertificate, AGenuinelyInfeasibleFlatProblemStaysCertified) {
    const FnModel m = annulus();
    const SqpResult r = solve(m, options(GetParam()));
    ASSERT_EQ(r.status, SolveStatus::kInfeasible);
    EXPECT_TRUE(r.infeasibility_certified);
    EXPECT_EQ(r.counters.restoration_second_order_escapes, 0);
    EXPECT_NE(r.infeasibility_second_order, SecondOrderCheckState::kNotRun);
}

TEST_P(SqpSecondOrderCertificate, ANonsmoothGenuineMinimumStaysCertifiedAndSaysItIsLimited) {
    const FnModel m = lewispol();
    const SqpResult r = solve(m, options(GetParam()));
    ASSERT_EQ(r.status, SolveStatus::kInfeasible);
    EXPECT_TRUE(r.infeasibility_certified);
    EXPECT_EQ(r.counters.restoration_second_order_escapes, 0);
    EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kLimited);
    EXPECT_GE(r.counters.restoration_second_order_limited, 1);
    EXPECT_NE(r.message.find("certified to first order"), std::string::npos) << r.message;
}

TEST_P(SqpSecondOrderCertificate, ReviewA_DuplicateKinkRowsSolve) {
    const FnModel m = dup_kinks();
    for (bool basis : {false, true}) {
        SqpOptions o = options(GetParam());
        o.advanced.equality_basis = basis;
        const SqpResult r = solve(m, o);
        EXPECT_FALSE(r.status == SolveStatus::kInfeasible && r.infeasibility_certified) << basis;
        if (r.status == SolveStatus::kOptimal) {
            EXPECT_NEAR(r.x(1), 1.0, 1e-5) << basis;
        }
    }
}

TEST_P(SqpSecondOrderCertificate, ReviewB_TheStrictLocalMinimizerStaysCertified) {
    const FnModel m = remote_decrease();
    const SqpResult r = solve(m, options(GetParam()));
    ASSERT_EQ(r.status, SolveStatus::kInfeasible);
    EXPECT_TRUE(r.infeasibility_certified);
    EXPECT_EQ(r.counters.restoration_second_order_escapes, 0);
    EXPECT_NEAR(r.x(0), 0.0, 1e-3);
}

TEST_P(SqpSecondOrderCertificate, ReviewC_TheHiddenCurvatureProblemSolves) {
    const FnModel m = hidden_curvature();
    const SqpResult r = solve(m, options(GetParam()));
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_NEAR(std::abs(hidden_u().dot(r.x)), std::sqrt(2.0), 1e-5);
}

TEST_P(SqpSecondOrderCertificate, ARefutedPointPastTheBudgetIsNeverCertifiedAndSaysWhy) {
    const FnModel m = fletcher();
    SqpOptions o = options(GetParam());
    o.advanced.max_restoration_escapes = 0;
    const SqpResult r = solve(m, o);
    ASSERT_EQ(r.status, SolveStatus::kInfeasible);
    EXPECT_FALSE(r.infeasibility_certified);
    EXPECT_EQ(r.stop_reason, StopReason::kRestorationSecondOrderRefuted);
    EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kRefuted);
    EXPECT_EQ(r.counters.restoration_second_order_escapes, 0);
    EXPECT_EQ(r.counters.restoration_second_order_refuted_stops, 1);
    EXPECT_NE(r.message.find("second-order evidence refuted the point"), std::string::npos)
        << r.message;
    expect_partition(r.counters);
}

// THREE COMPLETED ESCAPES. cE_k = 1 - a_k x_k^2 (a = rows, ..., 1) and f = (y - 3)^2 on one more
// variable y, started at the origin: every row violated with a zero gradient that no step of the
// main loop touches. The check refutes along the most negative eigen-direction (e_1: -2 a_1), the
// phase solves that row and stops where the others still have zero gradients, and so on: with three
// rows, three escapes in one entry and then feasible; with four, the budget of three is spent
// first.
FnModel staircase(Index rows) {
    FnModel m(rows + 1, rows, 0);
    const Vec a = Vec::LinSpaced(rows, static_cast<double>(rows), 1.0);
    m.f = [rows](const Vec &x) { return (x(rows) - 3) * (x(rows) - 3); };
    m.grad = [rows](const Vec &x) {
        Vec g = Vec::Zero(rows + 1);
        g(rows) = 2 * (x(rows) - 3);
        return g;
    };
    m.ce = [a, rows](const Vec &x) {
        return Vec(1.0 - (a.array() * x.head(rows).array().square()));
    };
    m.je = [a, rows](const Vec &x) {
        Mat J = Mat::Zero(rows, rows + 1);
        J.leftCols(rows) = Vec(-2.0 * a.cwiseProduct(x.head(rows))).asDiagonal();
        return J;
    };
    m.hess = [a, rows](const Vec &, double s, const Vec &le, const Vec &) {
        Mat H = Mat::Zero(rows + 1, rows + 1);
        H.topLeftCorner(rows, rows) = Vec(-2.0 * a.cwiseProduct(le)).asDiagonal();
        H(rows, rows) = 2 * s;
        return H;
    };
    return m;
}

// Under quasi-Newton the phase's model is convex and never leaves a saddle by itself, so every
// saddle the staircase presents is a certification event: exactly three escapes, then feasible;
// with four rows the fourth is refuted with the budget spent. Under exact second derivatives the
// phase's own trust-region step follows the negative curvature once it iterates, so the first
// escape is enough.
TEST(SqpSecondOrderCertificateEscapes, ThreeCompletedEscapesInOneEntry) {
    const SqpResult r = solve(staircase(3), options(true));
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.counters.restoration_second_order_escapes, 3);
    EXPECT_EQ(r.counters.restoration_entries, 1);
    expect_partition(r.counters);
    const SqpResult r4 = solve(staircase(4), options(true));
    EXPECT_EQ(r4.status, SolveStatus::kInfeasible);
    EXPECT_FALSE(r4.infeasibility_certified);
    EXPECT_EQ(r4.stop_reason, StopReason::kRestorationSecondOrderRefuted);
    EXPECT_EQ(r4.infeasibility_second_order, SecondOrderCheckState::kRefuted);
    EXPECT_EQ(r4.counters.restoration_second_order_escapes, 3);
    EXPECT_EQ(r4.counters.restoration_second_order_refuted_stops, 1);
    expect_partition(r4.counters);
    const SqpResult rx = solve(staircase(3), options(false));
    EXPECT_EQ(rx.status, SolveStatus::kOptimal);
    EXPECT_GE(rx.counters.restoration_second_order_escapes, 1);
}

TEST_P(SqpSecondOrderCertificate, AWorkLimitInsideTheCheckIsTheWorkLimitExit) {
    const FnModel m = fletcher();
    SqpOptions o = options(GetParam());
    o.advanced.max_restoration_escapes = 0;
    const SqpResult full = solve(m, o);
    ASSERT_EQ(full.stop_reason, StopReason::kRestorationSecondOrderRefuted);
    const Index check_f = full.counters.restoration_second_order_factorizations;
    ASSERT_GE(check_f, 1);
    o.common.max_factorizations = full.counters.factorizations - check_f;
    const SqpResult r = solve(m, o);
    EXPECT_EQ(r.status, SolveStatus::kWorkLimit);
    EXPECT_FALSE(r.infeasibility_certified);
    EXPECT_EQ(r.counters.restoration_second_order_limit_stops, 1);
    EXPECT_EQ(r.counters.restoration_second_order_factorizations, 0);
    EXPECT_EQ(r.counters.factorizations, *o.common.max_factorizations);
    expect_partition(r.counters);
}

// The check's first column difference (quasi-Newton dense tier) evaluates the Jacobian at
// x_r + 2^-26 e1 with x_r = (0, 3): a point nothing else visits. A model that acts there lands a
// stop or a deadline INSIDE the check.
struct SentinelModel final : NlpModel {
    FnModel inner = fletcher();
    std::function<void()> at_sentinel;
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    const Vec &lower() const override { return inner.lo_; }
    const Vec &upper() const override { return inner.up_; }
    Vec start_point() const override { return inner.x0_; }
    double eval_f(const Vec &x) const override { return inner.eval_f(x); }
    Vec eval_grad(const Vec &x) const override { return inner.eval_grad(x); }
    Vec eval_ce(const Vec &x) const override { return inner.eval_ce(x); }
    Vec eval_ci(const Vec &x) const override { return inner.eval_ci(x); }
    SpMatRM eval_jac_e(const Vec &x) const override {
        if (x(0) == std::ldexp(1.0, -26) && at_sentinel) {
            at_sentinel();
        }
        return inner.eval_jac_e(x);
    }
    SpMatRM eval_jac_i(const Vec &x) const override { return inner.eval_jac_i(x); }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &le, const Vec &li) const override {
        return inner.eval_hess(x, s, le, li);
    }
};

TEST(SqpSecondOrderCertificateLimits, AStopRequestedInsideTheCheckIsHonoured) {
    SentinelModel m;
    StopSource source;
    int hits = 0;
    m.at_sentinel = [&] {
        ++hits;
        source.request_stop();
    };
    SolveBudget budget;
    budget.stop = source.token();
    SqpSolver s(options(true));
    const SqpResult r = s.solve(detail::problem_ref(m), m.start_point(), budget);
    ASSERT_EQ(hits, 1);
    EXPECT_EQ(r.status, SolveStatus::kInterrupted);
    EXPECT_EQ(r.stop_reason, StopReason::kStopRequested);
    EXPECT_EQ(r.counters.restoration_second_order_limit_stops, 1);
    EXPECT_TRUE(r.returned_pre_restoration_point);
}

TEST(SqpSecondOrderCertificateLimits, ADeadlinePassingInsideTheCheckIsTheTimeLimitExit) {
    SentinelModel m;
    m.at_sentinel = [] { std::this_thread::sleep_for(std::chrono::milliseconds(2500)); };
    SqpOptions o = options(true);
    o.common.time_limit_seconds = 2.0;
    const SqpResult r = SqpSolver(o).solve(detail::problem_ref(m), m.start_point());
    EXPECT_EQ(r.status, SolveStatus::kTimeLimit);
    EXPECT_FALSE(r.infeasibility_certified);
    EXPECT_EQ(r.counters.restoration_second_order_limit_stops, 1);
}

// THE COUNTING MODEL: a public Nlp that tallies its own callbacks; on solves where the check fires
// the solve's public evaluation counters must equal those tallies exactly.
class CountingFletcher final : public Nlp {
  public:
    mutable Index f = 0, g = 0, c = 0, j = 0, h = 0;
    NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl.setConstant(-kInf);
        xu.setConstant(kInf);
        gl << 0.0;
        gu << 0.0;
    }
    double eval_f(ConstVecRef x) const override {
        ++f;
        return (x[1] - 3) * (x[1] - 3);
    }
    void eval_grad_f(ConstVecRef x, VecRef gr) const override {
        ++g;
        gr << 0.0, 2 * (x[1] - 3);
    }
    void eval_g(ConstVecRef x, VecRef out) const override {
        ++c;
        out[0] = 1 - x[0] * x[0];
    }
    void jacobian_structure(IndexVecRef r, IndexVecRef cc) const override {
        r << 0, 0;
        cc << 0, 1;
    }
    void eval_jacobian(ConstVecRef x, VecRef v) const override {
        ++j;
        v << -2 * x[0], 0.0;
    }
    void hessian_structure(IndexVecRef r, IndexVecRef cc) const override {
        r << 0, 1;
        cc << 0, 1;
    }
    void eval_hessian(ConstVecRef, double s, ConstVecRef lambda, VecRef v) const override {
        ++h;
        v << -2 * lambda[0], 2 * s;
    }
    std::string name() const override { return "CountingFletcher"; }
};

TEST_P(SqpSecondOrderCertificate, PublicEvaluationCountersEqualTheModelsOwnTallies) {
    for (const Index escapes : {Index{0}, Index{3}}) {
        auto nlp = std::make_shared<CountingFletcher>();
        Problem problem(nlp);
        SqpOptions o = options(GetParam());
        o.advanced.max_restoration_escapes = escapes;
        const SqpResult r = SqpSolver(o).solve(problem, Vec{{0.0, 3.0}});
        ASSERT_GE(r.counters.restoration_second_order_checks, 1) << escapes;
        EXPECT_GE(r.counters.restoration_second_order_jacobian_evals, 1) << escapes;
        EXPECT_EQ(r.work.objective_evals, nlp->f) << escapes;
        EXPECT_EQ(r.work.gradient_evals, nlp->g) << escapes;
        EXPECT_EQ(r.work.constraint_evals, nlp->c) << escapes;
        EXPECT_EQ(r.work.jacobian_evals, nlp->j) << escapes;
        EXPECT_EQ(r.work.hessian_evals, nlp->h) << escapes;
        EXPECT_EQ(r.work.factorizations, r.counters.factorizations) << escapes;
    }
}

TEST_P(SqpSecondOrderCertificate, ASolveThatNeverCertifiesNeverRunsTheCheck) {
    // Restoration entered and resumed (the FLETCHER-like shape solved from a generic start never
    // reaches a certification event): all eight counters stay 0.
    FnModel m = fletcher();
    m.x0_ << 0.3, 0.0;
    const SqpResult r = solve(m, options(GetParam()));
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.counters.restoration_second_order_checks, 0);
    EXPECT_EQ(r.counters.restoration_second_order_factorizations, 0);
    EXPECT_EQ(r.counters.restoration_second_order_jacobian_evals, 0);
    EXPECT_EQ(r.timing.restoration_second_order_seconds, 0.0);
}

INSTANTIATE_TEST_SUITE_P(ExactAndQuasiNewton, SqpSecondOrderCertificate, ::testing::Bool(),
                         [](const ::testing::TestParamInfo<bool> &p) {
                             return p.param ? std::string("QuasiNewton") : std::string("Exact");
                         });

} // namespace
} // namespace hven

HVEN_SUPPRESS_DEPRECATED_END
