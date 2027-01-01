// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// Scaled solves in which the rows are feasible only if they are so in the caller's units: the
// kernel's row limit (qp_row_limit.h) and the places of the driver that read the violation in
// those units. Each solve needs one of those places to end as it does.

#include <cmath>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/model/nlp_model.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/sqp/sqp_solver_types.h>

#include "sqp/support/quadratic_models.h"
#include "support/build_fp_mode.h"
#include "support/sqp_walk.h"

namespace {

using hven::test_support::with_sqp_walk;

using namespace hven;
using namespace hven::detail;
using hven::test_support::kInf;
using Mat = Eigen::MatrixXd;

/// Two rows 0.5 x'Q_i x + a_i'x + b_i, the first me of them equalities, and
/// 0.5 x_2^2 + u x_0 - 5 x_2 over a box.
struct TwoRows final : NlpModel {
    Index me_ = 0, mi_ = 2;
    Vec g = Vec::Zero(3), b = Vec::Zero(2), lo = Vec::Constant(3, -kInf),
        up = Vec::Constant(3, kInf);
    Mat A = Mat::Zero(2, 3), curvature = Mat::Zero(2, 3); // curvature(i, j): Q_i(j, j)

    /// The made family: -K x_1 + K x_0 + r / 2 and (-K - s) x_0 + K x_1 - q x_0^2 / 2 + r / 2,
    /// the second multiplied by @p second; x_0 in [0, W], q from f so that the rows meet at x_0 =
    /// W.
    TwoRows(double K, double r, double s, double W, double f, bool equality, double u,
            double second = 1.0) {
        const double q = 2.0 * (f * r - s * W) / (W * W);
        me_ = equality ? 2 : 0;
        mi_ = 2 - me_;
        g << u, 0.0, -5.0;
        A << K, -K, 0.0, -K - s, K, 0.0;
        curvature(1, 0) = -q;
        b.setConstant(r / 2.0);
        A.row(1) *= second;
        curvature.row(1) *= second;
        b(1) *= second;
        lo(0) = 0.0;
        up(0) = W;
        lo(1) = -W - 1.0;
        up(1) = W + 1.0;
    }

