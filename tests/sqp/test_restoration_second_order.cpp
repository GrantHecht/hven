// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_restoration_second_order.cpp -- the restoration certificate's second-order check, design
// v3 (detail/sqp/globalization/second_order_certificate.h and
// docs/notes/2026-12-ainf-second-order-certificate.md, section 13 for v3).
//
//   SecondOrderCheck.*          the check alone at hand-derived points and prices, exact second
//                               derivatives and differences: refutations (a saddle, a maximum, a
//                               ridge on an unpriced bound, both weak-face branches, both endpoint
//                               orientations of equality and inequality kinks), passes (a convex
//                               and a flat minimum, priced and fixed bounds), LIMITED (a nonsmooth
//                               genuine minimum), the review's three counterexamples, column-scaled
//                               copies, difference noise, the large tier, and the limits; v3: the
//                               re-review's two counterexamples, limits at entry and during the
//                               terminal operation, the large tier's in-shift pass. Under
//                               differences nothing ever passes: a pass fixture is LIMITED.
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
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <Eigen/Cholesky>
#include <Eigen/SparseCore>
#include <fmt/format.h>
#include <gtest/gtest.h>

#include <hven/core/compiler.h>
#include <hven/core/errors.h>
#include <hven/core/stop.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/assembly_eval_seam.h>
#include <hven/detail/sqp/globalization/funnel.h>
#include <hven/detail/sqp/globalization/second_order_certificate.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>
#include <hven/sqp/sqp_solver.h>
#include <hven/sqp/sqp_solver_types.h>
#include <hven/trace/trace.h>

#include "sqp/support/unproved_infeasibility.h"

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

// A MINIMUM ON EVERY STRAIGHT LINE ONLY (LEWISPOL-like). cE1 = x2 - x1^2 (kink, price 1/2:
// strong, cone d2 = 0), cE2 = (x2 - 1)/2 violated. Along e1 the composite h'' = |q1| + 0 = 2:
// h = 1/2 + t^2. On the parabola of the kink row h = 1/2 - t^2/2, down to 0 at (+-1, 1).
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

// REVIEW FINDING 1: a STRICT local minimizer that a forward
// difference reads as a maximum. eta = 2^-26 (the difference step at x = 0), K = 4096,
// P(y) = y^2 - 33/8 y^3 + 63/16 y^4 - 3/2 y^5 + 3/16 y^6; kink row c1 = -K x^2 (price 1/2),
// violated c2 = 1 + K eta^2 (P(x/eta) - (x/eta)^2). Near 0, h = 1 + K eta^2 P(x/eta) with
// P(y) = y^2 + O(y^3) > 0: x = 0 is a strict local minimizer, and the EXACT composite is
// |c1''| + c2'' = 2K + 0 > 0. The forward difference at eta reads q1 = -2K, q2 = -3K (h'' = -K),
// and P(1) = -1/2, P(2) = -2, P(4) = -8 realise exactly the predicted decrease at eta, 2 eta,
// 4 eta: three "confirming" probes outside the region where h curves up.
constexpr double kF1K = 4096.0;
const double kF1Eta = std::ldexp(1.0, -26);
FnModel finding1() {
    FnModel m(1, 2, 0);
    m.ce = [](const Vec &x) {
        const double y = x(0) / kF1Eta;
        const double p_minus_y2 =
            y * y * y * (-33.0 / 8.0 + y * (63.0 / 16.0 + y * (-1.5 + y * (3.0 / 16.0))));
        return Vec{{-kF1K * x(0) * x(0), 1.0 + kF1K * kF1Eta * kF1Eta * p_minus_y2}};
    };
    m.je = [](const Vec &x) {
        const double y = x(0) / kF1Eta;
        const double dp_minus_2y =
            y * y * (-99.0 / 8.0 + y * (63.0 / 4.0 + y * (-7.5 + y * (9.0 / 8.0))));
        return Mat{{-2.0 * kF1K * x(0)}, {kF1K * kF1Eta * dp_minus_2y}};
    };
    m.hess = [](const Vec &x, double, const Vec &le, const Vec &) {
        const double y = x(0) / kF1Eta;
        const double ddp_minus_2 =
            y * (-99.0 / 4.0 + y * (189.0 / 4.0 + y * (-30.0 + y * 45.0 / 8.0)));
        return Mat{{le(0) * (-2.0 * kF1K) + le(1) * kF1K * ddp_minus_2}};
    };
    return m;
}

// REVIEW FINDING 2: c = 1 - x^2 + 2/(3 eta) x^3, violated, at x = 0. c''(0) = -2: a strict
// local maximum of h (h = 1 - t^2 + O(t^3)), but the forward difference of the Jacobian at the
// step eta reads J(eta) = -2 eta + 2 eta = 0, a ZERO generator: v2's differenced dense tier passed.
// Along -e1 h falls at every scale; along +e1 the cubic overtakes beyond t = 1.5 eta.
FnModel finding2() {
    FnModel m(1, 1, 0);
    m.ce = [](const Vec &x) {
        const double t = x(0);
        return Vec{{1.0 - t * t + 2.0 / (3.0 * kF1Eta) * t * t * t}};
    };
    m.je = [](const Vec &x) {
        const double t = x(0);
        return Mat{{-2.0 * t + 2.0 / kF1Eta * t * t}};
    };
    m.hess = [](const Vec &x, double, const Vec &le, const Vec &) {
        return Mat{{le(0) * (-2.0 + 4.0 / kF1Eta * x(0))}};
    };
    return m;
}

// n = 106 (the large tier), violated c = 1 + x'Dx / 2, D = diag(-5e-7, 1, ..., 1), no held
// rows. The true curvature along e1 is -5e-7, INSIDE the large tier's stated shift 1e-6 max|H_ij|.
constexpr Index kShiftN = 106;
FnModel in_shift() {
    FnModel m(kShiftN, 1, 0);
    Vec D = Vec::Ones(kShiftN);
    D(0) = -5e-7;
    m.ce = [D](const Vec &x) { return Vec{{1.0 + 0.5 * x.dot(D.cwiseProduct(x))}}; };
    m.je = [D](const Vec &x) { return Mat(D.cwiseProduct(x).transpose()); };
    m.hess = [D](const Vec &, double, const Vec &le, const Vec &) {
        return Mat(le(0) * Mat(D.asDiagonal()));
    };
    return m;
}

// A constant violated row on n = 106 (large tier): H == 0, the exact tier's direct pass.
FnModel large_constant() {
    FnModel m(kShiftN, 1, 0);
    m.ce = [](const Vec &) { return Vec{{1.0}}; };
    m.je = [](const Vec &) { return Mat(Mat::Zero(1, kShiftN)); };
    m.hess = [](const Vec &, double, const Vec &, const Vec &) {
        return Mat(Mat::Zero(kShiftN, kShiftN));
    };
    return m;
}

// A CRITICAL CONE OF DIMENSION 0. Kink equalities c1 = x1, c2 = x2 (prices -1/2 and -1/4,
// strictly inside (-1, 1): two STRONG rows of full rank 2), violated c3 = 1 + x1/2 + x2/4 - |x|^2.
// The cone is {0}: h = |t d1| + |t d2| + t (d1/2 + d2/4) + O(t^2) rises to first order along
// every direction, whatever the (negative) curvature of c3. The rank of the strong rows comes from
// the exact Jacobian and the prices alone, so no second derivative enters the pass.
FnModel zero_cone() {
    FnModel m(2, 3, 0);
    m.x0_ << 0.3, -0.2;
    m.ce = [](const Vec &x) {
        return Vec{{x(0), x(1), 1.0 + 0.5 * x(0) + 0.25 * x(1) - x.squaredNorm()}};
    };
    m.je = [](const Vec &x) {
        return Mat{{1.0, 0.0}, {0.0, 1.0}, {0.5 - 2.0 * x(0), 0.25 - 2.0 * x(1)}};
    };
    m.hess = [](const Vec &, double, const Vec &le, const Vec &) {
        return Mat(-2.0 * le(2) * Mat::Identity(2, 2));
    };
    return m;
}
const Vec kZeroConePrices{{-0.5, -0.25, 1.0}};

// The same shape in the large tier (n = 106): kink equalities c_k = x_k (prices -1/2), violated
// c_n = 1 + sum x / 2 - |x|^2. n strong unit rows: the cone is {0}.
FnModel large_zero_cone() {
    FnModel m(kShiftN, kShiftN + 1, 0);
    m.ce = [](const Vec &x) {
        Vec c(kShiftN + 1);
        c.head(kShiftN) = x;
        c(kShiftN) = 1.0 + 0.5 * x.sum() - x.squaredNorm();
        return c;
    };
    m.je = [](const Vec &x) {
        Mat J = Mat::Zero(kShiftN + 1, kShiftN);
        J.topRows(kShiftN) = Mat::Identity(kShiftN, kShiftN);
        J.row(kShiftN) = (Vec::Constant(kShiftN, 0.5) - 2.0 * x).transpose();
        return J;
    };
    m.hess = [](const Vec &, double, const Vec &le, const Vec &) {
        return Mat(-2.0 * le(kShiftN) * Mat::Identity(kShiftN, kShiftN));
    };
    return m;
}
Vec large_zero_cone_prices() {
    Vec le = Vec::Constant(kShiftN + 1, -0.5);
    le(kShiftN) = 1.0;
    return le;
}

// DEPENDENT HELD ROWS above the dense bound (n = 106): @p held equality rows of rank held - 1 (the
// first and the third are parallel), all at price 0, and the violated cI = 1 - (z'x)^2 / 2 with z
// along (0, -1, 2, 0, ...), which every row allows. With held = n the rows leave exactly that line.
FnModel large_dependent_rows(Index held) {
    FnModel m(kShiftN, held, 1);
    const Vec z = (Vec::Unit(kShiftN, 2) * 2.0 - Vec::Unit(kShiftN, 1)).normalized();
    Mat A = Mat::Zero(held, kShiftN);
    A(0, 0) = -0.7;
    A.row(1).head(3) << -0.1, 0.8, 0.4;
    A(2, 0) = 0.6;
    for (Index i = 3; i < held; ++i) {
        A(i, i) = 1.0;
    }
    m.ce = [A](const Vec &x) { return Vec(A * x); };
    m.je = [A](const Vec &) { return A; };
    m.ci = [z](const Vec &x) {
        const double p = z.dot(x);
        return Vec{{1.0 - 0.5 * p * p}};
    };
    m.ji = [z](const Vec &x) { return Mat(-(z.dot(x)) * z.transpose()); };
    m.hess = [z](const Vec &, double, const Vec &, const Vec &li) {
        return Mat(-li(0) * z * z.transpose());
    };
    return m;
}

// MORE HELD ROWS THAN VARIABLES (n = 106): x_i = 0 for every i, and x_i + x_(i+1) = 0 for
// i = 0 ... 4 again, all at price 0; the violated cI = 1 - |x|^2 / 2. No direction is left.
FnModel large_more_rows_than_variables() {
    constexpr Index kExtra = 5;
    FnModel m(kShiftN, kShiftN + kExtra, 1);
    Mat A = Mat::Zero(kShiftN + kExtra, kShiftN);
    A.topRows(kShiftN).setIdentity();
    for (Index i = 0; i < kExtra; ++i) {
        A(kShiftN + i, i) = 1.0;
        A(kShiftN + i, i + 1) = 1.0;
    }
    m.ce = [A](const Vec &x) { return Vec(A * x); };
    m.je = [A](const Vec &) { return A; };
    m.ci = [](const Vec &x) { return Vec{{1.0 - 0.5 * x.squaredNorm()}}; };
    m.ji = [](const Vec &x) { return Mat(-x.transpose()); };
    m.hess = [](const Vec &, double, const Vec &, const Vec &li) {
        return Mat(-li(0) * Mat::Identity(kShiftN, kShiftN));
    };
    return m;
}

// COUPLED ROWS (n = 106): x_(2i) - x_(2i+1) = 0 for i = 0 ... 52, at price 0, and the violated
// cI = 1 + |x|^2 / 2 + 2 s x_0 x_1. Along (1, 1, 0, ...), which the rows allow, the curvature is
// 1 + 2 s; along (1, -1, 0, ...), which they do not, 1 - 2 s. So s = 1 is a strict local minimizer
// of h on the rows and s = -1 has a way down.
FnModel large_coupled_rows(double s) {
    constexpr Index kPairs = kShiftN / 2;
    FnModel m(kShiftN, kPairs, 1);
    Mat A = Mat::Zero(kPairs, kShiftN);
    for (Index i = 0; i < kPairs; ++i) {
        A(i, 2 * i) = 1.0;
        A(i, 2 * i + 1) = -1.0;
    }
    m.ce = [A](const Vec &x) { return Vec(A * x); };
    m.je = [A](const Vec &) { return A; };
    m.ci = [s](const Vec &x) { return Vec{{1.0 + 0.5 * x.squaredNorm() + 2.0 * s * x(0) * x(1)}}; };
    m.ji = [s](const Vec &x) {
        Mat J = x.transpose();
        J(0, 0) += 2.0 * s * x(1);
        J(0, 1) += 2.0 * s * x(0);
        return J;
    };
    m.hess = [s](const Vec &, double, const Vec &, const Vec &li) {
        Mat H = li(0) * Mat::Identity(kShiftN, kShiftN);
        H(0, 1) = H(1, 0) = 2.0 * s * li(0);
        return H;
    };
    return m;
}

// A CHAIN p+ = p + v / 64, v+ = v + a / 64 over 50 steps with both ends fixed (n = 150, 102 held
// rows, ill-conditioned), and the violated cI = 1 + x'Hx / 2 with H = A'C + C'A + I - (1 + k) u u':
// u spans one line that the rows allow, so on them h has the curvatures 1 and -k only, and the
// terms A'C + C'A are large beside them. The search ends after a few steps, on a vector that it has
// to divide by a small length.
FnModel large_chain_with_two_curvatures() {
    constexpr Index kSteps = 50, kN = 3 * kSteps, kM = 2 * (kSteps - 1) + 4;
    constexpr double kH = 1.0 / 64, kK = 1e-3;
    Mat A = Mat::Zero(kM, kN), C = Mat::Zero(kM, kN);
    Index r = 0;
    for (Index s = 0; s + 1 < kSteps; ++s, r += 2) {
        A(r, 3 * s + 3) = 1.0, A(r, 3 * s) = -1.0, A(r, 3 * s + 1) = -kH;
        A(r + 1, 3 * s + 4) = 1.0, A(r + 1, 3 * s + 1) = -1.0, A(r + 1, 3 * s + 2) = -kH;
    }
    for (const Index c : {Index(0), Index(1), 3 * (kSteps - 1), 3 * (kSteps - 1) + 1}) {
        A(r++, c) = 1.0;
    }
    for (Index i = 0; i < kM; ++i) {
        for (std::uint64_t q = 0; q < 2; ++q) {
            const auto at = static_cast<std::uint64_t>(i);
            const double place = 0.5 * (hash_uniform(at, 100 + 2 * q) + 1.0);
            C(i, static_cast<Index>(place * static_cast<double>(kN - 1))) =
                100.0 * hash_uniform(at, 101 + 2 * q);
        }
    }
    Vec u(kN);
    for (Index i = 0; i < kN; ++i) {
        u(i) = hash_uniform(static_cast<std::uint64_t>(i), 107);
    }
    for (int pass = 0; pass < 2; ++pass) {
        u -= A.transpose() * (A * A.transpose()).ldlt().solve(A * u);
    }
    u.normalize();
    Mat H = A.transpose() * C + C.transpose() * A + Mat::Identity(kN, kN) -
            (1.0 + kK) * u * u.transpose();
    H = (0.5 * (H + H.transpose())).eval();
    FnModel m(kN, kM, 1);
    m.ce = [A](const Vec &x) { return Vec(A * x); };
    m.je = [A](const Vec &) { return A; };
    m.ci = [H](const Vec &x) { return Vec{{1.0 + 0.5 * x.dot(H * x)}}; };
    m.ji = [H](const Vec &x) { return Mat((H * x).transpose()); };
    m.hess = [H](const Vec &, double, const Vec &, const Vec &li) { return Mat(li(0) * H); };
    return m;
}

