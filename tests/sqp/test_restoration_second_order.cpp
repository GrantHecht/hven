// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_restoration_second_order.cpp -- the restoration certificate's second-order check
// (ainf-fix, ruling C783; detail/sqp/globalization/second_order_certificate.h and
// docs/notes/2026-12-ainf-second-order-certificate.md).
//
//   SecondOrderCheck.*        the check alone, at hand-derived points with hand-derived
//                             prices: a saddle, a maximum and a ridge on a bound ESCAPE
//                             (negative curvature AND a realised decrease); a convex minimum
//                             and a flat one PASS; a nonsmooth genuine minimum whose single
//                             multiplier shows negative curvature is kNoDecrease. Each
//                             under exact second derivatives and differences.
//   SqpSecondOrderCertificate.*  the driver: the three false-infeasibility shapes of the
//                             diagnosis (FLETCHER-, HS88- and LOOTSMA-like) now SOLVE,
//                             exact and quasi-Newton; the controls stay certified
//                             infeasible; the per-entry escape budget; the counters.
//
// The verdicts and optima are properties of the problems (hand-derived below) and are
// asserted tightly; iteration and evaluation counts are observations and are not pinned.

#include <cmath>
#include <limits>
#include <vector>

#include <Eigen/SparseCore>
#include <gtest/gtest.h>

#include <hven/core/compiler.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/globalization/second_order_certificate.h>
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
using detail::SecondOrderVerdict;

constexpr double kInf = std::numeric_limits<double>::infinity();

/// Every entry of A stored, zeros included: a model's sparsity pattern must not depend on the
/// point (nlp_model.h's STRUCTURAL PATTERN INVARIANCE).
SpMatRM dense_to_sparse(const Eigen::MatrixXd &A) {
    SpMatRM S(A.rows(), A.cols());
    for (Index r = 0; r < A.rows(); ++r) {
        for (Index c = 0; c < A.cols(); ++c) {
            S.insert(r, c) = A(r, c);
        }
    }
    S.makeCompressed();
    return S;
}

/// The upper triangle of a symmetric A, every entry stored (the Hessian contract).
SpMatRM upper_of(const Eigen::MatrixXd &A) {
    SpMatRM S(A.rows(), A.cols());
    for (Index r = 0; r < A.rows(); ++r) {
        for (Index c = r; c < A.cols(); ++c) {
            S.insert(r, c) = A(r, c);
        }
    }
    S.makeCompressed();
    return S;
}

/// A two-variable analytic model: f, cE, cI and their derivatives as callables.
class Analytic : public NlpModel {
  public:
    Index n() const override { return 2; }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return x0_; }

  protected:
    Vec lower_ = Vec::Constant(2, -kInf), upper_ = Vec::Constant(2, kInf), x0_ = Vec::Zero(2);
};

// FLETCHER-LIKE. cE = 1 - x1^2, a zero gradient at x1 = 0 where h = |1 - x1^2| has a strict
// local MAXIMUM along x1; f = (x2 - 3)^2 never moves x1. The Jacobian carries a structural
// zero on x2, so the row is "nonempty in pattern" and moving x2 completes the equality basis's
// two-iterate test on a row whose values are identically zero. Optimum (+-1, 3), f* = 0.
class ZeroGradientEqualityMax final : public Analytic {
  public:
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return (x(1) - 3.0) * (x(1) - 3.0); }
    Vec eval_grad(const Vec &x) const override { return Vec{{0.0, 2.0 * (x(1) - 3.0)}}; }
    Vec eval_ce(const Vec &x) const override { return Vec{{1.0 - x(0) * x(0)}}; }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM J(1, 2);
        J.insert(0, 0) = -2.0 * x(0);
        J.insert(0, 1) = 0.0;
        J.makeCompressed();
        return J;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_hess(const Vec &, double s, const Vec &le, const Vec &) const override {
        return upper_of(Eigen::Matrix2d{{-2.0 * le(0), 0.0}, {0.0, 2.0 * s}});
    }
};

// HS88-LIKE. cI = 1 + x1^2 - x2^2 <= 0: at the origin cI = 1 with a zero gradient, and
// h = max(0, 1 + x1^2 - x2^2) has a SADDLE there (it falls along x2). f = x1^2 + x2^2.
// Optimum (0, +-1), f* = 1.
class OriginSaddle final : public Analytic {
  public:
    Index me() const override { return 0; }
    Index mi() const override { return 1; }
    double eval_f(const Vec &x) const override { return x.squaredNorm(); }
    Vec eval_grad(const Vec &x) const override { return 2.0 * x; }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override { return Vec{{1.0 + x(0) * x(0) - x(1) * x(1)}}; }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_jac_i(const Vec &x) const override {
        return dense_to_sparse(Eigen::RowVector2d{2.0 * x(0), -2.0 * x(1)});
    }
    SpMatRM eval_hess(const Vec &, double s, const Vec &, const Vec &li) const override {
        return upper_of(
            Eigen::Matrix2d{{2.0 * s + 2.0 * li(0), 0.0}, {0.0, 2.0 * s - 2.0 * li(0)}});
    }
};

