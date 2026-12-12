// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// THE NULL-SPACE EQP on the independence test's own factor (DenseIndependence::
// solve_nullspace_eqp; design rev 5 step N1) and its gate predicates (certifies, holds). The
// oracle is the mu-free proximal KKT system on the free columns, solved in long double by a
// pivoted LU with long-double residual refinement.

#include <cmath>
#include <random>
#include <stdexcept>
#include <vector>

#include <Eigen/Dense>
#include <gtest/gtest.h>

#include <hven/detail/qp/walk/dense_independence.h>
#include <hven/detail/qp/walk/eqp_solve.h>
#include <hven/detail/qp/walk/walk_engine.h>

using namespace hven;
using namespace hven::detail;

namespace {

using LD = long double;
using Ml = Eigen::Matrix<LD, Eigen::Dynamic, Eigen::Dynamic>;
using Vl = Eigen::Matrix<LD, Eigen::Dynamic, 1>;

QpProblem make_qp(const Mat &H, const Vec &g, const Mat &Ae, const Vec &be, const Mat &Ai,
                  const Vec &bi) {
    QpProblem qp;
    qp.H = SpMatRM(Mat(H.triangularView<Eigen::Upper>()).sparseView());
    qp.g = g;
    qp.Ae = SpMatRM(Ae.sparseView());
    qp.be = be;
    qp.Ai = SpMatRM(Ai.sparseView());
    qp.bi = bi;
    qp.lower = Vec::Constant(g.size(), -1e20);
    qp.upper = Vec::Constant(g.size(), 1e20);
    return qp;
}

// The reference: the proximal EQP at x_k with no dual regularization, in long double. x over all
// columns (pinned ones at their values), multipliers in the engine's convention (equality rows,
// then ws.active_ineq()).
struct Reference {
    Vec x;
    Vec lam;
};

Reference reference(const QpProblem &qp, const WorkingSet &ws, const Vec &x_k, double delta) {
    const Index n = qp.n();
    std::vector<Index> fr;
    Vec xb = Vec::Zero(n);
    for (Index i = 0; i < n; ++i) {
        const BoundState st = ws.bound_state()[static_cast<std::size_t>(i)];
        if (st == BoundState::kFree) {
            fr.push_back(i);
        } else {
            xb(i) = st == BoundState::kAtUpper ? qp.upper(i) : qp.lower(i);
        }
    }
    const Index nf = static_cast<Index>(fr.size());
    const Mat H = Mat(qp.H).selfadjointView<Eigen::Upper>();
    const Mat Ae = Mat(qp.Ae);
    const Mat Ai = Mat(qp.Ai);
    std::vector<Vec> rows;
    std::vector<double> rhs;
    for (Index r = 0; r < qp.me(); ++r) {
        rows.push_back(Ae.row(r).transpose());
        rhs.push_back(qp.be(r));
    }
    for (const Index r : ws.active_ineq()) {
        rows.push_back(Ai.row(r).transpose());
        rhs.push_back(qp.bi(r));
    }
    const Index m = static_cast<Index>(rows.size());
    const Index dim = nf + m;
    Ml K = Ml::Zero(dim, dim);
    Vl b(dim);
    const Vec hxb = H * xb;
    for (Index a = 0; a < nf; ++a) {
        for (Index c = 0; c < nf; ++c) {
            K(a, c) = static_cast<LD>(
                H(fr[static_cast<std::size_t>(a)], fr[static_cast<std::size_t>(c)]));
        }
        K(a, a) += static_cast<LD>(delta);
        const Index i = fr[static_cast<std::size_t>(a)];
        b(a) = -static_cast<LD>(qp.g(i)) - static_cast<LD>(hxb(i)) +
               static_cast<LD>(delta) * static_cast<LD>(x_k(i));
    }
    for (Index k = 0; k < m; ++k) {
        LD fixed = 0;
        for (Index i = 0; i < n; ++i) {
            fixed += static_cast<LD>(rows[static_cast<std::size_t>(k)](i)) * xb(i);
        }
        for (Index a = 0; a < nf; ++a) {
            const LD v = rows[static_cast<std::size_t>(k)](fr[static_cast<std::size_t>(a)]);
            K(nf + k, a) = v;
            K(a, nf + k) = v;
        }
        b(nf + k) = static_cast<LD>(rhs[static_cast<std::size_t>(k)]) - fixed;
    }
    const Eigen::PartialPivLU<Ml> lu(K);
    Vl y = lu.solve(b);
    for (int it = 0; it < 4; ++it) {
        y += lu.solve(Vl(b - K * y));
    }
    Reference ref;
    ref.x = xb;
    for (Index a = 0; a < nf; ++a) {
        ref.x(fr[static_cast<std::size_t>(a)]) = static_cast<double>(y(a));
    }
    ref.lam = y.tail(m).cast<double>();
    return ref;
}

double rel_err(const Vec &a, const Vec &b) {
    const double s = std::max(1.0, b.lpNorm<Eigen::Infinity>());
    return (a - b).lpNorm<Eigen::Infinity>() / s;
}

Vec lam_of(const NullspaceEqp &ns) {
    Vec l(ns.lambda_e.size() + ns.lambda_w.size());
    l << ns.lambda_e, ns.lambda_w;
    return l;
}

// The working rows' miss on the face: max over the equality rows and ws's inequality rows.
double face_residual(const QpProblem &qp, const WorkingSet &ws, const Vec &x) {
    double r = qp.me() > 0 ? (qp.Ae * x - qp.be).lpNorm<Eigen::Infinity>() : 0.0;
    const Vec ai = qp.Ai * x;
    for (const Index k : ws.active_ineq()) {
        r = std::max(r, std::abs(ai(k) - qp.bi(k)));
    }
    return r;
}

// A test factor holding `ws`, read NORMAL.
DenseIndependence read_factor(const QpProblem &qp, const WorkingSet &ws) {
    DenseIndependence d(QpOptions{}.independence_sigma_tol);
    QpCounters c;
    const IndepSetReading rd = d.read_set(qp, ws, Vec::Zero(qp.mi()), QpOptions{}, c);
    EXPECT_EQ(rd.outcome, IndepSetReading::Outcome::kFullRank);
    EXPECT_TRUE(d.holds(ws));
    EXPECT_FALSE(d.unread());
    EXPECT_FALSE(d.degraded());
    return d;
}

constexpr double kDelta = 1e-8; // QpOptions' primal_regularization default

// Rev4's soft-row EQP: the row (1e-3, 0, 0) beside H_00 = 1e5 has Schur eigenvalue 1e-11, three
// decades below mu = 1e-8. The test certifies it (its normalized rows are orthonormal).
QpProblem soft_row_qp() {
    Mat H = Mat::Zero(3, 3);
    H.diagonal() << 1e5, 1.0, 2.0;
    Vec g(3);
    g << -1.0, 1.0, -0.5;
    Mat Ae(2, 3);
    Ae << 1e-3, 0.0, 0.0, 0.0, 1.0, 1.0;
    Vec be(2);
    be << 2e-3, 1.0;
    return make_qp(H, g, Ae, be, Mat(0, 3), Vec(0));
}

} // namespace