// SECOND DIFFERENCES x_r - 2 x_(r+1) + x_(r+2) = 0 (n = 110), every tenth row once more as a sum
// with the next one: the rows leave a plane, on which h has a way down. The search spans the plane
// in two steps, and what is left of its third vector is the projection's error, of a length just
// above the bound at which the search ends.
FnModel large_second_differences() {
    constexpr Index kN = 110, kBase = kN - 2, kM = kBase + (kBase - 1 + 9) / 10;
    Mat A = Mat::Zero(kM, kN), C = Mat::Zero(kM, kN);
    for (Index r = 0; r < kBase; ++r) {
        A(r, r) = 1.0, A(r, r + 1) = -2.0, A(r, r + 2) = 1.0;
    }
    for (Index r = 0, at = kBase; r + 1 < kBase; r += 10, ++at) {
        A.row(at) = A.row(r) + A.row(r + 1);
    }
    for (Index i = 0; i < kM; ++i) {
        for (std::uint64_t q = 0; q < 2; ++q) {
            const auto at = static_cast<std::uint64_t>(i);
            const double place = 0.5 * (hash_uniform(at, 200 + 2 * q) + 1.0);
            C(i, static_cast<Index>(place * static_cast<double>(kN - 1))) =
                0.1 * hash_uniform(at, 201 + 2 * q);
        }
    }
    Vec b(kN);
    for (Index i = 0; i < kN; ++i) {
        b(i) = hash_uniform(static_cast<std::uint64_t>(i), 207);
    }
    b.normalize();
    Mat H = A.transpose() * C + C.transpose() * A - 0.1 * Mat::Identity(kN, kN) +
            0.1 * b * b.transpose();
    H = (0.5 * (H + H.transpose())).eval();
    FnModel m(kN, kM, 1);
    m.ce = [A](const Vec &x) { return Vec(A * x); };
    m.je = [A](const Vec &) { return A; };
    m.ci = [H](const Vec &x) { return Vec{{1.0 + 0.5 * x.dot(H * x)}}; };
    m.ji = [H](const Vec &x) { return Mat((H * x).transpose()); };
    m.hess = [H](const Vec &, double, const Vec &, const Vec &li) { return Mat(li(0) * H); };
    return m;
}

/// A model that counts every callback the check makes and can act on the k-th one.
struct CallCounting final : NlpModel {
    const NlpModel &inner;
    mutable Index calls = 0;
    Index act_at = -1;
    std::function<void()> act;
    explicit CallCounting(const NlpModel &m) : inner(m) {}
    void tick() const {
        ++calls;
        if (calls == act_at && act) {
            act();
        }
    }
    Index n() const override { return inner.n(); }
    Index me() const override { return inner.me(); }
    Index mi() const override { return inner.mi(); }
    const Vec &lower() const override { return inner.lower(); }
    const Vec &upper() const override { return inner.upper(); }
    Vec start_point() const override { return inner.start_point(); }
    double eval_f(const Vec &x) const override { return inner.eval_f(x); }
    Vec eval_grad(const Vec &x) const override { return inner.eval_grad(x); }
    Vec eval_ce(const Vec &x) const override {
        tick();
        return inner.eval_ce(x);
    }
    Vec eval_ci(const Vec &x) const override {
        tick();
        return inner.eval_ci(x);
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        tick();
        return inner.eval_jac_e(x);
    }
    SpMatRM eval_jac_i(const Vec &x) const override {
        tick();
        return inner.eval_jac_i(x);
    }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &le, const Vec &li) const override {
        tick();
        return inner.eval_hess(x, s, le, li);
    }
};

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
    if (GetParam()) {
        EXPECT_EQ(r.hessian_evals, 2) << "the generator, then the violated rows' exact curvature";
        EXPECT_EQ(r.jacobian_evals, 0) << "exact mode differences nothing";
    } else {
        EXPECT_EQ(r.hessian_evals, 0);
        EXPECT_GE(r.jacobian_evals, 1) << "the composite's one directional difference";
    }
}

TEST_P(SecondOrderCheck, AnOriginSaddleIsRefuted) {
    const FnModel m = saddle();
    const SecondOrderCheckResult r =
        check_restoration_second_order(input_at(m, Vec::Zero(2), Vec(0), Vec{{1.0}}, GetParam()));
    ASSERT_EQ(r.outcome, SecondOrderOutcome::kRefuted);
    EXPECT_NEAR(r.composite_curvature, -2.0, 1e-5);
    EXPECT_NEAR(r.x_escape(0), 0.0, 1e-12) << "along e2";
}

// 1 + s x = 0 beside s x = 0 with the multiplier -(1 - delta): the slope s delta of the violation
// against terms of size 2 - delta. One limit for every coordinate that can follow the slope: a free
// one, and one at its bound where the slope falls away from it. A slope that falls into the bound
// is the bound's price, and a fixed coordinate can follow none.
TEST_P(SecondOrderCheck, OneLimitForASlopeThatIsFreeAndOneAtABound) {
    struct Place {
        const char *name;
        double lo, up;
        bool rises, falls; ///< Whether x can go up, and down.
    };
    const Place places[] = {{"free", -1.0, 1.0, true, true},
                            {"at the lower bound", 0.0, 1.0, true, false},
                            {"at the upper bound", -1.0, 0.0, false, true},
                            {"fixed", 0.0, 0.0, false, false}};
    for (const Index n : {1, 110}) { // both tiers
        for (const Place &p : places) {
            for (const double s : {1.0, -1.0}) {
                for (const double of_the_limit : {0.99, 1.01}) {
                    SCOPED_TRACE(
                        fmt::format("{}, n {}, s {}, {} of the limit", p.name, n, s, of_the_limit));
                    FnModel m(n, 2, 0);
                    m.lo_(0) = p.lo;
                    m.up_(0) = p.up;
                    m.ce = [s](const Vec &x) { return Vec{{1 + s * x(0), s * x(0)}}; };
                    m.je = [s, n](const Vec &) {
                        Mat J = Mat::Zero(2, n);
                        J.col(0).setConstant(s);
                        return J;
                    };
                    m.hess = [n](const Vec &, double, const Vec &, const Vec &) {
                        return Mat(Mat::Zero(n, n));
                    };
                    SecondOrderCheckInput in =
                        input_at(m, Vec::Zero(n), Vec{{1.0, -1.0}}, Vec(0), GetParam());
                    const double gross = detail::kSecondOrderMultiplierGross;
                    // delta = gross * (2 - delta) + the tolerance
                    const double limit = (2.0 * gross + in.stationarity_tol) / (1.0 + gross);
                    in.lambda_e(1) = -(1.0 - of_the_limit * limit);
                    const bool can_follow = s > 0.0 ? p.falls : p.rises;
                    const SecondOrderCheckResult r = check_restoration_second_order(in);
                    EXPECT_EQ(r.limited_reason == SecondOrderLimitedReason::kMultiplierInconsistent,
                              can_follow && of_the_limit > 1.0);
                }
            }
        }
    }
}

// 1 + x - y^2 = 0 at x = 0, free or at its upper bound: the violation falls with x, and in y the
// point is its maximum. The slope takes the word only where the check finds no lower point.
TEST_P(SecondOrderCheck, ASlopeDoesNotStopTheSearch) {
    for (const Index n : {2, 110}) { // both tiers
        for (const auto &[q, up] : {std::pair{1.0, 0.0}, {-1.0, 0.0}, {1.0, 1.0}, {-1.0, 1.0}}) {
            SCOPED_TRACE(fmt::format("n {}, q {}, x <= {}", n, q, up));
            FnModel m(n, 1, 0);
            m.up_(0) = up;
            m.ce = [q = q](const Vec &x) { return Vec{{1 + x(0) - q * x(1) * x(1)}}; };
            m.je = [q = q, n](const Vec &x) {
                Mat J = Mat::Zero(1, n);
                J(0, 0) = 1.0;
                J(0, 1) = -2 * q * x(1);
                return J;
            };
            m.hess = [q = q, n](const Vec &, double, const Vec &le, const Vec &) {
                Mat H = Mat::Zero(n, n);
                H(1, 1) = -2 * q * le(0);
                return H;
            };
            const SecondOrderCheckResult r = check_restoration_second_order(
                input_at(m, Vec::Zero(n), Vec{{1.0}}, Vec(0), GetParam()));
            if (q > 0.0) {
                EXPECT_EQ(r.outcome, SecondOrderOutcome::kRefuted);
                EXPECT_LT(r.h_escape, r.h0);
            } else {
                EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
                EXPECT_EQ(r.limited_reason, SecondOrderLimitedReason::kMultiplierInconsistent);
            }
        }
    }
}

// 1 + x + y^2 = 0 or 1 + x - y^2 = 0 at the upper bound 0 of x, with a slope that falls away from
// it, on a model that has no derivatives, or no values, where y is not 0. The check could not look
// for a lower point: that is what it says, not that the multipliers leave a slope.
TEST_P(SecondOrderCheck, AFailedEvaluationIsNotTakenForAnInconsistentSlope) {
    for (const Index n : {2, 110}) { // both tiers
        for (const bool values : {false, true}) {
            SCOPED_TRACE(fmt::format("n {}, no {}", n, values ? "values" : "derivatives"));
            const double q = values ? 1.0 : -1.0;
            FnModel m(n, 1, 0);
            m.up_(0) = 0.0;
            m.ce = [=](const Vec &x) {
                if (values && x(1) != 0.0) {
                    throw EvaluationError("no value beside y = 0");
                }
                return Vec{{1 + x(0) - q * x(1) * x(1)}};
            };
            m.je = [=](const Vec &x) {
                if (!values && x(1) != 0.0) {
                    throw EvaluationError("no derivative beside y = 0");
                }
                Mat J = Mat::Zero(1, n);
                J(0, 0) = 1.0;
                J(0, 1) = -2 * q * x(1);
                return J;
            };
            m.hess = [=](const Vec &, double, const Vec &le, const Vec &) {
                if (!values) {
                    throw EvaluationError("no second derivative");
                }
                Mat H = Mat::Zero(n, n);
                H(1, 1) = -2 * q * le(0);
                return H;
            };
            const SecondOrderCheckResult r = check_restoration_second_order(
                input_at(m, Vec::Zero(n), Vec{{1.0}}, Vec(0), GetParam()));
            EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
            EXPECT_EQ(r.limited_reason, SecondOrderLimitedReason::kEvaluationFailed);
        }
    }
}

// 1 + x - q y^2 = 0 beside 2 x = 0 with the multiplier -(1 - delta) / 2: the violation has the
// slope delta in x, and in y the point is its maximum (q = 1) or nothing (q = 0). The check passes
// only where the slope is within the stationarity tolerance, and refutes also above it.
TEST_P(SecondOrderCheck, APassNeedsASlopeWithinTheTolerance) {
    for (const Index n : {2, 110}) { // both tiers
        for (const double q : {0.0, 1.0}) {
            for (const double delta : {0.9e-8, 1.1e-8, 1e-3}) {
                SCOPED_TRACE(fmt::format("n {}, q {}, slope {}", n, q, delta));
                FnModel m(n, 2, 0);
                m.ce = [q](const Vec &x) { return Vec{{1 + x(0) - q * x(1) * x(1), 2 * x(0)}}; };
                m.je = [q, n](const Vec &x) {
                    Mat J = Mat::Zero(2, n);
                    J(0, 0) = 1.0;
                    J(1, 0) = 2.0;
                    J(0, 1) = -2 * q * x(1);
                    return J;
                };
                m.hess = [q, n](const Vec &, double, const Vec &le, const Vec &) {
                    Mat H = Mat::Zero(n, n);
                    H(1, 1) = -2 * q * le(0);
                    return H;
                };
                // Without curvature only a cone {0} passes under differences: the other variables
                // are held between equal bounds.
                m.lo_.tail(n - 2).setZero();
                m.up_.tail(n - 2).setZero();
                if (q == 0.0) {
                    m.lo_(1) = m.up_(1) = 0.0;
                }
                const SecondOrderCheckResult r = check_restoration_second_order(input_at(
                    m, Vec::Zero(n), Vec{{1.0, -0.5 * (1.0 - delta)}}, Vec(0), GetParam()));
                if (q == 1.0) {
                    EXPECT_EQ(r.outcome, SecondOrderOutcome::kRefuted);
                } else if (delta < 1e-8) {
                    EXPECT_EQ(r.outcome, SecondOrderOutcome::kPassed);
                } else {
                    EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
                    EXPECT_EQ(r.limited_reason, SecondOrderLimitedReason::kSlopeAboveTolerance);
                }
            }
        }
    }
}

// cE = 1 - (x - 1)^2, x in [1, 10], at x = 1: the only way down is to the right. With the caller's
// variable d x and d just below the largest double, x is finite there and every step to the right
// is not. Exact mode meets such a step at a probe, differences at a Jacobian. The model is finite
// at all of them and must not be asked.
TEST_P(SecondOrderCheck, APointThatIsInfiniteInTheCallersColumnsIsNotRead) {
    FnModel m(1, 1, 0);
    m.lo_(0) = 1.0;
    m.up_(0) = 10.0;
    std::vector<double> asked;
    m.ce = [&asked](const Vec &x) {
        asked.push_back(x(0));
        return Vec{{1 - (x(0) - 1) * (x(0) - 1)}};
    };
    m.je = [&asked](const Vec &x) {
        asked.push_back(x(0));
        return Mat{{-2 * (x(0) - 1)}};
    };
    m.hess = [](const Vec &, double, const Vec &le, const Vec &) { return Mat{{-2 * le(0)}}; };
    SecondOrderCheckInput in = input_at(m, Vec{{1.0}}, Vec{{1.0}}, Vec(0), GetParam());
    EXPECT_EQ(check_restoration_second_order(in).outcome, SecondOrderOutcome::kRefuted)
        << "premise";
    const Vec d{{std::numeric_limits<double>::max() * (1.0 - 1e-9)}};
    ASSERT_TRUE(std::isinf(d(0) * (1.0 + std::sqrt(std::numeric_limits<double>::epsilon()))))
        << "premise";
    in.column_units = &d;
    asked.clear();
    const SecondOrderCheckResult r = check_restoration_second_order(in);
    EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
    EXPECT_EQ(r.limited_reason, SecondOrderLimitedReason::kEvaluationFailed);
    EXPECT_EQ(r.x_escape.size(), 0);
    EXPECT_GT(GetParam() ? r.value_evals : r.jacobian_evals, 0) << "the step was tried";
    for (const double x : asked) {
        EXPECT_EQ(x, 1.0);
    }
}

TEST_P(SecondOrderCheck, ARidgeOnAnUnpricedBoundIsRefutedIntoTheBox) {
    const FnModel m = ridge();
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec{{0.0, 1.0}}, Vec{{1.0}}, Vec(0), GetParam()));
    ASSERT_EQ(r.outcome, SecondOrderOutcome::kRefuted);
    EXPECT_GT(r.x_escape(0), 0.0) << "into the box, the weak bound's allowed side";
}

/// The outcome a genuine minimum gets: kPassed under exact second derivatives; under
/// differences never a pass -- kLimited, no negative curvature at the differencing
/// resolution.
void expect_pass_or_differenced_limited(const SecondOrderCheckResult &r, bool exact,
                                        const std::string &what = std::string()) {
    if (exact) {
        EXPECT_EQ(r.outcome, SecondOrderOutcome::kPassed) << what;
    } else {
        EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited) << what;
        EXPECT_EQ(r.limited_reason, SecondOrderLimitedReason::kDifferencedNoProof) << what;
    }
}