    Index n() const override { return 3; }
    Index me() const override { return me_; }
    Index mi() const override { return mi_; }
    const Vec &lower() const override { return lo; }
    const Vec &upper() const override { return up; }
    Vec start_point() const override { return Vec::Zero(3); }
    double eval_f(const Vec &x) const override { return 0.5 * x(2) * x(2) + g.dot(x); }
    Vec eval_grad(const Vec &x) const override {
        Vec d = g;
        d(2) += x(2);
        return d;
    }
    Vec rows(Index from, Index count, const Vec &x) const {
        Vec c(count);
        for (Index i = 0; i < count; ++i) {
            c(i) = 0.5 * (curvature.row(from + i).transpose().cwiseProduct(x)).dot(x) +
                   A.row(from + i).dot(x) + b(from + i);
        }
        return c;
    }
    Vec eval_ce(const Vec &x) const override { return rows(0, me_, x); }
    Vec eval_ci(const Vec &x) const override { return rows(me_, mi_, x); }
    SpMatRM jac(Index from, Index count, const Vec &x) const {
        SpMatRM j(count, 3);
        for (Index i = 0; i < count; ++i) {
            for (Index c = 0; c < 3; ++c) {
                j.insert(i, c) = curvature(from + i, c) * x(c) + A(from + i, c);
            }
        }
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_e(const Vec &x) const override { return jac(0, me_, x); }
    SpMatRM eval_jac_i(const Vec &x) const override { return jac(me_, mi_, x); }
    SpMatRM eval_hess(const Vec &, double sigma, const Vec &le, const Vec &li) const override {
        Mat h = Mat::Zero(3, 3);
        h(2, 2) = sigma;
        for (Index i = 0; i < 2; ++i) {
            const double l = i < me_ ? le(i) : li(i - me_);
            h.diagonal() += l * curvature.row(i).transpose();
        }
        SpMatRM out(3, 3);
        for (Index i = 0; i < 3; ++i) {
            for (Index j = i; j < 3; ++j) {
                out.insert(i, j) = h(i, j);
            }
        }
        out.makeCompressed();
        return out;
    }
};

/// Two rows of a slope with curvature far away, beside e + x_3^2 - x_3^3 / Y <= 0, which has a
/// local minimum of its violation at x_3 = 0 and is met far from it. Both problems used here are
/// feasible.
struct SlopeRows final : NlpModel {
    double K, r, s, W, q, u, e, Y, v, x3;
    bool eq;
    Vec lo = Vec::Constant(4, -kInf), up = Vec::Constant(4, kInf);
    SlopeRows(double K_, double r_, double s_, double W_, double q_, double u_, double e_,
              double Y_, double v_, bool eq_, double x3_)
        : K(K_), r(r_), s(s_), W(W_), q(q_), u(u_), e(e_), Y(Y_), v(v_), x3(x3_), eq(eq_) {
        lo(0) = 0.0;
        up(0) = W;
        lo(1) = -W - 1.0;
        up(1) = W + 1.0;
        lo(3) = -Y;
        up(3) = 4.0 * Y;
    }
    Vec rows(const Vec &x) const {
        Vec c(3);
        c(0) = K * (x(0) - x(1)) + r / 2.0;
        c(1) = r / 2.0 - (K + s) * x(0) + K * x(1) - q * x(0) * x(0) / 2.0;
        c(2) = e + x(3) * x(3) - x(3) * x(3) * x(3) / Y;
        return c;
    }
    Index n() const override { return 4; }
    Index me() const override { return eq ? 1 : 0; }
    Index mi() const override { return eq ? 2 : 3; }
    const Vec &lower() const override { return lo; }
    const Vec &upper() const override { return up; }
    Vec start_point() const override { return (Vec(4) << 0.0, 0.0, 0.0, x3).finished(); }
    double eval_f(const Vec &x) const override {
        return u * x(0) + (x(2) - 5.0) * (x(2) - 5.0) / 2.0 + v * x(3);
    }
    Vec eval_grad(const Vec &x) const override {
        return (Vec(4) << u, 0.0, x(2) - 5.0, v).finished();
    }
    Vec eval_ce(const Vec &x) const override { return Vec(rows(x).head(me())); }
    Vec eval_ci(const Vec &x) const override { return Vec(rows(x).tail(mi())); }
    SpMatRM jac(Index from, Index count, const Vec &x) const {
        SpMatRM j(count, 4);
        for (Index i = 0; i < count; ++i) {
            const Index row = from + i;
            if (row == 0) {
                j.insert(i, 0) = K;
                j.insert(i, 1) = -K;
            } else if (row == 1) {
                j.insert(i, 0) = -(K + s) - q * x(0);
                j.insert(i, 1) = K;
            } else {
                j.insert(i, 3) = 2.0 * x(3) - 3.0 * x(3) * x(3) / Y;
            }
        }
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_e(const Vec &x) const override { return jac(0, me(), x); }
    SpMatRM eval_jac_i(const Vec &x) const override { return jac(me(), mi(), x); }
    SpMatRM eval_hess(const Vec &x, double sigma, const Vec &, const Vec &li) const override {
        const Index o = eq ? 0 : 1;
        SpMatRM h(4, 4);
        h.insert(0, 0) = -q * li(o);
        h.insert(2, 2) = sigma;
        h.insert(3, 3) = li(o + 1) * (2.0 - 6.0 * x(3) / Y);
        h.makeCompressed();
        return h;
    }
};

SqpOptions scaled_options(double radius) {
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    o.common.max_iterations = 200;
    o.trust_region_initial = radius;
    o.row_scaling = true;
    return o;
}

SqpResult solve(const NlpModel &model, const SqpOptions &o, bool kernel) {
    SqpSolver solver(kernel ? o : with_sqp_walk(o));
    if (kernel) {
        SqpSolverAccess::impl(solver).use_active_set_kernel(true);
    }
    return solver.solve(problem_ref(model), model.start_point());
}

/// The largest violation of a row or bound at the end, in the caller's units.
double violation(const TwoRows &m, const Vec &x) {
    double v = 0.0;
    if (m.me() > 0) {
        v = m.eval_ce(x).lpNorm<Eigen::Infinity>();
    }
    if (m.mi() > 0) {
        v = std::max(v, m.eval_ci(x).maxCoeff());
    }
    return std::max(v, std::max((m.lo - x).maxCoeff(), (x - m.up).maxCoeff()));
}

void expect_optimal_and_feasible(const TwoRows &m, double radius, bool kernel, Index majors) {
    const SqpResult r = solve(m, scaled_options(radius), kernel);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.counters.major_iters, majors);
    EXPECT_LE(violation(m, r.x), 1e-6);
}

#if defined(HVEN_HAS_QP_KERNEL)

// The projected step, the failed QP and the elastic answer read the rows in the caller's units.
TEST(QpRowLimitSolves, TheStepTestsReadTheCallersUnits) {
    const TwoRows m(1e6, 1e-4, 1e-7, 10.0, 1.01, true, 0.0);
    const SqpResult r = solve(m, scaled_options(10.0), true);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_LE(violation(m, r.x), 1e-6);
}

// A rung relaxes and closes each row by its own unit, and the kernel holds the rows to the row
// limit of the QP.
TEST(QpRowLimitSolves, TheElasticRungsAndTheKernelLimitUseTheCallersUnits) {
    expect_optimal_and_feasible(TwoRows(1e6, 1e-5, 1e-7, 1.0, 1.01, true, 0.0), 10.0, true, 1);
}

// Where one row's factor is 100 times the other's, a rung relaxes a row from no more than the
// kernel's row limit on.
TEST(QpRowLimitSolves, ARungRelaxesARowFromTheKernelsLimitOn) {
    expect_optimal_and_feasible(TwoRows(1e4, 1e-5, 1e-9, 1.0, 1.01, true, 1.0, 0.01), 0.1, true, 6);
}

#endif // HVEN_HAS_QP_KERNEL

#if defined(HVEN_HAS_QP_KERNEL)

// The promise of f that keeps an elastic step reads the rows in the solver's units: a merit.
TEST(QpRowLimitSolves, TheElasticStepsPromiseIsAMerit) {
    const SlopeRows m(1.097e+04, 2.127e-05, 3.405e-12, 38.57, 3.34e-08, 0.0, 1.647e-07, 2.18, 0.0,
                      false, 0.0);
    const SqpResult r = solve(m, scaled_options(0.204), true);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_LE(r.feasibility, 1e-6);
}

// Whether a relaxed step was shut, which lets the radius grow, is read in the solver's units: a
// merit, where the claim `closed` is in the caller's.
TEST(QpRowLimitSolves, TheRadiusReadsARelaxedStepInTheSolversUnits) {
    const SlopeRows m(564.3, 1.57e-05, 1.801e-09, 130.6, 2.866e-09, 0.0, 3.28e-07, 13.77, 0.08882,
                      false, 0.0);
    const SqpResult r = solve(m, scaled_options(1.024), true);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_LE(r.feasibility, 1e-6);
}

#endif // HVEN_HAS_QP_KERNEL

/// a x = 0 and b x = c in one variable, beside x^2 / 2: dependent rows that no point meets
/// exactly. Row factors make the second row count for far less in the solver's units.
struct DependentPair final : NlpModel {
    double a, b, c, x0;
    Vec lo = Vec::Constant(1, -kInf), up = Vec::Constant(1, kInf);
    DependentPair(double a_, double b_, double c_, double x0_) : a(a_), b(b_), c(c_), x0(x0_) {}
    Index n() const override { return 1; }
    Index me() const override { return 2; }
    Index mi() const override { return 0; }
    const Vec &lower() const override { return lo; }
    const Vec &upper() const override { return up; }
    Vec start_point() const override { return Vec::Constant(1, x0); }
    double eval_f(const Vec &x) const override { return 0.5 * x(0) * x(0); }
    Vec eval_grad(const Vec &x) const override { return x; }
    Vec eval_ce(const Vec &x) const override {
        return (Vec(2) << a * x(0), b * x(0) - c).finished();
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_jac_e(const Vec &) const override {
        SpMatRM j(2, 1);
        j.insert(0, 0) = a;
        j.insert(1, 0) = b;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 1); }
    SpMatRM eval_hess(const Vec &, double sigma, const Vec &, const Vec &) const override {
        SpMatRM h(1, 1);
        h.insert(0, 0) = sigma;
        h.makeCompressed();
        return h;
    }
};

// One of the two rows is set aside, and the gap is shared out in the caller's units: the point
// x = c / b meets both rows. Shared out in the solver's units the second row is missed by far
// more than the tolerance.
TEST(QpRowLimitSolves, TheShareOfADependentRowIsInTheCallersUnits) {
    const DependentPair m(100.0, 1e6, 5e-3, 1.0);
#if defined(HVEN_HAS_QP_KERNEL)
    for (const bool kernel : {false, true}) {
#else
    for (const bool kernel : {false}) {
#endif
        SCOPED_TRACE(kernel ? "kernel" : "walk");
        const SqpResult r = solve(m, scaled_options(1.0), kernel);
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_EQ(r.equality_basis.dropped_rows.size(), 1u);
        EXPECT_LE(m.eval_ce(r.x).lpNorm<Eigen::Infinity>(), 1e-6);
    }
}

/// Solves of the made family with a row scaled, each ending as it does because of one reading in
/// the caller's units.
struct PlaceCase {
    const char *name;
    double K, r, s, W, f;
    bool equality;
    double u, second, radius;
    bool kernel;
    SolveStatus status;
};

// With the reading it is named for put back to the solver's units, a case ends with another status.
// The cases are chosen so that rounding does not decide them: the status stays when K, r, s, W, f,
// u, the second row's factor or the radius move by a relative 1e-9 or less; a zero stays zero.
TEST(QpRowLimitSolves, EachReadingDecidesItsSolve) {
    const PlaceCase cases[] = {
        {"a failed QP goes to the elastic rung for rows off in the caller's units", 1e2, 1e-5, 9e-7,
         10, 1.01, true, 1, 1e6, 0.1, true, SolveStatus::kOptimal},
        {"restoration's measure and its end are in the caller's units", 1e4, 1e-4, 0, 1, 1.01,
         false, 0, 100, 1.0, true, SolveStatus::kOptimal},
        {"restoration resumes only where the caller's rows hold", 1e6, 1e-5, 1e-9, 1, 4, true, 1,
         100, 0.1, true, SolveStatus::kNumericalError},
        {"a relaxed step is closed in the caller's units", 1e4, 1e-5, 1e-11, 1, 4, true, 0, 100,
         0.1, false, SolveStatus::kOptimal},
        {"the end check's QP has the row limit", 1e4, 1e-5, 1e-9, 1, 4, false, 1, 100, 10.0, true,
         SolveStatus::kOptimal},
        {"a QP refused for a row is compared with the next one", 1, 1e-4, 0, 1, 4, true, 0, 1e6,
         0.1, false, SolveStatus::kStalled},
        {"a rung's QP has the row limit", 1e6, 1e-5, 1e-7, 1, 1.01, false, 0, 1e6, 0.1, true,
         SolveStatus::kOptimal},
        {"a slack is for each row's own unit", 1, 1e-5, 0, 10, 1.01, true, 0, 1e6, 0.1, false,
         SolveStatus::kOptimal},
        {"restoration's check of its end for a way down is in the caller's units", 1e4, 1e-4, 0, 1,
         4, false, 0, 100, 1.0, true, SolveStatus::kOptimal},
        {"a failed QP at a row off in the caller's units is a violated linearization", 1e6, 1e-6,
         1e-7, 10, 4, true, 0, 100, 10.0, true, SolveStatus::kOptimal},
    };
    for (const PlaceCase &c : cases) {
#if !defined(HVEN_HAS_QP_KERNEL)
        if (c.kernel) {
            continue;
        }
#endif
        SCOPED_TRACE(c.name);
        const TwoRows m(c.K, c.r, c.s, c.W, c.f, c.equality, c.u, c.second);
        const SqpResult r = solve(m, scaled_options(c.radius), c.kernel);
        EXPECT_EQ(r.status, c.status) << r.message;
    }
}

/// min 0  s.t.  1e4 x_0 + x_1 = 0, x_0 = 0, from x_1 = 5e-5. The row's factor is 1e-2: x_1 = 5e-5
/// is within 1e-6 in the solver's units and not in the caller's. The row reads 1e12 everywhere
/// else, so every trial is rejected.
struct RefusingRow final : NlpModel {
    Vec lo = (Vec(2) << 0.0, -1.0).finished(), up = (Vec(2) << 0.0, 1.0).finished();
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    const Vec &lower() const override { return lo; }
    const Vec &upper() const override { return up; }
    Vec start_point() const override { return (Vec(2) << 0.0, 5e-5).finished(); }
    double eval_f(const Vec &) const override { return 0.0; }
    Vec eval_grad(const Vec &) const override { return Vec::Zero(2); }
    Vec eval_ce(const Vec &x) const override {
        return Vec::Constant(1, x(1) == 5e-5 ? 1e4 * x(0) + x(1) : 1e12);
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override {
        SpMatRM j(1, 2);
        j.insert(0, 0) = 1e4;
        j.insert(0, 1) = 1.0;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
};

// A rejected step that takes the radius to its floor ends the solve only at a point that is
// feasible; this one is off its row in the caller's units, so restoration is asked.
TEST(QpRowLimitSolves, TheRejectedStepsFloorExitReadsTheCallersUnits) {
    const RefusingRow m;
    SqpOptions o = scaled_options(1e-4);
    o.trust_region_min = 8e-5;
    const SqpResult r = solve(m, o, false);
    ASSERT_TRUE(r.scaling.active);
    ASSERT_NEAR(r.scaling.row_min, 0.01, 1e-12);
    EXPECT_EQ(r.counters.diagnostics.trust_region_floor_exits, 0) << r.message;
    EXPECT_GE(r.counters.restoration_entries, 1) << r.message;
}

/// min x_1^2 / 2 - x_1  s.t.  K (x_0^2 - 2) = 0, x_0 in [0, 10]. No double meets the row to
/// 1e-6 in the caller's units.
struct SteepRow final : NlpModel {
    double K;
    Vec lo, up;
    explicit SteepRow(double k) : K(k), lo(Vec(2)), up(Vec(2)) {
        lo << 0.0, -kInf;
        up << 10.0, kInf;
    }
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    const Vec &lower() const override { return lo; }
    const Vec &upper() const override { return up; }
    Vec start_point() const override { return (Vec(2) << 1.0, 0.0).finished(); }
    double eval_f(const Vec &x) const override { return 0.5 * x(1) * x(1) - x(1); }
    Vec eval_grad(const Vec &x) const override {
        Vec d(2);
        d << 0.0, x(1) - 1.0;
        return d;
    }
    // The value in this order of operations: the row is near 0 only up to its rounding, and the
    // majors counted below follow that rounding.
    Vec eval_ce(const Vec &x) const override {
        return Vec::Constant(1, 0.5 * (x(0) * (2.0 * K * x(0))) - 2.0 * K);
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM j(1, 2);
        j.insert(0, 0) = 2.0 * K * x(0);
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_hess(const Vec &, double sigma, const Vec &le, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = 2.0 * K * le(0);
        h.insert(1, 1) = sigma;
        h.makeCompressed();
        return h;
    }
};

// After a refusal by a row the same QP, asked again, ends the solve.
TEST(QpRowLimitSolves, AQpRefusedByARowAndAskedAgainEndsTheSolve) {
    const SteepRow model(1e10);
    SqpOptions o = scaled_options(SqpOptions{}.trust_region_initial);
#if defined(HVEN_HAS_QP_KERNEL)
    for (const bool kernel : {false, true}) {
#else
    for (const bool kernel : {false}) {
#endif
        SCOPED_TRACE(kernel ? "kernel" : "walk");
        const SqpResult r = solve(model, o, kernel);
        EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
        if (hven::test_support::kSaferFast && !kernel) {
            EXPECT_LE(r.counters.major_iters, 12) << r.message;
            EXPECT_NE(r.message.find("the same QP subproblem came up again"), std::string::npos)
                << r.message;
        } else {
            EXPECT_EQ(r.counters.major_iters, kernel ? 10 : 8) << r.message;
        }
        EXPECT_NE(r.message.find("equality row 0"), std::string::npos) << r.message;
    }
}

// A row whose terms are near 1e10 cannot be decided at 1e-6. The message of the end names it and
// says so; at the iteration limit too where the last point was refused for the row, and not where
// the limit ends a solve that was not refused.
TEST(QpRowLimitSolves, TheMessageNamesTheRowThatCannotBeDecided) {
    const SteepRow model(1e10);
    const std::string cannot = "so it cannot be decided at this scale";
#if defined(HVEN_HAS_QP_KERNEL)
    for (const bool kernel : {false, true}) {
#else
    for (const bool kernel : {false}) {
#endif
        SCOPED_TRACE(kernel ? "kernel" : "walk");
        SqpOptions o = scaled_options(SqpOptions{}.trust_region_initial);
        const SqpResult repeated = solve(model, o, kernel);
        EXPECT_EQ(repeated.status, SolveStatus::kStalled);
        EXPECT_NE(repeated.message.find("the rounding of the variables alone can change it by"),
                  std::string::npos)
            << repeated.message;
        EXPECT_NE(repeated.message.find(cannot), std::string::npos) << repeated.message;
        o.common.max_iterations = static_cast<int>(repeated.counters.major_iters) - 1;
        const SqpResult capped = solve(model, o, kernel);
        EXPECT_EQ(capped.status, SolveStatus::kIterationLimit) << capped.message;
        EXPECT_NE(capped.message.find("equality row 0 is violated by"), std::string::npos)
            << capped.message;
        EXPECT_NE(capped.message.find(cannot), std::string::npos) << capped.message;
        o.common.max_iterations = 1;
        const SqpResult early = solve(model, o, kernel);
        EXPECT_EQ(early.message, "iteration limit reached (max_iterations = 1)");
    }
}

// Each call makes its own limit: a second solve on one solver, with other row factors, is the
// solve of a fresh solver.
TEST(QpRowLimitSolves, ASecondSolveMakesItsOwnLimit) {
    const TwoRows first(1e6, 1e-4, 1e-7, 10.0, 1.01, true, 0.0);
    const TwoRows second(1e4, 1e-5, 1e-9, 1.0, 1.01, true, 1.0, 0.01);
    SqpSolver solver(scaled_options(10.0));
#if defined(HVEN_HAS_QP_KERNEL)
    SqpSolverAccess::impl(solver).use_active_set_kernel(true);
    const bool kernel = true;
#else
    const bool kernel = false;
#endif
    (void)solver.solve(problem_ref(first), first.start_point());
    const SqpResult again = solver.solve(problem_ref(second), second.start_point());
    const SqpResult fresh = solve(second, scaled_options(10.0), kernel);
    EXPECT_EQ(again.status, fresh.status);
    EXPECT_EQ(again.counters.major_iters, fresh.counters.major_iters);
    EXPECT_EQ(again.counters.factorizations, fresh.counters.factorizations);
    ASSERT_EQ(again.x.size(), fresh.x.size());
    EXPECT_TRUE((again.x.array() == fresh.x.array()).all())
        << again.x.transpose() << " | " << fresh.x.transpose();
}

} // namespace