// The soft row: the regularized solve (today's path) is off the face by orders of magnitude more
// than rounding; the null-space solve is on it and equals the mu-free answer.
TEST(EqpNullspace, SoftRowIsOnTheFaceWhereTheRegularizedSolveIsNot) {
    const QpProblem qp = soft_row_qp();
    const WorkingSet ws(3, 0);
    const Vec x_k = Vec::Zero(3);
    const Reference ref = reference(qp, ws, x_k, kDelta);
    detail::KktFactor kkt(0, hven::linear::DensePolicy::kNever);
    const EqpResult reg = solve_eqp(qp, ws, x_k, kkt, QpOptions{});
    EXPECT_GT(face_residual(qp, ws, reg.x), 1e-6);

    const DenseIndependence d = read_factor(qp, ws);
    const NullspaceEqp ns = d.solve_nullspace_eqp(qp, ws, x_k, kDelta, kNullspaceOrderCap);
    ASSERT_EQ(ns.outcome, NullspaceEqp::Outcome::kSolved);
    EXPECT_EQ(ns.order, 1);
    EXPECT_FALSE(ns.indefinite);
    EXPECT_LT(face_residual(qp, ws, ns.x), 1e-15);
    EXPECT_LT(rel_err(ns.x, ref.x), 1e-14);
    EXPECT_LT(rel_err(lam_of(ns), ref.lam), 1e-13);
    EXPECT_GT(rel_err(Vec(reg.lambda_e), ref.lam), 1e-3); // today's multipliers are wrong
}