TEST_P(SecondOrderCheck, AConvexMinimumPasses) {
    const FnModel m = convex_pair();
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec{{0.75, 0.75}}, Vec{{1.0, -1.0}}, Vec(0), GetParam()));
    expect_pass_or_differenced_limited(r, GetParam());
    EXPECT_EQ(r.x_escape.size(), 0);
}

TEST_P(SecondOrderCheck, AFlatMinimumPassesZeroCurvatureNeverRefutes) {
    const FnModel m = annulus();
    const double c = std::sqrt(0.25);
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec{{c, c}}, Vec(0), Vec{{1.0, 1.0}}, GetParam()));
    expect_pass_or_differenced_limited(r, GetParam());
}

TEST_P(SecondOrderCheck, AMinimumOnStraightLinesOnlyIsRefutedAlongTheArc) {
    const FnModel m = lewispol();
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec::Zero(2), Vec{{0.5, -1.0}}, Vec(0), GetParam()));
    EXPECT_NEAR(r.generator_curvature, -1.0, 1e-5);
    if (GetParam()) {
        ASSERT_EQ(r.outcome, SecondOrderOutcome::kRefuted);
        EXPECT_NEAR(r.composite_curvature, -1.0, 1e-12) << "on the parabola";
        EXPECT_LT(r.h_escape, 0.5);
    } else {
        EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
        EXPECT_EQ(r.limited_reason, SecondOrderLimitedReason::kUnconfirmed);
        EXPECT_NEAR(r.composite_curvature, 2.0, 1e-5) << "on the straight line";
    }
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
        expect_pass_or_differenced_limited(r, GetParam(), fixed ? "fixed" : "priced");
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

TEST_P(SecondOrderCheck, LargeTierFollowsTheArcWhenTheCompositeRefusesTheGenerator) {
    const FnModel m = large_lewispol();
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec::Zero(kLargeN), Vec{{0.5, -1.0}}, Vec(0), GetParam()));
    EXPECT_EQ(r.tier, SecondOrderTier::kLarge);
    EXPECT_GE(r.candidates, 1) << static_cast<int>(r.limited_reason) << " faces " << r.faces;
    if (GetParam()) {
        EXPECT_EQ(r.outcome, SecondOrderOutcome::kRefuted);
        EXPECT_NEAR(r.composite_curvature, -1.0, 1e-4);
    } else {
        EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
        EXPECT_NEAR(r.composite_curvature, 2.0, 1e-4);
    }
}

TEST_P(SecondOrderCheck, LimitsInsideTheCheckStopItWithoutAVerdict) {
    const FnModel m = fletcher();
    // A work budget of zero decompositions is in force at entry: no work, kStopped.
    SecondOrderCheckInput in = input_at(m, Vec{{0.0, 3.0}}, Vec{{1.0}}, Vec(0), GetParam());
    in.factorizations_left = 0;
    SecondOrderCheckResult r = check_restoration_second_order(in);
    EXPECT_EQ(r.outcome, SecondOrderOutcome::kStopped);
    EXPECT_EQ(r.stopped_by, SecondOrderLimit::kWork);
    EXPECT_EQ(r.factorizations, 0);
    EXPECT_EQ(r.x_escape.size(), 0);
    // A budget of ONE decomposition on a check that needs two (dup_kinks: the strong rows' SVD,
    // then a face's eigen-decomposition): the work limit arrives inside the check.
    const FnModel dk = dup_kinks();
    SecondOrderCheckInput one =
        input_at(dk, Vec::Zero(2), Vec{{0.5, 0.5, 1.0}}, Vec(0), GetParam());
    one.factorizations_left = 1;
    r = check_restoration_second_order(one);
    EXPECT_EQ(r.outcome, SecondOrderOutcome::kStopped);
    EXPECT_EQ(r.stopped_by, SecondOrderLimit::kWork);
    EXPECT_EQ(r.factorizations, 1);
    EXPECT_EQ(r.x_escape.size(), 0);
    // A time limit and a stop request landing at the k-th poll, for every k the check reaches:
    // the first poll is the entry's (a limit in force there is kStopped with no work),
    // every later one precedes an operation (kStopped too).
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

// WHICHEVER CALL OF THE MODEL FAILS: an EvaluationError is contained and never makes the check
// pass; an exception of any other type leaves it unchanged, with the work done so far reported.
TEST_P(SecondOrderCheck, OnlyAnEvaluationErrorIsAFailedEvaluation) {
    struct Case {
        const char *name;
        FnModel m;
        SecondOrderCheckInput in;
    };
    std::vector<Case> cases;
    cases.push_back({"maximum", fletcher(), {}});
    cases.back().in = input_at(cases.back().m, Vec{{0.0, 3.0}}, Vec{{1.0}}, Vec(0), GetParam());
    cases.push_back({"saddle", saddle(), {}});
    cases.back().in = input_at(cases.back().m, Vec::Zero(2), Vec(0), Vec{{1.0}}, GetParam());
    cases.push_back({"minimum", convex_pair(), {}});
    cases.back().in =
        input_at(cases.back().m, Vec{{0.75, 0.75}}, Vec{{1.0, -1.0}}, Vec(0), GetParam());
    cases.push_back({"large saddle", large_quadratic(1.0), {}});
    cases.back().in = input_at(cases.back().m, Vec::Zero(kLargeN), Vec{{1.0}}, Vec(0), GetParam());
    cases.push_back({"large minimum", large_quadratic(-1.0), {}});
    cases.back().in = input_at(cases.back().m, Vec::Zero(kLargeN), Vec{{1.0}}, Vec(0), GetParam());
    for (const Case &c : cases) {
        SCOPED_TRACE(c.name);
        const CallCounting clean(c.m);
        SecondOrderCheckInput in = c.in;
        in.model = &clean;
        (void)check_restoration_second_order(in);
        const Index calls = clean.calls;
        ASSERT_GE(calls, 2) << "the rows and the Jacobian at the point";
        for (Index k = 1; k <= calls; ++k) {
            if (k > 12 && k + 6 < calls) {
                continue; // the large tier's differenced products are all one kind of call
            }
            SCOPED_TRACE("call " + std::to_string(k) + " of " + std::to_string(calls));
            CallCounting failing(c.m);
            failing.act_at = k;
            failing.act = [] { throw EvaluationError("not here"); };
            in.model = &failing;
            SecondOrderCheckResult r;
            ASSERT_NO_THROW(r = check_restoration_second_order(in));
            EXPECT_GE(failing.calls, k);
            EXPECT_NE(r.outcome, SecondOrderOutcome::kPassed);
            if (k <= 2) {
                EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
                EXPECT_EQ(r.limited_reason, SecondOrderLimitedReason::kEvaluationFailed);
            }

            CallCounting foreign(c.m);
            foreign.act_at = k;
            foreign.act = [] { throw std::runtime_error("the caller's own"); };
            in.model = &foreign;
            SecondOrderCheckResult partial;
            try {
                check_restoration_second_order(in, partial);
                ADD_FAILURE() << "the model's std::runtime_error was swallowed";
            } catch (const std::runtime_error &e) {
                EXPECT_STREQ(e.what(), "the caller's own");
            }
            EXPECT_EQ(partial.full_evals, 1) << "the work done is still reported";
        }
    }
}

// ---- design v3 (the review's findings and their resolutions) ----------------------

TEST_P(SecondOrderCheck, V3Finding1_AStrictMinimizerUnderDifferenceBias) {
    const FnModel m = finding1();
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec::Zero(1), Vec{{0.5, 1.0}}, Vec(0), GetParam()));
    EXPECT_DOUBLE_EQ(r.h0, 1.0);
    if (GetParam()) {
        // EXACT: the decision curvatures are the model's second derivatives, |q1| + q2 = 2K + 0.
        EXPECT_NE(r.outcome, SecondOrderOutcome::kRefuted) << "a strict local minimizer";
        EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
        EXPECT_EQ(r.limited_reason, SecondOrderLimitedReason::kUnconfirmed);
        EXPECT_NEAR(r.generator_curvature, -kF1K, 1e-6 * kF1K) << "the generator proposes e1";
        EXPECT_NEAR(r.composite_curvature, 2.0 * kF1K, 1e-6 * kF1K);
        EXPECT_EQ(r.jacobian_evals, 0);
        EXPECT_EQ(r.value_evals, 0) << "no probe is taken";
    } else {
        // DIFFERENCED: the probes find a point of strictly lower TRUE violation within the local
        // radius at three shrinking scales -- which is all differenced mode claims.
        ASSERT_EQ(r.outcome, SecondOrderOutcome::kRefuted);
        ASSERT_EQ(r.x_escape.size(), 1);
        const double h_true = detail::restoration_violation_l1(m, r.x_escape);
        EXPECT_EQ(h_true, r.h_escape) << "the reported h is the evaluated one";
        EXPECT_LT(h_true, r.h0) << "the escape lands strictly lower";
        EXPECT_LE(std::abs(r.x_escape(0)), 0.1) << "inside the local radius";
    }
}

TEST_P(SecondOrderCheck, V3Finding2_CurvatureErasedBySymmetricDifferenceBias) {
    const FnModel m = finding2();
    const SecondOrderCheckResult r =
        check_restoration_second_order(input_at(m, Vec::Zero(1), Vec{{1.0}}, Vec(0), GetParam()));
    EXPECT_NE(r.outcome, SecondOrderOutcome::kPassed) << "a strict local maximum never passes";
    if (GetParam()) {
        ASSERT_EQ(r.outcome, SecondOrderOutcome::kRefuted) << "exact c'' = -2 on a critical line";
        EXPECT_NEAR(r.composite_curvature, -2.0, 1e-9);
        EXPECT_LT(r.x_escape(0), 0.0) << "along -e1, where h falls at every scale";
        EXPECT_LT(detail::restoration_violation_l1(m, r.x_escape), r.h0);
    } else {
        EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
        EXPECT_EQ(r.limited_reason, SecondOrderLimitedReason::kDifferencedNoProof)
            << "the difference reads a zero generator: no negative curvature at its resolution";
    }
}

TEST_P(SecondOrderCheck, V3_3a_ALimitArrivingDuringTheTerminalOperationKeepsTheVerdict) {
    // Limits are honoured BEFORE every operation; a verdict already computed is returned
    // ("converged beats stop"). The stop is raised from inside the check's LAST model callback.
    const FnModel base = fletcher();
    CallCounting m(base);
    SecondOrderCheckInput in = input_at(m, Vec{{0.0, 3.0}}, Vec{{1.0}}, Vec(0), GetParam());
    bool stop = false;
    in.poll = [&stop] { return stop ? SecondOrderLimit::kStop : SecondOrderLimit::kNone; };
    const SecondOrderCheckResult ref = check_restoration_second_order(in);
    ASSERT_EQ(ref.outcome, SecondOrderOutcome::kRefuted);
    const Index total = m.calls;
    ASSERT_GE(total, 2);
    m.calls = 0;
    m.act_at = total;
    m.act = [&stop] { stop = true; };
    const SecondOrderCheckResult r = check_restoration_second_order(in);
    EXPECT_TRUE(stop) << "the stop was raised inside the last callback";
    EXPECT_EQ(r.outcome, SecondOrderOutcome::kRefuted);
    EXPECT_EQ(r.h_escape, ref.h_escape);
    // The review's concrete case: an exact large-tier problem with a zero generator whose Hessian
    // callback requests the stop: the pass is returned.
    if (GetParam()) {
        const FnModel zb = large_constant();
        CallCounting z(zb);
        SecondOrderCheckInput zin = input_at(z, Vec::Zero(kShiftN), Vec{{1.0}}, Vec(0), GetParam());
        bool zstop = false;
        zin.poll = [&zstop] { return zstop ? SecondOrderLimit::kStop : SecondOrderLimit::kNone; };
        zin.at_x = nullptr;
        z.act_at = 3; // ce, Je (the point), then the Hessian
        z.act = [&zstop] { zstop = true; };
        const SecondOrderCheckResult zr = check_restoration_second_order(zin);
        EXPECT_TRUE(zstop);
        EXPECT_EQ(zr.tier, SecondOrderTier::kLarge);
        EXPECT_EQ(zr.outcome, SecondOrderOutcome::kPassed);
    }
}

TEST_P(SecondOrderCheck, V3_3b_ALimitInForceAtEntryDoesNoWorkAndStops) {
    const FnModel base = fletcher();
    struct Case {
        const char *name;
        std::optional<SecondOrderLimit> poll;
        std::optional<Index> work;
    };
    const std::vector<Case> cases = {{"stop", SecondOrderLimit::kStop, std::nullopt},
                                     {"deadline", SecondOrderLimit::kTime, std::nullopt},
                                     {"work", std::nullopt, Index{0}}};
    for (const Case &c : cases) {
        CallCounting m(base);
        SecondOrderCheckInput in = input_at(m, Vec{{0.0, 3.0}}, Vec{{1.0}}, Vec(0), GetParam());
        if (c.poll) {
            const SecondOrderLimit l = *c.poll;
            in.poll = [l] { return l; };
        }
        in.factorizations_left = c.work;
        const SecondOrderCheckResult r = check_restoration_second_order(in);
        EXPECT_EQ(r.outcome, SecondOrderOutcome::kStopped) << c.name;
        EXPECT_EQ(r.stopped_by, c.poll ? *c.poll : SecondOrderLimit::kWork) << c.name;
        EXPECT_EQ(m.calls, 0) << c.name << ": no model callback";
        EXPECT_EQ(r.factorizations, 0) << c.name;
        EXPECT_EQ(r.full_evals + r.value_evals + r.hessian_evals + r.jacobian_evals, 0) << c.name;
        EXPECT_EQ(r.faces, 0) << c.name;
        EXPECT_EQ(r.x_escape.size(), 0) << c.name;
    }
}

TEST_P(SecondOrderCheck, V3_4_TheLargeTierPassesToItsStatedShiftedTolerance) {
    // DOCUMENTED BEHAVIOUR, not a defect: the large tier's pass is "no reduced eigenvalue below
    // -1e-6 max|H_ij|" (kSecondOrderLargeShiftRel). True curvature -5e-7 on the cone lies inside
    // that shift and is not seen; the pass says so (SecondOrderCheckState::kPassed's
    // documentation).
    const FnModel m = in_shift();
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec::Zero(kShiftN), Vec{{1.0}}, Vec(0), GetParam()));
    EXPECT_EQ(r.tier, SecondOrderTier::kLarge);
    if (GetParam()) {
        EXPECT_EQ(r.outcome, SecondOrderOutcome::kPassed) << "inside the stated shift";
    } else {
        EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited) << "differences never pass";
    }
}

TEST_P(SecondOrderCheck, V3_ExactCurvaturesAreBoundedAndShared) {
    // Exact mode evaluates the violated rows' sum once and each kink row once, shared by every
    // candidate of the check; differenced mode evaluates no Hessian for the composite.
    const FnModel m = two_weak_faces();
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec::Zero(2), Vec(0), Vec{{0.0, 0.0, 1.0}}, GetParam()));
    ASSERT_EQ(r.outcome, SecondOrderOutcome::kRefuted);
    if (GetParam()) {
        EXPECT_GE(r.candidates, 1);
        EXPECT_LE(r.hessian_evals, 1 + 1 + 2) << "generator + violated sum + the two kink rows";
        EXPECT_EQ(r.jacobian_evals, 0);
    }
}

// ---- a critical cone of dimension 0 is a FIRST-order fact ----------------