// LOOTSMA-LIKE. cE = 1 - x1^2 with x1 in [0, 10], started at x1 = -1 and projected onto the
// bound: at x1 = 0 the gradient vanishes, the bound carries no price (WEAK, d1 >= 0), and h
// falls into the box. f = (x2 - 1)^2. Optimum (1, 1), f* = 0.
class RidgeOnBound final : public Analytic {
  public:
    RidgeOnBound() {
        lower_(0) = 0.0;
        upper_(0) = 10.0;
        x0_ << -1.0, 0.0;
    }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return (x(1) - 1.0) * (x(1) - 1.0); }
    Vec eval_grad(const Vec &x) const override { return Vec{{0.0, 2.0 * (x(1) - 1.0)}}; }
    Vec eval_ce(const Vec &x) const override { return Vec{{1.0 - x(0) * x(0)}}; }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM J(1, 2);
        J.insert(0, 0) = -2.0 * x(0);
        J.insert(0, 1) = 0.0;
        J.makeCompressed();
        return J;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_hess(const Vec &, double s, const Vec &le, const Vec &) const override {
        return upper_of(Eigen::Matrix2d{{-2.0 * le(0), 0.0}, {0.0, 2.0 * s}});
    }
};

// CONTROL, CONVEX. x1 + x2 = 1 and x1 + x2 = 2: h = |s - 1| + |s - 2| >= 1 (s = x1 + x2),
// minimal on the slab 1 <= s <= 2; H = 0. f = x1^2 + x2^2.
class ConvexInconsistentPair final : public Analytic {
  public:
    Index me() const override { return 2; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return x.squaredNorm(); }
    Vec eval_grad(const Vec &x) const override { return 2.0 * x; }
    Vec eval_ce(const Vec &x) const override { return Vec{{x(0) + x(1) - 1.0, x(0) + x(1) - 2.0}}; }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_jac_e(const Vec &) const override {
        return dense_to_sparse(Eigen::Matrix2d{{1.0, 1.0}, {1.0, 1.0}});
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_hess(const Vec &, double s, const Vec &, const Vec &) const override {
        return upper_of(Eigen::Matrix2d{{2.0 * s, 0.0}, {0.0, 2.0 * s}});
    }
};

// CONTROL, NONCONVEX AND GENUINELY INFEASIBLE (BURKEHAN-like). Outside the unit disc AND
// inside the disc of radius 1/2: cI1 = 1 - r^2 <= 0, cI2 = r^2 - 1/4 <= 0. h = 3/4 on the
// whole annulus 1/4 <= r^2 <= 1 (both rows violated, H = -2I + 2I = 0: zero curvature, which
// never justifies an escape) and larger elsewhere. f = x1. Started at (2, 0).
class AnnulusInfeasible final : public Analytic {
  public:
    AnnulusInfeasible() { x0_ << 2.0, 0.0; }
    Index me() const override { return 0; }
    Index mi() const override { return 2; }
    double eval_f(const Vec &x) const override { return x(0); }
    Vec eval_grad(const Vec &) const override { return Vec{{1.0, 0.0}}; }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override {
        const double r2 = x.squaredNorm();
        return Vec{{1.0 - r2, r2 - 0.25}};
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_jac_i(const Vec &x) const override {
        return dense_to_sparse(
            Eigen::Matrix2d{{-2.0 * x(0), -2.0 * x(1)}, {2.0 * x(0), 2.0 * x(1)}});
    }
    SpMatRM eval_hess(const Vec &, double, const Vec &, const Vec &li) const override {
        const double c = 2.0 * (li(1) - li(0));
        return upper_of(Eigen::Matrix2d{{c, 0.0}, {0.0, c}});
    }
};

// CONTROL, NONSMOOTH GENUINE LOCAL MINIMUM (LEWISPOL-like). cE1 = x2 - x1^2, cE2 =
// (x2 - 1)/2. At the origin cE1 = 0 is a kink row, cE2 = -1/2 violated; stationarity
// lambda1 * (0, 1) - (0, 1/2) = 0 gives lambda1 = 1/2, strictly inside (-1, 1): STRONG, so the
// cone is d2 = 0. The single multiplier's curvature there is lambda1 * (-2) = -1 < 0, but the
// true h along (t, 0) is |-t^2| + 1/2 = 1/2 + t^2: a strict local minimum (h = 0 is reached at
// (+-1, 1), so it is not global). f = x2. Started at the origin.
class NonsmoothGenuineMin final : public Analytic {
  public:
    Index me() const override { return 2; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return x(1); }
    Vec eval_grad(const Vec &) const override { return Vec{{0.0, 1.0}}; }
    Vec eval_ce(const Vec &x) const override {
        return Vec{{x(1) - x(0) * x(0), 0.5 * (x(1) - 1.0)}};
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_jac_e(const Vec &x) const override {
        return dense_to_sparse(Eigen::Matrix2d{{-2.0 * x(0), 1.0}, {0.0, 0.5}});
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_hess(const Vec &, double, const Vec &le, const Vec &) const override {
        return upper_of(Eigen::Matrix2d{{-2.0 * le(0), 0.0}, {0.0, 0.0}});
    }
};

SecondOrderCheckInput input_at(const NlpModel &m, const Vec &x, const Vec &le, const Vec &li,
                               const Vec &z, bool exact) {
    SecondOrderCheckInput in;
    in.model = &m;
    in.x = x;
    in.lambda_e = le;
    in.lambda_i = li;
    in.z = z;
    in.feas_tol = 1e-6;
    in.exact_hessian = exact;
    return in;
}

class SecondOrderCheck : public ::testing::TestWithParam<bool> {};

TEST_P(SecondOrderCheck, AZeroGradientMaximumEscapes) {
    const ZeroGradientEqualityMax m;
    // At (0, 3): cE = 1 (violated, selector +1), grad 0, z = 0. h(t, 3) = 1 - t^2.
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec{{0.0, 3.0}}, Vec{{1.0}}, Vec(0), Vec::Zero(2), GetParam()));
    ASSERT_EQ(r.verdict, SecondOrderVerdict::kEscape);
    EXPECT_DOUBLE_EQ(r.h0, 1.0);
    EXPECT_LT(r.h_escape, r.h0);
    // The face is all of R^2 and H = diag(-2, 0): CG's first negative-curvature direction
    // lies in [-2, -tau] (it need not be the eigenvector e1).
    EXPECT_LE(r.curvature, -1e-6 * 2.0);
    EXPECT_GE(r.curvature, -2.0 - 1e-6);
    EXPECT_EQ(r.face_dim, 2);
    EXPECT_EQ(r.factorizations, GetParam() ? 1 : 0) << "one inertia read; no rows to project";
    EXPECT_EQ(r.hessian_evals, GetParam() ? 1 : 0);
    EXPECT_GE(r.hv_products, 1);
}

TEST_P(SecondOrderCheck, AnOriginSaddleEscapes) {
    const OriginSaddle m;
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec::Zero(2), Vec(0), Vec{{1.0}}, Vec::Zero(2), GetParam()));
    ASSERT_EQ(r.verdict, SecondOrderVerdict::kEscape);
    EXPECT_LT(r.h_escape, r.h0);
    // H = diag(2, -2): any direction CG reports has curvature in [-2, -tau].
    EXPECT_LE(r.curvature, -1e-6 * 2.0);
    EXPECT_GE(r.curvature, -2.0 - 1e-6);
}