// An indefinite Hessian on the face (and a pinned column, and an inequality member): the
// stationary point is returned and the indefiniteness reported.
TEST(EqpNullspace, NonconvexFaceReturnsTheStationaryPointAndReportsIt) {
    const Index n = 5;
    Mat H(n, n);
    H << 4, 1, 0, 0, 1, //
        1, -3, 1, 0, 0, //
        0, 1, 2, 1, 0,  //
        0, 0, 1, -1, 0, //
        1, 0, 0, 0, 3;
    Vec g(n);
    g << 1, -2, 0.5, 1, -1;
    Mat Ae(1, n);
    Ae << 1, 1, 1, 1, 1;
    Vec be(1);
    be << 1;
    Mat Ai(2, n);
    Ai << 1, -1, 0, 2, 0, //
        0, 0, 1, 0, 1;
    Vec bi(2);
    bi << 0.5, -1;
    QpProblem qp = make_qp(H, g, Ae, be, Ai, bi);
    qp.lower(4) = 0.25;
    WorkingSet ws(n, 2);
    ws.add_ineq(0);
    ws.bound_state()[4] = BoundState::kAtLower;
    Vec x_k(n);
    x_k << 0.1, -0.2, 0.3, 0.0, 0.25;
    const Reference ref = reference(qp, ws, x_k, kDelta);
    const DenseIndependence d = read_factor(qp, ws);
    const NullspaceEqp ns = d.solve_nullspace_eqp(qp, ws, x_k, kDelta, kNullspaceOrderCap);
    ASSERT_EQ(ns.outcome, NullspaceEqp::Outcome::kSolved);
    EXPECT_EQ(ns.order, 2); // 4 free columns, 2 members
    EXPECT_TRUE(ns.indefinite);
    EXPECT_EQ(ns.x(4), 0.25);
    EXPECT_LT(face_residual(qp, ws, ns.x), 1e-14);
    EXPECT_LT(rel_err(ns.x, ref.x), 1e-13);
    EXPECT_LT(rel_err(lam_of(ns), ref.lam), 1e-13);
    ASSERT_EQ(ns.lambda_w.size(), 1);
}

// A square set (n_Z = 0): the vertex solve, no reduced Hessian.
TEST(EqpNullspace, SquareSetIsTheVertexSolve) {
    Mat H = Mat::Identity(3, 3);
    H(0, 1) = H(1, 0) = 0.5;
    Vec g(3);
    g << 1, 2, 3;
    Mat Ae(2, 3);
    Ae << 1, 2, 0, 0, 1, -1;
    Vec be(2);
    be << 1, 0.5;
    Mat Ai(1, 3);
    Ai << 3, 0, 1;
    Vec bi(1);
    bi << 2;
    const QpProblem qp = make_qp(H, g, Ae, be, Ai, bi);
    WorkingSet ws(3, 1);
    ws.add_ineq(0);
    const Vec x_k = Vec::Zero(3);
    const Reference ref = reference(qp, ws, x_k, kDelta);
    const DenseIndependence d = read_factor(qp, ws);
    const NullspaceEqp ns = d.solve_nullspace_eqp(qp, ws, x_k, kDelta, 0);
    ASSERT_EQ(ns.outcome, NullspaceEqp::Outcome::kSolved);
    EXPECT_EQ(ns.order, 0);
    EXPECT_LT(face_residual(qp, ws, ns.x), 1e-15);
    EXPECT_LT(rel_err(ns.x, ref.x), 1e-14);
    EXPECT_LT(rel_err(lam_of(ns), ref.lam), 1e-14);
}