TEST_P(SecondOrderCheck, V3_7_ACriticalConeOfDimensionZeroPassesInBothModes) {
    // The dimension comes from the exact Jacobian and the multipliers: no second derivative, exact
    // or differenced, is evaluated, so the pass stands under exact AND differenced derivatives.
    {
        const FnModel m = zero_cone();
        const SecondOrderCheckResult r = check_restoration_second_order(
            input_at(m, Vec::Zero(2), kZeroConePrices, Vec(0), GetParam()));
        EXPECT_EQ(r.tier, SecondOrderTier::kDense);
        EXPECT_EQ(r.outcome, SecondOrderOutcome::kPassed)
            << "reason " << static_cast<int>(r.limited_reason);
        EXPECT_EQ(r.cone_dim, 0);
        EXPECT_EQ(r.hessian_evals, 0) << "no second derivative enters";
        EXPECT_EQ(r.jacobian_evals, 0) << "no Jacobian difference enters";
        EXPECT_EQ(r.hv_products, 0) << "no operator product (assembled or differenced)";
        EXPECT_EQ(r.value_evals, 0);
        EXPECT_EQ(r.factorizations, 1) << "the strong rows' rank-revealing SVD only";
        EXPECT_EQ(r.x_escape.size(), 0);
    }
    {
        const FnModel m = large_zero_cone();
        const SecondOrderCheckResult r = check_restoration_second_order(
            input_at(m, Vec::Zero(kShiftN), large_zero_cone_prices(), Vec(0), GetParam()));
        EXPECT_EQ(r.tier, SecondOrderTier::kLarge);
        EXPECT_EQ(r.outcome, SecondOrderOutcome::kPassed)
            << "reason " << static_cast<int>(r.limited_reason);
        EXPECT_EQ(r.cone_dim, 0);
        EXPECT_EQ(r.hessian_evals, 0) << "no second derivative enters";
        EXPECT_EQ(r.jacobian_evals, 0) << "no Jacobian difference enters";
        EXPECT_EQ(r.hv_products, 0);
        EXPECT_EQ(r.value_evals, 0);
        EXPECT_EQ(r.factorizations, 1) << "the strong rows' projector (full row rank) only";
    }
}

TEST_P(SecondOrderCheck,
       V3_7_ADifferencedConeOfPositiveDimensionWithoutNegativeCurvatureIsLimited) {
    // The control: priced_bound's cone is span{e2} (dimension 1), where h curves up. Exact
    // derivatives pass; differenced ones still never pass on a curvature search (that rule stands
    // there): LIMITED, kDifferencedNoProof.
    const FnModel m = priced_bound(false);
    const SecondOrderCheckResult r =
        check_restoration_second_order(input_at(m, Vec::Zero(2), Vec{{1.0}}, Vec(0), GetParam()));
    EXPECT_EQ(r.cone_dim, 1);
    if (GetParam()) {
        EXPECT_EQ(r.outcome, SecondOrderOutcome::kPassed);
    } else {
        EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
        EXPECT_EQ(r.limited_reason, SecondOrderLimitedReason::kDifferencedNoProof);
    }
}

// ---- held rows above the dense bound ------------------------------------------------------------

TEST_P(SecondOrderCheck, LargeTierDoesNotTakeDependentRowsForIndependentOnes) {
    // 106 held rows of rank 105: the count of rows is not their rank.
    const FnModel m = large_dependent_rows(kShiftN);
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec::Zero(kShiftN), Vec::Zero(kShiftN), Vec{{1.0}}, GetParam()));
    EXPECT_EQ(r.tier, SecondOrderTier::kLarge);
    if (GetParam()) {
        // Known limit: the curvature along z takes one Hessian per held row.
        EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
        EXPECT_EQ(r.limited_reason, SecondOrderLimitedReason::kCurvatureEvalBound);
    } else {
        ASSERT_EQ(r.outcome, SecondOrderOutcome::kRefuted)
            << "reason " << static_cast<int>(r.limited_reason);
        EXPECT_LT(r.h_escape, r.h0);
    }
}

TEST_P(SecondOrderCheck, LargeTierProjectsOntoRowsThatDependOnEachOther) {
    // 53 held rows of rank 52. The projection's matrix must factor cleanly all the same.
    const FnModel m = large_dependent_rows(53);
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec::Zero(kShiftN), Vec::Zero(53), Vec{{1.0}}, GetParam()));
    EXPECT_EQ(r.tier, SecondOrderTier::kLarge);
    ASSERT_EQ(r.outcome, SecondOrderOutcome::kRefuted)
        << "reason " << static_cast<int>(r.limited_reason);
    EXPECT_LT(r.h_escape, r.h0);
}

TEST_P(SecondOrderCheck, LargeTierSearchThatEndsEarlyStillFindsTheWayDown) {
    const FnModel m = large_chain_with_two_curvatures();
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec::Zero(m.n()), Vec::Zero(m.me()), Vec{{1.0}}, GetParam()));
    EXPECT_EQ(r.tier, SecondOrderTier::kLarge);
    ASSERT_EQ(r.outcome, SecondOrderOutcome::kRefuted)
        << "reason " << static_cast<int>(r.limited_reason);
    EXPECT_NEAR(r.generator_curvature, -1e-3, 1e-6);
}

TEST_P(SecondOrderCheck, LargeTierPassesWhereMoreHeldRowsThanVariablesLeaveNoDirection) {
    const FnModel m = large_more_rows_than_variables();
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec::Zero(kShiftN), Vec::Zero(m.me()), Vec{{1.0}}, GetParam()));
    EXPECT_EQ(r.tier, SecondOrderTier::kLarge);
    EXPECT_EQ(r.outcome, SecondOrderOutcome::kPassed)
        << "reason " << static_cast<int>(r.limited_reason);
    EXPECT_EQ(r.cone_dim, 0);
    EXPECT_EQ(r.hessian_evals, 0) << "a first-order fact";
}

TEST_P(SecondOrderCheck, LargeTierSearchDoesNotGoOnFromTheProjectionsError) {
    const FnModel m = large_second_differences();
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec::Zero(m.n()), Vec::Zero(m.me()), Vec{{1.0}}, GetParam()));
    EXPECT_EQ(r.tier, SecondOrderTier::kLarge);
    if (GetParam()) {
        // Known limit: more than 105 held rows.
        EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
        EXPECT_EQ(r.limited_reason, SecondOrderLimitedReason::kCurvatureEvalBound);
    } else {
        ASSERT_EQ(r.outcome, SecondOrderOutcome::kRefuted)
            << "reason " << static_cast<int>(r.limited_reason);
        EXPECT_LT(r.h_escape, r.h0);
    }
}

TEST_P(SecondOrderCheck, LargeTierWithCoupledRowsPassesAMinimizerAndRefutesASaddle) {
    for (const double s : {1.0, -1.0}) {
        SCOPED_TRACE(s);
        const FnModel m = large_coupled_rows(s);
        const SecondOrderCheckResult r = check_restoration_second_order(
            input_at(m, Vec::Zero(kShiftN), Vec::Zero(m.me()), Vec{{1.0}}, GetParam()));
        EXPECT_EQ(r.tier, SecondOrderTier::kLarge);
        if (s < 0.0) {
            EXPECT_EQ(r.outcome, SecondOrderOutcome::kRefuted)
                << "reason " << static_cast<int>(r.limited_reason);
        } else if (GetParam()) {
            EXPECT_EQ(r.outcome, SecondOrderOutcome::kPassed)
                << "reason " << static_cast<int>(r.limited_reason);
        } else {
            EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited) << "differences never pass here";
            EXPECT_EQ(r.limited_reason, SecondOrderLimitedReason::kNotExhaustive);
        }
    }
}

// DOCUMENTED LIMIT, not a defect: cI = 1 - y z <= 0 and cE = z - y^2 = 0 at 0, price 0. Both
// curvatures vanish along y, the one direction that the row leaves, so the second-order condition
// holds and exact derivatives pass. Yet along the curve z = y^2 the violation is 1 - y^3: it falls
// to third order, which no second-order test can see.
TEST_P(SecondOrderCheck, AFallOfThirdOrderAlongACurveIsPassed) {
    FnModel m(2, 1, 1);
    m.ce = [](const Vec &x) { return Vec{{x(1) - x(0) * x(0)}}; };
    m.je = [](const Vec &x) { return Mat{{-2.0 * x(0), 1.0}}; };
    m.ci = [](const Vec &x) { return Vec{{1.0 - x(0) * x(1)}}; };
    m.ji = [](const Vec &x) { return Mat{{-x(1), -x(0)}}; };
    m.hess = [](const Vec &, double, const Vec &le, const Vec &li) {
        return Mat{{-2.0 * le(0), -li(0)}, {-li(0), 0.0}};
    };
    const Vec on_curve{{0.1, 0.01}};
    ASSERT_LT(m.ce(on_curve).lpNorm<1>() + m.ci(on_curve)(0), 1.0) << "premise: a lower point";
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec::Zero(2), Vec{{0.0}}, Vec{{1.0}}, GetParam()));
    if (GetParam()) {
        EXPECT_EQ(r.outcome, SecondOrderOutcome::kPassed)
            << "reason " << static_cast<int>(r.limited_reason);
    } else {
        EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited) << "differences never pass";
    }
}

INSTANTIATE_TEST_SUITE_P(ExactAndDifferenced, SecondOrderCheck, ::testing::Bool(),
                         [](const ::testing::TestParamInfo<bool> &p) {
                             return p.param ? std::string("Exact") : std::string("Differenced");
                         });

// AN ALLOWANCE THAT IS NOT FINITE LETS NOTHING PASS. 1 - a x^2 <= 0 at 0, where the violation has
// its maximum: the second derivative -2a is finite, its square is not.
FnModel steep_maximum(double a) {
    FnModel m(1, 0, 1);
    m.ci = [a](const Vec &x) { return Vec{{1.0 - a * x(0) * x(0)}}; };
    m.ji = [a](const Vec &x) { return Mat{{-2.0 * a * x(0)}}; };
    m.hess = [a](const Vec &, double, const Vec &, const Vec &li) {
        return Mat{{-2.0 * a * li(0)}};
    };
    return m;
}

TEST(SecondOrderAllowance, ACurvatureWhoseNormOverflowsIsNotPassed) {
    for (const double a : {1e160, 1e300}) {
        SCOPED_TRACE(a);
        const FnModel m = steep_maximum(a);
        const SecondOrderCheckResult r = check_restoration_second_order(
            input_at(m, Vec::Zero(1), Vec(0), Vec{{1.0}}, /*exact=*/true));
        EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
        EXPECT_EQ(r.limited_reason, SecondOrderLimitedReason::kNumerical);
    }
    // The control: an ordinary curvature is refuted.
    const FnModel m = steep_maximum(1.0);
    EXPECT_EQ(check_restoration_second_order(
                  input_at(m, Vec::Zero(1), Vec(0), Vec{{1.0}}, /*exact=*/true))
                  .outcome,
              SecondOrderOutcome::kRefuted);
}

// The large tier divides by the largest second derivative: 1/1e-310 is not finite.
TEST(SecondOrderAllowance, ACurvatureThatCannotBeScaledIsNotPassed) {
    FnModel m(kShiftN, 1, 0);
    m.ce = [](const Vec &x) { return Vec{{1.0 - 0.5e-310 * x(0) * x(0)}}; };
    m.je = [](const Vec &x) {
        Mat J = Mat::Zero(1, kShiftN);
        J(0, 0) = -1e-310 * x(0);
        return J;
    };
    m.hess = [](const Vec &, double, const Vec &le, const Vec &) {
        Mat H = Mat::Zero(kShiftN, kShiftN);
        H(0, 0) = -1e-310 * le(0);
        return H;
    };
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec::Zero(kShiftN), Vec{{1.0}}, Vec(0), /*exact=*/true));
    EXPECT_EQ(r.tier, SecondOrderTier::kLarge);
    EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
}

// Three violated rows whose slopes 1.2e308, -1.2e308 and 1e308 sum to 1e308: the sum of their sizes
// overflows, and with it the limit of a slope that is not gross.
TEST(SecondOrderAllowance, ASlopeAgainstTermsWhoseSumOverflowsIsGross) {
    const Mat J{{1.2e308}, {-1.2e308}, {1e308}};
    FnModel m(1, 3, 0);
    m.ce = [J](const Vec &x) { return Vec(J * x + Vec::Ones(3)); };
    m.je = [J](const Vec &) { return J; };
    m.hess = [](const Vec &, double, const Vec &, const Vec &) { return Mat(Mat::Zero(1, 1)); };
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec::Zero(1), Vec::Ones(3), Vec(0), /*exact=*/true));
    EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
    EXPECT_EQ(r.limited_reason, SecondOrderLimitedReason::kMultiplierInconsistent);
}

// The check reads the caller's own row values on a scaled solve. 108 x - 0.000010000000000000003
// <= 0 at 0 is satisfied by more than the tolerance 1e-5, so its price may not hold the slope of
// 1 - x/100 <= 0. Its value times the factor 100/108 and divided by it again is -1e-5: active.
TEST(SecondOrderCheckInCallerUnits, ARowSatisfiedByMoreThanTheToleranceIsNotActive) {
    FnModel m(1, 0, 2);
    m.ci = [](const Vec &x) {
        return Vec{{1.0 - 0.01 * x(0), 108.0 * x(0) - 0.000010000000000000003}};
    };
    m.ji = [](const Vec &) { return Mat{{-0.01}, {108.0}}; };
    m.hess = [](const Vec &, double, const Vec &, const Vec &) { return Mat(Mat::Zero(1, 1)); };
    const Vec x = Vec::Zero(1);
    detail::NlpModelAssembly bridge{std::shared_ptr<const NlpModel>(std::shared_ptr<void>(), &m)};
    detail::AssemblyEvalSeam seam{bridge};
    detail::ProblemScaling scaling;
    scaling.active = true;
    scaling.eq_rows = Vec(0);
    scaling.ineq_rows = Vec{{1.0, 100.0 / 108.0}};
    seam.install_scaling(scaling);
    detail::NlpEval at_x = seam.eval_constraints(x);
    ASSERT_EQ(at_x.ci(1) / scaling.ineq_rows(1), -1e-5) << "the premise";
    seam.to_caller_scale(at_x);
    SecondOrderCheckInput in = input_at(m, x, Vec(0), Vec{{1.0, 0.01 / 108.0}}, /*exact=*/true);
    in.feas_tol = 1e-5;
    in.stationarity_tol = 1e-6;
    in.at_x = &at_x;
    const SecondOrderCheckResult r = check_restoration_second_order(in);
    EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
    EXPECT_EQ(r.limited_reason, SecondOrderLimitedReason::kMultiplierInconsistent);
}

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
    EXPECT_EQ(c.diagnostics.restoration_second_order_checks,
              c.diagnostics.restoration_second_order_passed +
                  c.diagnostics.restoration_second_order_limited +
                  c.diagnostics.restoration_second_order_escapes +
                  c.diagnostics.restoration_second_order_refuted_stops +
                  c.diagnostics.restoration_second_order_limit_stops);
    EXPECT_LE(c.diagnostics.restoration_second_order_factorizations, c.factorizations);
}

class SqpSecondOrderCertificate : public ::testing::TestWithParam<bool> {};

TEST_P(SqpSecondOrderCertificate, FletcherLikeZeroGradientMaximumSolves) {
    const FnModel m = fletcher();
    SecondOrderMessages msgs;
    const SqpResult r = solve(m, options(GetParam()), &msgs);
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_NEAR(std::abs(r.x(0)), 1.0, 1e-5);
    EXPECT_NEAR(r.x(1), 3.0, 1e-5);
    EXPECT_GE(r.counters.diagnostics.restoration_second_order_escapes, 1);
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_checks,
              static_cast<Index>(msgs.verdicts.size()));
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
    // Passes under exact second derivatives; under quasi-Newton never a pass: certified to
    // first order, LIMITED.
    const FnModel m = convex_pair();
    for (bool basis : {false, true}) {
        SqpOptions o = options(GetParam());
        o.advanced.equality_basis = basis;
        const SqpResult r = solve(m, o);
        ASSERT_EQ(r.status, SolveStatus::kInfeasible) << basis;
        // Provable without bounds: the two rows have equal coefficients, so opposite weights cancel
        // the slopes exactly, and the check also tries the weights rounded to 2^-10.
        EXPECT_TRUE(r.infeasibility_certified) << basis;
        EXPECT_EQ(r.stop_reason, StopReason::kNone) << basis;
        EXPECT_EQ(r.infeasibility_second_order,
                  GetParam() ? SecondOrderCheckState::kLimited : SecondOrderCheckState::kPassed)
            << basis;
        EXPECT_EQ(r.counters.diagnostics.restoration_second_order_escapes, 0) << basis;
        EXPECT_NE(r.message.find(GetParam() ? "the second-order check was limited"
                                            : "passed the second-order check"),
                  std::string::npos)
            << basis << " " << r.message;
        expect_partition(r.counters);
    }
}