TEST_P(SecondOrderCheck, ARidgeOnAnUnpricedBoundEscapesIntoTheBox) {
    const RidgeOnBound m;
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec{{0.0, 1.0}}, Vec{{1.0}}, Vec(0), Vec::Zero(2), GetParam()));
    ASSERT_EQ(r.verdict, SecondOrderVerdict::kEscape);
    EXPECT_GT(r.x_escape(0), 0.0) << "into the box, the weak bound's allowed side";
    EXPECT_LT(r.h_escape, r.h0);
}

TEST_P(SecondOrderCheck, AConvexMinimumPasses) {
    const ConvexInconsistentPair m;
    // At (0.75, 0.75): s = 1.5, rows -1/2 and +1/2... both violated: h = 1, H = 0.
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec{{0.75, 0.75}}, Vec{{1.0, -1.0}}, Vec(0), Vec::Zero(2), GetParam()));
    EXPECT_EQ(r.verdict, SecondOrderVerdict::kPasses);
    EXPECT_TRUE(r.x_escape.size() == 0);
}

TEST_P(SecondOrderCheck, AFlatMinimumPassesZeroCurvatureNeverEscapes) {
    const AnnulusInfeasible m;
    // r^2 = 0.5: both rows violated, H = -2I + 2I = 0.
    const double c = std::sqrt(0.25);
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec{{c, c}}, Vec(0), Vec{{1.0, 1.0}}, Vec::Zero(2), GetParam()));
    EXPECT_EQ(r.verdict, SecondOrderVerdict::kPasses);
}