// A reduced Hessian that is exactly singular (no curvature on the face and no primal delta): the
// solve refuses (the regularized answer stands), and computes nothing.
TEST(EqpNullspace, SingularReducedHessianFallsBack) {
    Vec g(3);
    g << 1, -1, 0.5;
    Mat Ae(1, 3);
    Ae << 1, 0, 0;
    const QpProblem qp = make_qp(Mat::Zero(3, 3), g, Ae, Vec::Ones(1), Mat(0, 3), Vec(0));
    const WorkingSet ws(3, 0);
    const DenseIndependence d = read_factor(qp, ws);
    const NullspaceEqp ns = d.solve_nullspace_eqp(qp, ws, Vec::Zero(3), 0.0, kNullspaceOrderCap);
    EXPECT_EQ(ns.outcome, NullspaceEqp::Outcome::kSingular);
    EXPECT_EQ(ns.order, 2);
    EXPECT_EQ(ns.x.size(), 0);
    // With the proximal term the same face is solved.
    EXPECT_EQ(d.solve_nullspace_eqp(qp, ws, Vec::Zero(3), kDelta, kNullspaceOrderCap).outcome,
              NullspaceEqp::Outcome::kSolved);
}

// The order cap: above it nothing is computed; at it the face is solved.
TEST(EqpNullspace, OrderCapFallsBack) {
    const QpProblem qp = soft_row_qp();
    const WorkingSet ws(3, 0);
    const DenseIndependence d = read_factor(qp, ws);
    const NullspaceEqp capped = d.solve_nullspace_eqp(qp, ws, Vec::Zero(3), kDelta, 0);
    EXPECT_EQ(capped.outcome, NullspaceEqp::Outcome::kOrderCap);
    EXPECT_EQ(capped.order, 1);
    EXPECT_EQ(capped.x.size(), 0);
    EXPECT_EQ(d.solve_nullspace_eqp(qp, ws, Vec::Zero(3), kDelta, 1).outcome,
              NullspaceEqp::Outcome::kSolved);
}

// Multiplier accuracy at the conditioning the test certifies (cond(R) ~ 1e6 at tau = 1e-6) with
// ||H|| = 1e7, on a factor reached by the test's own Givens updates (a drop synced, not rebuilt):
// the face to rounding, the multipliers to 1e-9 relative. A factor that does not hold the set is
// refused until synced.
TEST(EqpNullspace, IllConditionedRowsOnAnUpdatedFactor) {
    const Index n = 6;
    Mat H = Mat::Identity(n, n);
    H(0, 0) = 1e7;
    H(1, 2) = H(2, 1) = 0.3;
    H(3, 4) = H(4, 3) = -0.2;
    H(5, 5) = 4.0;
    Vec g(n);
    g << 1, -1, 2, 0.5, -0.25, 1;
    Mat Ae(1, n);
    Ae << 1, 0, 0, 0, 0, 0;
    Vec be(1);
    be << 0.5;
    Mat Ai(3, n);
    Ai << 1, 3e-6, 0, 0, 0, 0, //
        0, 0, 1, 1, 0, 0,      //
        0, 0, 0, 0, 1, 1;
    Vec bi(3);
    bi << 0.5, 1.0, -1.0;
    const QpProblem qp = make_qp(H, g, Ae, be, Ai, bi);
    WorkingSet big(n, 3);
    big.add_ineq(0);
    big.add_ineq(1);
    big.add_ineq(2);
    DenseIndependence d = read_factor(qp, big);
    WorkingSet ws = big;
    ws.drop_ineq(1);
    Vec x_k(n);
    x_k << 0.5, 0.1, -0.1, 0.2, 0.3, -0.4;
    EXPECT_TRUE(d.certifies(ws));
    EXPECT_FALSE(d.holds(ws));
    EXPECT_EQ(d.solve_nullspace_eqp(qp, ws, x_k, kDelta, kNullspaceOrderCap).outcome,
              NullspaceEqp::Outcome::kNotCurrent);
    QpCounters c;
    d.sync(qp, ws, c);
    ASSERT_TRUE(d.holds(ws));
    EXPECT_EQ(c.indep_qr_refreshes, 0); // the Givens-updated factor, not a rebuild
    const Reference ref = reference(qp, ws, x_k, kDelta);
    const NullspaceEqp ns = d.solve_nullspace_eqp(qp, ws, x_k, kDelta, kNullspaceOrderCap);
    ASSERT_EQ(ns.outcome, NullspaceEqp::Outcome::kSolved);
    EXPECT_EQ(ns.order, 3);
    EXPECT_LT(face_residual(qp, ws, ns.x), 1e-15);
    EXPECT_LT(rel_err(ns.x, ref.x), 1e-12);
    EXPECT_LT(rel_err(lam_of(ns), ref.lam), 1e-9);
}