TEST_P(SqpSecondOrderCertificate, AGenuinelyInfeasibleFlatProblemStaysCertified) {
    const FnModel m = annulus();
    const SqpResult r = solve(m, options(GetParam()));
    ASSERT_EQ(r.status, SolveStatus::kInfeasible);
    // Provable without bounds: the two rows have opposite coefficients at every point, so equal
    // weights cancel the slopes exactly, and the check also tries the weights rounded to 2^-10.
    EXPECT_TRUE(r.infeasibility_certified);
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_escapes, 0);
    EXPECT_NE(r.infeasibility_second_order, SecondOrderCheckState::kNotRun);
}

TEST_P(SqpSecondOrderCertificate, AMinimumOnStraightLinesOnlySolvesWithExactDerivatives) {
    // (1, 1) and (-1, 1) are feasible. Without exact second derivatives no arc is followed: the
    // solve ends at the origin, and the message says that the check was limited.
    const FnModel m = lewispol();
    const SqpResult r = solve(m, options(GetParam()));
    if (!GetParam()) {
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_NEAR(std::abs(r.x(0)), 1.0, 1e-5);
        EXPECT_NEAR(r.x(1), 1.0, 1e-5);
        EXPECT_GE(r.counters.diagnostics.restoration_second_order_escapes, 1);
        return;
    }
    ASSERT_EQ(r.status, SolveStatus::kInfeasible);
    // The slope of the kink row in x1 is -2 x1, and x1 has no bound: only an exact 0 gives a proof.
    // Whether the solve returns 0 or a value near 1e-25 depends on the platform's arithmetic.
    EXPECT_EQ(r.infeasibility_certified, r.x(0) == 0.0) << r.message;
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_escapes, 0);
    EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kLimited);
    EXPECT_GE(r.counters.diagnostics.restoration_second_order_limited, 1);
    EXPECT_NE(r.message.find("the second-order check was limited"), std::string::npos) << r.message;
}

TEST_P(SqpSecondOrderCertificate, ReviewA_DuplicateKinkRowsSolve) {
    const FnModel m = dup_kinks();
    for (bool basis : {false, true}) {
        SqpOptions o = options(GetParam());
        o.advanced.equality_basis = basis;
        const SqpResult r = solve(m, o);
        EXPECT_FALSE(r.infeasibility_certified) << basis;
        // Nor is the saddle accepted by the second-order check. The flag alone would not show that:
        // without bounds it needs a slope of exactly 0.
        EXPECT_FALSE(test_support::stationary_and_unproved(r)) << basis;
        if (r.status == SolveStatus::kOptimal) {
            EXPECT_NEAR(r.x(1), 1.0, 1e-5) << basis;
        }
    }
}

TEST_P(SqpSecondOrderCertificate, ReviewB_TheStrictLocalMinimizerStaysCertified) {
    const FnModel m = remote_decrease();
    const SqpResult r = solve(m, options(GetParam()));
    ASSERT_EQ(r.status, SolveStatus::kInfeasible);
    // No bounds, and both slopes are 0 only at 0: the proof needs exactly that point.
    EXPECT_EQ(r.infeasibility_certified, r.x(0) == 0.0) << r.message;
    EXPECT_EQ(r.stop_reason, StopReason::kNone);
    EXPECT_NE(r.infeasibility_second_order, SecondOrderCheckState::kNotRun);
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_escapes, 0);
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
    ASSERT_EQ(r.status, SolveStatus::kNumericalError);
    EXPECT_FALSE(r.infeasibility_certified);
    EXPECT_EQ(r.stop_reason, StopReason::kRestorationSecondOrderRefuted);
    EXPECT_EQ(r.message.find("infeasible"), std::string::npos) << r.message;
    EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kRefuted);
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_escapes, 0);
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_refuted_stops, 1);
    // What each mode verified: exact, a proved local decrease; quasi-Newton, a lower point.
    EXPECT_NE(r.message.find(GetParam() ? "a strictly lower-violation point exists"
                                        : "second-order evidence refuted the point"),
              std::string::npos)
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
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_escapes, 3);
    EXPECT_EQ(r.counters.restoration_entries, 1);
    expect_partition(r.counters);
    const SqpResult r4 = solve(staircase(4), options(true));
    EXPECT_EQ(r4.status, SolveStatus::kNumericalError);
    EXPECT_FALSE(r4.infeasibility_certified);
    EXPECT_EQ(r4.stop_reason, StopReason::kRestorationSecondOrderRefuted);
    EXPECT_EQ(r4.infeasibility_second_order, SecondOrderCheckState::kRefuted);
    EXPECT_EQ(r4.counters.diagnostics.restoration_second_order_escapes, 3);
    EXPECT_EQ(r4.counters.diagnostics.restoration_second_order_refuted_stops, 1);
    expect_partition(r4.counters);
    const SqpResult rx = solve(staircase(3), options(false));
    EXPECT_EQ(rx.status, SolveStatus::kOptimal);
    EXPECT_GE(rx.counters.diagnostics.restoration_second_order_escapes, 1);
}

// THE WAY BACK. cE1 = (2 - x1 - x2)/4 and cI = (x2^2 - x1^2)/8 + 3/4 (x2 - 1), x1 <= 3 and
// 1 <= x2 <= 2. The only feasible point is (1, 1). At (-1, 1) the violation is 1/2 and has slope 0
// along x1, and it falls on both sides of the kink of cI: the check refutes the point and hands
// over (x1, 1) with a violation of about 0.1. A phase that starts there with radius 1 walks back to
// (-1, 1), every time. x3 = 0 is stated @p copies times: stated twice, one of the two is set aside
// and holds where the check refutes, so that restoration goes on from the lower point over every
// row.
FnModel way_back(Index copies) {
    FnModel m(3, 1 + copies, 1);
    m.lo_(1) = 1.0;
    m.up_(0) = 3.0;
    m.up_(1) = 2.0;
    m.x0_ << -2.0, 0.0, 0.0;
    m.f = [](const Vec &x) {
        return -0.5 * x(0) * x(0) + 1.5 * x(1) * x(1) + 0.5 * x(2) * x(2) + x(0) + 4 * x(1);
    };
    m.grad = [](const Vec &x) { return Vec{{1 - x(0), 3 * x(1) + 4, x(2)}}; };
    m.ce = [copies](const Vec &x) {
        Vec c = Vec::Constant(1 + copies, x(2));
        c(0) = (2 - x(0) - x(1)) / 4;
        return c;
    };
    m.je = [copies](const Vec &) {
        Mat J = Mat::Zero(1 + copies, 3);
        J.col(2).setOnes();
        J.row(0) << -0.25, -0.25, 0.0;
        return J;
    };
    m.ci = [](const Vec &x) { return Vec{{(x(1) * x(1) - x(0) * x(0)) / 8 + 0.75 * (x(1) - 1)}}; };
    m.ji = [](const Vec &x) { return Mat{{-x(0) / 4, x(1) / 4 + 0.75, 0.0}}; };
    m.hess = [](const Vec &, double o, const Vec &, const Vec &li) {
        return Mat{{-o - li(0) / 4, 0.0, 0.0}, {0.0, 3 * o + li(0) / 4, 0.0}, {0.0, 0.0, o}};
    };
    return m;
}

TEST_P(SqpSecondOrderCertificate, TheRestartedPhaseDoesNotWalkBackToTheRefutedPoint) {
    for (const Index copies : {Index{1}, Index{2}}) {
        SCOPED_TRACE(copies);
        SqpOptions o = options(GetParam());
        o.trust_region_initial = 10.0;
        o.advanced.equality_basis = true;
        const SqpResult r = solve(way_back(copies), o);
        ASSERT_EQ(r.equality_basis.dropped_rows.size(), copies > 1 ? 1U : 0U) << "premise";
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_NEAR(r.x(0), 1.0, 1e-5);
        EXPECT_NEAR(r.x(1), 1.0, 1e-5);
        EXPECT_EQ(r.counters.diagnostics.restoration_second_order_escapes, 1);
        EXPECT_EQ(r.counters.diagnostics.restoration_second_order_refuted_stops, 0);
        expect_partition(r.counters);
    }
}

// The same problem without an escape: it has a feasible point, and the solve must not call it
// infeasible at the point the check refuted.
TEST_P(SqpSecondOrderCertificate, ARefutedPointOfAFeasibleProblemIsAFailedRestoration) {
    for (const bool scaled : {false, true}) {
        SCOPED_TRACE(scaled);
        SqpOptions o = options(GetParam());
        o.trust_region_initial = 10.0;
        o.row_scaling = scaled;
        o.advanced.max_restoration_escapes = 0;
        const SqpResult r = solve(way_back(1), o);
        EXPECT_NEAR(r.x(0), -1.0, 1e-5) << "premise: the refuted point";
        EXPECT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
        EXPECT_EQ(r.stop_reason, StopReason::kRestorationSecondOrderRefuted);
        EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kRefuted);
        EXPECT_FALSE(r.infeasibility_certified);
        EXPECT_EQ(r.message.find("infeasible"), std::string::npos) << r.message;
    }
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
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_limit_stops, 1);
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
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_limit_stops, 1);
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
        ASSERT_GE(r.counters.diagnostics.restoration_second_order_checks, 1) << escapes;
        if (GetParam()) {
            EXPECT_GE(r.counters.diagnostics.restoration_second_order_jacobian_evals, 1) << escapes;
        } else {
            EXPECT_EQ(r.counters.diagnostics.restoration_second_order_jacobian_evals, 0)
                << escapes << ": exact mode's curvatures are Hessian evaluations";
        }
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
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_checks, 0);
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_factorizations, 0);
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_jacobian_evals, 0);
    EXPECT_EQ(r.timing.restoration_second_order_seconds, 0.0);
}

// ---- design v3, the driver ----------------------------------------------------------------

TEST_P(SqpSecondOrderCertificate, V3_1b_TheRefutedExitSaysExactlyWhatEachModeVerified) {
    const FnModel m = fletcher();
    SqpOptions o = options(GetParam());
    o.advanced.max_restoration_escapes = 0;
    const SqpResult r = solve(m, o);
    ASSERT_EQ(r.stop_reason, StopReason::kRestorationSecondOrderRefuted);
    EXPECT_NE(r.message.find("escape budget was spent"), std::string::npos) << r.message;
    if (GetParam()) {
        // Quasi-Newton: differenced second derivatives prove nothing about local minimality.
        EXPECT_NE(r.message.find("a strictly lower-violation point exists within the local radius "
                                 "of the point, confirmed at three shrinking scales"),
                  std::string::npos)
            << r.message;
        EXPECT_EQ(r.message.find("refuted"), std::string::npos) << r.message;
        EXPECT_EQ(r.message.find("curved path"), std::string::npos) << r.message;
    } else {
        EXPECT_NE(r.message.find("exact second derivatives"), std::string::npos) << r.message;
    }
}

TEST_P(SqpSecondOrderCertificate, V3_2_DifferencedModeNeverPasses) {
    const FnModel m = convex_pair();
    const SqpResult r = solve(m, options(GetParam()));
    ASSERT_EQ(r.status, SolveStatus::kInfeasible);
    // The rows of AConvexInconsistentPairStaysCertifiedAndPasses: the slopes cancel exactly.
    EXPECT_TRUE(r.infeasibility_certified);
    if (GetParam()) {
        EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kLimited);
        EXPECT_EQ(r.counters.diagnostics.restoration_second_order_passed, 0);
        EXPECT_NE(r.message.find("no negative curvature was found at the differencing resolution"),
                  std::string::npos)
            << r.message;
    } else {
        EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kPassed);
    }
    expect_partition(r.counters);
}

TEST_P(SqpSecondOrderCertificate, V3_3b_AWorkBudgetExhaustedAtTheCheckEndsAtTheLimitAndDoesNoWork) {
    const FnModel m = fletcher();
    SqpOptions o = options(GetParam());
    o.advanced.max_restoration_escapes = 0;
    const SqpResult full = solve(m, o);
    ASSERT_EQ(full.stop_reason, StopReason::kRestorationSecondOrderRefuted);
    const Index check_f = full.counters.diagnostics.restoration_second_order_factorizations;
    ASSERT_GE(check_f, 1);
    o.common.max_factorizations = full.counters.factorizations - check_f;
    const SqpResult r = solve(m, o);
    EXPECT_EQ(r.status, SolveStatus::kWorkLimit) << r.message;
    EXPECT_FALSE(r.infeasibility_certified) << r.message;
    EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kNotRun);
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_limited, 0);
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_limit_stops, 1);
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_factorizations, 0);
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_jacobian_evals, 0);
    EXPECT_EQ(r.counters.factorizations, *o.common.max_factorizations);
    expect_partition(r.counters);
}

// FLETCHER WITH A KINK ROW: fletcher() plus cE2 = x2 - 3, feasible at the restored point (0, 3)
// and priced inside (-1, 1) there: a STRONG row, so the check performs a strong-row SVD before its
// face's eigen-decomposition (two decompositions), and the point is still a strict maximum of h
// along e1. Optimum (+-1, 3).
FnModel fletcher_kink() {
    FnModel m(2, 2, 0);
    m.f = [](const Vec &x) { return (x(1) - 3) * (x(1) - 3); };
    m.grad = [](const Vec &x) { return Vec{{0.0, 2 * (x(1) - 3)}}; };
    m.ce = [](const Vec &x) { return Vec{{1 - x(0) * x(0), x(1) - 3}}; };
    m.je = [](const Vec &x) { return Mat{{-2 * x(0), 0.0}, {0.0, 1.0}}; };
    m.hess = [](const Vec &, double s, const Vec &le, const Vec &) {
        return Mat{{-2 * le(0), 0.0}, {0.0, 2 * s}};
    };
    return m;
}

TEST_P(SqpSecondOrderCertificate, V3_3b_AWorkLimitArrivingInsideTheCheckIsTheWorkLimitExit) {
    // fletcher_kink's check performs a strong-row SVD and then an eigen-decomposition: a budget
    // with exactly one decomposition left lets the check start and stops it at the second.
    const FnModel m = fletcher_kink();
    SqpOptions o = options(GetParam());
    o.advanced.max_restoration_escapes = 0;
    const SqpResult full = solve(m, o);
    ASSERT_EQ(full.stop_reason, StopReason::kRestorationSecondOrderRefuted) << full.message;
    const Index check_f = full.counters.diagnostics.restoration_second_order_factorizations;
    ASSERT_GE(check_f, 2);
    o.common.max_factorizations = full.counters.factorizations - check_f + 1;
    const SqpResult r = solve(m, o);
    EXPECT_EQ(r.status, SolveStatus::kWorkLimit);
    EXPECT_FALSE(r.infeasibility_certified);
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_limit_stops, 1);
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_factorizations, 1);
    EXPECT_EQ(r.counters.factorizations, *o.common.max_factorizations);
    expect_partition(r.counters);
}