TEST_P(SecondOrderCheck, ANonsmoothGenuineMinimumIsNotRefuted) {
    const NonsmoothGenuineMin m;
    const SecondOrderCheckResult r = check_restoration_second_order(
        input_at(m, Vec::Zero(2), Vec{{0.5, -1.0}}, Vec(0), Vec::Zero(2), GetParam()));
    EXPECT_EQ(r.verdict, SecondOrderVerdict::kNoDecrease)
        << "the single multiplier shows curvature -1 on the cone d2 = 0, and h = 1/2 + t^2 "
           "along it: the realised decrease is what keeps the certificate";
    EXPECT_NEAR(r.curvature, -1.0, 1e-4);
    EXPECT_EQ(r.face_dim, 1);
}

INSTANTIATE_TEST_SUITE_P(ExactAndDifferenced, SecondOrderCheck, ::testing::Bool(),
                         [](const ::testing::TestParamInfo<bool> &p) {
                             return p.param ? std::string("Exact") : std::string("Differenced");
                         });

// ---------------------------------------------------------------------------------------
// The driver.
// ---------------------------------------------------------------------------------------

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

class SqpSecondOrderCertificate : public ::testing::TestWithParam<bool> {};

TEST_P(SqpSecondOrderCertificate, FletcherLikeZeroGradientMaximumSolves) {
    const ZeroGradientEqualityMax m;
    SecondOrderMessages msgs;
    const SqpResult r = solve(m, options(GetParam()), &msgs);
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_NEAR(std::abs(r.x(0)), 1.0, 1e-5);
    EXPECT_NEAR(r.x(1), 3.0, 1e-5);
    EXPECT_GE(r.counters.restoration_second_order_escapes, 1);
    EXPECT_EQ(r.counters.restoration_second_order_checks, static_cast<Index>(msgs.verdicts.size()));
}

TEST_P(SqpSecondOrderCertificate, Hs88LikeOriginSaddleSolves) {
    const OriginSaddle m;
    const SqpResult r = solve(m, options(GetParam()));
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_NEAR(r.x(0), 0.0, 1e-5);
    EXPECT_NEAR(std::abs(r.x(1)), 1.0, 1e-5);
}

TEST_P(SqpSecondOrderCertificate, LootsmaLikeRidgeOnABoundSolves) {
    const RidgeOnBound m;
    const SqpResult r = solve(m, options(GetParam()));
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_NEAR(r.x(0), 1.0, 1e-5);
    EXPECT_NEAR(r.x(1), 1.0, 1e-5);
}

TEST_P(SqpSecondOrderCertificate, AConvexInconsistentPairStaysCertified) {
    const ConvexInconsistentPair m;
    for (bool basis : {false, true}) {
        SqpOptions o = options(GetParam());
        o.advanced.equality_basis = basis;
        const SqpResult r = solve(m, o);
        ASSERT_EQ(r.status, SolveStatus::kInfeasible) << basis;
        EXPECT_TRUE(r.infeasibility_certified) << basis;
        EXPECT_EQ(r.counters.restoration_second_order_escapes, 0) << basis;
    }
}

TEST_P(SqpSecondOrderCertificate, AGenuinelyInfeasibleNonconvexProblemStaysCertified) {
    const AnnulusInfeasible m;
    const SqpResult r = solve(m, options(GetParam()));
    ASSERT_EQ(r.status, SolveStatus::kInfeasible);
    EXPECT_TRUE(r.infeasibility_certified);
    EXPECT_EQ(r.counters.restoration_second_order_escapes, 0);
}

TEST_P(SqpSecondOrderCertificate, ANonsmoothGenuineMinimumOfTheViolationStaysCertified) {
    const NonsmoothGenuineMin m;
    const SqpResult r = solve(m, options(GetParam()));
    ASSERT_EQ(r.status, SolveStatus::kInfeasible);
    EXPECT_TRUE(r.infeasibility_certified);
    EXPECT_EQ(r.counters.restoration_second_order_escapes, 0);
}

TEST_P(SqpSecondOrderCertificate, AnExhaustedEscapeBudgetNeverCertifiesARefutedPoint) {
    const ZeroGradientEqualityMax m;
    SqpOptions o = options(GetParam());
    o.advanced.max_restoration_escapes = 0;
    const SqpResult r = solve(m, o);
    ASSERT_EQ(r.status, SolveStatus::kInfeasible);
    EXPECT_FALSE(r.infeasibility_certified)
        << "refuted (negative curvature and a realised decrease) with no escape left";
    EXPECT_EQ(r.counters.restoration_second_order_escapes, 0);
    EXPECT_GE(r.counters.restoration_second_order_uncertified, 1);
}

INSTANTIATE_TEST_SUITE_P(ExactAndQuasiNewton, SqpSecondOrderCertificate, ::testing::Bool(),
                         [](const ::testing::TestParamInfo<bool> &p) {
                             return p.param ? std::string("QuasiNewton") : std::string("Exact");
                         });

} // namespace
} // namespace hven

HVEN_SUPPRESS_DEPRECATED_END