// The gate predicates: an unapproved row is neither held nor certified; an unread factor
// certifies nothing; sizes are validated at the boundary.
TEST(EqpNullspace, CertifiesHoldsAndBoundaryValidation) {
    Mat Ai(2, 3);
    Ai << 1, 0, 0, 0, 1, 0;
    const QpProblem qp =
        make_qp(Mat::Identity(3, 3), Vec::Ones(3), Mat(0, 3), Vec(0), Ai, Vec::Zero(2));
    WorkingSet ws(3, 2);
    ws.add_ineq(0);
    DenseIndependence fresh(QpOptions{}.independence_sigma_tol);
    EXPECT_FALSE(fresh.certifies(ws));
    EXPECT_FALSE(fresh.holds(ws));
    EXPECT_EQ(fresh.solve_nullspace_eqp(qp, ws, Vec::Zero(3), kDelta, 5).outcome,
              NullspaceEqp::Outcome::kNotCurrent);
    DenseIndependence d = read_factor(qp, ws);
    EXPECT_TRUE(d.certifies(ws));
    WorkingSet grown = ws;
    grown.add_ineq(1);
    EXPECT_FALSE(d.certifies(grown)); // growth no reading approved
    EXPECT_FALSE(d.holds(grown));
    QpCounters c;
    ASSERT_EQ(d.test(qp, true, 1, c).verdict, IndepVerdict::kIndependent);
    EXPECT_TRUE(d.certifies(grown)); // approved on this set at tau
    EXPECT_THROW((void)d.solve_nullspace_eqp(qp, ws, Vec::Zero(2), kDelta, 5),
                 std::invalid_argument);
    EXPECT_THROW((void)d.solve_nullspace_eqp(qp, ws, Vec::Zero(3), -1.0, 5), std::invalid_argument);
    EXPECT_THROW((void)d.solve_nullspace_eqp(qp, ws, Vec::Zero(3), kDelta, -1),
                 std::invalid_argument);
}