// The probes find the lower point (constraint values only), but the full evaluation there
// fails: the objective is not finite away from the line x1 = 0. The message names that cause.
TEST_P(SqpSecondOrderCertificate, V3_5_AnUnevaluableLowerPointSaysSo) {
    FnModel m = fletcher();
    m.f = [](const Vec &x) {
        return std::abs(x(0)) > 1e-3 ? std::numeric_limits<double>::quiet_NaN()
                                     : (x(1) - 3) * (x(1) - 3);
    };
    const SqpResult r = solve(m, options(GetParam()));
    ASSERT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
    EXPECT_FALSE(r.infeasibility_certified);
    EXPECT_EQ(r.stop_reason, StopReason::kRestorationSecondOrderRefuted);
    EXPECT_EQ(r.message.find("infeasible"), std::string::npos) << r.message;
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_refuted_stops, 1);
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_escapes, 0);
    EXPECT_NE(r.message.find("could not be evaluated"), std::string::npos) << r.message;
    EXPECT_EQ(r.message.find("escape budget was spent"), std::string::npos) << r.message;
    expect_partition(r.counters);
}

// End to end: a certificate at a point whose critical cone is {0} passes under exact AND
// quasi-Newton second derivatives (LEWISPOL under sqp-qn is the sweep's instance).
TEST_P(SqpSecondOrderCertificate, V3_7_AZeroDimensionalConePassesInBothModes) {
    const FnModel m = zero_cone();
    SecondOrderMessages msgs;
    const SqpResult r = solve(m, options(GetParam()), &msgs);
    ASSERT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
    EXPECT_EQ(r.stop_reason, StopReason::kNone);
    // `infeasibility_certified` is not asserted: without bounds it depends on the last bits of the
    // multipliers, and the subject is the check.
    EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kPassed) << r.message;
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_passed, 1);
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_jacobian_evals, 0);
    EXPECT_NE(r.message.find("passed the second-order check"), std::string::npos) << r.message;
    ASSERT_EQ(msgs.verdicts.size(), 1U);
    EXPECT_EQ(msgs.verdicts.back(), "passed");
    expect_partition(r.counters);
}

INSTANTIATE_TEST_SUITE_P(ExactAndQuasiNewton, SqpSecondOrderCertificate, ::testing::Bool(),
                         [](const ::testing::TestParamInfo<bool> &p) {
                             return p.param ? std::string("QuasiNewton") : std::string("Exact");
                         });

// =================================================================================================
// NO WORD WITHOUT THE CHECK. A limit or stop already in force when the check is due ends the solve
// with that limit or stop, and a check that cannot evaluate the model ends it as an evaluation
// failure. Nor is there a word where the check finds that the point is not stationary, and where it
// cannot decide the message opens with that. All on the default QP engine and on the active-set
// kernel (the parameter).

/// min x^2/2 s.t. c - x^2 = 0, |x| <= 10, from 0. At x = 0 the violation is stationary. With c = 2
/// it is largest there and the solutions are +-sqrt(2); with c = -1 it is least there and the
/// problem is infeasible.
FnModel parabola(double c) {
    FnModel m(1, 1, 0);
    m.lo_(0) = -10.0;
    m.up_(0) = 10.0;
    m.f = [](const Vec &x) { return 0.5 * x(0) * x(0); };
    m.grad = [](const Vec &x) { return Vec(x); };
    m.ce = [c](const Vec &x) { return Vec{{c - x(0) * x(0)}}; };
    m.je = [](const Vec &x) { return Mat{{-2 * x(0)}}; };
    m.hess = [](const Vec &, double s, const Vec &le, const Vec &) { return Mat{{s - 2 * le(0)}}; };
    return m;
}

void use_engine(SqpSolver &s, bool kernel) {
    detail::SqpSolverAccess::impl(s).use_active_set_kernel(kernel);
}

class SqpNoWordWithoutTheCheck : public ::testing::TestWithParam<bool> {};

// Every factorization limit from 1 to 30 (the value at which the limit is spent exactly when the
// check is due depends on the engine and may move with the platform): none gives a word that the
// unlimited solve does not give.
TEST_P(SqpNoWordWithoutTheCheck, NoFactorizationLimitGivesAWordTheUnlimitedSolveDoesNot) {
    for (const double c : {2.0, -1.0}) {
        const FnModel m = parabola(c);
        const auto run = [&](std::optional<Index> limit) {
            SqpOptions o = options(false);
            o.common.max_factorizations = limit;
            SqpSolver s(o);
            use_engine(s, GetParam());
            return s.solve(detail::problem_ref(m), m.start_point());
        };
        const SqpResult unlimited = run(std::nullopt);
        ASSERT_EQ(unlimited.status, c > 0.0 ? SolveStatus::kOptimal : SolveStatus::kInfeasible)
            << unlimited.message;
        Index stops_at_the_check = 0;
        for (Index limit = 1; limit <= 30; ++limit) {
            const SqpResult r = run(limit);
            EXPECT_TRUE(r.status == unlimited.status || r.status == SolveStatus::kWorkLimit)
                << "c " << c << ", max_factorizations " << limit << ": " << r.message;
            stops_at_the_check += r.counters.diagnostics.restoration_second_order_limit_stops;
            expect_partition(r.counters);
        }
        EXPECT_GE(stops_at_the_check, 1) << "premise: some limit is spent when the check is due";
    }
}

// A stop or a deadline that arrives on the restoration phase's last row is in force when the check
// is due.
TEST_P(SqpNoWordWithoutTheCheck, AStopOrDeadlineInForceAtTheCheckEndsTheSolve) {
    enum class How { kNothing, kCountRows, kStop, kStopReturnBest, kToken, kBoth, kDeadline };
    const FnModel m = parabola(2.0);
    Index rows = 0, last = -1; // rows of the phase seen; the one acted on
    const auto run = [&](How how) {
        SqpOptions o = options(false);
        // The counting run makes no escape, so it has one phase, and its rows are that phase's.
        if (how == How::kCountRows) {
            o.advanced.max_restoration_escapes = 0;
        }
        // Far beyond what the solve needs. The deadline row waits until it is over, counted from
        // the first event, which is after the solve's start: it is in force at the check.
        const auto limit = std::chrono::seconds(5);
        if (how == How::kDeadline) {
            o.common.time_limit_seconds = static_cast<double>(limit.count());
        }
        std::optional<std::chrono::steady_clock::time_point> first_event;
        SqpSolver s(o);
        use_engine(s, GetParam());
        StopSource source;
        SolveBudget budget;
        budget.stop = source.token();
        rows = 0;
        s.set_iteration_callback(
            [&](const IterationEvent &e) {
                if (!first_event) {
                    first_event = std::chrono::steady_clock::now();
                }
                if (e.sqp->depth == 0 || rows++ != last) {
                    return CallbackAction::kContinue;
                }
                if (how == How::kToken || how == How::kBoth) {
                    source.request_stop();
                }
                if (how == How::kDeadline) {
                    std::this_thread::sleep_until(*first_event + limit);
                }
                if (how == How::kStop || how == How::kBoth) {
                    return CallbackAction::kStop;
                }
                return how == How::kStopReturnBest ? CallbackAction::kStopReturnBest
                                                   : CallbackAction::kContinue;
            },
            kDefaultIterationPayload, CallbackScope::kIncludeRestoration);
        return s.solve(detail::problem_ref(m), m.start_point(), WarmStart{}, budget);
    };
    ASSERT_EQ(run(How::kNothing).status, SolveStatus::kOptimal);
    ASSERT_EQ(run(How::kCountRows).stop_reason, StopReason::kRestorationSecondOrderRefuted);
    ASSERT_GE(rows, 1);
    last = rows - 1; // the phase's last row: it has converged, and the check is due
    struct Case {
        How how;
        SolveStatus status;
        StopReason reason;
    };
    for (const Case &c :
         {Case{How::kStop, SolveStatus::kInterrupted, StopReason::kCallbackStop},
          Case{How::kStopReturnBest, SolveStatus::kInterrupted, StopReason::kCallbackStop},
          Case{How::kToken, SolveStatus::kInterrupted, StopReason::kStopRequested},
          Case{How::kBoth, SolveStatus::kInterrupted, StopReason::kCallbackStop},
          Case{How::kDeadline, SolveStatus::kTimeLimit, StopReason::kNone}}) {
        const int how = static_cast<int>(c.how);
        const SqpResult r = run(c.how);
        EXPECT_EQ(r.status, c.status) << how << ": " << r.message;
        EXPECT_EQ(r.stop_reason, c.reason) << how << ": " << r.message;
        EXPECT_FALSE(r.infeasibility_certified) << how;
        EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kNotRun) << how;
        EXPECT_EQ(r.counters.diagnostics.restoration_second_order_checks, 1) << how;
        EXPECT_EQ(r.counters.diagnostics.restoration_second_order_limit_stops, 1) << how;
        EXPECT_EQ(r.counters.diagnostics.restoration_second_order_factorizations, 0) << how;
        expect_partition(r.counters);
    }
}

// The start is feasible, so no infeasibility is claimed anywhere in the solve; a check that cannot
// evaluate the model afterwards does not replace that answer.
TEST_P(SqpNoWordWithoutTheCheck, AFeasiblePointSeenStillEndsStalled) {
    FnModel m(1, 0, 1);
    m.lo_(0) = -10.0;
    m.up_(0) = 10.0;
    m.f = [](const Vec &x) { return 0.5 * x(0) * x(0); };
    m.grad = [](const Vec &x) { return Vec(x); };
    m.ci = [](const Vec &x) {
        const double t = x(0);
        return Vec{{0.5 * (t * t * t * t / 4 - 5.5 * t * t * t / 3 + 3 * t * t) + 1}};
    };
    m.ji = [](const Vec &x) { return Mat{{0.5 * x(0) * (x(0) - 1.5) * (x(0) - 4)}}; };
    // The rows' curvature cannot be had beside 0, where the restoration ends.
    m.hess = [](const Vec &x, double s, const Vec &, const Vec &li) {
        if (li(0) != 0.0 && std::abs(x(0)) < 1e-3) {
            throw EvaluationError("no second derivative");
        }
        return Mat{{s + li(0) * 0.5 * (3 * x(0) * x(0) - 11 * x(0) + 6)}};
    };
    SqpOptions o = options(false);
    o.trust_region_initial = 10.0;
    SqpSolver s(o);
    use_engine(s, GetParam());
    const SqpResult r = s.solve(detail::problem_ref(m), Vec::Constant(1, 4.0));
    EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
    EXPECT_EQ(r.stop_reason, StopReason::kNone) << r.message;
    EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kNotRun);
    EXPECT_NE(r.message.find("had evaluated feasible points"), std::string::npos) << r.message;
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_checks, 1);
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_limited, 1);
    expect_partition(r.counters);
}

// Second derivatives that the model cannot give, or that are not finite, where the check needs
// them: no word, on a feasible problem and on an infeasible one. Under differences the second
// derivatives are made from the Jacobian, so a Jacobian that cannot be evaluated beside the point
// is the same case.
TEST_P(SqpNoWordWithoutTheCheck, ACheckThatCannotEvaluateTheModelGivesNoWord) {
    enum class Fails { kThrows, kNotFinite, kJacobianBesideThePoint };
    for (const Fails fails : {Fails::kThrows, Fails::kNotFinite, Fails::kJacobianBesideThePoint}) {
        for (const double c : {2.0, -1.0}) {
            const int which = static_cast<int>(fails);
            FnModel m = parabola(c);
            const auto hess = m.hess;
            const auto je = m.je;
            // Only the rows' curvature (objective weight 0, a price that is not 0): the phase and
            // the check ask for it, the main iteration does not.
            if (fails == Fails::kThrows || fails == Fails::kNotFinite) {
                m.hess = [hess, fails](const Vec &x, double s, const Vec &le, const Vec &li) {
                    if (s != 0.0 || le(0) == 0.0) {
                        return hess(x, s, le, li);
                    }
                    if (fails == Fails::kThrows) {
                        throw EvaluationError("no second derivative");
                    }
                    return Mat{{std::numeric_limits<double>::quiet_NaN()}};
                };
            } else {
                m.je = [je](const Vec &x) {
                    if (x(0) != 0.0) {
                        throw EvaluationError("no derivative beside 0");
                    }
                    return je(x);
                };
            }
            SqpSolver s(options(fails == Fails::kJacobianBesideThePoint));
            use_engine(s, GetParam());
            const SqpResult r = s.solve(detail::problem_ref(m), m.start_point());
            EXPECT_EQ(r.status, SolveStatus::kNumericalError)
                << which << " c " << c << ": " << r.message;
            EXPECT_EQ(r.stop_reason, StopReason::kEvaluationFailure)
                << which << " c " << c << ": " << r.message;
            EXPECT_FALSE(r.infeasibility_certified) << which << " c " << c;
            EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kNotRun)
                << which << " c " << c;
            EXPECT_EQ(r.counters.diagnostics.restoration_second_order_checks, 1) << which;
            EXPECT_EQ(r.counters.diagnostics.restoration_second_order_limited, 1) << which;
            EXPECT_NE(r.message.find("the model could not be evaluated"), std::string::npos)
                << which << " c " << c << ": " << r.message;
            ASSERT_EQ(r.x.size(), 1);
            EXPECT_LE(std::abs(r.x(0)), 1e-6) << which << " c " << c;
            expect_partition(r.counters);
        }
    }
}

// The rows have no value beside the point, where the check tries its directions. It cannot confirm
// what the second derivatives show, and that is no verdict either.
TEST_P(SqpNoWordWithoutTheCheck, RowsWithoutAValueAtTheTrialPointsGiveNoWord) {
    for (const bool inequality : {false, true}) {
        for (const bool not_finite : {false, true}) {
            FnModel m = parabola(2.0);
            const auto rows = [not_finite](const Vec &x) {
                if (x(0) != 0.0) {
                    if (not_finite) {
                        return Vec{{std::numeric_limits<double>::quiet_NaN()}};
                    }
                    throw EvaluationError("no value beside 0");
                }
                return Vec{{2.0 - x(0) * x(0)}};
            };
            if (inequality) {
                m.me_ = 0;
                m.mi_ = 1;
                m.ci = rows;
                m.ji = m.je;
                m.ce = [](const Vec &) { return Vec(0); };
                m.je = [](const Vec &) { return Mat(0, 1); };
                m.hess = [](const Vec &, double s, const Vec &, const Vec &li) {
                    return Mat{{s - 2 * li(0)}};
                };
            } else {
                m.ce = rows;
            }
            SqpSolver s(options(false));
            use_engine(s, GetParam());
            const SqpResult r = s.solve(detail::problem_ref(m), m.start_point());
            EXPECT_EQ(r.status, SolveStatus::kNumericalError)
                << inequality << not_finite << ": " << r.message;
            EXPECT_EQ(r.stop_reason, StopReason::kEvaluationFailure)
                << inequality << not_finite << ": " << r.message;
            EXPECT_EQ(r.counters.diagnostics.restoration_second_order_limited, 1)
                << inequality << not_finite;
            expect_partition(r.counters);
        }
    }
}

// The one variable is fixed by its bounds, so the second-order check needs no second derivative and
// passes; the test for rounding that follows it does. Where that one cannot be had, the infeasible
// problem gets no word either.
TEST_P(SqpNoWordWithoutTheCheck, ARoundingTestThatCannotRunGivesNoWord) {
    enum class Fails { kNever, kThrows, kNotFinite };
    for (const Fails fails : {Fails::kNever, Fails::kThrows, Fails::kNotFinite}) {
        const int which = static_cast<int>(fails);
        FnModel m = parabola(-1.0);
        m.lo_(0) = 0.0;
        m.up_(0) = 0.0;
        const auto hess = m.hess;
        m.hess = [hess, fails](const Vec &x, double s, const Vec &le, const Vec &li) {
            if (fails == Fails::kNever || s != 0.0 || le(0) == 0.0) {
                return hess(x, s, le, li);
            }
            if (fails == Fails::kThrows) {
                throw EvaluationError("no second derivative");
            }
            return Mat{{std::numeric_limits<double>::quiet_NaN()}};
        };
        SqpSolver s(options(false));
        use_engine(s, GetParam());
        const SqpResult r = s.solve(detail::problem_ref(m), m.start_point());
        EXPECT_EQ(r.counters.diagnostics.restoration_second_order_passed, 1) << which;
        if (fails == Fails::kNever) {
            EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
            continue;
        }
        EXPECT_EQ(r.status, SolveStatus::kNumericalError) << which << ": " << r.message;
        EXPECT_EQ(r.stop_reason, StopReason::kEvaluationFailure) << which << ": " << r.message;
        EXPECT_FALSE(r.infeasibility_certified) << which;
        EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kNotRun) << which;
        EXPECT_NE(r.message.find("the model could not be evaluated"), std::string::npos)
            << which << ": " << r.message;
    }
}