// Through the walk: with the option on, the certified passes take the null-space answer and the
// solve ends on the exact face with the mu-free multipliers; with it off nothing is counted.
TEST(EqpNullspace, WalkTakesTheNullspaceAnswerOnCertifiedPasses) {
    const QpProblem qp = soft_row_qp();
    const Reference ref = reference(qp, WorkingSet(3, 0), Vec::Zero(3), 0.0);
    QpOptions on;
    on.metric_free_independence = true;
    const QpSolution s = QpEngine(on, 0, hven::linear::DensePolicy::kNever).solve(qp);
    ASSERT_EQ(s.status, QpStatus::kOptimal);
    EXPECT_GE(s.counters.eqp_nullspace_passes, 1);
    EXPECT_EQ(s.counters.eqp_nullspace_order_max, 1);
    EXPECT_LT((qp.Ae * s.x - qp.be).lpNorm<Eigen::Infinity>(), 1e-15);
    EXPECT_LT(rel_err(s.x, ref.x), 1e-9);
    EXPECT_LT(rel_err(s.lambda_e, ref.lam), 1e-9);
    const QpSolution o = QpEngine(QpOptions{}, 0, hven::linear::DensePolicy::kNever).solve(qp);
    EXPECT_EQ(o.counters.eqp_nullspace_passes + o.counters.eqp_nullspace_uncertified +
                  o.counters.eqp_nullspace_not_current + o.counters.eqp_nullspace_order_cap +
                  o.counters.eqp_nullspace_singular + o.counters.eqp_nullspace_nonfinite +
                  o.counters.eqp_nullspace_order_max + o.counters.eqp_nullspace_order_sum +
                  o.counters.eqp_nullspace_indefinite,
              0);
}

// The walk's pass step (nullspace_eqp_pass): on a certified set the EQP answer's x AND its
// multipliers are the null-space solve's (the same solve); on an uncertified set, a factor that
// needs a rebuild, or a singular reduced Hessian, the regularized answer stands, counted by reason.
TEST(EqpNullspace, PassReplacesPointAndMultipliersOrLeavesTheAnswer) {
    const QpProblem qp = soft_row_qp();
    const WorkingSet ws(3, 0);
    const Vec x_k = Vec::Zero(3);
    const QpOptions opts;
    detail::KktFactor kkt(0, hven::linear::DensePolicy::kNever);
    const EqpResult reg = solve_eqp(qp, ws, x_k, kkt, opts);
    const Reference ref = reference(qp, ws, x_k, opts.primal_regularization);
    {
        DenseIndependence d = read_factor(qp, ws);
        EqpResult eqp = reg;
        QpCounters c;
        nullspace_eqp_pass(qp, ws, x_k, d, false, eqp, c, opts);
        EXPECT_EQ(c.eqp_nullspace_passes, 1);
        EXPECT_EQ(c.eqp_nullspace_order_max, 1);
        EXPECT_EQ(c.eqp_nullspace_order_sum, 1);
        EXPECT_LT(rel_err(eqp.x, ref.x), 1e-14);
        EXPECT_LT(rel_err(eqp.lambda_e, ref.lam), 1e-13);
        // A capped return: the factor needs a rebuild, the answer stands.
        EqpResult kept = reg;
        nullspace_eqp_pass(qp, ws, x_k, d, true, kept, c, opts);
        EXPECT_EQ(c.eqp_nullspace_not_current, 1);
        EXPECT_EQ(kept.x, reg.x);
        EXPECT_EQ(kept.lambda_e, reg.lambda_e);
    }
    {
        DenseIndependence fresh(opts.independence_sigma_tol); // never read: not certified
        EqpResult eqp = reg;
        QpCounters c;
        nullspace_eqp_pass(qp, ws, x_k, fresh, false, eqp, c, opts);
        EXPECT_EQ(c.eqp_nullspace_uncertified, 1);
        EXPECT_EQ(c.eqp_nullspace_passes, 0);
        EXPECT_EQ(eqp.x, reg.x);
        EXPECT_EQ(eqp.lambda_e, reg.lambda_e);
    }
    {
        Vec g(3);
        g << 1, -1, 0.5;
        Mat Ae(1, 3);
        Ae << 1, 0, 0;
        const QpProblem flat = make_qp(Mat::Zero(3, 3), g, Ae, Vec::Ones(1), Mat(0, 3), Vec(0));
        QpOptions o0;
        o0.primal_regularization = 0.0;
        DenseIndependence d = read_factor(flat, ws);
        EqpResult eqp;
        eqp.x = Vec::Constant(3, 7.0);
        eqp.lambda_e = Vec::Constant(1, 3.0);
        QpCounters c;
        nullspace_eqp_pass(flat, ws, x_k, d, false, eqp, c, o0);
        EXPECT_EQ(c.eqp_nullspace_singular, 1);
        EXPECT_EQ(eqp.x, Vec::Constant(3, 7.0));
        EXPECT_EQ(eqp.lambda_e, Vec::Constant(1, 3.0));
    }
}