/// The funnel, but the first step asks for restoration.
class RestoresFirst final : public detail::GlobalizationStrategy {
  public:
    StepVerdict judge(const detail::StepContext &step) override {
        return std::exchange(asked_, true) ? funnel_.judge(step) : StepVerdict::kRestore;
    }
    void reset(double h) override { funnel_.reset(h); }
    void resume_from_restoration(double h) override { funnel_.resume_from_restoration(h); }

  private:
    detail::FunnelStrategy funnel_;
    bool asked_ = false;
};

/// 1 + a x - q y^2 = 0 (or <= 0, as the first of two inequalities) and -x - k x^2 - w y^2 <= 0, no
/// objective, x >= -1, from (x0, 0). On y = 0 the violation of the first row falls with x until the
/// second row holds x at 0. The phase ends just before, with x (1 + k x) between one and ten
/// feasibility tolerances, which its complementarity test allows, and with the price a on the
/// second row. That row is neither violated nor active there, so the violation has the slope a: the
/// point is not stationary for it. With q = 1 and w = 0 it is a maximum in y, and (0, 1) is
/// feasible. With q = -1 and a w = 2 it is a minimum in y, and the violation falls along x = -w
/// y^2.
FnModel held_by_an_inactive_row(double a, double k, double x0, double box, bool equality, double q,
                                double w) {
    FnModel m(2, equality ? 1 : 0, equality ? 1 : 2);
    m.lo_ = Vec{{-1.0, -box}};
    m.up_ = Vec{{box, box}};
    m.x0_ = Vec{{x0, 0.0}};
    const auto c = [a, q](const Vec &x) { return 1 + a * x(0) - q * x(1) * x(1); };
    const auto wall = [k, w](const Vec &x) { return -x(0) - k * x(0) * x(0) - w * x(1) * x(1); };
    if (equality) {
        m.ce = [c](const Vec &x) { return Vec{{c(x)}}; };
        m.je = [a, q](const Vec &x) { return Mat{{a, -2 * q * x(1)}}; };
        m.ci = [wall](const Vec &x) { return Vec{{wall(x)}}; };
        m.ji = [k, w](const Vec &x) { return Mat{{-1 - 2 * k * x(0), -2 * w * x(1)}}; };
    } else {
        m.ci = [c, wall](const Vec &x) { return Vec{{c(x), wall(x)}}; };
        m.ji = [a, k, q, w](const Vec &x) {
            return Mat{{a, -2 * q * x(1)}, {-1 - 2 * k * x(0), -2 * w * x(1)}};
        };
    }
    m.hess = [k, q, w, equality](const Vec &, double, const Vec &le, const Vec &li) {
        const double of_c = equality ? le(0) : li(0);
        const double of_wall = li(equality ? 0 : 1);
        return Mat{{-2 * k * of_wall, 0.0}, {0.0, -2 * q * of_c - 2 * w * of_wall}};
    };
    return m;
}

/// The second row of held_by_an_inactive_row, or its mirror image (s = -1).
void expect_no_word_at_the_inactive_row(const SqpResult &r, double s, double k) {
    const double slack = r.x(0) * (s + k * r.x(0));
    ASSERT_GT(slack, 1.1e-6) << "premise: the second row is not active";
    ASSERT_LT(slack, 1e-5);
    ASSERT_EQ(r.counters.diagnostics.restoration_second_order_checks, 1);
    ASSERT_EQ(r.counters.diagnostics.restoration_second_order_limited, 1);
    EXPECT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
    EXPECT_EQ(r.stop_reason, StopReason::kRestorationNoClaim) << r.message;
    EXPECT_FALSE(r.infeasibility_certified);
    EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kNotRun);
    EXPECT_NE(r.message.find("violated or active there to feasibility_tol"), std::string::npos)
        << r.message;
    expect_partition(r.counters);
}

// The check finds that the multipliers are not stationary: "infeasible" says that the point is, so
// the solve gives no word.
TEST_P(SqpNoWordWithoutTheCheck, APointThatIsNotStationaryGivesNoWord) {
    const double k = 1.5e-6;
    const FnModel m = held_by_an_inactive_row(0.2, k, 2.0, 10.0, true, -1.0, 10.0);
    SqpOptions o = options(false);
    o.advanced.make_strategy = [] { return std::make_unique<RestoresFirst>(); };
    SqpSolver s(o);
    use_engine(s, GetParam());
    expect_no_word_at_the_inactive_row(s.solve(detail::problem_ref(m), m.start_point()), 1.0, k);
}

// The same on the solver's own way there, with quasi-Newton second derivatives, in both forms of
// the matrix. The kernel solves its rows exactly: it ends on the second row, where the point is
// stationary, so it says what a first-order test can.
TEST_P(SqpNoWordWithoutTheCheck, NorDoesOneReachedUnderQuasiNewton) {
    const double k = 3e-7;
    const FnModel m = held_by_an_inactive_row(0.002, k, 17.0, 100.0, false, -1.0, 1000.0);
    for (const Index full_memory : {Index(400), Index(0)}) {
        SCOPED_TRACE(full_memory);
        SqpOptions o = options(true);
        o.advanced.max_lbfgs_full_memory_dimension = full_memory;
        o.trust_region_initial = 0.27;
        SqpSolver s(o);
        use_engine(s, GetParam());
        const SqpResult r = s.solve(detail::problem_ref(m), m.start_point());
        if (!GetParam()) {
            expect_no_word_at_the_inactive_row(r, 1.0, k);
            continue;
        }
        EXPECT_EQ(r.x(0), 0.0);
        EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
        EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kLimited);
        EXPECT_NE(r.message.find("to first order only"), std::string::npos) << r.message;
        expect_partition(r.counters);
    }
}

// Both with a point that is a maximum in y: the check finds a lower one, and the solve goes on to a
// feasible point.
TEST_P(SqpNoWordWithoutTheCheck, WhereTheCheckFindsALowerPointTheSolveGoesOn) {
    for (const bool qn : {false, true}) {
        SCOPED_TRACE(qn ? "quasi-Newton, on the solver's own way" : "exact");
        const FnModel m = qn ? held_by_an_inactive_row(0.002, 3e-7, 17.0, 100.0, false, 1.0, 0.0)
                             : held_by_an_inactive_row(0.2, 1.5e-6, 2.0, 10.0, true, 1.0, 0.0);
        SqpOptions o = options(qn);
        if (qn) {
            o.trust_region_initial = 0.27;
        } else {
            o.advanced.make_strategy = [] { return std::make_unique<RestoresFirst>(); };
        }
        SqpSolver s(o);
        use_engine(s, GetParam());
        const SqpResult r = s.solve(detail::problem_ref(m), m.start_point());
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_EQ(r.counters.diagnostics.restoration_second_order_escapes, 1);
        expect_partition(r.counters);
    }
}

/// c + b'x + x'Qx.
struct QuadraticRow {
    double c;
    Vec b;
    Mat Q;
};

/// The rows @p e = 0 and @p i <= 0 within [@p lo, 10], no objective, from @p x0.
FnModel quadratic_rows(const std::vector<QuadraticRow> &e, const std::vector<QuadraticRow> &i,
                       const Vec &lo, const Vec &x0) {
    using Rows = std::vector<QuadraticRow>;
    FnModel m(x0.size(), static_cast<Index>(e.size()), static_cast<Index>(i.size()));
    m.lo_ = lo;
    m.up_.setConstant(10.0);
    m.x0_ = x0;
    const auto values = [](const Rows &rows, const Vec &x) {
        Vec c(static_cast<Index>(rows.size()));
        for (Index r = 0; r < c.size(); ++r) {
            const QuadraticRow &row = rows[static_cast<std::size_t>(r)];
            c(r) = row.c + row.b.dot(x) + x.dot(row.Q * x);
        }
        return c;
    };
    const auto slopes = [](const Rows &rows, const Vec &x) {
        Mat J(static_cast<Index>(rows.size()), x.size());
        for (Index r = 0; r < J.rows(); ++r) {
            const QuadraticRow &row = rows[static_cast<std::size_t>(r)];
            J.row(r) = row.b + 2 * row.Q * x;
        }
        return J;
    };
    m.ce = [=](const Vec &x) { return values(e, x); };
    m.ci = [=](const Vec &x) { return values(i, x); };
    m.je = [=](const Vec &x) { return slopes(e, x); };
    m.ji = [=](const Vec &x) { return slopes(i, x); };
    m.hess = [=](const Vec &x, double, const Vec &le, const Vec &li) {
        Mat H = Mat::Zero(x.size(), x.size());
        for (std::size_t r = 0; r < e.size(); ++r) {
            H += 2 * le(static_cast<Index>(r)) * e[r].Q;
        }
        for (std::size_t r = 0; r < i.size(); ++r) {
            H += 2 * li(static_cast<Index>(r)) * i[r].Q;
        }
        return H;
    };
    return m;
}

/// 1 + s x / 5 + y^2 beside -s x - k x^2 - 10 y^2 <= 0, with x beside a bound at @p bound, s =
/// sign(bound), and 20 the other way; from (@p x0, 0). (-10 s, 1) is all but feasible: along
/// s x = -10 y^2 the violation falls. The phase ends where the second row is satisfied by more than
/// feasibility_tol and still holds x with the price 1/5. Without that price the slope of the
/// violation falls away from the bound that x is at.
FnModel beside_a_bound(double k, double bound, double x0, bool equality) {
    const double s = bound > 0.0 ? 1.0 : -1.0;
    const QuadraticRow violated{1.0, Vec{{0.2 * s, 0.0}}, Mat{{0.0, 0.0}, {0.0, 1.0}}};
    const QuadraticRow wall{0.0, Vec{{-s, 0.0}}, Mat{{-k, 0.0}, {0.0, -10.0}}};
    std::vector<QuadraticRow> e, i;
    (equality ? e : i).push_back(violated);
    i.push_back(wall);
    FnModel m = quadratic_rows(e, i, Vec{{s > 0.0 ? -20.0 : bound, -10.0}}, Vec{{x0, 0.0}});
    m.up_(0) = s > 0.0 ? bound : 20.0;
    return m;
}

// The same as APointThatIsNotStationaryGivesNoWord with the variable at its bound, upper and lower.
// The check could even pass there: it read the slope away from the bound as a bound without a
// price.
TEST_P(SqpNoWordWithoutTheCheck, NorDoesOneWhereTheVariableIsAtItsBound) {
    struct Case {
        double k, bound, x0, radius;
        bool equality, qn;
    };
    const Case cases[] = {{6e-8, 2e-6, -7.5, 6.0, false, false},
                          {2.5e-6, 4.2e-6, -4.45, 0.2, true, true}};
    for (const Case &c : cases) {
        for (const double s : {1.0, -1.0}) {
            SCOPED_TRACE(fmt::format("k {}, s {}", c.k, s));
            const FnModel m = beside_a_bound(c.k, s * c.bound, s * c.x0, c.equality);
            SqpOptions o = options(c.qn);
            o.trust_region_initial = c.radius;
            o.advanced.make_strategy = [] { return std::make_unique<RestoresFirst>(); };
            SqpSolver solver(o);
            use_engine(solver, GetParam());
            const SqpResult r = solver.solve(detail::problem_ref(m), m.start_point());
            ASSERT_LE(c.bound - s * r.x(0), 1e-6) << "premise: x is at its bound";
            expect_no_word_at_the_inactive_row(r, s, c.k);
        }
    }
}

// 1 + s x / 5 - y^2 in the place of the violated row of beside_a_bound, with no value where y is
// not 0: the check cannot try the way down, and the solve ends as a failed evaluation. The same
// with x free.
TEST_P(SqpNoWordWithoutTheCheck, AFailedEvaluationKeepsItsStatusWhereASlopeIsLeft) {
    for (const double s : {1.0, -1.0}) {
        SCOPED_TRACE(s);
        FnModel m = beside_a_bound(6e-8, 2e-6 * s, -7.5 * s, false);
        const auto rows = m.ci;
        m.ci = [rows](const Vec &x) {
            if (x(1) != 0.0) {
                throw EvaluationError("no value beside y = 0");
            }
            return rows(x);
        };
        m.hess = [](const Vec &, double, const Vec &, const Vec &li) {
            return Mat{{-2 * 6e-8 * li(1), 0.0}, {0.0, -2 * li(0) - 20 * li(1)}};
        };
        SqpOptions o = options(false);
        o.trust_region_initial = 6.0;
        o.advanced.make_strategy = [] { return std::make_unique<RestoresFirst>(); };
        SqpSolver solver(o);
        use_engine(solver, GetParam());
        const SqpResult r = solver.solve(detail::problem_ref(m), m.start_point());
        ASSERT_LE(2e-6 - s * r.x(0), 1e-6) << "premise: x is at its bound";
        ASSERT_GT(-rows(r.x)(1), 1.1e-6) << "premise: the second row is not active";
        EXPECT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
        EXPECT_EQ(r.stop_reason, StopReason::kEvaluationFailure) << r.message;
        EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kNotRun);
    }
    FnModel m = held_by_an_inactive_row(0.2, 1.5e-6, 2.0, 10.0, true, 1.0, 0.0);
    m.ce = [row = m.ce](const Vec &x) {
        if (x(1) != 0.0) {
            throw EvaluationError("no value beside y = 0");
        }
        return row(x);
    };
    SqpOptions o = options(false);
    o.advanced.make_strategy = [] { return std::make_unique<RestoresFirst>(); };
    SqpSolver solver(o);
    use_engine(solver, GetParam());
    const SqpResult r = solver.solve(detail::problem_ref(m), m.start_point());
    EXPECT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
    EXPECT_EQ(r.stop_reason, StopReason::kEvaluationFailure) << r.message;
}

// 1 + s x / 5 + y^2 = 0 with x >= 0, x <= 0 or x = 0. Where the violation falls into the bound, or
// x is fixed, the point is stationary, and it is the least violation there is.
TEST_P(SqpNoWordWithoutTheCheck, ASlopeIntoABoundOrOfAFixedVariableKeepsItsWord) {
    struct Case {
        double lo, up, s;
    };
    for (const Case &c :
         {Case{0.0, 1.0, 1.0}, Case{-1.0, 0.0, -1.0}, Case{0.0, 0.0, 1.0}, Case{0.0, 0.0, -1.0}}) {
        SCOPED_TRACE(fmt::format("[{}, {}], s {}", c.lo, c.up, c.s));
        FnModel m = quadratic_rows({{1.0, Vec{{0.2 * c.s, 0.0}}, Mat{{0.0, 0.0}, {0.0, 1.0}}}}, {},
                                   Vec{{c.lo, -10.0}}, Vec{{0.5 * (c.lo + c.up), 0.0}});
        m.up_(0) = c.up;
        SqpSolver solver(options(false));
        use_engine(solver, GetParam());
        const SqpResult r = solver.solve(detail::problem_ref(m), m.start_point());
        EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
        EXPECT_TRUE(r.infeasibility_certified) << r.message;
        EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kPassed) << r.message;
    }
}

// 2 (x - y) = 0, 1 - (1 + s) x + y <= 0 and x - v^2 / 100 <= 0 from (0, 0, 0.2). With s = 1e-4 it
// is feasible at x = y = 1e4. The phase ends at x = 0.0015, v = 0.4 with the multiplier 1e-4 on the
// last row, which is satisfied there by far more than the tolerance: without that row the violation
// has the slope 1e-4, and the check does not pass. With s = 0 there is no slope and no feasible
// point.
TEST_P(SqpNoWordWithoutTheCheck, TheCheckDoesNotPassWhereASlopeIsLeft) {
    for (const double s : {0.0, 1e-4}) {
        SCOPED_TRACE(s);
        Mat last = Mat::Zero(3, 3);
        last(2, 2) = -0.01;
        const Mat zero = Mat::Zero(3, 3);
        FnModel m = quadratic_rows(
            {{0.0, Vec{{2.0, -2.0, 0.0}}, zero}},
            {{1.0, Vec{{-(1.0 + s), 1.0, 0.0}}, zero}, {0.0, Vec{{1.0, 0.0, 0.0}}, last}},
            Vec::Constant(3, -1e8), Vec{{0.0, 0.0, 0.2}});
        m.up_.setConstant(1e8);
        SqpOptions o = options(false);
        o.trust_region_initial = 0.1;
        SqpSolver solver(o);
        use_engine(solver, GetParam());
        const SqpResult r = solver.solve(detail::problem_ref(m), m.start_point());
        EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
        EXPECT_EQ(r.stop_reason, StopReason::kNone);
        if (s > 0.0) {
            ASSERT_LT(m.ci(r.x)(1), -5e-5) << "premise: the last row is not active";
        }
        EXPECT_EQ(r.infeasibility_second_order,
                  s > 0.0 ? SecondOrderCheckState::kLimited : SecondOrderCheckState::kPassed);
        EXPECT_EQ(r.message.find("the slope of the violation is above optimality_tol") !=
                      std::string::npos,
                  s > 0.0)
            << r.message;
    }
}

// With y = 40 x: 5 - (1 + 1e-7) y <= 0, 5 + y <= 0 and (y - 1) - (y - 1)^2 / 10 <= 0 from 0. The
// phase ends with the multiplier 1e-7 on the last row, which is satisfied by more than the
// tolerance. The slope left without it is 4e-6 in x, and below 1e-6 in the scaled variable of the
// solve: what "passed" says is about x.
TEST_P(SqpNoWordWithoutTheCheck, ThePassReadsTheSlopeInTheCallersColumns) {
    const double u = 40.0;
    FnModel m = quadratic_rows({},
                               {{5.0, Vec{{-(1.0 + 1e-7) * u}}, Mat{{0.0}}},
                                {5.0, Vec{{u}}, Mat{{0.0}}},
                                {-1.1, Vec{{1.2 * u}}, Mat{{-0.1 * u * u}}}},
                               Vec{{-1.0}}, Vec{{0.0}});
    m.up_(0) = 1.0;
    SqpOptions o = options(false);
    o.trust_region_initial = 1.0;
    o.column_scaling = SqpColumnScaling::kAlways;
    SqpSolver solver(o);
    use_engine(solver, GetParam());
    const SqpResult r = solver.solve(detail::problem_ref(m), m.start_point());
    ASSERT_LT(m.ci(r.x)(2), -1.1e-6) << "premise: the last row is not active";
    EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
    EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kLimited) << r.message;
}

/// A feasible problem whose restoration ends at 0, where the violation is 1 and stationary but no
/// local minimum: `lower` has a lower one. The linearized rows have no solution there.
struct LimitedCase {
    const char *name;
    FnModel m;
    Vec feasible, lower;
    bool exact, quasi_newton; ///< The modes in which the check cannot decide.
};

/// The kinds that docs/known-limitations.md, entry 6, names.
std::vector<LimitedCase> limited_cases() {
    const auto at = [](Index n, std::vector<std::pair<Index, double>> entries) {
        Vec x = Vec::Zero(n);
        for (const auto &[j, t] : entries) {
            x(j) = t;
        }
        return x;
    };
    struct Entry {
        Index r, c;
        double t;
    };
    const auto sym = [](Index n, std::vector<Entry> entries) {
        Mat Q = Mat::Zero(n, n);
        for (const Entry &q : entries) {
            Q(q.r, q.c) = Q(q.c, q.r) = q.t;
        }
        return Q;
    };
    const auto box = [](Index n) { return Vec(Vec::Constant(n, -10.0)); };
    // 1 + x/5 - y^2 = 0 beside rows that hold x at 0 or above: on them y is the way to a feasible
    // point, and the multiplier 1/5 is theirs.
    const auto saddle = [&](Index n) {
        return QuadraticRow{1.0, at(n, {{0, 0.2}}), sym(n, {{1, 1, -1.0}})};
    };
    std::vector<LimitedCase> cases;
    {
        // -x + 2.5 y^2 + 20 y z - 25 z^2 + 25 w^2 <= 0, and the same with z and w exchanged. With
        // the multiplier on either row the curvature is most negative beside its own z or w, where
        // the other row rises. The way down is y with x = 2.5 y^2.
        const std::vector<QuadraticRow> i{
            {0.0, at(4, {{0, -1.0}}),
             sym(4, {{1, 1, 2.5}, {1, 2, 10.0}, {2, 2, -25.0}, {3, 3, 25.0}})},
            {0.0, at(4, {{0, -1.0}}),
             sym(4, {{1, 1, 2.5}, {1, 3, 10.0}, {2, 2, 25.0}, {3, 3, -25.0}})}};
        cases.push_back(
            {"several sets of multipliers", quadratic_rows({saddle(4)}, i, box(4), Vec::Zero(4)),
             at(4, {{0, 5.0}, {1, std::sqrt(2.0)}}), at(4, {{0, 2.5e-4}, {1, 0.01}}), true, true});
    }
    // 1 - x_0^2/10 + 10 x_0 (x_1 + ... + x_{k-1}) = 0 with x_0, ..., x_{k-1} >= 0: down along x_0
    // alone.
    const auto many_bounds = [&](Index k, Index n) {
        Mat Q = Mat::Zero(n, n);
        Q(0, 0) = -0.1;
        Q.row(0).segment(1, k - 1).setConstant(5.0);
        Q.col(0).segment(1, k - 1).setConstant(5.0);
        Vec lo = box(n);
        lo.head(k).setZero();
        return quadratic_rows({{1.0, Vec::Zero(n), Q}}, {}, lo, Vec::Zero(n));
    };
    cases.push_back({"many active bounds", many_bounds(8, 8), at(8, {{0, std::sqrt(10.0)}}),
                     at(8, {{0, 0.01}}), true, true});
    cases.push_back({"more than 105 variables", many_bounds(6, 110),
                     at(110, {{0, std::sqrt(10.0)}}), at(110, {{0, 0.01}}), false, true});
    // x + y^2 = 0 and 1 + x/2 <= 0: down along x = -y^2.
    cases.push_back({"a curved way down",
                     quadratic_rows({{0.0, at(2, {{0, 1.0}}), sym(2, {{1, 1, 1.0}})}},
                                    {{1.0, at(2, {{0, 0.5}}), sym(2, {})}}, box(2), Vec::Zero(2)),
                     at(2, {{0, -2.0}, {1, std::sqrt(2.0)}}), at(2, {{0, -1e-4}, {1, 0.01}}), false,
                     true});
    {
        // -x - r y^2/100 <= 0 for r = 1, ..., 120: y alone leads down.
        std::vector<QuadraticRow> i;
        for (int r = 1; r <= 120; ++r) {
            i.push_back({0.0, at(2, {{0, -1.0}}), sym(2, {{1, 1, -0.01 * r}})});
        }
        cases.push_back({"many curved rows",
                         quadratic_rows({saddle(2)}, i, box(2), at(2, {{0, 2.0}})),
                         at(2, {{1, 1.0}}), at(2, {{1, 0.01}}), true, false});
    }
    return cases;
}

// "Infeasible" beside a check that could not decide is a statement to first order. The message
// opens with that, the flag keeps its meaning, and a lower violation is close by.
TEST_P(SqpNoWordWithoutTheCheck, AnUndecidedCheckIsWhatTheMessageOpensWith) {
    for (const LimitedCase &c : limited_cases()) {
        const auto violation = [&](const Vec &x) {
            return c.m.ce(x).lpNorm<1>() + c.m.ci(x).cwiseMax(0.0).sum();
        };
        ASSERT_LT(violation(c.feasible), 1e-12) << c.name;
        ASSERT_LT(violation(c.lower), 1.0 - 1e-6) << c.name;
        for (const bool qn : {false, true}) {
            if (!(qn ? c.quasi_newton : c.exact)) {
                continue;
            }
            SCOPED_TRACE(std::string(c.name) + (qn ? ", quasi-Newton" : ", exact"));
            SqpSolver s(options(qn));
            use_engine(s, GetParam());
            const SqpResult r = s.solve(detail::problem_ref(c.m), c.m.start_point());
            EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
            EXPECT_EQ(r.stop_reason, StopReason::kNone);
            EXPECT_LT(r.x.lpNorm<Eigen::Infinity>(), 1e-9);
            EXPECT_TRUE(r.infeasibility_certified);
            EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kLimited);
            EXPECT_EQ(r.message.rfind("locally infeasible to first order only (with the "
                                      "multipliers returned, the point is stationary for the "
                                      "constraint violation; whether it is a local minimizer of it "
                                      "was not decided, because",
                                      0),
                      0u)
                << r.message;
            EXPECT_NE(r.message.find("certified is only that the constraints linearized"),
                      std::string::npos)
                << r.message;
        }
    }
}

// Above the dense bound, x >= 0 held twice, as a row and as a bound: the two are dependent. The
// check decides all the same, and the solve goes on from the lower point to a feasible one.
TEST_P(SqpNoWordWithoutTheCheck, ARowEqualToABoundAboveTheDenseBoundIsDecided) {
    constexpr Index kN = 110;
    Vec linear = Vec::Zero(kN);
    linear(0) = 0.2;
    Mat Q = Mat::Zero(kN, kN);
    Q(1, 1) = -1.0;
    Vec row = Vec::Zero(kN);
    row(0) = -1.0;
    Vec lo = Vec::Constant(kN, -10.0);
    lo(0) = 0.0;
    // 1 + x/5 - y^2 = 0, -x <= 0, x >= 0, started at 0.
    const FnModel m =
        quadratic_rows({{1.0, linear, Q}}, {{0.0, row, Mat::Zero(kN, kN)}}, lo, Vec::Zero(kN));
    SqpSolver s(options(true));
    use_engine(s, GetParam());
    const SqpResult r = s.solve(detail::problem_ref(m), m.start_point());
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_LT(m.ce(r.x).lpNorm<1>() + m.ci(r.x).cwiseMax(0.0).sum(), 1e-6) << r.message;
}

// 1 - 1e160 x^2 <= 0 from 0, where the violation has its maximum: whatever the solve ends with, no
// check of that curvature has passed there.
TEST_P(SqpNoWordWithoutTheCheck, ACurvatureWhoseNormOverflowsHasNotPassed) {
    const FnModel m = steep_maximum(1e160);
    SqpOptions o = options(false);
    o.row_scaling = false;
    SqpSolver s(o);
    use_engine(s, GetParam());
    const SqpResult r = s.solve(detail::problem_ref(m), m.start_point());
    EXPECT_GE(r.counters.diagnostics.restoration_second_order_checks, 1) << r.message;
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_passed, 0) << r.message;
    EXPECT_NE(r.infeasibility_second_order, SecondOrderCheckState::kPassed) << r.message;
}

// 2x = 0 and 2x + 10 (x - 1)^2 = 0 have one value and one slope at x = 1, so the second is set
// aside; 3 + 2x^2 <= 0 has no solution. Restoration of the others ends at 0, where the second is
// violated by 10 and falls. With optimality_tol = 1 every test of the multipliers passes there, but
// no check has run: no word, whether the limit or a stop on the phase's last row keeps the phase
// from going on over every row.
TEST_P(SqpNoWordWithoutTheCheck, ADroppedRowThatNoCheckHasSeenGivesNoWord) {
    FnModel m(1, 2, 1);
    m.x0_(0) = 1.0;
    m.ce = [](const Vec &x) {
        return Vec{{2.0 * x(0), 2.0 * x(0) + 10.0 * (x(0) - 1.0) * (x(0) - 1.0)}};
    };
    m.je = [](const Vec &x) { return Mat{{2.0}, {2.0 + 20.0 * (x(0) - 1.0)}}; };
    m.ci = [](const Vec &x) { return Vec{{3.0 + 2.0 * x(0) * x(0)}}; };
    m.ji = [](const Vec &x) { return Mat{{4.0 * x(0)}}; };
    m.hess = [](const Vec &, double, const Vec &le, const Vec &li) {
        return Mat{{20.0 * le(1) + 4.0 * li(0)}};
    };
    const auto run = [&](int cap, int stop_at) {
        SqpOptions o = options(false);
        o.common.max_iterations = cap;
        o.common.optimality_tol = 1.0;
        o.row_scaling = false;
        o.advanced.make_strategy = [] { return std::make_unique<RestoresFirst>(); };
        SqpSolver s(o);
        use_engine(s, GetParam());
        int rows = 0;
        s.set_iteration_callback(
            [&](const IterationEvent &e) {
                return e.sqp->depth > 0 && ++rows == stop_at ? CallbackAction::kStop
                                                             : CallbackAction::kContinue;
            },
            kDefaultIterationPayload, CallbackScope::kIncludeRestoration);
        return s.solve(detail::problem_ref(m), m.start_point());
    };
    for (const bool stopped : {false, true}) {
        const std::string why = stopped
                                    ? "the second-order check of the point was due and did not run"
                                    : "no iterations were left to go on over all constraints";
        int cut_short = 0;
        for (int at = 1; at <= 12; ++at) {
            SCOPED_TRACE(fmt::format("stopped {}, at {}", stopped, at));
            const SqpResult r = stopped ? run(200, at) : run(at, 0);
            EXPECT_FALSE(r.status == SolveStatus::kInfeasible &&
                         r.infeasibility_second_order == SecondOrderCheckState::kNotRun)
                << r.message;
            if (r.message.find(why) == std::string::npos) {
                continue;
            }
            ++cut_short;
            EXPECT_EQ(r.status, SolveStatus::kNumericalError);
            EXPECT_EQ(r.stop_reason, StopReason::kRestorationNoClaim);
            EXPECT_FALSE(r.infeasibility_certified);
            EXPECT_EQ(r.equality_basis.dropped_rows, std::vector<Index>{1}) << "the premise";
        }
        EXPECT_GE(cut_short, 1) << "the premise: an end at that point, stopped " << stopped;
    }
}

// The limit of a violation is the caller's own value against it. x = 0 is fixed; 114 x + 2e-5 <= 0
// is violated by 2 * feasibility_tol exactly, and with the row's factor 100/114 taken on and off
// again by one unit in the last place more.
TEST_P(SqpNoWordWithoutTheCheck, AViolationAtItsLimitIsNotAboveItOnAScaledSolve) {
    FnModel m(1, 0, 1);
    m.lo_ = m.up_ = Vec::Zero(1);
    m.ci = [](const Vec &x) { return Vec{{114.0 * x(0) + 2e-5}}; };
    m.ji = [](const Vec &) { return Mat{{114.0}}; };
    m.hess = [](const Vec &, double, const Vec &, const Vec &) { return Mat(Mat::Zero(1, 1)); };
    SqpOptions o = options(false);
    o.common.feasibility_tol = 1e-5;
    o.row_scaling = true;
    o.column_scaling = SqpColumnScaling::kOff;
    SqpSolver s(o);
    use_engine(s, GetParam());
    const SqpResult r = s.solve(detail::problem_ref(m), m.start_point());
    ASSERT_TRUE(r.scaling.active) << "the premise";
    EXPECT_NE(r.status, SolveStatus::kInfeasible) << r.message;
    EXPECT_FALSE(r.infeasibility_certified);
}

INSTANTIATE_TEST_SUITE_P(DefaultAndKernel, SqpNoWordWithoutTheCheck, ::testing::Bool(),
                         [](const ::testing::TestParamInfo<bool> &i) {
                             return i.param ? "Kernel" : "Default";
                         });

} // namespace
} // namespace hven

HVEN_SUPPRESS_DEPRECATED_END