// THE REFINEMENT STEP: on a factor carried through ~100 Givens updates (rows admitted and dropped
// around a near-dependent pair at cond(R) ~ 5e4, so the face point is ~1e4 in size), Q T drifts
// from the explicit rows; the step against the explicit rows holds the face to rounding of x.
TEST(EqpNullspace, RefinementHoldsTheFaceOnADriftedFactor) {
    const Index n = 10;
    const Index churn = 40;
    std::mt19937 rng(7);
    std::uniform_real_distribution<double> u(-1.0, 1.0);
    Mat Ai = Mat::Zero(2 + churn, n);
    Ai(0, 0) = 1.0;
    Ai(1, 0) = 1.0;
    Ai(1, 1) = 3e-5;
    for (Index r = 2; r < 2 + churn; ++r) {
        for (Index j = 0; j < n; ++j) {
            Ai(r, j) = u(rng);
        }
    }
    Vec bi = Vec::Zero(2 + churn);
    bi(0) = 0.5;
    bi(1) = 0.8;
    for (Index r = 2; r < 2 + churn; ++r) {
        bi(r) = u(rng);
    }
    Mat H = Mat::Identity(n, n);
    H(0, 0) = 1e7;
    for (Index j = 2; j < n; ++j) {
        H(j, j) = 1.0 + 0.5 * j;
    }
    Vec g(n);
    for (Index j = 0; j < n; ++j) {
        g(j) = u(rng);
    }
    const QpProblem qp = make_qp(H, g, Mat(0, n), Vec(0), Ai, bi);
    WorkingSet ws(n, 2 + churn);
    ws.add_ineq(0);
    ws.add_ineq(2);
    ws.add_ineq(1);
    ws.add_ineq(3);
    DenseIndependence d = read_factor(qp, ws);
    QpCounters c;
    std::vector<Index> held = {2, 3};
    for (Index r = 4; r < 2 + churn; ++r) {
        ASSERT_EQ(d.test(qp, true, r, c).verdict, IndepVerdict::kIndependent) << r;
        ws.add_ineq(r);
        d.sync(qp, ws, c);
        ws.drop_ineq(held.front());
        held.erase(held.begin());
        held.push_back(r);
        d.sync(qp, ws, c);
    }
    ASSERT_EQ(c.indep_qr_refreshes, 0);
    ASSERT_GE(c.indep_qr_updates, 70);
    ASSERT_TRUE(d.holds(ws));
    const Vec x_k = Vec::Zero(n);
    const Reference ref = reference(qp, ws, x_k, kDelta);
    const NullspaceEqp ns = d.solve_nullspace_eqp(qp, ws, x_k, kDelta, kNullspaceOrderCap);
    ASSERT_EQ(ns.outcome, NullspaceEqp::Outcome::kSolved);
    const double face_rel = face_residual(qp, ws, ns.x) / ns.x.lpNorm<Eigen::Infinity>();
    const double x_err = rel_err(ns.x, ref.x);
    const double l_err = rel_err(lam_of(ns), ref.lam);
    // MEASURED (this build): face_rel 6.1e-17 with the step, 4.3e-16 without it; x and the
    // multipliers within 2e-16 / 4e-16 of the reference either way (cond(R) ~ 5e4). The bound is
    // the unit roundoff: what one step against the explicit rows restores.
    EXPECT_LT(face_rel, 2e-16);
    EXPECT_LT(x_err, 1e-14);
    EXPECT_LT(l_err, 1e-14);
}
