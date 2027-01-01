// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The restoration phase and the
// rapid infeasibility detection it makes possible.
//
// Three batteries:
//
//   RestorationModel.*      -- the l1 feasibility problem as an NlpModel
//                              wrapper, unit-tested away from the driver: the
//                              exactness of the reformulation (its start point
//                              is feasible with objective exactly h), all four
//                              derivative blocks against finite differences,
//                              and the sigma scaling the elastic tier's measurements ask
//                              this construction to apply.
//   SqpSolverRestoration.*  -- the phase itself: an infeasible NLP CERTIFIED
//                              (with the subgradient certificate re-derived
//                              in-test from the model, not read off the
//                              driver), a stalled-but-feasible NLP RECOVERED
//                              and resumed to its optimum, the once-per-solve
//                              cap, idleness on the clean battery, and the two
//                              authoritative triggers the phase now serves.
//   SqpSolverRadius.*       -- the radius rules the phase relies on: the floor
//                              (KLV Algorithm 4's alpha_min analogue) and the
//                              +inf degeneracy, both measured against the
//                              behaviour they replaced.
//
// THE DENSE-DEFAULT FLIP (declared): the SQP's default dense policy moved from kNever to
// kAuto. The driver fixtures marked "dense-default flip" construct their restoration, seed,
// excursion, entry-cap and radius scenarios from numerics derived on the sparse arm,
// so they set kNever explicitly; under kAuto those scenarios mostly do not arise
// (no restoration entry, no seed offer, a different radius history). The list and
// the kAuto outcomes are in docs/notes/data/2026-11-m8-dn3/DECLARATION-r4.md.
//
// A diagnosis found those divergences benign (regularization-defined terminal
// points and a non-unique elastic optimum; no dense inertia mis-report), so every fixture
// that still reaches a different reading on the dense arm keeps its kNever test AND has a
// "...DenseArm" twin whose pins are the dense arm's own readings (reference build only; macOS
// is UNOBSERVED and asserts contracts). A twin shares its kNever test's body through a
// run_<name>(DensePolicy) helper where the two arms differ only in a few pins.
//
// EVERY ITERATION COUNT HERE IS AN OBSERVATION ON THIS MACHINE and the
// assertions are looser than the observation, per test_sqp_solver.cpp's
// standing convention. The two fixtures' OPTIMA and CERTIFICATES, by contrast,
// are hand-derived in the comments and asserted tightly -- they are properties
// of the problems, not of the run.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <Eigen/SparseCore>
#include <fmt/format.h>
#include <gtest/gtest.h>

#include <hven/core/compiler.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/qp/walk/walk_engine.h>
#include <hven/detail/solver/declared_diagnostics.h>
#include <hven/detail/solver/result_access.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/experimental/options.h>
#include <hven/sqp/sqp_solver_types.h>

#include "model/support/derivative_check.h"
#include "model/support/hs_problems.h"
#include "sqp/support/nlp_kkt_check.h"
#include "sqp/support/unproved_infeasibility.h"
#include "support/build_fp_mode.h"
#include "support/route_reference.h"
#include "support/sqp_walk.h"

using hven::test_support::with_sqp_walk;

// by-value oracle of the in-place hot path; migration is a separate task
HVEN_SUPPRESS_DEPRECATED_BEGIN

using namespace hven;
using hven::Index;
using hven::SpMatRM;
using hven::Vec;
using hven::test_support::assert_gradient;
using hven::test_support::assert_hessian;
using hven::test_support::assert_jacobians;
using hven::test_support::HsProblem;
using hven::test_support::make_hs;

namespace {

constexpr double kInfBound = 1e20;

// =========================================================================
// FIXTURE 1 -- A PROVABLY INFEASIBLE NLP.
//
//     min  x0 + x1   s.t.  cE1(x) = x0^2 + x1^2 - 1 = 0
//                          cE2(x) = x0 + x1 - 2     = 0
//
// THE PROOF OF INFEASIBILITY, which is why this fixture certifies rather than
// merely fails to converge: cE1 = 0 says ||x||_2 = 1, and Cauchy-Schwarz gives
// |x0 + x1| = |(1,1) . x| <= ||(1,1)||_2 * ||x||_2 = sqrt(2) * 1 = sqrt(2)
// < 2, so cE2 = 0 is unreachable on the circle. The two constraints have no
// common solution anywhere in R^2.
//
// THE h-MINIMIZER, hand-derived, because the test asserts the point and not
// only the status. h(x) = |x0^2 + x1^2 - 1| + |x0 + x1 - 2| is symmetric under
// swapping x0 and x1, so look on the diagonal x0 = x1 = t (the symmetry
// argument is not a proof that the minimizer is there, but the certificate
// asserted in the test IS the proof that the point found is stationary):
//     h(t,t) = |2t^2 - 1| + |2t - 2|  for t <= 1
//            = (1 - 2t^2) + (2 - 2t)  = 3 - 2t - 2t^2   on t <= 1/sqrt(2),
//                                                        decreasing in t
//            = (2t^2 - 1) + (2 - 2t)  = 2t^2 - 2t + 1    on 1/sqrt(2) <= t <= 1,
//                                                        increasing (t > 1/2)
// so the minimum over the diagonal is at t = 1/sqrt(2), where
//     h* = 0 + (2 - sqrt(2)) = 0.585786437626905.
// At that point the CIRCLE is satisfied exactly and only the line is violated:
// cE1 = 0, cE2 = sqrt(2) - 2 < 0.
//
// THE SUBGRADIENT CERTIFICATE there, which is what the driver must return:
// 0 in dh(x) means t*grad cE1 + sign(cE2)*grad cE2 = 0 for some t in [-1,1]
// (t is the free selector on the EXACTLY SATISFIED row):
//     t*(2x0, 2x1) - (1, 1) = t*(sqrt(2), sqrt(2)) - (1,1) = 0
//        => t = 1/sqrt(2) = 0.7071..., which is inside [-1,1].
// So the expected multipliers are lambda_e = (1/sqrt(2), -1) exactly.
// =========================================================================
class InfeasibleCircleLineModel : public NlpModel {
  public:
    explicit InfeasibleCircleLineModel(double s0 = 2.0, double s1 = 2.0) : s0_(s0), s1_(s1) {}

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
    // f is linear and cE2 is linear, so the whole Lagrangian Hessian is
    // lambda_e(0) * hess(cE1) = 2*lambda_e(0)*I.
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
    // (2, 2) is on the diagonal, where grad cE1 = (4,4) is PARALLEL to
    // grad cE2 = (1,1) while the two rows demand different right-hand sides --
    // so the linearization is inconsistent there and the ELASTIC TIER is the
    // first mechanism to fire. See the test for the measured trajectory.
    Vec start_point() const override {
        Vec x(2);
        x << s0_, s1_;
        return x;
    }

  private:
    double s0_, s1_;
};

// =========================================================================
// FIXTURE 2 -- A FEASIBLE NLP WHOSE START STALLS THE FUNNEL.
//
//     min  -10 x1 + 5 x1^2 - 0.01 x0 + 0.0005 x0^2
//     s.t. cE(x) = x1 + 1000 x0^2 = 0,      x_start = (0, 0.5)
//
// THE CONSTRAINT AND THE START ARE test_sqp_solver.cpp's
// SecondOrderInfeasibleModel VERBATIM -- the reviewer-documented route to a
// funnel stall, and the fixture the restoration gate's own test is built on.
// WHAT IS CHANGED IS THE OBJECTIVE, and only in x1: the -10 x1 of that fixture
// is unbounded along the feasible manifold's own direction, so a solve resumed
// after restoration wanders instead of converging (measured: 40 majors, still
// at h = 6.3, when this file was written). Adding the +5 x1^2 term puts a
// genuine minimum where restoration lands, which is what makes this a RECOVERY
// fixture rather than a second stall fixture.
//
// THE STALL, hand-derived (identical to the sibling fixture's, since neither
// the constraint nor the start moved). Je = (2000 x0, 1) = (0, 1) at the start,
// so the linearized equality forces p1 = -0.5 EXACTLY at every radius, and the
// true violation of the trial point is pure second-order error:
//     cE(x + p) = (0.5 + p1) + 1000 p0^2 = 1000 p0^2.
// The objective's -0.01 x0 term against its 0.001 curvature puts the
// unconstrained p0 at 10, so p0 saturates the radius and h_new = 1000*Delta^2:
//     Delta = 8   -> h_new = 64000 > tau = 100   REJECT (rejections = 0)
//     Delta = 4   -> h_new = 16000 > 100         REJECT (1)
//     Delta = 2   -> h_new =  4000 > 100         REJECT (2)
//     Delta = 1   -> h_new =  1000 > 100         REJECT (3)
//     Delta = 0.5 -> h_new =   250 > 100         RESTORE (4 = kRestoreMinRejections)
// with pred_df < 0 throughout (the model pays 3.75 for the constraint-forced
// move in x1 -- f's x1 part goes from -3.75 at x1 = 0.5 to 0 at x1 = 0 -- and
// recovers only 0.01*Delta from x0), h_new >= h_old = 0.5, and tau_0 =
// max(100, 1.25*0.5) = 100. THE RADIUS SCHEDULE STARTS AT 8, NOT AT THE 4 THE
// SIBLING FIXTURE USES, because the gate is now 4 rather than 3 and at
// Delta = 0.25 the trial (h_new = 62.5 <= 100) would be funnel-acceptable --
// see funnel.h's kRestoreMinRejections for the re-derivation.
//
// THE SOLUTION, hand-derived. On the feasible manifold x1 = -1000 x0^2,
//     F(x0) = 10000 x0^2 + 5e6 x0^4 - 0.01 x0 + 0.0005 x0^2,
//     F'(x0) = 20000.001 x0 + 2e7 x0^3 - 0.01 = 0.
// The cubic term is 2.5e-12 at the root and is negligible, so
//     x0* = 0.01 / 20000.001 = 4.99999975e-7,
//     x1* = -1000 x0*^2      = -2.49999975e-10,
//     f*  = F(x0*)           = -2.5000000e-9   (2.5e-9 - 5e-9, to 8 digits).
// KKT there: grad f = (-0.01, -10) to 6 digits, Je = (0.001, 1), so
// lambda_e = 10 from the x1 row and the x0 row closes exactly:
// -0.01 + 0.001*10 = 0.
// =========================================================================
class StalledValleyModel : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }

    double eval_f(const Vec &x) const override {
        return -10.0 * x(1) + 5.0 * x(1) * x(1) - 0.01 * x(0) + 0.0005 * x(0) * x(0);
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(2);
        g << 0.001 * x(0) - 0.01, 10.0 * x(1) - 10.0;
        return g;
    }
    Vec eval_ce(const Vec &x) const override {
        Vec c(1);
        c << x(1) + 1000.0 * x(0) * x(0);
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &lambda_e,
                      const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale * 0.001 + lambda_e(0) * 2000.0;
        h.insert(1, 1) = obj_scale * 10.0;
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &x) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 2);
        j.insert(0, 0) = 2000.0 * x(0);
        j.insert(0, 1) = 1.0;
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
        x << 0.0, 0.5;
        return x;
    }
};

// =========================================================================
// FIXTURE 3 -- test_sqp_solver.cpp's InconsistentBoundedModel, copied here
// because this file uses it for a DIFFERENT purpose: its restoration problem
// is the smallest case in the suite where the FEASIBILITY problem's start
// point is ALREADY its solution, which is the normal state of affairs when
// restoration is entered at an infeasible stationary point and is what
// the driver's zero-step short-circuit exists for.
//
//     min 1/2 ||x||^2  s.t.  cE(x) = x0 - 5 = 0,  0 <= x <= 1.
//
// x0 = 5 is outside the box, so no radius makes the linearization consistent
// and the NLP itself is infeasible.
// =========================================================================
class BoxBlockedEqualityModel : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }

    double eval_f(const Vec &x) const override { return 0.5 * x.squaredNorm(); }
    Vec eval_grad(const Vec &x) const override { return x; }
    Vec eval_ce(const Vec &x) const override {
        Vec c(1);
        c << x(0) - 5.0;
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale;
        h.insert(1, 1) = obj_scale;
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 2);
        j.insert(0, 0) = 1.0;
        j.makeCompressed();
        return j;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Zero(2);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Ones(2);
        return u;
    }
    Vec start_point() const override { return Vec::Constant(2, 0.5); }
};

// A model with a general INEQUALITY, used only to exercise the wrapper's
// inequality blocks (its si slacks, their Jacobian column and their share of
// the objective), which the two fixtures above never reach: min x0 s.t.
// cI = x0^2 + x1^2 - 4 <= 0, -3 <= x <= 3.
class CircleInequalityModel : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 0; }
    Index mi() const override { return 1; }

    double eval_f(const Vec &x) const override { return x(0); }
    Vec eval_grad(const Vec &) const override {
        Vec g(2);
        g << 1.0, 0.0;
        return g;
    }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override {
        Vec c(1);
        c << x(0) * x(0) + x(1) * x(1) - 4.0;
        return c;
    }
    SpMatRM eval_hess(const Vec &, double, const Vec &, const Vec &lambda_i) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = 2.0 * lambda_i(0);
        h.insert(1, 1) = 2.0 * lambda_i(0);
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &x) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 2);
        j.insert(0, 0) = 2.0 * x(0);
        j.insert(0, 1) = 2.0 * x(1);
        j.makeCompressed();
        return j;
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -3.0);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, 3.0);
        return u;
    }
    Vec start_point() const override { return Vec::Constant(2, 2.0); }
};

// --- Observers ------------------------------------------------------------

// Wraps the real FunnelStrategy and records what the driver did to it. The
// RESUME hook is the field this file exists to observe: a driver that resumed
// from restoration must have re-based the funnel exactly once, through
// resume_from_restoration and NOT through a second reset().
struct FunnelLog {
    std::vector<double> resets;  // h0 at each reset()
    std::vector<double> resumes; // h_restored at each resume_from_restoration()
    std::vector<double> width_after_resume;
    std::vector<double> width_before_resume; // the width each resume found
    std::vector<StepVerdict> verdict;
    Index judged = 0;
};

class RecordingFunnel final : public GlobalizationStrategy {
  public:
    explicit RecordingFunnel(FunnelLog *log) : log_(log) {}

    void reset(double h0) override {
        inner_.reset(h0);
        log_->resets.push_back(h0);
    }
    void resume_from_restoration(double h) override {
        log_->width_before_resume.push_back(inner_.width());
        inner_.resume_from_restoration(h);
        log_->resumes.push_back(h);
        log_->width_after_resume.push_back(inner_.width());
    }
    StepVerdict judge(const StepContext &ctx) override {
        const StepVerdict v = inner_.judge(ctx);
        ++log_->judged;
        log_->verdict.push_back(v);
        return v;
    }

  private:
    FunnelStrategy inner_;
    FunnelLog *log_;
};

void record_funnel_into(SqpOptions &opts, FunnelLog *log) {
    opts.advanced.make_strategy = [log]() -> std::unique_ptr<GlobalizationStrategy> {
        return std::make_unique<RecordingFunnel>(log);
    };
}

// THE SUBGRADIENT CERTIFICATE, recomputed from the MODEL at the returned
// point. This is the in-test check the brief asks for, and it deliberately
// does NOT call the driver's evaluate_kkt or the restoration wrapper: it reads
// only sqp_solver_types.h's documented claim about what a certified kInfeasible exit
// returns, and re-derives it from eval_ce/eval_ci/eval_jac_* directly.
//
//     stationarity = ||Je^T lambda_e + Ji^T lambda_i - z||inf   (NO grad f term
//                    -- that absence is what makes this a certificate of
//                    INFEASIBILITY rather than of optimality)
//     selector     = how far lambda_e leaves [-1,1] / lambda_i leaves [0,1]
//     sign_error   = how far lambda_e(i) is from sign(cE_i) on a VIOLATED row
//                    (and lambda_i(j) from 1 on a violated inequality)
struct SubgradientCertificate {
    double stationarity = 0.0;
    double selector = 0.0;
    double sign_error = 0.0;
    double h = 0.0;
};

SubgradientCertificate check_certificate(const NlpModel &model, const SqpResult &sol,
                                         double row_tol) {
    SubgradientCertificate c;
    Vec r = Vec::Zero(model.n());
    if (model.me() > 0) {
        r += Eigen::MatrixXd(model.eval_jac_e(sol.x)).transpose() *
             hven::detail::engine_rows(sol).lambda_e;
    }
    if (model.mi() > 0) {
        r += Eigen::MatrixXd(model.eval_jac_i(sol.x)).transpose() *
             hven::detail::engine_rows(sol).lambda_i;
    }
    r -= sol.z;
    c.stationarity = r.lpNorm<Eigen::Infinity>();

    if (model.me() > 0) {
        const Vec ce = model.eval_ce(sol.x);
        for (Index i = 0; i < model.me(); ++i) {
            c.h += std::abs(ce(i));
            c.selector =
                std::max(c.selector, std::abs(hven::detail::engine_rows(sol).lambda_e(i)) - 1.0);
            if (std::abs(ce(i)) > row_tol) {
                const double want = ce(i) > 0.0 ? 1.0 : -1.0;
                c.sign_error = std::max(
                    c.sign_error, std::abs(hven::detail::engine_rows(sol).lambda_e(i) - want));
            }
        }
    }
    if (model.mi() > 0) {
        const Vec ci = model.eval_ci(sol.x);
        for (Index j = 0; j < model.mi(); ++j) {
            c.h += std::max(0.0, ci(j));
            c.selector =
                std::max(c.selector, std::max(-hven::detail::engine_rows(sol).lambda_i(j),
                                              hven::detail::engine_rows(sol).lambda_i(j) - 1.0));
            if (ci(j) > row_tol) {
                c.sign_error = std::max(c.sign_error,
                                        std::abs(hven::detail::engine_rows(sol).lambda_i(j) - 1.0));
            }
        }
    }
    c.selector = std::max(0.0, c.selector);
    return c;
}

} // namespace

// =========================================================================
// RestorationModel -- the wrapper, away from the driver.
// =========================================================================

// THE EXACTNESS OF THE REFORMULATION, which everything else rests on: the
// start point is FEASIBLE for the wrapper and its objective is EXACTLY
// h(x_entry), and at any wrapper-feasible point the objective is an upper
// bound on h. Checked on a model with both constraint types.
TEST(RestorationModel, IsTheSmoothL1FeasibilityProblem) {
    CircleInequalityModel ineq;
    InfeasibleCircleLineModel eq;

    { // equalities only: n + 2*me variables, same me, no inequalities
        Vec x(2);
        x << 2.0, 2.0;
        const NlpEval ev = eval_nlp(eq, x);
        const RestorationModel r(eq, x, ev);
        EXPECT_EQ(r.n(), 2 + 2 * 2);
        EXPECT_EQ(r.me(), 2);
        EXPECT_EQ(r.mi(), 0);

        const Vec y0 = r.start_point();
        EXPECT_TRUE(r.original_x(y0).isApprox(x));
        // FEASIBLE BY CONSTRUCTION: cE(x) + sigma*(sp - sm) == 0 exactly.
        EXPECT_LT(r.eval_ce(y0).lpNorm<Eigen::Infinity>(), 1e-12);
        // AND ITS OBJECTIVE IS h(x): cE = (7, 2) at (2,2), so h = 9.
        EXPECT_DOUBLE_EQ(constraint_violation_l1(ev), 9.0);
        EXPECT_DOUBLE_EQ(r.eval_f(y0), 9.0);
        // The slacks are one-sided: a positive residual loads sm, not sp.
        for (Index k = 0; k < 2; ++k) {
            EXPECT_DOUBLE_EQ(y0(2 + k), 0.0) << "sp must be 0 where cE > 0";
            EXPECT_GT(y0(2 + 2 + k), 0.0) << "sm carries a positive violation";
        }
        // The x-block keeps the caller's bounds; the slacks are >= 0.
        for (Index i = 0; i < 2; ++i) {
            EXPECT_DOUBLE_EQ(r.lower()(i), eq.lower()(i));
            EXPECT_DOUBLE_EQ(r.upper()(i), eq.upper()(i));
        }
        for (Index k = 2; k < r.n(); ++k) {
            EXPECT_DOUBLE_EQ(r.lower()(k), 0.0);
            EXPECT_GT(r.upper()(k), 0.0);
        }
        // THE OBJECTIVE HAS NO x-BLOCK -- the property that makes a stationary
        // point of this problem a stationary point of h and not of a trade-off.
        const Vec g = r.eval_grad(y0);
        EXPECT_DOUBLE_EQ(g(0), 0.0);
        EXPECT_DOUBLE_EQ(g(1), 0.0);
        for (Index k = 2; k < r.n(); ++k) {
            EXPECT_GT(g(k), 0.0);
        }
    }
    { // inequalities only: one si per row, relaxed downward
        Vec x(2);
        x << 2.0, 2.0; // cI = 4 + 4 - 4 = 4 > 0
        const NlpEval ev = eval_nlp(ineq, x);
        const RestorationModel r(ineq, x, ev);
        EXPECT_EQ(r.n(), 2 + 1);
        EXPECT_EQ(r.me(), 0);
        EXPECT_EQ(r.mi(), 1);

        const Vec y0 = r.start_point();
        EXPECT_DOUBLE_EQ(constraint_violation_l1(ev), 4.0);
        EXPECT_DOUBLE_EQ(r.eval_f(y0), 4.0);
        // cI(x) - sigma*si == 0 at the start: the slack absorbs the whole
        // violation, so the row is satisfied (<= 0) exactly.
        EXPECT_LT(std::abs(r.eval_ci(y0)(0)), 1e-12);
        // An UNDER-satisfied slack leaves the row violated -- i.e. the
        // objective really does bound h from above rather than replacing it.
        Vec y = y0;
        y(2) *= 0.5;
        EXPECT_GT(r.eval_ci(y)(0), 0.0);
        EXPECT_LT(r.eval_f(y), 4.0) << "and the objective is smaller there, which is why the "
                                       "wrapper's own constraints are what keep it honest";
    }
}

// THE WRAPPER'S PATTERNS WITHOUT A MODEL CALL are the ones its evaluations return, in every form
// the wrapper takes; and a bridge that is given them lays the same structure over a model that
// throws where the lay evaluates.
TEST(RestorationModel, ItsPatternsFollowFromTheWrappedModelsOwn) {
    const auto same_pattern = [](const SpMatRM &a, const SpMatRM &b) {
        ASSERT_EQ(a.rows(), b.rows());
        ASSERT_EQ(a.cols(), b.cols());
        ASSERT_EQ(a.nonZeros(), b.nonZeros());
        for (Index i = 0; i < a.rows(); ++i) {
            SpMatRM::InnerIterator ib(b, i);
            for (SpMatRM::InnerIterator ia(a, i); ia; ++ia, ++ib) {
                ASSERT_TRUE(static_cast<bool>(ib));
                EXPECT_EQ(ia.col(), ib.col());
            }
        }
    };
    CircleInequalityModel ineq;
    InfeasibleCircleLineModel eq;
    Vec x(2);
    x << 2.0, 2.0;
    for (const NlpModel *m :
         {static_cast<const NlpModel *>(&eq), static_cast<const NlpModel *>(&ineq)}) {
        const NlpEval ev = eval_nlp(*m, x);
        const SpMatRM inner_hess = m->eval_hess(x, 1.0, Vec::Ones(m->me()), Vec::Ones(m->mi()));
        for (const bool regularized : {false, true}) {
            const RestorationModel r(*m, x, ev, regularized);
            const Vec y = r.start_point();
            SpMatRM hess, jac_e, jac_i;
            r.augment_patterns(inner_hess, ev.Je, ev.Ji, hess, jac_e, jac_i);
            same_pattern(hess, r.eval_hess(y, 1.0, Vec::Ones(r.me()), Vec::Ones(r.mi())));
            same_pattern(jac_e, r.eval_jac_e(y));
            same_pattern(jac_i, r.eval_jac_i(y));
        }
    }

    struct ThrowingHessian final : InfeasibleCircleLineModel {
        SpMatRM eval_hess(const Vec &, double, const Vec &, const Vec &) const override {
            throw EvaluationError("no second derivatives here");
        }
    };
    const ThrowingHessian throwing;
    const NlpEval ev = eval_nlp(eq, x);
    const auto clean = std::make_shared<const RestorationModel>(eq, x, ev);
    const auto faulty = std::make_shared<const RestorationModel>(throwing, x, ev);
    EXPECT_THROW(NlpModelAssembly{faulty}, EvaluationError);
    const NlpModelAssembly laid{clean};
    const NlpModelAssembly contained{faulty, hven::detail::kDefaultInfiniteBound,
                                     [&](SpMatRM &hess, SpMatRM &jac_e, SpMatRM &jac_i) {
                                         clean->augment_patterns(
                                             eq.eval_hess(x, 1.0, Vec::Ones(2), Vec(0)), ev.Je,
                                             ev.Ji, hess, jac_e, jac_i);
                                     }};
    EXPECT_EQ(contained.kkt_claim_rows(), laid.kkt_claim_rows());
    EXPECT_EQ(contained.kkt_claim_cols(), laid.kkt_claim_cols());
}

// THE PHASE'S OWN BEST ORDER, at its edges. A candidate wins only when it is
// feasible for the phase (its own measure at most feas_tol, the boundary included) AND its parent
// h is STRICTLY below the incumbent's; the phase's own feasibility never ranks, so an
// exactly-feasible point with a larger h loses (the entry-point defect); NaN never wins.
TEST(RestorationBestOrder, TheLowestParentHAmongPhaseFeasibleIteratesWins) {
    const double tol = 1e-6;
    using hven::detail::restoration_best_improves;
    EXPECT_TRUE(restoration_best_improves(0.0, 5.0, 10.0, tol));
    EXPECT_TRUE(restoration_best_improves(tol, 5.0, 10.0, tol)) << "the tolerance is inclusive";
    EXPECT_FALSE(restoration_best_improves(std::nextafter(tol, 1.0), 5.0, 10.0, tol))
        << "phase-infeasible never wins, however low its h";
    EXPECT_FALSE(restoration_best_improves(0.0, 10.0, 10.0, tol)) << "a tie keeps the incumbent";
    EXPECT_TRUE(restoration_best_improves(tol, std::nextafter(10.0, 0.0), 10.0, tol));
    EXPECT_FALSE(restoration_best_improves(0.0, 10.000015, 10.0, tol))
        << "an exactly phase-feasible point with a larger parent h loses";
    const double nan = std::numeric_limits<double>::quiet_NaN();
    EXPECT_FALSE(restoration_best_improves(nan, 1.0, 10.0, tol));
    EXPECT_FALSE(restoration_best_improves(0.0, nan, 10.0, tol));
    EXPECT_FALSE(restoration_best_improves(0.0, 1.0, nan, tol)) << "an unset incumbent";
    const double inf = std::numeric_limits<double>::infinity();
    EXPECT_TRUE(restoration_best_improves(0.0, 1.0, inf, tol));
    EXPECT_FALSE(restoration_best_improves(0.0, inf, inf, tol));
}

// ... and the parent h it ranks by, read off the wrapper's own row values with the slack terms
// taken back out: equal to h(x) at the start (where the wrapper is exactly feasible) and at a
// moved point, on both row kinds.
TEST(RestorationBestOrder, TheParentViolationIsTheWrappedModelsH) {
    CircleInequalityModel ineq;
    InfeasibleCircleLineModel eq;
    for (const NlpModel *m :
         {static_cast<const NlpModel *>(&eq), static_cast<const NlpModel *>(&ineq)}) {
        Vec x(2);
        x << 2.0, 2.0;
        const NlpEval ev = eval_nlp(*m, x);
        const RestorationModel r(*m, x, ev);
        Vec y = r.start_point();
        EXPECT_NEAR(r.original_violation_l1(y, r.eval_ce(y), r.eval_ci(y)),
                    constraint_violation_l1(ev), 1e-12);
        y(0) = 0.5; // move x; the slacks stay
        y(1) = -0.25;
        const NlpEval ev_moved = eval_nlp(*m, r.original_x(y));
        EXPECT_NEAR(r.original_violation_l1(y, r.eval_ce(y), r.eval_ci(y)),
                    constraint_violation_l1(ev_moved), 1e-12);
        EXPECT_THROW((void)r.original_violation_l1(Vec::Zero(1), r.eval_ce(y), r.eval_ci(y)),
                     std::invalid_argument);
    }
}

// ALL FOUR DERIVATIVE BLOCKS, against central differences -- the same
// transcription guard every model in tests/model/support/hs_problems.h passes
// (test_nlp_model.cpp), pointed at the wrapper. This is the check that the
// Jacobian's constant slack columns, the linear objective's gradient and the
// obj_scale = 0 Hessian pass-through are all what the header says they are.
TEST(RestorationModel, DerivativesMatchFiniteDifferences) {
    InfeasibleCircleLineModel eq;
    CircleInequalityModel ineq;
    // A MODEL WITH A NONZERO OBJECTIVE HESSIAN. Both models
    // above have LINEAR objectives, so hess(f) == 0 and the wrapper's
    // obj_scale = 0 pass-through was unobservable -- mutating it to 1.0
    // survived the whole suite. f = 1/2||x||^2 has hess(f) = I, which the
    // wrapper's own Lagrangian must NOT contain (its objective is the linear
    // slack sum), so the mutation now shows up as an I-sized discrepancy.
    BoxBlockedEqualityModel quad;

    Vec x(2);
    x << 2.0, 2.0;
    const RestorationModel re(eq, x, eval_nlp(eq, x));
    const RestorationModel ri(ineq, x, eval_nlp(ineq, x));
    Vec xq(2);
    xq << 0.5, 0.5; // inside the [0,1] box, off the diagonal of its own bounds
    const RestorationModel rq(quad, xq, eval_nlp(quad, xq));

    // Two points each, per the derivative checker's own convention: the start
    // point and a perturbed one (slacks moved off their bounds, x moved off
    // the diagonal, so no block is accidentally zero).
    for (const RestorationModel *r : {&re, &ri, &rq}) {
        Vec y = r->start_point();
        Vec y2 = y;
        for (Index k = 0; k < y2.size(); ++k) {
            y2(k) += 0.25 * static_cast<double>(k + 1);
        }
        const Vec le = Vec::Constant(r->me(), -0.4);
        const Vec li = Vec::Constant(r->mi(), 0.6);
        for (const Vec *at : {&y, &y2}) {
            EXPECT_TRUE(assert_gradient(*r, *at, 1e-7));
            EXPECT_TRUE(assert_jacobians(*r, *at, 1e-6));
            EXPECT_TRUE(assert_hessian(*r, *at, le, li, 1e-5));
        }
    }
}

// THE SIGMA SCALING, APPLIED AND PINNED: the constructed slack column is scaled
// to the JACOBIAN ROW IT JOINS, sigma = max(1, ||grad c_i||inf), so the two
// entries of an augmented row stay within an order of magnitude of each other
// at any constraint scale. The elastic tier's sigma-scaling work measured what happens when
// they do not (a unit column against a row of magnitude S loses the O(1)
// objective tie-break and the solve drifts off the true optimum) and named
// this construction as the next place to check.
//
// Asserted at three scales on the SAME geometry, reading the wrapper's own
// Jacobian rather than an outcome, so the property is pinned where it lives.
TEST(RestorationModel, ScalesSlackColumnsToTheirJacobianRow) {
    for (const double s : {1.0, 1e4, 1e8}) {
        SCOPED_TRACE(fmt::format("scale {:g}", s));
        // grad cI = 2*s*x at x = (s, 0) is (2*s^2, 0) -- an arbitrary row scale
        // without touching the model's own class.
        CircleInequalityModel model;
        Vec x(2);
        x << 1.0, 0.5 * s; // ||grad cI||inf = max(2, s) = s for s >= 2
        const NlpEval ev = eval_nlp(model, x);
        const RestorationModel r(model, x, ev);

        const double row_max = std::max(2.0, s);
        const double sigma = std::max(1.0, row_max);
        ASSERT_EQ(r.slack_scale_i().size(), 1);
        EXPECT_DOUBLE_EQ(r.slack_scale_i()(0), sigma);

        // The augmented row is [ 2x0, 2x1, -sigma ]: the constructed entry is
        // within a factor of 1 of the row's largest Jacobian entry, by
        // construction, at every scale.
        const Eigen::MatrixXd J = Eigen::MatrixXd(r.eval_jac_i(r.start_point()));
        ASSERT_EQ(J.cols(), 3);
        EXPECT_DOUBLE_EQ(J(0, 2), -sigma);
        EXPECT_LE(std::abs(J(0, 2)), row_max) << "a column must never be scaled UP";
        EXPECT_GE(std::abs(J(0, 2)) * row_max, 1.0);

        // AND THE OBJECTIVE STILL PRICES THE ACTUAL VIOLATION, which is what
        // keeps h -- not some rescaled surrogate -- the thing being minimized:
        // the slack VARIABLE is the violation in units of sigma, the objective
        // COEFFICIENT is sigma, so the product is the violation itself. Read at
        // the START's x, which is the entry clamped into [-3, 3] (the clamped
        // start: x1 = 0.5 s is outside for s >= 1e4); the sigmas stay the entry's.
        const Vec xs = r.original_x(r.start_point());
        EXPECT_DOUBLE_EQ(r.eval_f(r.start_point()), constraint_violation_l1(eval_nlp(model, xs)));
    }
}

// QC-1 -- A SLACK'S BOUND ACTIVITY IS READ IN ITS OWN UNITS. One steep linear row,
// c(x) = 100 (x0 - x1), entered at x = (2.5e-7, 0): the row misses by 2.5e-5, sigma = 100,
// and the wrapper's start puts sm = 2.5e-7 -- inside feas_tol of its zero bound but outside
// feas_tol / sigma. The scalar tolerance reads that slack as bound-active, `z` absorbs its
// objective coefficient and the wrapper's stationarity is 0 at zero multipliers: the
// sub-solve's major-0 "convergence" behind ACOPR57's false certificate. The per-variable
// tolerance the driver hands its sub-driver reads it free, and the unpriced coefficient
// sigma is the stationarity.
class SteepRowModel final : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return x(0) * x(0) + x(1) * x(1); }
    Vec eval_grad(const Vec &x) const override { return 2.0 * x; }
    Vec eval_ce(const Vec &x) const override { return Vec::Constant(1, 100.0 * (x(0) - x(1))); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = 2.0 * obj_scale;
        h.insert(1, 1) = 2.0 * obj_scale;
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 2);
        j.insert(0, 0) = 100.0;
        j.insert(0, 1) = -100.0;
        j.makeCompressed();
        return j;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -10.0);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, 10.0);
        return u;
    }
    Vec start_point() const override { return Vec::Zero(2); }
};

TEST(RestorationModel, BoundActivityIsTheViolationToleranceInEachSlacksUnits) {
    constexpr double kTol = 1e-6;
    SteepRowModel model;
    Vec x(2);
    x << 2.5e-7, 0.0;
    const RestorationModel r(model, x, eval_nlp(model, x));
    ASSERT_EQ(r.n(), 4); // (x0, x1, sp, sm)
    ASSERT_DOUBLE_EQ(r.slack_scale_e()(0), 100.0);

    const Vec t = r.bound_activity_tolerance(kTol);
    ASSERT_EQ(t.size(), r.n());
    EXPECT_EQ(t(0), kTol);
    EXPECT_EQ(t(1), kTol);
    EXPECT_EQ(t(2), kTol / 100.0);
    EXPECT_EQ(t(3), kTol / 100.0);

    const Vec y = r.start_point();
    ASSERT_EQ(y(2), 0.0);
    ASSERT_NEAR(y(3), 2.5e-7, 1e-20);
    const NlpEval ev = eval_nlp(r, y);
    const Vec le = Vec::Zero(1);
    const Vec li = Vec(0);
    const SqpKkt scalar =
        detail::evaluate_kkt_over(r.n(), r.me(), r.mi(), r.lower(), r.upper(), ev, y, le, li, kTol);
    const SqpKkt per =
        detail::evaluate_kkt_over(r.n(), r.me(), r.mi(), r.lower(), r.upper(), ev, y, le, li, t);
    EXPECT_EQ(scalar.stationarity, 0.0) << "the defect: sm reads bound-active, z absorbs sigma";
    EXPECT_EQ(scalar.z(3), 100.0);
    EXPECT_EQ(per.stationarity, 100.0) << "sm is free, so its coefficient sigma is unpriced";
    EXPECT_EQ(per.z(3), 0.0);
    EXPECT_EQ(per.z(2), 100.0) << "sp, at its bound exactly, is active under both";

    // AT A CONSTANT VECTOR THE TWO OVERLOADS ARE ONE MEASUREMENT, field for field.
    const SqpKkt same = detail::evaluate_kkt_over(r.n(), r.me(), r.mi(), r.lower(), r.upper(), ev,
                                                  y, le, li, Vec::Constant(r.n(), kTol));
    EXPECT_EQ(same.stationarity, scalar.stationarity);
    EXPECT_EQ(same.feasibility, scalar.feasibility);
    EXPECT_EQ(same.complementarity, scalar.complementarity);
    EXPECT_EQ(same.z, scalar.z);
    EXPECT_EQ(same.grad_lag, scalar.grad_lag);

    // A MIS-SIZED TOLERANCE IS REFUSED AT THE BOUNDARY, not read past its end.
    EXPECT_THROW(detail::evaluate_kkt_over(r.n(), r.me(), r.mi(), r.lower(), r.upper(), ev, y, le,
                                           li, Vec::Constant(r.n() - 1, kTol)),
                 std::invalid_argument);
}

// A model with BOTH row kinds and different row scales: cE = 10 x0 - 1 (sigma_e = 10),
// cI = 3 x1 - 1 (sigma_i = 3), n = 2, me = mi = 1, wide box.
class MixedScaleRowsModel final : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 1; }
    double eval_f(const Vec &x) const override { return x.squaredNorm(); }
    Vec eval_grad(const Vec &x) const override { return 2.0 * x; }
    Vec eval_ce(const Vec &x) const override {
        Vec c(1);
        c << 10.0 * x(0) - 1.0;
        return c;
    }
    Vec eval_ci(const Vec &x) const override {
        Vec c(1);
        c << 3.0 * x(1) - 1.0;
        return c;
    }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = 2.0 * obj_scale;
        h.insert(1, 1) = 2.0 * obj_scale;
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 2);
        j.insert(0, 0) = 10.0;
        j.makeCompressed();
        return j;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 2);
        j.insert(0, 1) = 3.0;
        j.makeCompressed();
        return j;
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -10.0);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, 10.0);
        return u;
    }
    Vec start_point() const override { return Vec::Zero(2); }
};

// THE MIXED CASE (me >= 1 AND mi >= 1): every sp, sm and si slot carries tol over ITS row's
// sigma, at the indices the wrapper's layout (x, sp, sm, si) gives. With sigma_e != sigma_i an
// index slip anywhere in bound_activity_tolerance (e.g. si written at nx + me + j, which is the
// sm block) puts the wrong sigma in a slot and fails here.
TEST(RestorationModel, BoundActivityToleranceReachesEverySlackSlotWithBothRowKinds) {
    constexpr double kTol = 1e-6;
    MixedScaleRowsModel model;
    Vec x(2);
    x << 0.0, 0.0;
    const RestorationModel r(model, x, eval_nlp(model, x));
    ASSERT_EQ(r.me(), 1);
    ASSERT_EQ(r.mi(), 1);
    ASSERT_EQ(r.n(), 5); // (x0, x1, sp, sm, si)
    const double se = r.slack_scale_e()(0);
    const double si_scale = r.slack_scale_i()(0);
    ASSERT_EQ(se, 10.0);
    ASSERT_EQ(si_scale, 3.0);

    const Index nx = model.n();
    const Index sp = nx, sm = nx + r.me(), si = nx + 2 * r.me();
    ASSERT_EQ(r.original_x(r.start_point()).size(), nx);
    ASSERT_EQ(r.start_point().size(), r.n());

    const Vec t = r.bound_activity_tolerance(kTol);
    ASSERT_EQ(t.size(), r.n());
    EXPECT_EQ(t(0), kTol);
    EXPECT_EQ(t(1), kTol);
    EXPECT_EQ(t(sp), kTol / se);
    EXPECT_EQ(t(sm), kTol / se);
    EXPECT_EQ(t(si), kTol / si_scale);
}

// =========================================================================
// SqpSolverRestoration -- the phase.
// =========================================================================

// TEST (a). A PROVABLY INFEASIBLE NLP is CERTIFIED: the driver returns
// kInfeasible in bounded iterations, at a point the test independently
// verifies to be a stationary point of h.
//
// THE MEASURED TRAJECTORY from (2, 2) in border mode, which is the whole
// mechanism in three rows: the linearization is inconsistent on the diagonal
// (grad cE1 = (4,4) is parallel to grad cE2 = (1,1) with incompatible
// right-hand sides), so the ELASTIC TIER fires on every major; two elastic
// steps are h-reducing and are accepted (h: 9 -> 1.78 -> 1); at (1,1) the
// relaxation is open at rho_max, nothing reduces the linearized violation and
// the model promises no objective decrease -- the tier is EXHAUSTED, which is
// KLV Algorithm 5's authoritative trigger -- and the restoration phase runs.
// It converges in 4 majors to (1/sqrt(2), 1/sqrt(2)).
//
// THE TWO ALGEBRA MODES REACH THE SAME VERDICT BY DIFFERENT ROUTES AND AT
// VERY DIFFERENT COST, and a review correction fixed this note, which used to
// claim more invariance than the measurements support. In REFACTORIZE mode the
// elastic solve at (1,1) comes back marginally USABLE rather than exhausted,
// so the tier never signals and the solve instead grinds the radius down to
// the FLOOR (60 majors), which raises the request through the radius floor, the other
// authoritative trigger.
//
// THE INVARIANCE IS CONDITIONAL ON THE BUDGET, and that is the part the
// earlier text got wrong. Measured, max_iter swept:
//
//     max_iter     border                    refactorize
//     10..60       kInfeasible, 3 + 4        kIterationLimit, max_iter + 0
//     >= 65        kInfeasible, 3 + 4        kInfeasible, 60 + 5
//
// i.e. below 65 the two modes return DIFFERENT STATUSES -- refactorize never
// reaches restoration at all and reports a budget outcome. Above it, the
// certificate is identical: same point to 6 digits, same multipliers, same h.
// So the verdict is a property of the problem GIVEN ENOUGH BUDGET, and the
// budget it needs is mode-dependent by a factor of nine on this fixture. The
// route difference is in the elastic tier's borderline usability test, not in
// the restoration mechanism; the STATUS divergence under budget is
// carried to the HS battery (test_hs_battery.cpp).
//
// THE FIXTURE THEREFORE RUNS AT max_iter = 200, set explicitly: the
// refactorize path needs 65, and a run at a limit of 100 would sit one
// regression away from flipping status rather than failing an assertion. The
// margin is explicit here instead of implicit in the default.
TEST(SqpSolverRestoration, InfeasibleNlpCertifies) {
    for (const auto algebra :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        SCOPED_TRACE(algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize");
        InfeasibleCircleLineModel model;
        SqpOptions opts = with_sqp_walk();
        opts.common.max_iterations = 200; // observed need: 7 (border), 65 (refactorize)
        opts.qp.working_set_algebra = algebra;
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

        EXPECT_EQ(sol.status, SolveStatus::kInfeasible);
        EXPECT_TRUE(hven::test_support::stationary_and_unproved(sol))
            << "the status alone does not say whether the first-order test passed";
        EXPECT_GE(sol.counters.restoration_iters, 1) << "the phase must have RUN, not been skipped";
        // BOUNDED, and bounded by the VERDICT rather than by the budget: the
        // solve stops because the feasibility problem converged, with majors
        // to spare on both phases (observed 3 + 4 in border mode, 60 + 5 in
        // refactorize -- see the note above). The margin is asserted as a
        // FACTOR, not as "one less than the budget", so that a regression that
        // merely doubles the cost fails here instead of silently flipping the
        // status to kIterationLimit.
        EXPECT_LT((sol.counters.major_iters + sol.counters.restoration_iters) * 2,
                  opts.common.max_iterations)
            << "observed 7 (border) and 65 (refactorize) against a budget of "
            << opts.common.max_iterations;
        EXPECT_LE(sol.counters.restoration_iters, 20)
            << "the feasibility problem is small and must not be where the budget goes";

        // THE POINT: the h-minimizer derived in the fixture comment.
        const double t = 1.0 / std::sqrt(2.0);
        EXPECT_NEAR(sol.x(0), t, 1e-5);
        EXPECT_NEAR(sol.x(1), t, 1e-5);

        // THE CERTIFICATE, recomputed from the model (see check_certificate).
        // Its four parts together say: 0 is a subgradient of h at the returned
        // point, and h there is above the feasibility tolerance -- which is
        // exactly the Byrd-Curtis-Nocedal infeasible-stationary-point verdict.
        const SubgradientCertificate c = check_certificate(model, sol, opts.common.feasibility_tol);
        EXPECT_NEAR(c.h, 2.0 - std::sqrt(2.0), 1e-6);
        EXPECT_GT(c.h, opts.common.feasibility_tol)
            << "a certificate of infeasibility at a FEASIBLE point "
               "would be a contradiction, not a certificate";
        EXPECT_LE(c.stationarity, opts.common.optimality_tol)
            << "0 must be a subgradient of h here";
        EXPECT_LE(c.selector, 1e-9) << "the multipliers must be admissible selectors";
        EXPECT_LE(c.sign_error, 1e-5) << "a VIOLATED row's selector is pinned to its sign";
        // And the selector on the exactly-satisfied circle row is the interior
        // value the hand derivation predicts -- the part of the certificate
        // that could not have come out right by accident. (It is interior by a
        // wide margin, |lambda_e(0)| = 0.707 against the bound of 1, so this
        // is a genuine interior selector and not a saturated one.)
        EXPECT_NEAR(hven::detail::engine_rows(sol).lambda_e(0), t, 1e-5);
        EXPECT_NEAR(hven::detail::engine_rows(sol).lambda_e(1), -1.0, 1e-5);

        ::testing::Test::RecordProperty(
            "certificate",
            fmt::format("h={:.10g} stat={:.3g} le=({:.10g},{:.10g}) majors={}+{}", c.h,
                        c.stationarity, hven::detail::engine_rows(sol).lambda_e(0),
                        hven::detail::engine_rows(sol).lambda_e(1), sol.counters.major_iters,
                        sol.counters.restoration_iters));
    }
}

// THE MECHANISM BEHIND THE ALGEBRA-MODE STATUS DIVERGENCE
// THE TEST ABOVE DOCUMENTS, characterized and found BENIGN. The HS battery's close-out
// carried it forward as "genuinely a distinct mechanism, still unexplained at
// depth" (docs/notes/2026-07-29-phase-3-close-carries.md); the analysis is
// section 4 of docs/notes/2026-07-31-schur-cap-policy.md and this test is its
// evidence, kept executable rather than quoted.
//
// WHAT DIVERGES. Under a budget below 65, border mode certifies kInfeasible in
// 3 + 4 majors and refactorize mode reports kIterationLimit (it needs 60 + 5). The
// trajectories part company at MAJOR 1, and not by rounding: the elastic step
// there has |p|inf = 0.125 in border mode and 0.365 in refactorize mode.
//
// WHY IT IS NOT A DIVERGENCE IN THE ANSWER. At that major the elastic
// relaxation is still open, so elastic_project zeroes the multipliers
// (sqp_solver.h's MULTIPLIERS ARE NOT CARRIED OUT OF AN OPEN RELAXATION); this
// model's Lagrangian Hessian is 2*lambda_e(0)*I, so with lambda_e == 0 the
// SUBPROBLEM HESSIAN IS IDENTICALLY ZERO and the subproblem is a LINEAR
// PROGRAM. Its optimal set is a face, not a point: both modes land on the SAME
// face -- both iterates satisfy x0 + x1 = 2 exactly and give the same f -- and
// each returns a different, equally optimal point of it. Which point comes
// back selects which trajectory follows, and only a budget turns that into a
// status difference.
//
// THE FACE IS A NUMERICAL OBJECT, NOT AN EXACT ONE. The engine does not solve
// the model's H; it solves H + primal_delta*I (1e-8 at the defaults), which is
// formally strictly convex and so has a unique optimum. The precise statement
// is therefore: the MODEL subproblem's optimal set is a face, and the
// regularized problem selects a point on it that is determined only at O(delta)
// -- a 1e-8 curvature spread across an O(1) face is settled by whatever the
// linear algebra does in its last digits, which is why the two modes landed 0.24
// apart while agreeing on the objective to 1e-15 when this was written, and land
// on one point of the face, to 2e-15, in a build without fast-math. So the
// separation of the two modes is no property to assert: part (a) shows the face
// is not a point by solving such a subproblem from two starts, and part (b)
// holds the two modes to the FACE (x0 + x1 = 2 is a CONSTRAINT-side identity,
// not a curvature one), not to a point of it.
//
// SO THE EQUIVALENCE ORACLE IS NOT BROKEN. walk_engine.h scopes the
// border/refactorize equivalence claim to CONVEX H; H == 0 is convex but not
// strictly convex, so it delivers a common optimal VALUE and not a common
// optimal POINT. qp_types.h's QpWorkingSetAlgebra note carries that caveat
// explicitly since this task.
//
// AND IT IS NOT A MODE RANKING. Border mode's 3-major certification is a
// property of the EXACTLY SYMMETRIC start (2, 2), where grad cE1 = 2x*(1,1) is
// parallel to grad cE2 = (1,1) and the whole trajectory stays on the diagonal.
// Perturbing the start by 1e-6 destroys it: measured majors for
// (2, 1.999999) / (2, 1.99) / (2, 1.9) / (2, 1.5) are 61/47/44/47 in border
// mode and 46/43/57/44 in refactorize, i.e. both modes grind and neither wins.
// Every one of those eight runs returns kInfeasible at the same certified
// point (0.707107, 0.707107).
TEST(SqpSolverRestoration, AlgebraModeDivergenceIsANonUniqueSubproblemOptimum) {
    // (a) MANY OPTIMAL POINTS, ONE OPTIMAL VALUE. The subproblem of the open relaxation in its
    // plainest form: min x0 + x1 on x0 + x1 = 2, H = 0. The proximal term is centred on the
    // iterate, so a walk that starts on the face stays where it starts: two starts, two certified
    // answers a unit apart, one objective, in either algebra.
    for (const auto algebra :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        SCOPED_TRACE(algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize");
        hven::detail::QpProblem qp;
        qp.H = SpMatRM(2, 2);
        qp.g = Vec::Ones(2);
        qp.Ae = SpMatRM(1, 2);
        qp.Ae.insert(0, 0) = 1.0;
        qp.Ae.insert(0, 1) = 1.0;
        qp.Ae.makeCompressed();
        qp.be = Vec::Constant(1, 2.0);
        qp.Ai = SpMatRM(0, 2);
        qp.bi = Vec(0);
        qp.lower = Vec::Zero(2);
        qp.upper = Vec::Constant(2, 3.0);
        QpOptions options;
        options.working_set_algebra = algebra;
        std::vector<Vec> answers;
        for (const double x0 : {0.5, 1.5}) {
            hven::detail::QpSolution start;
            start.x = Vec(2);
            start.x << x0, 2.0 - x0;
            start.lambda_e = Vec::Zero(1);
            start.lambda_i = Vec(0);
            start.z = Vec::Zero(2);
            start.bound_state.assign(2, BoundState::kFree);
            const hven::detail::QpSolution answer =
                hven::detail::QpEngine(options, 0, hven::linear::DensePolicy::kNever,
                                       hven::detail::QpExperimental{})
                    .solve(qp, start);
            EXPECT_EQ(answer.status, QpStatus::kOptimal);
            EXPECT_NEAR(answer.x.sum(), 2.0, 1e-9) << "on the face, so the objective is 2";
            answers.push_back(answer.x);
        }
        EXPECT_GT((answers[0] - answers[1]).lpNorm<Eigen::Infinity>(), 0.5)
            << "two different optimal points of one subproblem";
    }

    // (b) THE DRIVER'S ITERATE LIES ON THAT FACE. Stop both modes after the major where they part
    // company and read the iterate each landed on.
    Vec x_border(2), x_refac(2);
    for (const auto algebra :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        InfeasibleCircleLineModel model;
        SqpOptions opts = with_sqp_walk();
        opts.linear.dense_policy = hven::linear::DensePolicy::kNever; // dense-default flip
        // The fixture's inconsistency is a dependent row pair; the equality basis removes it.
        opts.advanced.equality_basis = false;
        // The two algebras' different points on the face belong to the walk without the
        // independent working set; with it both land on
        // x0 + x1 = 2.25, the same point.
        opts.qp.independent_working_set = false;
        opts.common.max_iterations = 2;
        opts.qp.working_set_algebra = algebra;
        // The restoration-route fixtures on this family pin the route from before the
        // failed-subproblem step, so that step is off (see
        // SqpSolverRestorationSeed.TheFailedStepKeepsTheCertifiedAnswer for the default).
        opts.advanced.qp_failure_step = false;
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
#if HVEN_TEST_ROUTE_REFERENCE
        // The multipliers the NEXT subproblem would be built from are zero,
        // which is what makes that subproblem's Hessian 2*lambda_e(0)*I == 0
        // and its optimum a face rather than a point.
        EXPECT_EQ(hven::detail::engine_rows(sol).lambda_e(0), 0.0)
            << "an open elastic relaxation carries no multipliers";
#else
        // Off the reference build the cap can land mid-restoration (origin divergence D14:
        // the first elastic subproblem may exit with a zero step and route into the phase),
        // where lambda_e(0) is a restoration-phase multiplier. The structural reading: it is
        // exactly 0 (open relaxation) or the phase ran. No per-backend float is committed.
        hven::test_support::record_off_reference_route(
            std::string("algebra_divergence_lambda_e0_") +
                (algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize"),
            fmt::format("lambda_e0={:.17g} restoration_entries={}",
                        hven::detail::engine_rows(sol).lambda_e(0),
                        sol.counters.restoration_entries));
        EXPECT_TRUE(hven::detail::engine_rows(sol).lambda_e(0) == 0.0 ||
                    sol.counters.restoration_entries >= 1)
            << "lambda_e(0) is neither the open relaxation's 0 nor a restoration multiplier";
#endif
        (algebra == QpWorkingSetAlgebra::kSchurBorder ? x_border : x_refac) = sol.x;
    }

    // Each iterate lies on the open-relaxation face x0 + x1 = 2 or, when the cap lands
    // mid-restoration (a build with fast-math does that in border mode, at (1.125, 1.125)), on the
    // diagonal x0 = x1, the symmetric path of the phase. Which point of the face each algebra
    // returns is the engines' last-digit choice and is recorded, not asserted.
    hven::test_support::record_off_reference_route(
        "algebra_divergence_iterates",
        fmt::format("border=({:.17g},{:.17g}) refactorize=({:.17g},{:.17g})", x_border(0),
                    x_border(1), x_refac(0), x_refac(1)));
    // The diagonal disjunct is 1e-8, not 1e-12: the recorded D14 mid-restoration point sat
    // 6.2e-10 off the diagonal (1.50000000031, 1.49999999969), a structural near-diagonal.
    for (const Vec *x : {&x_border, &x_refac}) {
        EXPECT_TRUE(std::abs((*x)(0) + (*x)(1) - 2.0) <= 1e-12 ||
                    std::abs((*x)(0) - (*x)(1)) <= 1e-8)
            << "iterate (" << (*x)(0) << ", " << (*x)(1)
            << ") is on neither the face nor the diagonal";
    }

    // (c) FRAGILITY. Break the start's symmetry by 1e-6 and border mode loses
    // its cheap certification, while BOTH modes still return the same
    // certified point -- so the divergence is a property of this start, not a
    // property of either algebra mode.
    for (const auto algebra :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        SCOPED_TRACE(algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize");
        InfeasibleCircleLineModel model(2.0, 1.999999);
        SqpOptions opts = with_sqp_walk();
        opts.linear.dense_policy = hven::linear::DensePolicy::kNever; // dense-default flip
        // The fixture's inconsistency is a dependent row pair; the equality basis removes it.
        opts.advanced.equality_basis = false;
        opts.common.max_iterations = 200;
        opts.qp.working_set_algebra = algebra;
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
        EXPECT_EQ(sol.status, SolveStatus::kInfeasible);
        EXPECT_TRUE(hven::test_support::stationary_and_unproved(sol));
        const double t = 1.0 / std::sqrt(2.0);
        EXPECT_NEAR(sol.x(0), t, 1e-5);
        EXPECT_NEAR(sol.x(1), t, 1e-5);
        EXPECT_GT(sol.counters.major_iters, 10)
            << "the symmetric start's 3-major certification must not survive a "
               "1e-6 perturbation; if it does, this fixture is no longer the "
               "knife-edge the analysis says it is";
    }
}

// TEST (b). A FEASIBLE NLP whose start stalls the funnel is RECOVERED: the
// phase runs, the main loop resumes from the restored point and converges to
// the fixture's hand-derived optimum.
//
// THE OBSERVABLE MECHANISM, all four parts asserted rather than inferred from
// the status: restoration was entered, the funnel was RE-BASED (once, through
// resume_from_restoration and not through a second reset), the radius was
// restarted at the documented fraction of trust_region_initial, and the trial that raised
// the request was the fifth consecutive rejection at the start point -- i.e.
// the funnel's own signature, at the re-derived gate.
TEST(SqpSolverRestoration, RestorationRecoversAndResumes) {
    for (const auto algebra :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        SCOPED_TRACE(algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize");
        StalledValleyModel model;
        SqpOptions opts = with_sqp_walk();
        opts.trust_region_initial = 8.0; // the radius schedule in the fixture comment
        opts.common.max_iterations = 60;
        opts.qp.working_set_algebra = algebra;
        FunnelLog log;
        record_funnel_into(opts, &log);

        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

        ASSERT_EQ(sol.status, SolveStatus::kOptimal);
        EXPECT_FALSE(sol.infeasibility_certified) << "a RECOVERED solve certifies nothing";
        EXPECT_GE(sol.counters.restoration_iters, 1);

        // THE OPTIMUM, hand-derived in the fixture comment.
        EXPECT_NEAR(sol.x(0), 4.99999975e-7, 1e-11);
        EXPECT_NEAR(sol.x(1), -2.49999975e-10, 1e-13);
        EXPECT_NEAR(sol.f, -2.5e-9, 1e-11);
        EXPECT_NEAR(hven::detail::engine_rows(sol).lambda_e(0), 10.0, 1e-6);
        EXPECT_LE(
            std::max(sol.history.back().stationarity_caller, sol.history.back().feasibility_caller),
            opts.common.optimality_tol);

        // THE STALL, and that it is the FUNNEL's signature that broke it: five
        // consecutive rejections at the start point (rejections 0..4, the
        // fifth trial being the first at which conjunct (e) can hold), the
        // fifth carrying the kRestore verdict.
        ASSERT_GE(sol.history.size(), 6u);
        for (std::size_t k = 0; k < 5; ++k) {
            SCOPED_TRACE(fmt::format("trial {}", k));
            EXPECT_DOUBLE_EQ(sol.history[k].f.value(), sol.history[0].f.value())
                << "the iterate must not move";
            EXPECT_DOUBLE_EQ(sol.history[k].sqp->trust_radius, 8.0 / std::pow(2.0, k));
        }
        // 12b-2: trial k is on record k + 1; trial 4's restoration request is on the
        // hand-back record 5 (the phase resumed).
        for (std::size_t k = 0; k < 4; ++k) {
            EXPECT_EQ(sol.history[k + 1].sqp->verdict,
                      std::optional<StepVerdict>(StepVerdict::kReject))
                << "trial " << k;
        }
        EXPECT_EQ(sol.history[5].sqp->verdict, std::optional<StepVerdict>(StepVerdict::kRestore))
            << "exactly kRestoreMinRejections rejections precede the request";
        EXPECT_FALSE(sol.history[5].sqp->elastic.value_or(true))
            << "this is the funnel's own signature, not the elastic tier's exhaustion";

        // THE FUNNEL WAS RE-BASED, NOT RE-INITIALIZED. reset() ran once (at the
        // start point, h0 = 0.5); the resume ran once, at a point whose h is
        // below feas_tol; and Eq. (13) took the width DOWN from 100 to
        // 0.5*h + 0.5*100, i.e. essentially halved it. A driver that called
        // reset(h_restored) instead would have put it back to
        // max(100, 1.25*h) = 100.
        ASSERT_EQ(log.resets.size(), 1u);
        EXPECT_DOUBLE_EQ(log.resets[0], 0.5);
        ASSERT_EQ(log.resumes.size(), 1u);
        EXPECT_LE(log.resumes[0], opts.common.feasibility_tol);
        ASSERT_EQ(log.width_after_resume.size(), 1u);
        EXPECT_NEAR(log.width_after_resume[0], 50.0, 1e-9)
            << "Eq. (13) at h ~ 0: tau_+ = 0.5*h + 0.5*100";

        // THE RADIUS RESTARTED AT THE DOCUMENTED FRACTION of trust_region_initial, at the
        // first row after the request.
        EXPECT_DOUBLE_EQ(sol.history[5].sqp->trust_radius,
                         kRestoreRadiusFactor * opts.trust_region_initial);
        // And the restored iterate really is a different (feasible) point.
        EXPECT_LE(sol.history[5].sqp->violation_l1, opts.common.feasibility_tol);
        EXPECT_GT(sol.history[4].sqp->violation_l1, opts.common.feasibility_tol);

        ::testing::Test::RecordProperty(
            "recovery",
            fmt::format("majors={} restoration={} accepted={} f={:.10g}", sol.counters.major_iters,
                        sol.counters.restoration_iters, sol.counters.steps_accepted, sol.f));
    }
}

// TEST (c). The phase is INERT on every problem that does not need it. Same
// fixture set and same options as SqpSolverElastic.ElasticIsIdleOnCleanProblems
// (test_sqp_solver.cpp), which is the sibling claim for the tier below it.
TEST(SqpSolverRestoration, RestorationIsIdleOnCleanProblems) {
    struct Case {
        int number;
        SqpOptions opts;
    };
    std::vector<Case> cases;
    {
        SqpOptions o;
        o.common.max_iterations = 60;
        cases.push_back({1, o});
        cases.push_back({3, o});
    }
    {
        SqpOptions o;
        cases.push_back({5, o});
        cases.push_back({6, o});
        cases.push_back({76, o});
    }
    {
        SqpOptions o;
        o.trust_region_initial = 10.0;
        o.common.optimality_tol = 1e-8;
        o.common.feasibility_tol = 1e-8;
        cases.push_back({7, o});
    }

    for (const Case &c : cases) {
        SCOPED_TRACE(fmt::format("HS{}", c.number));
        const HsProblem p = make_hs(c.number);
        FunnelLog log;
        SqpOptions opts = c.opts;
        record_funnel_into(opts, &log);
        SqpSolver driver(with_sqp_walk(opts));
        const SqpResult sol =
            driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
        EXPECT_EQ(sol.status, SolveStatus::kOptimal);
        EXPECT_FALSE(sol.infeasibility_certified);
        EXPECT_EQ(sol.counters.restoration_iters, 0);
        EXPECT_TRUE(log.resumes.empty()) << "the funnel must not be re-based on a clean solve";
        EXPECT_EQ(log.resets.size(), 1u);
        EXPECT_EQ(std::count_if(sol.history.begin(), sol.history.end(),
                                [](const IterationRecord &h) {
                                    return h.sqp->verdict.value_or(hven::StepVerdict::kReject) ==
                                           StepVerdict::kRestore;
                                }),
                  0);
    }
}

// ONE RESTORATION PER SOLVE, and what the second request reports. The fixture
// is test_sqp_solver.cpp's SecondOrderInfeasibleModel geometry with the
// ORIGINAL unbounded-along-the-manifold objective -- i.e. this file's
// StalledValleyModel with the +5 x1^2 term removed -- which is precisely the
// case the cap exists for: restoration recovers a feasible point, the
// optimality phase walks back out to a second stall, and a driver without a cap
// would alternate. See sqp_solver.h's ONE RESTORATION PER SOLVE paragraph for
// why the cap is set at one and what would relax it.
namespace {
class RunawayValleyModel : public StalledValleyModel {
  public:
    double eval_f(const Vec &x) const override {
        return -10.0 * x(1) - 0.01 * x(0) + 0.0005 * (x(0) * x(0) + x(1) * x(1));
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(2);
        g << 0.001 * x(0) - 0.01, 0.001 * x(1) - 10.0;
        return g;
    }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &lambda_e,
                      const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale * 0.001 + lambda_e(0) * 2000.0;
        h.insert(1, 1) = obj_scale * 0.001;
        h.makeCompressed();
        return h;
    }
};
} // namespace

TEST(SqpSolverRestoration, SecondRequestIsCappedAndReported) {
    RunawayValleyModel model;
    SqpOptions opts = with_sqp_walk();
    opts.trust_region_initial = 8.0;
    opts.common.max_iterations = 60;
    // THE ONCE-PER-SOLVE RULE, which this test pins, is `max_restoration_entries = 1`
    // since the entry cap became an option (SqpSolverRestorationEntries covers the cap above one).
    opts.advanced.max_restoration_entries = 1;
    FunnelLog log;
    record_funnel_into(opts, &log);
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    // The first request is serviced and the solve genuinely resumes...
    EXPECT_EQ(log.resumes.size(), 1u);
    EXPECT_GE(sol.counters.restoration_iters, 1);
    EXPECT_GT(sol.counters.steps_accepted, 1) << "the resumed loop made real progress";
    // ...and the second is reported rather than serviced -- as kNumericalError,
    // never kInfeasible (re-pinned from kInfeasible: this
    // fixture's NLP is feasible, so kInfeasible was the wrong answer).
    EXPECT_EQ(sol.status, SolveStatus::kNumericalError);
    // THE STOP REASON NAMES THIS EXIT, which the counters cannot.
    EXPECT_EQ(sol.stop_reason, StopReason::kRestorationRefused);
    EXPECT_NE(sol.message.find("could not be serviced"), std::string::npos) << sol.message;
    EXPECT_FALSE(sol.infeasibility_certified)
        << "the cap exit makes NO claim about the model -- and this fixture's NLP is in fact "
           "feasible, so a certificate here would be a wrong answer, not a conservative one";
    ASSERT_FALSE(sol.history.empty());
    EXPECT_EQ(sol.history.back().sqp->verdict.value_or(hven::StepVerdict::kReject),
              StepVerdict::kRestore);
    // The counters CANNOT tell this exit from the certified one -- both
    // report restoration_iters > 0. Nor is the last row's verdict a reliable
    // discriminator in general: it is kRestore here (this request came from
    // the funnel's own signature, as does a certified exit reached the same
    // way), but a certified exit reached via the RADIUS FLOOR route instead
    // leaves kReject on its last row (sqp_solver.h's RESTORATION PHASE note
    // has the corrected decision table; SqpSolverRadius.
    // FloorRaisesTheRestorationRequest exercises that route). So neither
    // field says which exit this is -- the status and the flag do
    // (sqp_solver_types.h's SqpResult::infeasibility_certified).
    EXPECT_GE(sol.counters.restoration_iters, 1);
    EXPECT_LT(sol.counters.major_iters, opts.common.max_iterations)
        << "the cap must END the solve, not let it grind to the budget";
    ::testing::Test::RecordProperty("capped", fmt::format("majors={} restoration={} f={:.10g}",
                                                          sol.counters.major_iters,
                                                          sol.counters.restoration_iters, sol.f));
}

// KLV ALGORITHM 2'S ||d|| = 0 SHORT-CIRCUIT (the driver's zero-step short-circuit).
// The cleanest instance in the project is the restoration phase's OWN
// feasibility problem entered at an infeasible stationary point, where the
// start point is already the solution: the subproblem returns p = 0 (measured
// at 1.3e-23), and the funnel -- comparing a predicted and an actual decrease
// that are both rounding noise -- rejects it. Without the short-circuit the
// multipliers that make the point stationary are discarded on every trial and
// the solve rejects 64 times to the radius floor (measured before the fix);
// with it the QP's prices are adopted and the next convergence test passes.
//
// PINNED ON THE MECHANISM, not only the outcome: the strategy is never asked
// to judge the zero step (Algorithm 2 tests ||d|| = 0 AHEAD of the funnel
// condition), so a recording funnel sees zero judge calls before the accepted
// row.
TEST(SqpSolverRestoration, ZeroStepIsAcceptedAsAKktPoint) {
    BoxBlockedEqualityModel model;
    Vec x(2);
    x << 1.0, 0.0; // the point the outer solve's elastic tier leaves it at
    const NlpEval ev = eval_nlp(model, x);
    const RestorationModel feasibility(model, x, ev);

    SqpOptions opts;
    FunnelLog log;
    record_funnel_into(opts, &log);
    SqpSolver driver(opts);
    const SqpResult sol =
        driver.solve(hven::detail::problem_ref(feasibility), feasibility.start_point());

    EXPECT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_EQ(sol.counters.major_iters, 1) << "one subproblem to price the multipliers, no more";
    EXPECT_EQ(sol.counters.rejected_steps, 0);
    ASSERT_GE(sol.history.size(), 2u);
    // 12b-2: the one subproblem's accepted zero step is on record 1.
    EXPECT_EQ(sol.history[1].sqp->verdict,
              std::optional<StepVerdict>(StepVerdict::kAcceptObjectiveStep));
    ASSERT_TRUE(sol.history[1].step_norm.has_value());
    EXPECT_LT(*sol.history[1].step_norm, 1e-12);
    EXPECT_EQ(log.judged, 0) << "the strategy is bypassed, per Algorithm 2's ordering";
    // The multipliers the accepted zero step delivered are what certify it:
    // stationarity in the slack sp forces lambda_e = -1 = sign(cE) at x0 = 1.
    EXPECT_NEAR(hven::detail::engine_rows(sol).lambda_e(0), -1.0, 1e-9);
    EXPECT_LE(sol.history.back().stationarity_caller, opts.common.optimality_tol);
}

// THE OUTER SOLVE OF THE SAME MODEL, end to end: a genuinely infeasible NLP
// whose linearization is inconsistent at every radius now CERTIFIES instead of
// reporting the elastic tier's exhaustion verbatim. This is
// SqpSolverElastic.RhoEscalationIsBoundedAndSignals' successor claim -- that
// test pins the tier's own signature, this one pins what the signature now
// buys.
TEST(SqpSolverRestoration, ExhaustedElasticTierEntersRestoration) {
    BoxBlockedEqualityModel model;
    SqpOptions opts;
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    EXPECT_EQ(sol.status, SolveStatus::kInfeasible);
    EXPECT_TRUE(sol.infeasibility_certified);
    EXPECT_GE(sol.counters.elastic_activations, 1);
    EXPECT_GE(sol.counters.restoration_iters, 1);
    ASSERT_FALSE(sol.history.empty());
    EXPECT_TRUE(sol.history.back().sqp->elastic.value_or(false))
        << "the trigger here is Algorithm 5's, not the funnel's signature";
    EXPECT_EQ(sol.history.back().sqp->verdict.value_or(hven::StepVerdict::kReject),
              StepVerdict::kRestore);

    // x0 = 5 is unreachable inside [0,1], and the closest the box allows is
    // x0 = 1 with h = 4. The certificate: grad cE = (1,0) and lambda_e = -1 =
    // sign(cE), balanced by the bound price z = (-1, 0) at the ACTIVE upper
    // bound -- a stationary point of h whose stationarity lives entirely in
    // the normal cone of the box.
    EXPECT_NEAR(sol.x(0), 1.0, 1e-9);
    const SubgradientCertificate c = check_certificate(model, sol, opts.common.feasibility_tol);
    EXPECT_NEAR(c.h, 4.0, 1e-9);
    EXPECT_LE(c.stationarity, opts.common.optimality_tol);
    EXPECT_LE(c.selector, 1e-9);
    EXPECT_LE(c.sign_error, 1e-9);
    EXPECT_NEAR(sol.z(0), -1.0, 1e-9) << "at an ACTIVE UPPER bound the price must be <= 0";
}

// THE SHARED DECLARED DIAGNOSTICS OF THAT EXIT DESCRIBE THE RETURNED DUALS.
// This is the fixture where the
// distinction bites. At x = (1, 0) the declared objective gradient is (1, 0)
// and the returned bound price is the CERTIFICATE's z = (-1, 0), so the
// declared stationarity |grad L - z|inf is 1 -- an infeasible point is not a
// stationary point of the declared problem, and the result must not say it is.
// The scaled arm used to compute the shared four from a RE-MEASURED bound price
// (grad L at the active bound, i.e. 0) while RETURNING the certificate's, and
// so reported 0 on the scaled path and 1 on the unscaled one for the same
// solve of the same model.
TEST(SqpSolverRestoration, TheSharedDiagnosticsOfACertifiedExitUseTheReturnedPrices) {
    BoxBlockedEqualityModel model;
    SqpOptions opts;
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    ASSERT_EQ(sol.status, SolveStatus::kInfeasible);
    ASSERT_TRUE(sol.infeasibility_certified);
    ASSERT_NEAR(sol.x(0), 1.0, 1e-9);
    ASSERT_NEAR(sol.z(0), -1.0, 1e-9);

    // INDEPENDENTLY, from the model itself at exactly the vectors this call
    // returns. A test may evaluate; a solve may not.
    const NlpEval ev = eval_nlp(model, sol.x);
    const hven::detail::DeclaredDiagnostics d = hven::detail::compute_declared_diagnostics(
        sol.x, hven::detail::engine_rows(sol).lambda_e, hven::detail::engine_rows(sol).lambda_i,
        sol.z, ev.grad, ev.Je, ev.Ji, ev.ce, ev.ci, model.lower(), model.upper(), {});
    EXPECT_NEAR(d.stationarity, sol.stationarity, 1e-9);
    EXPECT_NEAR(d.feasibility_e, hven::detail::engine_rows(sol).feasibility_e, 1e-9);
    EXPECT_NEAR(d.feasibility_i, hven::detail::engine_rows(sol).feasibility_i, 1e-9);
    EXPECT_NEAR(d.complementarity, sol.complementarity, 1e-9);
    // And the numbers themselves, hand-derived above: the price the caller gets
    // back does NOT close the declared stationarity at this point, and it must
    // not be made to look as though it does.
    EXPECT_NEAR(sol.stationarity, 1.0, 1e-6);
    EXPECT_NEAR(hven::detail::engine_rows(sol).feasibility_e, 4.0, 1e-6);
}

// THE SAME EXHAUSTION IN THE OTHER TWO MODES: the
// route and the certificate do not depend on which kernel solved the
// subproblems -- kIpqp reaches it through the certified fallback's own ladder.
TEST(SqpSolverRestoration, ExhaustedElasticTierEntersRestorationUnderEveryMode) {
    for (const QpMode mode : {QpMode::kSsn, QpMode::kIpqp}) {
        SCOPED_TRACE(mode == QpMode::kSsn ? "ssn" : "ipm");
        BoxBlockedEqualityModel model;
        SqpOptions opts;
        opts.qp_mode = mode;
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

        EXPECT_EQ(sol.status, SolveStatus::kInfeasible);
        EXPECT_TRUE(sol.infeasibility_certified);
        EXPECT_GE(sol.counters.restoration_iters, 1);
        ASSERT_FALSE(sol.history.empty());
        EXPECT_TRUE(sol.history.back().sqp->elastic.value_or(false));
        EXPECT_EQ(sol.history.back().sqp->verdict.value_or(hven::StepVerdict::kReject),
                  StepVerdict::kRestore);
        EXPECT_NEAR(sol.x(0), 1.0, 1e-9);
        const SubgradientCertificate c = check_certificate(model, sol, opts.common.feasibility_tol);
        EXPECT_NEAR(c.h, 4.0, 1e-9);
        EXPECT_LE(c.stationarity, opts.common.optimality_tol);
        EXPECT_LE(c.selector, 1e-9);
        EXPECT_LE(c.sign_error, 1e-9);
        EXPECT_NEAR(sol.z(0), -1.0, 1e-9);
    }
}

// =========================================================================
// SqpSolverRadius -- the two radius rules the phase relies on.
// =========================================================================

// THE RADIUS FLOOR IS A TRIGGER, NOT A CLAMP -- KLV Algorithm 4's "alpha <
// alpha_min" in trust-region form. The fixture is the infeasible circle/line
// model from an OFF-DIAGONAL start, where the funnel's own signature never
// fires (its conjuncts fail: the trial usually does reduce h, so (d) is false)
// and the solve instead grinds the radius down. When the next halving would
// cross trust_region_min the driver enters restoration, which then certifies -- so the
// floor is what turns an otherwise budget-bound grind into a verdict.
//
// THREE THINGS ARE ASSERTED AND THEY ARE THE WHOLE CLAIM:
//   (1) the STRATEGY's last verdict is kReject, i.e. the funnel did NOT ask
//       for restoration -- the floor escalated an ordinary rejection;
//   (2) no radius ever goes below trust_region_min, and the last one is the smallest
//       value above it, so the floor was reached exactly and not overshot;
//   (3) trust_region_min is a REAL KNOB: raising it by six orders of magnitude reaches
//       the same verdict at the same point in 20 fewer majors.
// RE-PREMISED AND RENAMED with the QP-answer polish (old name
// `FloorRaisesTheRestorationRequest`), and this is the SECOND time this fixture's
// trigger has moved out from under it -- the U0 note below records the first.
//
// WHAT HAPPENS NOW, MEASURED: on this model the driver's first step is ACCEPTED
// (verdict kAccept at tr_radius 1, h 1) and the elastic tier's exhaustion raises
// the restoration request on the very next major (kRestore, tr_radius still 1). The
// radius NEVER SHRINKS, so no floor value can be reached, and route (3) -- the
// floor as a trigger -- is not exercised on this model at all. The U0 remedy (move
// the floor above the radius at which route (2) fires) has no analogue here: there
// is no grind to place a floor inside.
//
// WHAT IS ASSERTED NOW: that the solve reaches the SAME verdict, the same
// certificate and the same point by route (2), that the funnel still never asks,
// and that the radius never crosses the floor -- plus, explicitly, that the floor
// was NOT the trigger, so a return of the grind fails this test and route (3)'s
// read-out can be reinstated from the history above.
//
// OPEN GAP: route (3) -- the radius floor as a restoration
// trigger -- has NO fixture on the current engine. It needs a model whose trial is
// rejected often enough to grind the radius down; this one no longer is. The rule
// itself is unchanged code.
TEST(SqpSolverRadius, TheElasticExhaustionPreemptsTheRadiusFloorOnThisModel) {
    struct Run {
        double tr_min;
        Index majors = 0;
        double last_radius = 0.0;
    };
    // FLOOR VALUES MOVED AT U0 (unified flags, 2026-08-16, declared): 1e-10
    // -> 1e-5 and 1e-4 -> 1e-2. Under -ffast-math the elastic tier's
    // exhaustion (restoration route (2), KLV Algorithm 5's authoritative
    // trigger) fires on this fixture at Delta = 2^-18 ~ 3.8e-6 -- sixteen
    // halvings before a 1e-10 floor -- so the original floor could never be
    // reached in Release and the test was measuring the wrong trigger. Both
    // floors now sit ABOVE that radius, so the floor pre-empts route (2) in
    // BOTH configs and the test's subject -- route (3) exists, is reached
    // exactly, and is a real knob -- is back to being what is measured. The
    // knob claim (3) below is unchanged in form: the higher floor still
    // saves exactly the halvings between the two floors.
    std::vector<Run> runs{{1e-5}, {1e-2}};

    for (Run &run : runs) {
        SCOPED_TRACE(fmt::format("trust_region_min {:g}", run.tr_min));
        InfeasibleCircleLineModel model(1.0, 0.0);
        SqpOptions opts = with_sqp_walk();
        opts.linear.dense_policy = hven::linear::DensePolicy::kNever; // dense-default flip
        opts.trust_region_min = run.tr_min;
        FunnelLog log;
        record_funnel_into(opts, &log);
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
        run.majors = sol.counters.major_iters;
        ASSERT_FALSE(sol.history.empty());
        run.last_radius = sol.history.back().sqp->trust_radius;

        // (1) THE FUNNEL DID NOT ASK. Its signature never fired anywhere in
        // the solve, so every kRestore on this path came from the driver.
#if HVEN_TEST_ROUTE_REFERENCE
        EXPECT_EQ(std::count(log.verdict.begin(), log.verdict.end(), StepVerdict::kRestore), 0)
            << "if the signature fires here this test is measuring the wrong trigger";
        ASSERT_FALSE(log.verdict.empty());
        // RE-DERIVED: kReject -> kAcceptFeasibilityStep. The strategy's last verdict is an h-type
        // ACCEPT now, because the step is taken and route (2) raises the request on the next major;
        // the floor never escalates an ordinary rejection here.
        EXPECT_EQ(log.verdict.back(), StepVerdict::kAcceptFeasibilityStep);
        EXPECT_TRUE(log.resumes.empty()) << "this fixture is infeasible; there is nothing to "
                                            "resume to";
#else
        // Off the reference build WHICH trigger raised the restoration request (route (2),
        // the elastic tier's exhaustion, or route (3), the radius floor) is
        // a route and is recorded, not pinned.
        hven::test_support::record_off_reference_route(
            fmt::format("radius_floor_trigger_tr_min_{:g}", run.tr_min),
            fmt::format("restore_verdicts={} last_verdict={} resumes={} last_radius={:.17g}",
                        std::count(log.verdict.begin(), log.verdict.end(), StepVerdict::kRestore),
                        log.verdict.empty() ? -1 : static_cast<int>(log.verdict.back()),
                        log.resumes.size(), run.last_radius));
#endif

        // (2) THE FLOOR HELD, AND WAS REACHED. Every radius is >= trust_region_min, and
        // the last one is within one halving of it -- which is exactly the
        // condition the driver escalates on (the NEXT shrink would cross).
        for (const IterationRecord &h : sol.history) {
            EXPECT_GE(h.sqp->trust_radius, opts.trust_region_min) << "trial " << h.iteration;
        }
#if HVEN_TEST_ROUTE_REFERENCE
        // RE-DERIVED, AND THE SENSE IS REVERSED: the request is raised WELL ABOVE the
        // floor, because it is route (2)'s and not route (3)'s. Asserted as the
        // negation so that a grind back down to the floor fails here.
        EXPECT_GE(run.last_radius * 0.5, opts.trust_region_min)
            << "the radius reached the floor again: route (3) is back and this fixture's "
               "original read-out can be reinstated";
        EXPECT_EQ(run.last_radius, 1.0) << "the radius never shrank at all";
#endif

        // And the phase ran, and produced the same verdict and the same
        // certificate as the elastic tier's route does (InfeasibleNlpCertifies).
        EXPECT_EQ(sol.status, SolveStatus::kInfeasible);
        EXPECT_TRUE(hven::test_support::stationary_and_unproved(sol));
#if HVEN_TEST_ROUTE_REFERENCE
        EXPECT_GE(sol.counters.restoration_iters, 1);
#endif
        const SubgradientCertificate c = check_certificate(model, sol, opts.common.feasibility_tol);
        EXPECT_NEAR(c.h, 2.0 - std::sqrt(2.0), 1e-6);
        EXPECT_LE(c.stationarity, opts.common.optimality_tol);
        EXPECT_LE(c.selector, 1e-9);
    }

    // (3) trust_region_min IS INERT ON THIS MODEL NOW, which is the same statement as "the
    // floor is not the trigger" read from the knob's end: three orders of magnitude
    // of trust_region_min buy nothing because no halving ever happens. RE-DERIVED from
    // `LT`/`GT` (20 majors saved at the higher floor) to equality, so that a knob
    // that starts biting again fails here.
#if HVEN_TEST_ROUTE_REFERENCE
    EXPECT_EQ(runs[1].majors, runs[0].majors)
        << "trust_region_min moved the trajectory: the floor is a "
           "trigger again on this model";
    EXPECT_EQ(runs[1].last_radius, runs[0].last_radius);
#endif
    ::testing::Test::RecordProperty(
        "floor_knob",
        fmt::format(
            "trust_region_min=1e-10 -> {} majors (last delta {:.3g}); trust_region_min=1e-4 -> "
            "{} majors (last delta {:.3g})",
            runs[0].majors, runs[0].last_radius, runs[1].majors, runs[1].last_radius));
}

// THE +inf DEGENERACY, fixed and measured against what it replaced. It was
// carried forward as a known defect: at trust_region_initial = +inf a rejection could
// not shrink the radius (inf/2 is inf), so a solve that ever rejected rejected
// forever. MEASURED ON THIS FIXTURE SET before the fix (re-measured when the fix
// landed, trust_region_max = 10, max_iter = 60):
//     HS1  kIterationLimit, 59 of 60 trials rejected, f = 8.97 against f* = 0
//     HS5  kIterationLimit, 59 of 60 trials rejected, f = -1.02 against f* = -1.913
//     HS7  kNumericalError after 2 majors
// With the first shrink landing on trust_region_max, all three converge to their cited
// f*. The three problems that never reject (HS3/HS6/HS76) are unaffected and
// are included to pin that: their radius stays +inf for the whole solve, which
// is what "no trust region" is supposed to mean.
TEST(SqpSolverRadius, InfiniteInitialRadiusShrinksToTrMax) {
    struct Case {
        int number;
        bool rejects;
    };
    for (const Case c : {Case{1, true}, Case{3, false}, Case{5, true}, Case{6, false},
                         Case{7, true}, Case{76, false}}) {
        SCOPED_TRACE(fmt::format("HS{}", c.number));
        const HsProblem p = make_hs(c.number);
        SqpOptions opts;
        opts.trust_region_initial = std::numeric_limits<double>::infinity();
        opts.trust_region_max = 10.0;
        opts.common.max_iterations = 60;
        SqpSolver driver(with_sqp_walk(opts));
        const SqpResult sol =
            driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());

        EXPECT_EQ(sol.status, SolveStatus::kOptimal);
        EXPECT_NEAR(sol.f, p.f_star, 1e-6);
        EXPECT_EQ(sol.counters.rejected_steps > 0, c.rejects);

        const bool ever_finite =
            std::any_of(sol.history.begin(), sol.history.end(), [](const IterationRecord &h) {
                return std::isfinite(h.sqp->trust_radius);
            });
        EXPECT_EQ(ever_finite, c.rejects)
            << "a solve that never rejects must never materialize a radius";
        if (c.rejects) {
            // The FIRST finite radius is trust_region_max itself, never trust_region_max/2 and
            // never some other large constant.
            const auto it =
                std::find_if(sol.history.begin(), sol.history.end(), [](const IterationRecord &h) {
                    return std::isfinite(h.sqp->trust_radius);
                });
            ASSERT_NE(it, sol.history.end());
            EXPECT_DOUBLE_EQ(it->sqp->trust_radius, opts.trust_region_max);
        }
    }
}

// The floor joins the option validation, on the same terms as the rest of the
// radius triple: positive, and not above either end of the range it floors.
TEST(SqpSolverRadius, RejectsUnusableFloors) {
    {
        SqpOptions opts;
        opts.trust_region_min = 0.0;
        EXPECT_THROW(SqpSolver{opts}, std::invalid_argument);
    }
    {
        SqpOptions opts;
        opts.trust_region_min = -1.0;
        EXPECT_THROW(SqpSolver{opts}, std::invalid_argument);
    }
    {
        SqpOptions opts;
        opts.trust_region_min = std::numeric_limits<double>::quiet_NaN();
        EXPECT_THROW(SqpSolver{opts}, std::invalid_argument);
    }
    {
        SqpOptions opts; // trust_region_initial = 1.0
        opts.trust_region_min = 2.0;
        EXPECT_THROW(SqpSolver{opts}, std::invalid_argument);
    }
    {
        SqpOptions opts; // a +inf trust_region_initial still has to clear trust_region_max
        opts.trust_region_initial = std::numeric_limits<double>::infinity();
        opts.trust_region_max = 1.0;
        opts.trust_region_min = 2.0;
        EXPECT_THROW(SqpSolver{opts}, std::invalid_argument);
    }
    { // and the default triple is admissible
        EXPECT_NO_THROW(SqpSolver{SqpOptions{}});
    }
}

// SqpSolverRestorationSeed -- the phase starts at a request site's
// CANDIDATE only when its MEASURED violation is below the entry's. Every
// "taken" pin here has a "refused" sibling on the same site (non-vacuity).

namespace {
// Counts model calls, so the decision-driven eval counters are read beside an
// independent count -- test_sqp_solver.cpp's SqpSolverEvalEconomics
// convention, and the only thing that caught a desync last time.
class SeedCountingModel final : public NlpModel {
  public:
    explicit SeedCountingModel(double s0, double s1) : inner_(s0, s1) {}

    Index n() const override { return inner_.n(); }
    Index me() const override { return inner_.me(); }
    Index mi() const override { return inner_.mi(); }
    double eval_f(const Vec &x) const override { return inner_.eval_f(x); }
    Vec eval_grad(const Vec &x) const override {
        ++n_grad;
        return inner_.eval_grad(x);
    }
    Vec eval_ce(const Vec &x) const override {
        ++n_ce;
        return inner_.eval_ce(x);
    }
    Vec eval_ci(const Vec &x) const override { return inner_.eval_ci(x); }
    SpMatRM eval_hess(const Vec &x, double o, const Vec &le, const Vec &li) const override {
        return inner_.eval_hess(x, o, le, li);
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &x) const override {
        ++n_jac_e;
        return inner_.eval_jac_e(x);
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &x) const override {
        return inner_.eval_jac_i(x);
    }
    const Vec &lower() const override { return inner_.lower(); }
    const Vec &upper() const override { return inner_.upper(); }
    Vec start_point() const override { return inner_.start_point(); }

    mutable Index n_grad = 0, n_ce = 0, n_jac_e = 0;

  private:
    InfeasibleCircleLineModel inner_;
};

// The circle/line fixture with cE POISONED to NaN away from the start, so
// that every candidate a request site can offer is a point the model cannot
// measure.
class NanAwayFromStartModel final : public InfeasibleCircleLineModel {
  public:
    Vec eval_ce(const Vec &x) const override {
        Vec c = InfeasibleCircleLineModel::eval_ce(x);
        if ((x - start_point()).lpNorm<Eigen::Infinity>() > 1e-12) {
            c.setConstant(std::numeric_limits<double>::quiet_NaN());
        }
        return c;
    }
};

// The circle/line fixture with the JACOBIAN (not the values) poisoned to NaN
// at the k-th DISTINCT point eval_jac_e is queried at -- ordinal-keyed, no
// driver knowledge: a point re-queried (the values-then-full upgrade) counts once.
class JacobianPoisonedAtOrdinalModel final : public InfeasibleCircleLineModel {
  public:
    explicit JacobianPoisonedAtOrdinalModel(Index k) : InfeasibleCircleLineModel(2.0, 2.0), k_(k) {}

    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &x) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j = InfeasibleCircleLineModel::eval_jac_e(x);
        Index ord = -1;
        for (Index i = 0; i < static_cast<Index>(points_.size()); ++i) {
            if (points_[i].size() == x.size() && points_[i] == x) {
                ord = i + 1;
                break;
            }
        }
        if (ord < 0) {
            points_.push_back(x);
            ord = static_cast<Index>(points_.size());
        }
        if (ord == k_) {
            j.valuePtr()[0] = std::numeric_limits<double>::quiet_NaN();
            ++poisoned;
        }
        return j;
    }

    mutable Index poisoned = 0;

  private:
    Index k_;
    mutable std::vector<Vec> points_;
};

// ROW FACTORS THAT ACTUALLY SPREAD, inside a box: row 0's Jacobian is 1e4 and
// rows 1-2's are 90, so problem scaling scales row 0 by 1e-2 and leaves the others at 1
// (measured row_min 0.01, row_max 1) -- min 1/2||x||^2 on 0 <= x <= 1.
class ScaledRowSpreadModel : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 3; }
    Index mi() const override { return 0; }

    double eval_f(const Vec &x) const override { return 0.5 * x.squaredNorm(); }
    Vec eval_grad(const Vec &x) const override { return x; }
    Vec eval_ce(const Vec &x) const override {
        Vec c(3);
        c << kSteep * (x(0) - 5.0), kFlat * (x(0) + 0.001 * x(1)), kFlat * (x(0) - 0.001 * x(1));
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale;
        h.insert(1, 1) = obj_scale;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override {
        SpMatRM j(3, 2);
        j.insert(0, 0) = kSteep;
        j.insert(1, 0) = kFlat;
        j.insert(1, 1) = 0.001 * kFlat;
        j.insert(2, 0) = kFlat;
        j.insert(2, 1) = -0.001 * kFlat;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override {
        static const Vec l = Vec::Zero(2);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Ones(2);
        return u;
    }
    Vec start_point() const override {
        Vec x(2);
        x << 0.5, 0.5;
        return x;
    }

    static constexpr double kSteep = 1.0e4;
    static constexpr double kFlat = 90.0;

  protected:
    ScaledRowSpreadModel() = default;
};

// The same model, watching every point the solve evaluates it at -- which is
// how the restoration START is observed from outside the driver, the seeded
// candidate included.
class BoxWatchingSpreadModel final : public ScaledRowSpreadModel {
  public:
    BoxWatchingSpreadModel() = default;

    double eval_f(const Vec &x) const override {
        this->watch(x);
        return ScaledRowSpreadModel::eval_f(x);
    }
    Vec eval_ce(const Vec &x) const override {
        this->watch(x);
        return ScaledRowSpreadModel::eval_ce(x);
    }

    mutable double worst_excursion = 0.0;
    mutable Index points = 0;

  private:
    void watch(const Vec &x) const {
        ++points;
        const double out_lo = (lower() - x).maxCoeff();
        const double out_hi = (x - upper()).maxCoeff();
        worst_excursion = std::max(worst_excursion, std::max(out_lo, out_hi));
    }
};

Index seeded_rows(const SqpResult &sol) {
    Index k = 0;
    for (const IterationRecord &row : sol.history) {
        k += row.diagnostics.sqp->restoration_seed_used.value_or(false) ? 1 : 0;
    }
    return k;
}

const IterationRecord *seeded_row(const SqpResult &sol) {
    for (const IterationRecord &row : sol.history) {
        if (row.diagnostics.sqp->restoration_seed_used.value_or(false)) {
            return &row;
        }
    }
    return nullptr;
}

const QpMode kSeedModes[3] = {QpMode::kWalk, QpMode::kSsn, QpMode::kIpqp};
const char *seed_mode_name(QpMode m) {
    return m == QpMode::kWalk ? "walk" : (m == QpMode::kSsn ? "ssn" : "ipm");
}
} // namespace

// ===========================================================================
// THE SEED FAMILY'S RE-PREMISE (after the QP-answer polish)
// ===========================================================================
//
// SEVEN fixtures in this file and one in the proximity group read
// `seeded_rows(sol) == 0` where they pinned 1. It is ONE ROUTE CHANGE, at one
// line of `src/sqp/sqp_solver.cpp`: the seed guard takes an offered candidate
// only when it MEASURES BETTER,
//
//     if (constraint_violation_l1(probe) < h_entry) { ... take = true; }
//
// and the margin it decides on is a KNIFE EDGE on every one of these fixtures.
// Their own comments record it: `TheTakenCandidateIsRecordedOnTheRequestingRow`
// measured h = 1.00143238 for the candidate against 1.00143320 for the entry
// (8.2e-07 RELATIVE), `TheRadiusFloorSeedsFromTheRejectedTrial` 1.00053814
// against 1.00053914 (1.0e-06), and `TheGuardAndThePhaseRunOnTheCallerScale`
// 49999.999999992513 against 50000 (1.5e-13). The QP-answer polish changes every QP answer in
// the solve -- the proximal EQP, its unregularized polish, the terminal polish --
// so the trial and ladder steps these candidates ARE differ, and on margins that
// small the comparison goes the other way.
//
// THE GUARD IS NOT AT FAULT AND NOTHING IS LOST: the request is still raised, the
// restoration phase still RUNS from the requesting iterate
// (`restoration_iters >= 1`, asserted below where the fixture asserted it before),
// and every one of these fixtures still reaches ITS OWN ANSWER -- kInfeasible,
// certified, at the analytic point -- which is what the driver is judged on. What
// is gone is a candidate measuring better on a knife edge, and a fixture cannot
// hold a premise the arithmetic no longer supports.
//
// SO EACH IS RE-PREMISED AS A DECLARED EVENT, with the seed's own coverage kept
// wherever it does not need a TAKEN candidate: the guard's refusal arms
// (`ANonFiniteEvaluationAtTheCandidateIsRefused`, and the Jacobian screen's
// mutation-kill half) are unmoved, and the tests that needed a take are RENAMED to say
// that the candidate is offered and refused.
//   TheTakenCandidateIsRecordedOnTheRequestingRow
//     -> TheOfferedCandidateNoLongerMeasuresBetterAndIsNotTaken
//   TheSeedIsNotGatedOnTheQpMode
//     -> TheSeedOfferIsNotGatedOnTheQpModeAndIsRefusedInEveryOne
//   TheExhaustedLadderSiteSeedsFromItsOwnStep
//     -> TheExhaustedLadderSiteOffersItsOwnStepAndTheGuardRefusesIt
//   (both re-premised again when the build dropped fast-math: the offer and the guard are pinned by
//   TheLaddersStepIsTakenExactlyWhenItMeasuresBetterInEveryMode, whose candidates are nowhere near
//   a tie, and the two model tests keep the answer and the site:
//   EveryQpModeReachesTheCertifiedAnswerPastTheLadder, TheLaddersExhaustionRequestsThePhase)
//   TheRadiusFloorSeedsFromTheRejectedTrial
//     -> TheRadiusFloorOffersTheRejectedTrialAndTheGuardRefusesIt
//   TheGuardAndThePhaseRunOnTheCallerScale  (name unchanged: it still does)
//   TheSeedsEvaluationIsCountedExactlyOnce  (name unchanged: counts re-derived)
//   AJacobianPoisonedCandidateIsRefusedNotTaken (name unchanged: still true, and
//     now at the h screen rather than at the Jacobian one)
//
// THE ROUTE WRITTEN OUT. On this model the walk fails on the way to the
// request (kIterationLimit / kNumericalError), and the failed-subproblem step (on by default)
// judges the failed subproblem's own step and often takes it, which moves WHERE the request is
// raised and what the knife-edge candidate measures. The fixtures above pin the
// ROUTE, so each sets `qp_failure_step = false` and keeps every pinned value; the
// default's own reading on the same model is
// SqpSolverRestorationSeed.TheFailedStepKeepsTheCertifiedAnswer (the same certified
// kInfeasible at the same analytic point).

// THE R2 DEFAULT ON THE FAMILY'S KNIFE-EDGE MODEL: whatever route the failed
// subproblems' own steps take it by, the answer is the one the family pins --
// kInfeasible, certified, at the analytic point -- on both walks.
TEST(SqpSolverRestorationSeed, TheFailedStepKeepsTheCertifiedAnswer) {
    for (const bool independent : {false, true}) {
        SCOPED_TRACE(independent ? "independent working set" : "pre-E2 walk");
        InfeasibleCircleLineModel model(2.0, 1.999999);
        SqpOptions opts = with_sqp_walk();
        opts.qp.independent_working_set = independent;
        opts.common.max_iterations = 200;
        ASSERT_TRUE(opts.advanced.qp_failure_step);
        const SqpResult sol =
            SqpSolver(opts).solve(hven::detail::problem_ref(model), (model).start_point());
        EXPECT_EQ(SolveStatus::kInfeasible, sol.status);
        EXPECT_TRUE(hven::test_support::stationary_and_unproved(sol));
        const double t = 1.0 / std::sqrt(2.0);
        EXPECT_NEAR(sol.x(0), t, 1e-5);
        EXPECT_NEAR(sol.x(1), t, 1e-5);
        EXPECT_EQ(sol.counters.diagnostics.nonfinite_subproblems, 0);
    }
}

// A CANDIDATE THAT MEASURES BETTER IS TAKEN, and the row that RAISED the
// request records it. Measured at the exhaustion (Release, MKL, clang++): the
// ladder's own step reads h = 1.00143238 against the entry's 1.00143320.
static void run_the_offered_candidate_no_longer_measures_better_and_is_not_taken(
    hven::linear::DensePolicy policy) {
    const Index want_seeded = policy == hven::linear::DensePolicy::kAuto ? 1 : 0;
    (void)want_seeded; // read on the reference build only
    InfeasibleCircleLineModel model(2.0, 1.999999);
    SqpOptions opts;
    opts.linear.dense_policy = policy;
    // The taken candidate belongs to the walk without the independent working set (Release
    // takes none with it on).
    opts.qp.independent_working_set = false;
    opts.common.max_iterations = 200;
    opts.advanced.qp_failure_step = false; // route before the failed-subproblem step (family note)
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    // RE-PREMISED (see the family note above): 1 -> 0, the candidate is offered and
    // the guard refuses it because it no longer measures better.
    // (Whether the knife-edge candidate measures better, and that the phase ran, are the
    // route: reference-only.)
#if HVEN_TEST_ROUTE_REFERENCE
    ASSERT_EQ(want_seeded, seeded_rows(sol))
        << "the candidate measures better again: the guard took it";
    EXPECT_EQ(want_seeded == 0, seeded_row(sol) == nullptr);
    EXPECT_GE(sol.counters.restoration_iters, 1)
        << "the phase RAN from the requesting iterate -- the half that never needed the seed";
#else
    hven::test_support::record_off_reference_route(
        "seed_offered_not_taken",
        fmt::format("seeded_rows={} restoration_iters={} status={}", seeded_rows(sol),
                    sol.counters.restoration_iters, static_cast<int>(sol.status)));
#endif
    // WHICH SITE offered it is build-arithmetic-dependent on this knife-edge
    // fixture -- Release reaches the ladder's exhaustion, Debug the radius floor
    // -- so the site is pinned elsewhere, on fixtures that agree in both.

    // AND THE ANSWER IS UNCHANGED by the better start.
    EXPECT_EQ(SolveStatus::kInfeasible, sol.status);
    EXPECT_TRUE(hven::test_support::stationary_and_unproved(sol));
    const double t = 1.0 / std::sqrt(2.0);
    EXPECT_NEAR(sol.x(0), t, 1e-5);
    EXPECT_NEAR(sol.x(1), t, 1e-5);
}

TEST(SqpSolverRestorationSeed, TheOfferedCandidateNoLongerMeasuresBetterAndIsNotTaken) {
    run_the_offered_candidate_no_longer_measures_better_and_is_not_taken(
        hven::linear::DensePolicy::kNever);
}

// DENSE-ARM TWIN of
// SqpSolverRestorationSeed.TheOfferedCandidateNoLongerMeasuresBetterAndIsNotTaken. The kNever test
// above is kept as it was; this one runs the same fixture on the default (kAuto, the dense arm)
// with that arm's own readings: the candidate is offered AND TAKEN (seeded_rows 1, both configs),
// the old pre-flip premise. Exact readings are pinned on the reference build only (Linux/MKL, per
// Release/Debug); elsewhere (macOS/Accelerate: UNOBSERVED) the route is recorded and only
// status-level contracts are asserted.
TEST(SqpSolverRestorationSeed, TheOfferedCandidateNoLongerMeasuresBetterAndIsNotTakenDenseArm) {
    run_the_offered_candidate_no_longer_measures_better_and_is_not_taken(
        hven::linear::DensePolicy::kAuto);
}

// THE OFFER AND THE GUARD BY CONSTRUCTION, in every kernel and on both factorization arms.
// min kCurvature/2 ||x||^2 s.t. x0^2 + kSlope x0 = 1, from (0, 0), the objective's own minimizer.
// The row's slope there is 1e-7: no step inside the radius lowers its linearized violation by the
// feasibility tolerance (1e-7 radius against 1e-6), so no penalty closes it, and every step raises
// the objective. The ladder therefore climbs to its last penalty (1e8), where the violation's pull,
// 1e8 kSlope = 10, beats the objective's, kCurvature radius <= 0.2, and carries the step to the
// radius: p = (radius, 0), a step that promises nothing, so the ladder is exhausted and requests
// the restoration phase with that step on offer. What the guard compares is then the true violation
// h(p) = |radius^2 - 1| against h(0) = 1:
//   radius 0.5   h = 0.75, better by a quarter: taken;
//   radius 2.0   h = 3, worse by a factor of three: refused.
// The model is x0^2 + 1e-7 x0 = 1 from the origin: the row is nearly flat there, the ladder's step
// runs to the radius, (radius, 0), and h there is 0.75 (radius 0.5) or 3 (radius 2) against 1 at
// the origin, so the comparison is nowhere near a tie and does not depend on the arithmetic. An
// offer gated on the kernel fails the first case in two of the three modes; a guard that does not
// compare fails the second. The fixtures below on InfeasibleCircleLineModel reach the same site
// with a candidate that measures 1.00143238 against 1.00143320, where every change of the last
// digits turns the guard's answer; they pin the solve's answer, not the guard's.
namespace {
class NearlyFlatRowModel : public NlpModel {
  public:
    static constexpr double kSlope = 1e-7;
    static constexpr double kCurvature = 0.1;
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }

    double eval_f(const Vec &x) const override { return 0.5 * kCurvature * x.squaredNorm(); }
    Vec eval_grad(const Vec &x) const override { return kCurvature * x; }
    Vec eval_ce(const Vec &x) const override {
        if (first_point_away_from_start_.size() == 0 && x.norm() > 0.0) {
            first_point_away_from_start_ = x;
        }
        return Vec::Constant(1, x(0) * x(0) + kSlope * x(0) - 1.0);
    }
    // Empty until the constraint is asked about anywhere but the start.
    const Vec &first_point_away_from_start() const { return first_point_away_from_start_; }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &lambda_e,
                      const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale * kCurvature + 2.0 * lambda_e(0);
        h.insert(1, 1) = obj_scale * kCurvature;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM j(1, 2);
        j.insert(0, 0) = 2.0 * x(0) + kSlope;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -10.0);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, 10.0);
        return u;
    }
    Vec start_point() const override { return Vec::Zero(2); }

  private:
    mutable Vec first_point_away_from_start_;
};
} // namespace

TEST(SqpSolverRestorationSeed, TheLaddersStepIsTakenExactlyWhenItMeasuresBetterInEveryMode) {
    for (const auto policy :
         {hven::linear::DensePolicy::kNever, hven::linear::DensePolicy::kAuto}) {
        for (const QpMode mode : kSeedModes) {
            for (const double radius : {0.5, 2.0}) {
                const bool better = radius == 0.5;
                SCOPED_TRACE(
                    fmt::format("{} {} radius {}",
                                policy == hven::linear::DensePolicy::kNever ? "sparse" : "dense",
                                seed_mode_name(mode), radius));
                const NearlyFlatRowModel model;
                SqpOptions opts = with_sqp_walk();
                opts.linear.dense_policy = policy;
                opts.qp_mode = mode;
                opts.trust_region_initial = radius;
                opts.advanced.elastic_funnel_restoration = false; // the exhaustion route
                const SqpResult sol =
                    SqpSolver(opts).solve(hven::detail::problem_ref(model), model.start_point());
                ASSERT_FALSE(sol.history.empty());
                EXPECT_DOUBLE_EQ(sol.history.front().sqp->violation_l1, 1.0);
                const auto request = std::find_if(
                    sol.history.begin(), sol.history.end(), [](const IterationRecord &r) {
                        return r.sqp->verdict.value_or(hven::StepVerdict::kReject) ==
                               StepVerdict::kRestore;
                    });
                ASSERT_NE(request, sol.history.end()) << "the ladder's exhaustion raised a request";
                EXPECT_LE(request - sol.history.begin(), 1) << "at the first major";
                EXPECT_TRUE(request->sqp->elastic.value_or(false)) << "the ladder ran";
                // The ladder's step runs to the radius: what is left of the linearized row is
                // 1 - slope * radius.
                ASSERT_TRUE(request->diagnostics.sqp->ladder.has_value());
                EXPECT_NEAR(request->diagnostics.sqp->ladder->slack_l1,
                            1.0 - NearlyFlatRowModel::kSlope * radius, 1e-10);
                // The candidate is measured, taken or not: the model is asked about (radius, 0)
                // before any other point.
                const Vec &offered = model.first_point_away_from_start();
                ASSERT_EQ(offered.size(), 2);
                EXPECT_NEAR(offered(0), radius, 1e-6);
                EXPECT_NEAR(offered(1), 0.0, 1e-6);
                // The record that carries the request is the point the phase hands back: the
                // feasible root (1 - slope / 2, 0), one unit from the start.
                EXPECT_NEAR(request->sqp->violation_l1, 0.0, 1e-6);
                EXPECT_NEAR(request->step_norm.value_or(0.0), 1.0, 1e-6);
                EXPECT_EQ(request->diagnostics.sqp->restoration_seed_used.value_or(false), better);
                EXPECT_EQ(seeded_rows(sol), better ? 1 : 0);
                EXPECT_GE(sol.counters.restoration_entries, 1);
                EXPECT_FALSE(sol.infeasibility_certified) << "x0 = 1 is feasible";
                if (sol.status == SolveStatus::kOptimal) {
                    EXPECT_NEAR(std::abs(sol.x(0)), 1.0, 1e-6);
                }
                if (better) {
                    EXPECT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
                }
            }
        }
    }
}

// THE CIRCLE-LINE MODEL IN EVERY KERNEL, from its symmetric start, on both arms (the sparse arm
// without the independent working set, the dense arm with it): the certified answer. Whether the
// guard takes the ladder's step here is a knife edge (above) and is recorded only.
static void
run_every_qp_mode_reaches_the_certified_answer_past_the_ladder(hven::linear::DensePolicy policy) {
    const bool dense = policy == hven::linear::DensePolicy::kAuto;
    for (const QpMode mode : kSeedModes) {
        SCOPED_TRACE(seed_mode_name(mode));
        InfeasibleCircleLineModel model;
        SqpOptions opts = with_sqp_walk();                // the walk is its QpMode::kWalk arm
        opts.advanced.elastic_funnel_restoration = false; // resto-slow: pins the exhaustion route
        opts.linear.dense_policy = policy;
        opts.qp.independent_working_set = dense;
        opts.common.max_iterations = 200;
        opts.qp_mode = mode;
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
        hven::test_support::record_off_reference_route(
            std::string("seed_offer_") + seed_mode_name(mode),
            fmt::format("seeded_rows={}", seeded_rows(sol)));
        EXPECT_GE(sol.counters.restoration_entries, 1);
        EXPECT_EQ(SolveStatus::kInfeasible, sol.status);
        EXPECT_TRUE(hven::test_support::stationary_and_unproved(sol));
        const double t = 1.0 / std::sqrt(2.0);
        EXPECT_NEAR(sol.x(0), t, 1e-5);
        EXPECT_NEAR(sol.x(1), t, 1e-5);
    }
}

TEST(SqpSolverRestorationSeed, EveryQpModeReachesTheCertifiedAnswerPastTheLadder) {
    run_every_qp_mode_reaches_the_certified_answer_past_the_ladder(
        hven::linear::DensePolicy::kNever);
}

TEST(SqpSolverRestorationSeed, EveryQpModeReachesTheCertifiedAnswerPastTheLadderDenseArm) {
    run_every_qp_mode_reaches_the_certified_answer_past_the_ladder(
        hven::linear::DensePolicy::kAuto);
}

// The seed fixtures on this model keep the walk without the independent working set
// for their candidate premise; this one runs the SAME configuration with the
// independent working set ON and asserts the ANSWER, so the on-path is
// covered on the circle-line model too.
TEST(SqpSolverRestorationSeed, TheIndependentWorkingSetReachesTheSameCertifiedAnswer) {
    for (const QpMode mode : kSeedModes) {
        SCOPED_TRACE(seed_mode_name(mode));
        InfeasibleCircleLineModel model;
        SqpOptions opts;
        ASSERT_TRUE(opts.qp.independent_working_set);
        opts.common.max_iterations = 200;
        opts.qp.working_set_algebra = QpWorkingSetAlgebra::kRefactorize;
        opts.qp_mode = mode;
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
        EXPECT_EQ(SolveStatus::kInfeasible, sol.status);
        EXPECT_TRUE(hven::test_support::stationary_and_unproved(sol));
        const double t = 1.0 / std::sqrt(2.0);
        EXPECT_NEAR(sol.x(0), t, 1e-5);
        EXPECT_NEAR(sol.x(1), t, 1e-5);
    }
}

// THE EXHAUSTED-LADDER SITE, config-stable: the requesting row carries the ladder's kRestore
// verdict, so this is the elastic route's arm and not the radius floor's. Whether the guard takes
// the step offered there is a knife edge on this model (the constructed fixture above) and is
// recorded only: a build's last digits decide it, on either arm.
static void run_the_ladders_exhaustion_requests_the_phase(hven::linear::DensePolicy policy) {
    for (const QpMode mode : kSeedModes) {
        SCOPED_TRACE(seed_mode_name(mode));
        InfeasibleCircleLineModel model(2.0, 1.999999);
        SqpOptions opts;
        opts.linear.dense_policy = policy;
        opts.qp.independent_working_set = false;
        opts.common.max_iterations = 200;
        opts.qp_mode = mode;
        // Scaling is what makes the ROUTE config-stable on this knife-edge
        // fixture (measured: kRestore in both configs with it, kReject in Debug
        // without); the seeding rule itself is the same at either site.
        opts.row_scaling = true;
        opts.advanced.qp_failure_step = false;            // pre-failure-step route (family note)
        opts.advanced.elastic_funnel_restoration = false; // resto-slow: pins the exhaustion route
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

        const auto restore_rows =
            std::count_if(sol.history.begin(), sol.history.end(), [](const IterationRecord &r) {
                return r.sqp->verdict.value_or(hven::StepVerdict::kReject) == StepVerdict::kRestore;
            });
        hven::test_support::record_off_reference_route(
            std::string("exhausted_ladder_") + seed_mode_name(mode),
            fmt::format("seeded_rows={} restore_rows={}", seeded_rows(sol), restore_rows));
#if HVEN_TEST_ROUTE_REFERENCE
        EXPECT_GE(restore_rows, 1) << "the ladder's exhaustion, not the floor";
#endif
        EXPECT_EQ(SolveStatus::kInfeasible, sol.status);
        EXPECT_TRUE(hven::test_support::stationary_and_unproved(sol));
    }
}

TEST(SqpSolverRestorationSeed, TheLaddersExhaustionRequestsThePhase) {
    run_the_ladders_exhaustion_requests_the_phase(hven::linear::DensePolicy::kNever);
}

TEST(SqpSolverRestorationSeed, TheLaddersExhaustionRequestsThePhaseDenseArm) {
    run_the_ladders_exhaustion_requests_the_phase(hven::linear::DensePolicy::kAuto);
}

// THE SAME MODEL, THE SAME SITE, A WORSE CANDIDATE: from the symmetric start
// the exhausted ladder's step measures h = 3.0 against the entry's 1.0.
// `reduced` is false at any exhaustion, so only the measurement can tell.
TEST(SqpSolverRestorationSeed, AWorseElasticCandidateIsRefusedOnTheSameModel) {
    InfeasibleCircleLineModel model;
    SqpOptions opts = with_sqp_walk();
    // The fixture's inconsistency is a dependent row pair; the equality basis removes it.
    opts.advanced.equality_basis = false;
    opts.common.max_iterations = 200;
    opts.advanced.qp_failure_step = false; // route before the failed-subproblem step (family note)
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    // Declared mover, Debug only: 0 -> 1. The implied blocker changes one of
    // this model's walk QPs under Debug's rounding, and Debug's trajectory then reaches the
    // ladder's exhaustion only at major 39 (40 rows, against Release's 4) from an iterate
    // where the elastic candidate measures BETTER (h = 1.0000382 at the entry), so the guard
    // takes it. The site is still reached with an offer under kRestore and the solve still
    // ends certified kInfeasible (asserted below in both configs); the WORSE-candidate
    // refusal this fixture is named for is Release's reading. Release unchanged.
    // Declared mover, Debug only: 1 -> 0. THE STAGNATION READING (walk_engine.h)
    // takes Debug's walk off the idle run that delayed its request, and Debug reaches the
    // ladder's exhaustion where Release does: the refusal is now both configurations' reading.
    // WHICH candidate the ladder's exhaustion offers (and so whether the guard refuses it) is
    // the route (off the reference build an AVX-512 MKL runner took one, seeded_rows = 1): the
    // refusal is the reference build's reading, recorded elsewhere. The site reached with an offer
    // and the certified verdict below are the portable contract.
#if HVEN_TEST_ROUTE_REFERENCE
    EXPECT_EQ(0, seeded_rows(sol)) << "h(x + p_elastic) = 3 > 1 = h(x): refused";
#else
    hven::test_support::record_off_reference_route(
        "worse_elastic_candidate_refused",
        fmt::format("seeded_rows={} history_rows={}", seeded_rows(sol), sol.history.size()));
#endif
    ASSERT_FALSE(sol.history.empty());
    EXPECT_TRUE(sol.history.back().sqp->elastic.value_or(false))
        << "and the site was REACHED with an offer";
    EXPECT_EQ(StepVerdict::kRestore,
              sol.history.back().sqp->verdict.value_or(hven::StepVerdict::kReject));
    EXPECT_EQ(SolveStatus::kInfeasible, sol.status);
    EXPECT_TRUE(hven::test_support::stationary_and_unproved(sol));
}

// A ZERO STEP IS NOT A CANDIDATE. This fixture's ladder exhausts AT the bound
// with p_elastic = 0, so x + p_elastic IS x and a "seeded" flag would be a
// lie. Every mode: no seed, and the certificate is the file's usual one.
TEST(SqpSolverRestorationSeed, AZeroElasticStepIsNotACandidate) {
    for (const QpMode mode : kSeedModes) {
        SCOPED_TRACE(seed_mode_name(mode));
        BoxBlockedEqualityModel model;
        SqpOptions opts = with_sqp_walk();
        opts.qp_mode = mode;
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

        EXPECT_EQ(0, seeded_rows(sol));
        // WHAT THE ZERO-STEP CHECK BUYS is not the refusal (a candidate equal to
        // x fails the strict guard anyway) but NOT PAYING for the guard query:
        // deleting it spends a sixth full evaluation here. Measured, both configs.
        EXPECT_EQ(5, sol.counters.evals_full) << "no guard evaluation was spent on a zero step";
        EXPECT_EQ(SolveStatus::kInfeasible, sol.status);
        EXPECT_TRUE(sol.infeasibility_certified);
        EXPECT_NEAR(sol.x(0), 1.0, 1e-9);
    }
}

// A CANDIDATE THE MODEL CANNOT MEASURE IS REFUSED: every offer here is a
// TRIAL whose bundle is non-finite, so the site refuses it on the bundle --
// before any query, and without reclassifying the trial's own.
TEST(SqpSolverRestorationSeed, ANonFiniteEvaluationAtTheCandidateIsRefused) {
    NanAwayFromStartModel model;
    SqpOptions opts = with_sqp_walk();
    opts.common.max_iterations = 60;
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    EXPECT_EQ(0, seeded_rows(sol));
    // THE COUNT IS THE PIN: discriminating on the measured h instead of on the
    // OFFER's shape sent this NaN-h trial down the unmeasured arm and spent a
    // fresh full query there. Measured at 3 in both configs.
    EXPECT_EQ(3, sol.counters.evals_full) << "a measured non-finite trial is refused for FREE";
    EXPECT_GE(sol.counters.restoration_iters, 1) << "fixture premise: the phase RAN";
    ASSERT_FALSE(sol.history.empty());
    // THE NON-FINITE-POINT GUARD (`cand.x->allFinite()`) IS DELIBERATELY
    // UNPINNED and disowned here: no kOptimal elastic rung and no judged trial
    // can produce a non-finite POINT, so it is defensive, not reachable.
}

// A CANDIDATE WITH A NON-FINITE JACOBIAN (values finite): jacobian_values_finite
// (sqp_solver.cpp) is the only screen against it. k sweeps [1, 40) -- EXISTS a
// refused-candidate k (certifies, no seed) and NO k with mutant M7's taken-then-died signature.
static void
run_a_jacobian_poisoned_candidate_is_refused_not_taken(hven::linear::DensePolicy policy) {
    // THE CANDIDATE'S OWN k is build-arithmetic-dependent in general; every
    // OTHER k is unaffected by the mutant M7 below, since the guard is read
    // only inside the candidate-seeding block enter_restoration owns.
    bool found_refused_signature = false;
    Index refused_at_k = -1;
    Index refused_count = 0;
    for (Index k = 1; k < 40; ++k) {
        SCOPED_TRACE(fmt::format("k = {}", k));
        JacobianPoisonedAtOrdinalModel model(k);
        SqpOptions opts;
        opts.linear.dense_policy = policy;
        // The entry repair releases a seed pin dependent on the
        // equalities on this knife-edge model, and the candidate premise below
        // belongs to the trajectory without the independent working set (answer unchanged either
        // way).
        opts.qp.independent_working_set = false;
        opts.common.max_iterations = 200;
        opts.qp.working_set_algebra = QpWorkingSetAlgebra::kRefactorize;
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

        const bool refused_signature =
            static_cast<bool>(hven::test_support::stationary_and_unproved(sol)) &&
            seeded_rows(sol) == 0 && sol.counters.restoration_iters >= 1 &&
            sol.counters.nonfinite_step_rollbacks == 0 && model.poisoned == 1;
        // THE KILL: mutant M7 (jacobian_values_finite dropped) reaches this
        // signature at the candidate's own k -- taken, poisoned, sub-solve dies.
        const bool m7_signature = seeded_rows(sol) == 1 && model.poisoned >= 1 &&
                                  sol.status == SolveStatus::kNumericalError &&
                                  sol.counters.restoration_iters == 0;
        EXPECT_FALSE(m7_signature) << "the Jacobian screen let a poisoned candidate through and "
                                      "the sub-solve died on it (M7's signature)";
        // RE-PREMISED with the non-finite step rollback. BASE: k = 2..8 ended
        // numerical_error at (1.118, 1.118) -- the poisoned point was stepped from.
        // HEAD: the first major after the commit finds the poisoned Jacobian non-finite
        // and rolls the step back (nonfinite_step_rollbacks >= 1); the solve then reaches
        // the CORRECT certified kInfeasible at the analytic point (0.7071, 0.7071)
        // without a non-finite subproblem. The poisoned ordinal is still fetched
        // (poisoned >= 1), and the kill half above holds at every k.
        if (k >= 2 && k <= 8) {
            EXPECT_EQ(sol.status, SolveStatus::kInfeasible);
            EXPECT_TRUE(hven::test_support::stationary_and_unproved(sol));
            EXPECT_NEAR(sol.x(0), std::sqrt(0.5), 1e-3);
            EXPECT_NEAR(sol.x(1), std::sqrt(0.5), 1e-3);
            EXPECT_EQ(sol.counters.diagnostics.nonfinite_subproblems, 0);
            EXPECT_GE(model.poisoned, 1);
            EXPECT_GE(sol.counters.nonfinite_step_rollbacks, 1);
        }
        if (refused_signature) {
            found_refused_signature = true;
            refused_at_k = k;
            ++refused_count;
        }
    }
    // THE NAME IS KEPT (it appears in frozen inventories and mutant records): the Jacobian
    // screen still refuses any poisoned candidate it is shown, and no k takes one.
    // RE-PREMISED AGAIN: the screen's refused-candidate signature is keyed on
    // `nonfinite_step_rollbacks == 0` too -- a poisoned ordinal that the step rollback
    // handles (k = 2..8, asserted in the loop) is not the screen refusing a candidate.
    //
    // RE-PREMISED (the family note). The refused-candidate signature required
    // `model.poisoned == 1`, i.e. that the candidate's DERIVATIVES were fetched and
    // the Jacobian screen then refused it. With the h comparison refusing the
    // candidate first, no k in [1, 40) reaches the poisoned ordinal at all, so the
    // existential premise is unreachable and is re-derived as its absence.
    //
    // THE SAFETY HALF IS UNCHANGED AND IS WHAT THIS TEST IS FOR: `m7_signature` is
    // asserted FALSE at every k inside the loop, so mutant M7 (the
    // `jacobian_values_finite` screen dropped) is still killed here -- a poisoned
    // candidate taken, the sub-solve dying on it, seeded_rows 1 and
    // restoration_iters 0 -- and the screen's own arm keeps that coverage. What the
    // change costs is the demonstration that the screen is REACHED on this model,
    // and that is stated rather than hidden.
    if (policy == hven::linear::DensePolicy::kNever) {
#if HVEN_TEST_ROUTE_REFERENCE
        EXPECT_FALSE(found_refused_signature)
            << "a k in [1, 40) reached the Jacobian screen again (k = " << refused_at_k
            << "): the h guard no longer refuses the candidate first, and the existential "
               "premise above can be reinstated";
        EXPECT_EQ(-1, refused_at_k);
#else
        // RS-6b: that no k reaches the screen is a ROUTE absence measured at the reference
        // dispatch; Windows MKL (off-reference) reached it at k = 20 and refused the candidate,
        // which is the screen doing its job. Off the reference build the route is recorded and
        // the safety half (m7_signature false at every k, asserted in the loop) is the contract.
        hven::test_support::record_off_reference_route(
            "jacobian_screen_k_sparse",
            fmt::format("found={} refused_at_k={} refused_count={}", found_refused_signature,
                        refused_at_k, refused_count));
#endif
    } else {
        // Dense arm: exactly ONE k reaches the Jacobian screen and sees it refuse the
        // candidate (the existential premise is back, at a config-dependent k); the
        // safety half (m7_signature false at every k) is asserted in the loop.
#if HVEN_TEST_ROUTE_REFERENCE
        EXPECT_TRUE(found_refused_signature);
        EXPECT_EQ(1, refused_count);
        // Which k it is follows the rounding, so it is asserted on the build it was read on.
        switch (hven::test_support::rounding_column()) {
        case hven::test_support::RoundingColumn::kRelease:
            if (!hven::test_support::kSaferFast) {
                EXPECT_EQ(18, refused_at_k); // 16 under fast-math
            }
            break;
        case hven::test_support::RoundingColumn::kDebug:
            EXPECT_EQ(17, refused_at_k);
            break;
        case hven::test_support::RoundingColumn::kNone:
            break;
        }
#else
        hven::test_support::record_off_reference_route(
            "jacobian_screen_k", fmt::format("found={} refused_at_k={} refused_count={}",
                                             found_refused_signature, refused_at_k, refused_count));
#endif
    }
}

TEST(SqpSolverRestorationSeed, AJacobianPoisonedCandidateIsRefusedNotTaken) {
    run_a_jacobian_poisoned_candidate_is_refused_not_taken(hven::linear::DensePolicy::kNever);
}

// DENSE-ARM TWIN of SqpSolverRestorationSeed.AJacobianPoisonedCandidateIsRefusedNotTaken.
// The kNever test above is kept as it was; this one runs the same fixture on the default (kAuto,
// the dense arm) with that arm's own readings: exactly one k (18 Release, 17 Debug) reaches the
// Jacobian screen and sees it refuse. Exact readings are pinned on the reference build only
// (Linux/MKL, per Release/Debug); elsewhere (macOS/Accelerate: UNOBSERVED) the route is recorded
// and only status-level contracts are asserted.
TEST(SqpSolverRestorationSeed, AJacobianPoisonedCandidateIsRefusedNotTakenDenseArm) {
    run_a_jacobian_poisoned_candidate_is_refused_not_taken(hven::linear::DensePolicy::kAuto);
}

// THE RADIUS FLOOR'S SITE, whose candidate is the REJECTED TRIAL and whose
// violation is already judged (so the guard is free). Measured at the floor
// (Release): the trial reads h = 1.00053814 against the entry's 1.00053914.
static void run_the_off_diagonal_start_offers_the_ladder_step_and_the_guard_refuses_it(
    hven::linear::DensePolicy policy) {
    const Index want_seeded = policy == hven::linear::DensePolicy::kAuto ? 1 : 0;
    (void)want_seeded; // read on the reference build only
    InfeasibleCircleLineModel model(1.0, 0.0);
    SqpOptions opts = with_sqp_walk();
    opts.advanced.elastic_funnel_restoration = false; // resto-slow: pins the exhaustion route
    opts.linear.dense_policy = policy;
    opts.trust_region_min = 1e-5;
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    // RE-PREMISED (the family note): 1 -> 0. The FLOOR'S OWN SIGNATURE -- a
    // kReject verdict on the requesting row, where the ladder's exhaustion writes
    // kRestore -- is this fixture's subject and is asserted off the history.
#if HVEN_TEST_ROUTE_REFERENCE
    ASSERT_EQ(want_seeded, seeded_rows(sol));
    EXPECT_EQ(want_seeded == 0, seeded_row(sol) == nullptr);
#endif
    // RE-DERIVED WITH THE SITE (see
    // `TheElasticExhaustionPreemptsTheRadiusFloorOnThisModel` for the measurement):
    // on this model the radius never shrinks, so the floor is not the site any more.
    // The request is raised by the elastic tier's exhaustion, whose signature on the
    // requesting row is kRestore where the floor's is kReject, and the seed offered
    // there is the LADDER's own step rather than a rejected trial. MEASURED: the
    // whole history is kAccept then kRestore, with tr_radius 1 on both rows.
    bool saw_restore_row = false;
    bool saw_reject_row = false;
    for (const IterationRecord &r : sol.history) {
        saw_restore_row = saw_restore_row || r.sqp->verdict.value_or(hven::StepVerdict::kReject) ==
                                                 StepVerdict::kRestore;
        // 12b-2: an absent verdict (the stepless first record) is no row's verdict.
        saw_reject_row = saw_reject_row || r.sqp->verdict.value_or(hven::StepVerdict::kRestore) ==
                                               StepVerdict::kReject;
    }
#if HVEN_TEST_ROUTE_REFERENCE
    // Dense arm: the FLOOR'S OWN signature is back -- a kReject row, no kRestore row.
    EXPECT_EQ(policy != hven::linear::DensePolicy::kAuto, saw_restore_row)
        << "the ladder's exhaustion is the site now";
    EXPECT_EQ(policy == hven::linear::DensePolicy::kAuto, saw_reject_row)
        << "a kReject row is back: the radius floor is the site again and this fixture's "
           "original read-out can be reinstated";
#else
    hven::test_support::record_off_reference_route(
        "off_diagonal_site", fmt::format("seeded_rows={} saw_restore_row={} saw_reject_row={}",
                                         seeded_rows(sol), saw_restore_row, saw_reject_row));
#endif
    EXPECT_EQ(SolveStatus::kInfeasible, sol.status);
    EXPECT_TRUE(hven::test_support::stationary_and_unproved(sol));
}

TEST(SqpSolverRestorationSeed, TheOffDiagonalStartOffersTheLadderStepAndTheGuardRefusesIt) {
    run_the_off_diagonal_start_offers_the_ladder_step_and_the_guard_refuses_it(
        hven::linear::DensePolicy::kNever);
}

// DENSE-ARM TWIN of
// SqpSolverRestorationSeed.TheOffDiagonalStartOffersTheLadderStepAndTheGuardRefusesIt. The kNever
// test above is kept as it was; this one runs the same fixture on the default (kAuto, the dense
// arm) with that arm's own readings: the seed is taken and the radius floor (a kReject row, no
// kRestore row) is the site. Exact readings are pinned on the reference build only (Linux/MKL, per
// Release/Debug); elsewhere (macOS/Accelerate: UNOBSERVED) the route is recorded and only
// status-level contracts are asserted.
TEST(SqpSolverRestorationSeed, TheOffDiagonalStartOffersTheLadderStepAndTheGuardRefusesItDenseArm) {
    run_the_off_diagonal_start_offers_the_ladder_step_and_the_guard_refuses_it(
        hven::linear::DensePolicy::kAuto);
}

// THE GUARD, AND THE PHASE, ARE ON THE CALLER'S SCALE, pinned where the two
// scales genuinely differ: row 0 carries the factor 1e-2 and rows 1-2 carry 1,
// so engine-scale h and caller-scale h rank this box's two ends oppositely.
TEST(SqpSolverRestorationSeed, TheGuardAndThePhaseRunOnTheCallerScale) {
    for (const QpMode mode : kSeedModes) {
        SCOPED_TRACE(seed_mode_name(mode));
        BoxWatchingSpreadModel model;
        SqpOptions opts;
        // The fixture's inconsistency is a dependent row pair; the equality basis removes it.
        opts.advanced.equality_basis = false;
        // The taken seed belongs to the trajectory of the walk without the independent working
        // set (the ipm mode takes none with the option on).
        opts.qp.independent_working_set = false;
        opts.common.max_iterations = 60;
        opts.qp_mode = mode;
        opts.row_scaling = true;
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

        // THE FIXTURE'S PREMISE, asserted rather than assumed: scaling ran and
        // the row factors are NON-UNIFORM by two orders.
        ASSERT_TRUE(sol.scaling.active);
        EXPECT_NEAR(sol.scaling.row_min, 0.01, 1e-12);
        EXPECT_NEAR(sol.scaling.row_max, 1.0, 1e-12);

        // RE-PREMISED (the family note): 1 -> 0. The two scales' OPPOSITE ordering
        // of the offer was a 1.5e-13 relative margin (50000 -> 49999.999999992513
        // taken on the caller scale, 500 -> 500.00000000006105 refused on the
        // engine's), which is the thinnest of the family's edges; the polish's answers put
        // both sides of it on the refusing side. What this fixture still asserts,
        // and it is the rule's own subject, is that the guard and the phase read
        // the CALLER's scale: the phase minimizes the caller-scale h and lands at
        // x0 = 1 where the engine-scale measure would have stopped at x0 = 0.
        // OFF THE REFERENCE BUILD the offer's verdict is a route: a 1.5e-13 relative margin
        // decides it, and since the dense-default flip this fixture factors on the dense arm, whose
        // kernels MKL picks per CPU (the AVX-512 Intel runners of CI runs 43501262925 and
        // 43655190606 take the seed on the walk, seeded_rows 1). Recorded, not pinned; the subject
        // -- the phase on the caller's scale, x0 = 1, a certified kInfeasible, no point off the box
        // -- is asserted below on every build.
#if HVEN_TEST_ROUTE_REFERENCE
        ASSERT_EQ(0, seeded_rows(sol));
        EXPECT_EQ(nullptr, seeded_row(sol));
#else
        hven::test_support::record_off_reference_route(
            std::string("caller_scale_seed_") + seed_mode_name(mode),
            fmt::format("seeded_rows={}", seeded_rows(sol)));
#endif
        bool saw_restore_row = false;
        for (const IterationRecord &r : sol.history) {
            saw_restore_row =
                saw_restore_row ||
                r.sqp->verdict.value_or(hven::StepVerdict::kReject) == StepVerdict::kRestore;
        }
        EXPECT_TRUE(saw_restore_row);
        // AND THE TWO SCALES ORDER THE OFFER OPPOSITELY, which is what makes
        // this pin bite: measured caller 50000 -> 49999.999999992513 (taken) and
        // engine 500 -> 500.00000000006105 (refused), on a tiny x0 displacement.
        EXPECT_EQ(SolveStatus::kInfeasible, sol.status);
        // The phase minimizes that SAME caller-scale h and lands at x0 = 1, where
        // the engine-scale measure would have stopped at x0 = 0.
        EXPECT_TRUE(sol.infeasibility_certified);
        EXPECT_NEAR(sol.x(0), 1.0, 1e-9);
        // RE-PINNED (declared): x(1) was pinned at 0. On the box the
        // caller-scale h is flat in x(1) wherever x(0) >= 0.001 x(1) (the two kFlat rows'
        // x(1) terms cancel), so x(1) is any point of that face; walk and ssn reached 0
        // through a restoration QP certified kOptimal with a lower pin priced -1e10, which
        // the certificate's sign half now refuses, and they land at 0.5. Asserted: on the box.
        EXPECT_GE(sol.x(1), 0.0);
        EXPECT_LE(sol.x(1), 1.0);

        // AND NO POINT THE SOLVE EVALUATED LEFT THE BOX, the seeded start
        // included. The QP carries the box (build_subproblem), so the clamp on
        // x + p_elastic is DEFENSIVE and is deliberately left unpinned.
        EXPECT_GT(model.points, 0);
        EXPECT_LE(model.worst_excursion, 1e-9) << "worst box excursion over every evaluated point";
    }
}

// THE SEED'S EVALUATION IS COUNTED ONCE. A taken TRIAL candidate is an
// UPGRADE of a query already charged values-only, so it is RECLASSIFIED
// (--values, ++full). No count is pinned: the trajectory's length is not the
// subject, and it moves with the build type, the arm and the engine. The two
// counters are held against what the model was asked instead.
static void run_the_seeds_evaluation_is_counted_exactly_once(hven::linear::DensePolicy policy) {
    SeedCountingModel model(2.0, 2.0);
    SqpOptions opts;
    opts.advanced.elastic_funnel_restoration = false; // resto-slow: pins the exhaustion route
    opts.linear.dense_policy = policy;
    // The entry repair releases a seed pin dependent on the
    // equalities on this knife-edge model, and the candidate premise below
    // belongs to the trajectory without the independent working set (answer unchanged either way).
    opts.qp.independent_working_set = false;
    // The fixture's inconsistency is a dependent row pair; the equality basis removes it.
    opts.advanced.equality_basis = false;
    opts.common.max_iterations = 200;
    opts.qp.working_set_algebra = QpWorkingSetAlgebra::kRefactorize;
    // The PARTITION below counts row reads; the column rule's start-point Jacobian
    // probe (default kAuto) is a counted query with none, pinned in
    // test_column_scaling.cpp.
    opts.column_scaling = SqpColumnScaling::kOff;
    // RE-PREMISED AT qp-cert-contract (declared;
    // docs/notes/2026-12-qp-certificate-driver-contract.md, CHANGELOG). The seed this fixture takes
    // is the elastic ladder's step, and at the default feasibility_tol 1e-6 the rung's QP answer
    // ends kInexact on a gray row of 4.77e-7 relative -- 4.8x the driver's acceptance bound 0.1 x
    // feasibility_tol -- so the driver refuses it, the ladder ends, and no candidate exists to take
    // (measured). The subject is the COUNTING of a taken seed's evaluation, not the tolerance: at
    // feasibility_tol 1e-5 the bound is 1e-6, the same rung answers are accepted as ordinary steps,
    // the take is back.
    opts.common.feasibility_tol = 1e-5;
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    // THE TAKE SURVIVES HERE -- this is the one fixture of the family whose
    // candidate still measures better -- so the in-place upgrade happens.
    //
    // The take is the route (macOS takes another), so it is the reference build's. The partition
    // identity below is bookkeeping and holds on any route; with no take the in-place upgrade just
    // is not exercised.
#if HVEN_TEST_ROUTE_REFERENCE
    ASSERT_EQ(1, seeded_rows(sol)) << "fixture premise: a candidate was TAKEN";
    ASSERT_EQ(SolveStatus::kInfeasible, sol.status)
        << "premise: the phase ends at a restored point, which the Jacobian count below reads";
    // THE SECOND COUNT, WHICH THE PARTITION CANNOT REPLACE: an upgrade charged to neither counter
    // leaves their sum alone. The model sees it, for the upgrade reads the Jacobian. Every query
    // charged to evals_full reads cE's Jacobian once, as does each of the second-order check's
    // Jacobian-only evaluations. Beyond those it is read where no query is charged: once when an
    // assembly is laid out (the main one, and one layout per phase run), and once more per restored
    // point, one read where the objective's gradient is added after the rows.
    // A phase runs once per entry only without an escape and without a restart with regularized
    // curvature, so the count below holds only then.
    ASSERT_EQ(0, sol.counters.diagnostics.restoration_second_order_escapes);
    ASSERT_EQ(0, sol.counters.diagnostics.restoration_curvature_switches);
    EXPECT_EQ(sol.counters.evals_full +
                  sol.counters.diagnostics.restoration_second_order_jacobian_evals + 1 +
                  2 * sol.counters.restoration_entries,
              model.n_jac_e)
        << "a query that read derivatives was not charged to evals_full";
#else
    hven::test_support::record_off_reference_route(
        "seed_eval_counted_once",
        fmt::format("seeded_rows={} evals_full={} evals_values={} n_ce={} n_jac_e={}",
                    seeded_rows(sol), sol.counters.evals_full,
                    sol.counters.diagnostics.evals_values, model.n_ce, model.n_jac_e));
#endif
    // EVERY QUERY IS CHARGED ONCE: a query reads cE once, whether or not it is upgraded later.
    EXPECT_EQ(sol.counters.evals_full + sol.counters.diagnostics.evals_values, model.n_ce)
        << "the two counters PARTITION the model queries -- a fresh eval_nlp in place of the "
           "in-place upgrade adds an eval_ce and breaks this";
}

TEST(SqpSolverRestorationSeed, TheSeedsEvaluationIsCountedExactlyOnce) {
    run_the_seeds_evaluation_is_counted_exactly_once(hven::linear::DensePolicy::kNever);
}

// DENSE-ARM TWIN of SqpSolverRestorationSeed.TheSeedsEvaluationIsCountedExactlyOnce: the same
// fixture and the same two counts on the default (kAuto, the dense arm).
TEST(SqpSolverRestorationSeed, TheSeedsEvaluationIsCountedExactlyOnceDenseArm) {
    run_the_seeds_evaluation_is_counted_exactly_once(hven::linear::DensePolicy::kAuto);
}

// THE SAME FIXTURE UNDER THE SHIPPED DEFAULT (kAuto): below the gate the
// solve is the kOff solve plus the rule's one Jacobian probe, charged to evals_values
// and nothing else -- so the seed's evaluation is still counted exactly once.
TEST(SqpSolverRestorationSeed, TheSeedsEvaluationIsCountedExactlyOnceUnderTheDefaultPlusProbe) {
    SqpOptions opts;
    opts.advanced.elastic_funnel_restoration = false; // resto-slow: pins the exhaustion route
    opts.qp.independent_working_set = false;
    opts.advanced.equality_basis = false;
    opts.common.max_iterations = 200;
    opts.qp.working_set_algebra = QpWorkingSetAlgebra::kRefactorize;
    // qp-cert-contract: the sibling's tolerance window (see its RE-PREMISED note): the take needs
    // the elastic rung's answer to be acceptable.
    opts.common.feasibility_tol = 1e-5;
    SeedCountingModel off_model(2.0, 2.0);
    SqpOptions off = opts;
    off.column_scaling = SqpColumnScaling::kOff;
    const SqpResult a =
        SqpSolver(off).solve(hven::detail::problem_ref(off_model), (off_model).start_point());
    SeedCountingModel model(2.0, 2.0);
    const SqpResult b =
        SqpSolver(opts).solve(hven::detail::problem_ref(model), (model).start_point());
    ASSERT_FALSE(b.scaling.columns_active) << "fixture premise: below the gate";
    // That a candidate was TAKEN is the route (see the sibling above); the probe's accounting
    // below is bookkeeping that holds with or without a take.
#if HVEN_TEST_ROUTE_REFERENCE
    ASSERT_EQ(1, seeded_rows(b)) << "fixture premise: a candidate was TAKEN";
#else
    hven::test_support::record_off_reference_route(
        "seed_eval_counted_once_plus_probe",
        fmt::format("seeded_rows={} evals_full={} evals_values={}", seeded_rows(b),
                    b.counters.evals_full, b.counters.diagnostics.evals_values));
#endif
    EXPECT_EQ(a.status, b.status);
    EXPECT_EQ(a.counters.evals_full, b.counters.evals_full);
    EXPECT_EQ(a.counters.diagnostics.evals_values + 1, b.counters.diagnostics.evals_values)
        << "the probe is the only addition";
    EXPECT_EQ(off_model.n_ce, model.n_ce) << "the probe reads Jacobians, not values";
}

// =========================================================================
// THE RESTORATION EXCURSION RECORD.
// =========================================================================
//
// FIVE COUNTERS AND NO BEHAVIOUR: `restoration_entries` plus the four
// absolutes `(h_in, h_out, f_in, f_out)` of the LAST measured entry. An
// earlier analysis measured a restoration that bought feasibility at
// eleven orders of objective and showed that NO counter said so -- the phase
// produces no history row by contract, and `restoration_iters` is a count.
// These four are that reading, and the tests below pin them AGAINST EVIDENCE
// THE RECORD DOES NOT PRODUCE: the requesting row's own `violation_l1` and
// `f`, the value the funnel is re-based on, the row at the restored point, and
// a certificate's independently recomputed h. A record that agreed only with
// itself would pin nothing.

TEST(SqpSolverRestorationExcursion, TheResumeArmRecordsTheCallersOwnExcursion) {
    StalledValleyModel model;
    SqpOptions opts;
    opts.trust_region_initial = 8.0; // SqpSolverRestoration.RestorationRecoversAndResumes' options
    opts.common.max_iterations = 60;
    FunnelLog log;
    record_funnel_into(opts, &log);
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    ASSERT_EQ(log.resumes.size(), 1u) << "fixture premise: exactly one RESUME";
    EXPECT_EQ(sol.counters.restoration_entries, 1)
        << "one phase ran and was measured, whatever its iteration count";
    EXPECT_GT(sol.counters.restoration_iters, 0);

    // THE ENTRY HALF IS THE REQUESTING ITERATE'S OWN MEASUREMENT. Row 4 is the
    // row that carries the kRestore verdict (the sibling test pins that), and
    // its `violation_l1` and `f` are computed by the driver from the SAME
    // bundle this record reads -- so the agreement is exact, not approximate,
    // and a record taken at the wrong point (the seed, or the restored point)
    // would break it.
    ASSERT_GE(sol.history.size(), 6u);
    // 12b-2: the request (trial 4) is on the hand-back record 5; h_in and f_in are the STATE at
    // the requesting point 4.
    ASSERT_EQ(sol.history[5].sqp->verdict, std::optional<StepVerdict>(StepVerdict::kRestore));
    EXPECT_DOUBLE_EQ(sol.counters.diagnostics.restoration_h_in, sol.history[4].sqp->violation_l1);
    EXPECT_DOUBLE_EQ(sol.counters.diagnostics.restoration_f_in, sol.history[4].f.value());
    EXPECT_GT(sol.counters.diagnostics.restoration_h_in, opts.common.feasibility_tol)
        << "the phase was entered at an INFEASIBLE point -- that is what h_in is for";

    // THE EXIT HALF. `h_out` is the `h_r` the funnel was re-based with; the
    // resume decision read `restoration_feas_out` (the sufficient-reduction resume rule), the
    // inf-norm the l1 `h_out` bounds, so both sit inside feas_tol on a resume.
    EXPECT_LE(sol.counters.diagnostics.restoration_h_out, opts.common.feasibility_tol);
    EXPECT_LE(sol.counters.diagnostics.restoration_feas_out, opts.common.feasibility_tol);
    EXPECT_LE(sol.counters.diagnostics.restoration_feas_out,
              sol.counters.diagnostics.restoration_h_out);
    EXPECT_DOUBLE_EQ(sol.counters.diagnostics.restoration_h_out, log.resumes[0]);
    // And `f_out` is the objective the solve CARRIES FORWARD: the restored
    // point becomes the iterate, so the first row after the resume reports it.
    EXPECT_DOUBLE_EQ(sol.counters.diagnostics.restoration_f_out, sol.history[5].f.value());
    // AND THE SUB-SOLVE'S OWN VERDICT. On THIS fixture the phase
    // both converged and returned a point inside `feas_tol`, so the record
    // names `kOptimal`. It is NOT the resume's cause: the parent takes that
    // decision on `restoration_feas_out <= feas_tol` alone, before it looks at this
    // status at all (a review correction fixed the note that said otherwise). Pinning it
    // here is what makes the field's OTHER values evidence rather than
    // decoration.
    EXPECT_EQ(sol.counters.diagnostics.restoration_sub_status, RestorationSubStatus::kOptimal);
    // THE EXCURSION THIS FIXTURE MADE, recorded rather than asserted as a
    // bound: it is a recovery, and a benign one.
    ::testing::Test::RecordProperty(
        "excursion",
        fmt::format("entries={} h {:.10g} -> {:.10g}  f {:.10g} -> {:.10g}",
                    sol.counters.restoration_entries, sol.counters.diagnostics.restoration_h_in,
                    sol.counters.diagnostics.restoration_h_out,
                    sol.counters.diagnostics.restoration_f_in,
                    sol.counters.diagnostics.restoration_f_out));
}

TEST(SqpSolverRestorationExcursion, TheTerminalArmRecordsThePointItReports) {
    InfeasibleCircleLineModel model;
    SqpOptions opts;
    opts.common.max_iterations = 200;
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    ASSERT_EQ(sol.status, SolveStatus::kInfeasible);
    ASSERT_TRUE(hven::test_support::stationary_and_unproved(sol))
        << "fixture premise: the terminal arm that passed the first-order test";
    EXPECT_EQ(sol.counters.restoration_entries, 1);

    // h_out ABOVE feas_tol is what says this entry took the other arm -- no
    // second field is needed to tell the two apart.
    EXPECT_GT(sol.counters.diagnostics.restoration_h_out, opts.common.feasibility_tol);
    // AND IT IS THE h AT THE POINT THE RESULT REPORTS, recomputed from the
    // model by the certificate helper and not by the engine.
    const SubgradientCertificate c = check_certificate(model, sol, opts.common.feasibility_tol);
    EXPECT_NEAR(sol.counters.diagnostics.restoration_h_out, c.h, 1e-12);
    // `f_out` is the objective of that same reported point -- on this arm the
    // result's own `f` (the solve is unscaled, so no map stands between them).
    EXPECT_DOUBLE_EQ(sol.counters.diagnostics.restoration_f_out, sol.f);
    // The entry half is the requesting row's, which on a terminal exit is the
    // LAST row: the phase pushes none of its own.
    ASSERT_FALSE(sol.history.empty());
    EXPECT_DOUBLE_EQ(sol.counters.diagnostics.restoration_h_in,
                     sol.history.back().sqp->violation_l1);
    EXPECT_DOUBLE_EQ(sol.counters.diagnostics.restoration_f_in, sol.history.back().f.value());
    // AND THE ARM IS NAMED, NOT INFERRED. A terminal exit that passed the
    // first-order test is reachable from the sub-solve's own `kOptimal` and from
    // nothing else -- the test hangs off that switch arm -- so this pin and the
    // `ASSERT_TRUE` above are two readings of one fact, taken from opposite ends
    // of the phase.
    EXPECT_EQ(sol.counters.diagnostics.restoration_sub_status, RestorationSubStatus::kOptimal);
}

TEST(SqpSolverRestorationExcursion, ARefusedSecondRequestLeavesTheFirstEntrysRecord) {
    RunawayValleyModel model;
    SqpOptions opts = with_sqp_walk();
    opts.trust_region_initial =
        8.0; // SqpSolverRestoration.SecondRequestIsCappedAndReported' options
    opts.common.max_iterations = 60;
    opts.advanced.max_restoration_entries = 1;
    FunnelLog log;
    record_funnel_into(opts, &log);
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    // kNumericalError since the failure-ladder change: a refused request is never
    // spelled kInfeasible.
    ASSERT_EQ(sol.status, SolveStatus::kNumericalError);
    ASSERT_EQ(log.resumes.size(), 1u) << "fixture premise: one serviced request, one refused";
    // THE CAP EXIT RAN NO PHASE AND MEASURED NOTHING, so it moves neither the
    // count nor the four absolutes: this solve requested restoration TWICE and
    // reports ONE entry.
    EXPECT_EQ(sol.counters.restoration_entries, 1);
    // And the record is still the SERVICED entry's -- which resumed, so its
    // h_out is inside feas_tol even though the solve ends unsuccessfully. A
    // reader that inferred the exit from the record alone would be wrong, and
    // that is the point of `infeasibility_certified` being the field that says
    // which exit this is.
    EXPECT_LE(sol.counters.diagnostics.restoration_h_out, opts.common.feasibility_tol);
    EXPECT_DOUBLE_EQ(sol.counters.diagnostics.restoration_h_out, log.resumes[0]);
    EXPECT_FALSE(sol.infeasibility_certified);
    // The sub-status is the SERVICED entry's too: the refusal ran no sub-solve,
    // so there is no second status for it to overwrite this one with.
    EXPECT_EQ(sol.counters.diagnostics.restoration_sub_status, RestorationSubStatus::kOptimal);
}

TEST(SqpSolverRestorationExcursion, ACleanSolveHoldsNoReading) {
    const HsProblem p = make_hs(1);
    SqpOptions opts;
    opts.common.max_iterations = 60;
    SqpSolver driver(with_sqp_walk(opts));
    const SqpResult sol =
        driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());

    ASSERT_EQ(sol.status, SolveStatus::kOptimal);
    ASSERT_EQ(sol.counters.restoration_iters, 0) << "fixture premise: the phase never ran";
    // THE ABSENCE READING IS THE COUNT, and the four absolutes hold their
    // defaults -- which is why the count and not a sentinel is what a consumer
    // asks: 0.0 is a legal observed violation and a legal observed objective.
    EXPECT_EQ(sol.counters.restoration_entries, 0);
    EXPECT_EQ(sol.counters.diagnostics.restoration_h_in, 0.0);
    EXPECT_EQ(sol.counters.diagnostics.restoration_h_out, 0.0);
    EXPECT_EQ(sol.counters.diagnostics.restoration_f_in, 0.0);
    EXPECT_EQ(sol.counters.diagnostics.restoration_f_out, 0.0);
    // AND THE SUB-STATUS SAYS SO ITSELF (corrected in review). It is
    // the one field of this record that CAN: the four absolutes above have no
    // spare value -- `0.0` is a legal violation and a legal objective -- so
    // their absence is the count, while this field's own enum carries a
    // `kNotRun` zero and spends it here. It shipped as a bare `SolveStatus`
    // defaulting to `kOptimal`, which made this line read "the feasibility
    // sub-solve converged" on a solve that never ran one; that is what the correction
    // withdrew. THE ASSERTION IS THE WHOLE POINT OF THE CHANGE.
    EXPECT_EQ(sol.counters.diagnostics.restoration_sub_status, RestorationSubStatus::kNotRun);
}

// THE FIELD IS NOT A CONSTANT, and this is the fixture that says so:
// ONE model, ONE restoration phase, TWO different sub-solve outcomes, told apart
// by this key and by nothing else the counters carry.
//
// `InfeasibleCircleLineModel` is the certified fixture above. Given room, its
// feasibility sub-solve CONVERGES -- that is what makes the certificate gate
// reachable at all. Given a budget that ends just after the request, the
// parent lends the sub-solve what is left (`ropts.max_iter = eff_max_iter -
// spent`, sqp_solver.cpp) and the sub-solve spends it: it returns `kIterationLimit`
// from the same call site, at the same arm of the phase, having measured a
// point the parent then reports.
//
// WHAT WAS UNOBSERVABLE BEFORE. The parent's own status is NOT this reading: it
// spells the sub-solve's `kOptimal`-but-still-infeasible arm and the sub-solve's
// own `kInfeasible` arm identically (`kInfeasible`), which is why the proximity-term analysis had
// to infer its rows' arms from row shape. Here the two solves differ in the
// parent status too -- but the pin that matters is that the RECORD names the
// sub-solve's verdict, and the two records differ.
// THE BUDGETS ARE SOLVED FOR, NOT PINNED: the major a restoration request falls on depends on the
// arithmetic of the build and on the factorization arm, so a pinned budget reaches the phase in one
// build and ends before it in the next. The smallest budget at which the phase runs leaves its
// sub-solve one iteration, and one major less ends the solve on the refused request.
struct BudgetedSolve {
    Index budget = 0;
    SqpResult sol;
};

template <class Holds>
static std::optional<BudgetedSolve> smallest_budget_where(const NlpModel &model, SqpOptions opts,
                                                          Holds holds) {
    const Index roomy = opts.common.max_iterations;
    for (Index budget = 1; budget < roomy; ++budget) {
        opts.common.max_iterations = budget;
        SqpResult sol =
            SqpSolver(opts).solve(hven::detail::problem_ref(model), model.start_point());
        if (holds(sol)) {
            return BudgetedSolve{budget, std::move(sol)};
        }
    }
    return std::nullopt;
}

static bool the_phase_ran(const SqpResult &sol) { return sol.counters.restoration_entries == 1; }

static void run_the_sub_status_tells_a_cut_off_sub_solve_from_a_converged_one(
    hven::linear::DensePolicy policy, [[maybe_unused]] const std::string &arm) {
    InfeasibleCircleLineModel model;

    SqpOptions roomy = with_sqp_walk(); // the arms are the walk's two linear algebras
    roomy.linear.dense_policy = policy;
    // The fixture's inconsistency is a dependent row pair; the equality basis removes it.
    roomy.advanced.equality_basis = false;
    roomy.common.max_iterations = 200;
    roomy.advanced.qp_failure_step =
        false; // the route before the failed-subproblem step (see the seed family's note)
    const SqpResult converged =
        SqpSolver(roomy).solve(hven::detail::problem_ref(model), (model).start_point());
    // The fixture premise (the phase ran) is the route: asserted on the reference build; off it
    // the sub-status block is skipped, with the route recorded, when the phase did not run.
#if HVEN_TEST_ROUTE_REFERENCE
    ASSERT_EQ(converged.status, SolveStatus::kInfeasible);
    ASSERT_EQ(converged.counters.restoration_entries, 1);
#else
    if (converged.status == SolveStatus::kInfeasible) {
        EXPECT_TRUE(hven::test_support::stationary_and_unproved(converged))
            << "the point passed the first-order test";
    }
    if (converged.status != SolveStatus::kInfeasible ||
        converged.counters.restoration_entries != 1) {
        hven::test_support::record_off_reference_route(
            "substatus_converged_" + arm,
            fmt::format("status={} restoration_entries={}", static_cast<int>(converged.status),
                        converged.counters.restoration_entries));
        return;
    }
#endif

    // The same solve with as many majors as reach the phase and none more.
    const std::optional<BudgetedSolve> cramped = smallest_budget_where(model, roomy, the_phase_ran);
    ASSERT_TRUE(cramped.has_value())
        << "the roomy solve ran the phase, so some smaller budget reaches it";
    const SqpResult &cut_off = cramped->sol;

    // THE TWO READINGS, AND THEY DISAGREE.
    EXPECT_EQ(converged.counters.diagnostics.restoration_sub_status,
              RestorationSubStatus::kOptimal);
    EXPECT_EQ(cut_off.counters.diagnostics.restoration_sub_status,
              RestorationSubStatus::kIterationLimit);
    EXPECT_NE(converged.counters.diagnostics.restoration_sub_status,
              cut_off.counters.diagnostics.restoration_sub_status);

    // AND EACH AGREES WITH THE EXIT IT IMPLIES. The certificate gate hangs off
    // the sub-solve's `kOptimal` arm, so a cut-off sub-solve cannot certify --
    // and this is a REFUSAL BY ARM, not a refusal by residual.
    EXPECT_TRUE(hven::test_support::stationary_and_unproved(converged));
    EXPECT_FALSE(cut_off.infeasibility_certified);
    EXPECT_EQ(cut_off.status, SolveStatus::kIterationLimit);

    // The record is the not-feasible-enough arm's on BOTH solves: neither
    // resumed, and `restoration_feas_out` above `feas_tol` is what says so (the
    // resume decision's reading since the sufficient-reduction resume rule; `h_out` is the l1 sum
    // beside it).
    EXPECT_GT(converged.counters.diagnostics.restoration_feas_out, roomy.common.feasibility_tol);
    EXPECT_GT(cut_off.counters.diagnostics.restoration_feas_out, roomy.common.feasibility_tol);
    EXPECT_GT(converged.counters.diagnostics.restoration_h_out, roomy.common.feasibility_tol);
    EXPECT_GT(cut_off.counters.diagnostics.restoration_h_out, roomy.common.feasibility_tol);
    // The sub-solve did real work before the budget ended it -- a phase that returned at once would
    // make the pin above a statement about nothing -- and it did the one iteration it was lent.
    EXPECT_EQ(cut_off.counters.restoration_iters, 1) << "at a budget of " << cramped->budget;
}

TEST(SqpSolverRestorationExcursion, TheSubStatusTellsACutOffSubSolveFromAConvergedOne) {
    run_the_sub_status_tells_a_cut_off_sub_solve_from_a_converged_one(
        hven::linear::DensePolicy::kNever, "sparse");
}

// The same fixture on the default (kAuto, the dense arm), where the request falls on another major.
TEST(SqpSolverRestorationExcursion, TheSubStatusTellsACutOffSubSolveFromAConvergedOneDenseArm) {
    run_the_sub_status_tells_a_cut_off_sub_solve_from_a_converged_one(
        hven::linear::DensePolicy::kAuto, "dense");
}

// THE PARENT'S STATUS DISCRIMINATES NONE OF THE THREE, and this
// fixture is that statement made three times at ONE parent status.
//
// The fixture above tells two sub-solve outcomes apart, but its two solves
// differ in the PARENT's status too (`infeasible` against `max_iter`), so a
// reader could take the parent's status for the discriminator and be right by
// accident. The review asked for the same reading at a FIXED parent status.
// Here every solve ends `kIterationLimit` and the three records read `not_run`,
// `optimal` and `max_iter` -- so the field is carrying information that exists
// nowhere else on the result.
//
// AND THE FIRST ARM IS THE ONE ADDED IN REVIEW (the withdrawal of "default
// kOptimal + restoration_entries == 0"). `RunawayValleyModel` one major short
// of its phase REQUESTS restoration -- its last row carries `kRestore` -- and is
// REFUSED for want of majors, which is one of the record's three refusals: the
// phase never ran, nothing was measured, and the record says `not_run` rather
// than a legal success value. Under the shipped-then-withdrawn representation
// this solve reported `optimal` for a feasibility sub-solve it never started,
// AT A PARENT STATUS THAT LOOKS EXACTLY LIKE THE ARM BELOW IT.
static void
run_the_sub_status_discriminates_at_one_parent_status(hven::linear::DensePolicy policy,
                                                      [[maybe_unused]] const std::string &arm) {
    RunawayValleyModel valley;
    SqpOptions valley_options = with_sqp_walk();
    valley_options.linear.dense_policy = policy;
    // The fixture's inconsistency is a dependent row pair; the equality basis removes it.
    valley_options.advanced.equality_basis = false;
    valley_options.trust_region_initial = 8.0;
    valley_options.common.max_iterations = 60;
    // Each arm's budget is solved for (smallest_budget_where). A budget that is not found means the
    // phase did not run on this route: a failure on the reference build, recorded off it.
    const auto missing = [&](const char *which) {
#if HVEN_TEST_ROUTE_REFERENCE
        ADD_FAILURE() << "fixture premise: no budget reaches " << which;
#else
        hven::test_support::record_off_reference_route("discriminates_" + arm,
                                                       std::string("no budget reaches ") + which);
#endif
    };

    // ARM 1 -- requested, refused for budget, NEVER RAN: one major short of the phase.
    const std::optional<BudgetedSolve> first_entry =
        smallest_budget_where(valley, valley_options, the_phase_ran);
    if (!first_entry.has_value()) {
        missing("the valley's phase");
        return;
    }
    ASSERT_GT(first_entry->budget, 1);
    SqpOptions refused = valley_options;
    refused.common.max_iterations = first_entry->budget - 1;
    const SqpResult never_ran =
        SqpSolver(refused).solve(hven::detail::problem_ref(valley), valley.start_point());
    // Fixture premise: the request WAS raised on the last major -- the absence below is a refused
    // phase, not an uneventful solve -- and the refusal ran no phase and measured nothing.
    if (never_ran.status != SolveStatus::kIterationLimit || never_ran.history.empty() ||
        never_ran.history.back().sqp->verdict.value_or(hven::StepVerdict::kReject) !=
            StepVerdict::kRestore ||
        never_ran.counters.restoration_entries != 0) {
        missing("a request refused for want of majors");
        return;
    }
    EXPECT_EQ(never_ran.counters.restoration_iters, 0);
    EXPECT_EQ(never_ran.counters.diagnostics.restoration_sub_status, RestorationSubStatus::kNotRun);

    // ARM 2 -- the SAME model and the SAME options with the majors the phase needs: it
    // runs, converges, and the parent RESUMES on `feas_out <= feas_tol`; the budget is
    // spent there and the solve ends at the same status as arm 1.
    const std::optional<BudgetedSolve> resumed =
        smallest_budget_where(valley, valley_options, [](const SqpResult &sol) {
            return the_phase_ran(sol) && sol.counters.diagnostics.restoration_sub_status ==
                                             RestorationSubStatus::kOptimal;
        });
    if (!resumed.has_value()) {
        missing("the end of the valley's phase");
        return;
    }
    const SqpResult &sub_optimal = resumed->sol;
    if (sub_optimal.status != SolveStatus::kIterationLimit) {
        missing("a resumed solve that is cut off");
        return;
    }
    EXPECT_LE(sub_optimal.counters.diagnostics.restoration_feas_out,
              valley_options.common.feasibility_tol)
        << "this entry RESUMED, and restoration_feas_out is the number that decision was "
           "taken on";
    EXPECT_LE(sub_optimal.counters.diagnostics.restoration_h_out,
              valley_options.common.feasibility_tol);

    // ARM 3 -- a phase that ran and was CUT OFF, at the same parent status
    // again. `InfeasibleCircleLineModel`: the sub-solve spends the one major the
    // parent lends it and returns `kIterationLimit` with h still above
    // feas_tol, so the parent reports that status as its own.
    InfeasibleCircleLineModel circle;
    SqpOptions circle_options = with_sqp_walk();
    circle_options.linear.dense_policy = policy;
    // The fixture's inconsistency is a dependent row pair; the equality basis removes it.
    circle_options.advanced.equality_basis = false;
    circle_options.common.max_iterations = 200;
    // The route before the failed-subproblem step (see the seed family's note).
    circle_options.advanced.qp_failure_step = false;
    const std::optional<BudgetedSolve> cramped =
        smallest_budget_where(circle, circle_options, the_phase_ran);
    if (!cramped.has_value()) {
        missing("the circle's phase");
        return;
    }
    const SqpResult &sub_cut_off = cramped->sol;
    ASSERT_EQ(sub_cut_off.status, SolveStatus::kIterationLimit);
    EXPECT_EQ(sub_cut_off.counters.diagnostics.restoration_sub_status,
              RestorationSubStatus::kIterationLimit);
    EXPECT_GT(sub_cut_off.counters.diagnostics.restoration_feas_out,
              circle_options.common.feasibility_tol)
        << "not resumed";
    EXPECT_GT(sub_cut_off.counters.diagnostics.restoration_h_out,
              circle_options.common.feasibility_tol);
    EXPECT_FALSE(sub_cut_off.infeasibility_certified)
        << "the certificate gate hangs off the sub-solve's kOptimal arm";

    // THE POINT, STATED AS AN ASSERTION. One parent status, three records.
    EXPECT_EQ(never_ran.status, sub_optimal.status);
    EXPECT_EQ(never_ran.status, sub_cut_off.status);
    EXPECT_NE(never_ran.counters.diagnostics.restoration_sub_status,
              sub_optimal.counters.diagnostics.restoration_sub_status);
    EXPECT_NE(never_ran.counters.diagnostics.restoration_sub_status,
              sub_cut_off.counters.diagnostics.restoration_sub_status);
    EXPECT_NE(sub_optimal.counters.diagnostics.restoration_sub_status,
              sub_cut_off.counters.diagnostics.restoration_sub_status);
}

TEST(SqpSolverRestorationExcursion, TheSubStatusDiscriminatesAtOneParentStatus) {
    run_the_sub_status_discriminates_at_one_parent_status(hven::linear::DensePolicy::kNever,
                                                          "sparse");
}

// The same fixture on the default (kAuto, the dense arm), where the requests fall on other majors.
TEST(SqpSolverRestorationExcursion, TheSubStatusDiscriminatesAtOneParentStatusDenseArm) {
    run_the_sub_status_discriminates_at_one_parent_status(hven::linear::DensePolicy::kAuto,
                                                          "dense");
}

// The sufficient-reduction resume's boundary and its certificate guard.
TEST(RestorationResumeReductionOption, RefusesAFractionOutsideTheUnitIntervalByNameAndValue) {
    SqpOptions o;
    EXPECT_DOUBLE_EQ(o.advanced.restoration_resume_reduction, 0.1) << "0.1 by default (RF-1)";
    for (const double bad : {-0.5, 1.0, 2.0, std::numeric_limits<double>::infinity(),
                             std::numeric_limits<double>::quiet_NaN()}) {
        o.advanced.restoration_resume_reduction = bad;
        try {
            SqpSolver driver(o);
            FAIL() << "accepted " << bad;
        } catch (const std::invalid_argument &e) {
            EXPECT_NE(std::string(e.what()).find("restoration_resume_reduction"), std::string::npos)
                << e.what();
        }
    }
    for (const double good : {0.0, 1e-3, 0.999}) {
        o.advanced.restoration_resume_reduction = good;
        EXPECT_NO_THROW(SqpSolver{o}) << good;
    }
    o.advanced.restoration_resume_reduction = 0.25;
    std::ostringstream os;
    dump_options(o, os);
    EXPECT_NE(os.str().find("restoration_resume_reduction = 0.25\n"), std::string::npos);
}

// A CERTIFYING kOptimal never resumes by reduction, however far it cut h.
TEST(RestorationResumeReductionOption, ACertifyingSubSolveKeepsItsCertificate) {
    InfeasibleCircleLineModel model;
    SqpOptions opts;
    opts.common.max_iterations = 200;
    opts.advanced.restoration_resume_reduction = 0.999;
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
    ASSERT_EQ(sol.counters.restoration_entries, 1);
    // THE PREMISE: the entry cut h below the fraction, so only the guard refuses it.
    ASSERT_LE(sol.counters.diagnostics.restoration_h_out,
              0.999 * sol.counters.diagnostics.restoration_h_in);
    EXPECT_EQ(sol.counters.diagnostics.restoration_reduction_resumes, 0);
    EXPECT_EQ(sol.status, SolveStatus::kInfeasible);
    EXPECT_TRUE(hven::test_support::stationary_and_unproved(sol));
}

// THE CERTIFIED EXIT ON A SCALED SOLVE, with non-trivial row factors, two orders apart, on the
// fixture whose whole point is that the engine and caller scales order its offers oppositely.
TEST(SqpSolverRestoration, CertifiesOnAScaledSolve) {
    BoxWatchingSpreadModel model;
    SqpOptions opts;
    // The fixture's inconsistency is a dependent row pair; the equality basis removes it.
    opts.advanced.equality_basis = false;
    opts.common.max_iterations = 60;
    opts.row_scaling = true;
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    // THE FIXTURE'S PREMISE: scaling RAN, and the factors are not all 1.
    ASSERT_TRUE(sol.scaling.active) << "an unscaled solve would test nothing here";
    EXPECT_NEAR(sol.scaling.row_min, 0.01, 1e-12);
    EXPECT_NEAR(sol.scaling.row_max, 1.0, 1e-12);
    ASSERT_LT(sol.scaling.row_min, sol.scaling.row_max) << "the factors must be NON-TRIVIAL";

    ASSERT_EQ(SolveStatus::kInfeasible, sol.status);
    ASSERT_GE(sol.counters.restoration_iters, 1) << "the phase must have RUN";
    EXPECT_TRUE(sol.infeasibility_certified);
    EXPECT_NEAR(sol.x(0), 1.0, 1e-9);
    EXPECT_NEAR(sol.x(1), 0.0, 1e-9);
}

// =========================================================================
// THE CLAMPED START. An entry outside the box (the
// YORKNET's CUTEst x0, 40 components) made the sub-solve's first QP
// box-infeasible. The wrapper's start is the entry CLAMPED into the box, with
// the rows re-read there; an in-box entry is the wrapper that shipped.
// =========================================================================
namespace {
// min 0  s.t.  x0 + x1 - 1 = 0,  x0 - x1 - 3 <= 0,  0 <= x <= 5.
class BoxedLineModel : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 1; }
    double eval_f(const Vec &) const override { return 0.0; }
    Vec eval_grad(const Vec &) const override { return Vec::Zero(2); }
    Vec eval_ce(const Vec &x) const override { return Vec::Constant(1, x(0) + x(1) - 1.0); }
    Vec eval_ci(const Vec &x) const override { return Vec::Constant(1, x(0) - x(1) - 3.0); }
    SpMatRM eval_hess(const Vec &, double, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 2);
        j.insert(0, 0) = 1.0;
        j.insert(0, 1) = 1.0;
        j.makeCompressed();
        return j;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 2);
        j.insert(0, 0) = 1.0;
        j.insert(0, 1) = -1.0;
        j.makeCompressed();
        return j;
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Zero(2);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, 5.0);
        return u;
    }
    Vec start_point() const override { return Vec::Ones(2); }
};
} // namespace

TEST(RestorationModelClampedStart, AnOutOfBoxEntryStartsClampedWithItsRowsReadThere) {
    BoxedLineModel model;
    Vec x_entry(2);
    x_entry << -2.0, 6.0; // both outside [0, 5]; the rows read 3 here, 4 at (0, 5)
    const NlpEval ev = eval_nlp(model, x_entry);
    ASSERT_DOUBLE_EQ(constraint_violation_l1(ev), 3.0);
    const RestorationModel r(model, x_entry, ev);

    EXPECT_EQ(r.start_clamps(), 2);
    const Vec y = r.start_point();
    ASSERT_EQ(y.size(), 5); // (x0, x1, sp, sm, si)
    EXPECT_EQ(y(0), 0.0);
    EXPECT_EQ(y(1), 5.0);
    EXPECT_EQ(y(2), 0.0); // sp
    EXPECT_EQ(y(3), 4.0); // sm: cE(0, 5) = 4, sigma 1
    EXPECT_EQ(y(4), 0.0); // si: cI(0, 5) = -8
    // The start is inside the wrapper's box and satisfies its rows.
    for (Index i = 0; i < y.size(); ++i) {
        EXPECT_GE(y(i), r.lower()(i));
        EXPECT_LE(y(i), r.upper()(i));
    }
    EXPECT_DOUBLE_EQ(r.eval_ce(y)(0), 0.0);
    EXPECT_LE(r.eval_ci(y)(0), 0.0);
    // Its objective is h at the CLAMPED point, not at the entry.
    EXPECT_DOUBLE_EQ(r.eval_f(y), 4.0);
}

// A model that cannot be evaluated AT its own bound keeps the entry: the sub-solve
// throws on a non-finite start, and the entry's rows are finite.
TEST(RestorationModelClampedStart, ANonFiniteClampedPointKeepsTheEntry) {
    class SingularAtTheBoundModel : public BoxedLineModel {
      public:
        Vec eval_ce(const Vec &x) const override {
            return Vec::Constant(1, x(0) == 0.0 ? std::numeric_limits<double>::quiet_NaN()
                                                : x(0) + x(1) - 1.0);
        }
    };
    SingularAtTheBoundModel model;
    Vec x_entry(2);
    x_entry << -2.0, 6.0;
    const NlpEval ev = eval_nlp(model, x_entry);
    ASSERT_TRUE(ev.all_finite);
    const RestorationModel r(model, x_entry, ev);

    EXPECT_EQ(r.start_clamps(), 0);
    EXPECT_EQ(r.original_x(r.start_point()), x_entry);
    EXPECT_TRUE(r.start_point().allFinite());
    EXPECT_EQ(r.start_point()(3), 3.0); // sm from the ENTRY's cE = 3
}

TEST(RestorationModelClampedStart, AnInBoxEntryIsTheWrapperThatShipped) {
    BoxedLineModel model;
    Vec x_entry(2);
    x_entry << 1.0, 2.0;
    const NlpEval ev = eval_nlp(model, x_entry);
    const RestorationModel r(model, x_entry, ev);

    EXPECT_EQ(r.start_clamps(), 0);
    // The pre-L2 formula, byte for byte: x_entry, then the slacks from `ev`.
    Vec expect(5);
    expect << x_entry(0), x_entry(1), std::max(0.0, -ev.ce(0)), std::max(0.0, ev.ce(0)),
        std::max(0.0, ev.ci(0));
    EXPECT_EQ(r.start_point(), expect);
    // On a bound is not outside it.
    Vec on_bound(2);
    on_bound << 0.0, 5.0;
    EXPECT_EQ(RestorationModel(model, on_bound, eval_nlp(model, on_bound)).start_clamps(), 0);
}

// =========================================================================
// THE REGULARIZED CURVATURE (the restart of SqpOptions::restoration_curvature ==
// kModelThenRegularized, and until 0.2.0 the whole phase under kRegularized; restoration.h's
// eval_hess note). B = mu(x) D^2 on the original
// variables, mu(x) = min(1, h(x)), D = diag(min(1, 1/|x_i|)) at the start point,
// nothing on the slacks, and the multipliers and the wrapped model's own
// Hessian never read.
// =========================================================================

namespace {
Eigen::MatrixXd dense(const SpMatRM &h) { return Eigen::MatrixXd(h); }
} // namespace

TEST(RestorationModelRegularized, IsTheResidualScaledDiagonalWithNoConstraintCurvature) {
    InfeasibleCircleLineModel model;
    Vec x_entry(2);
    x_entry << 2.0, 0.5; // d = (1/2, 1): one coordinate of each branch
    const NlpEval ev = eval_nlp(model, x_entry);
    const RestorationModel reg(model, x_entry, ev, true);
    ASSERT_TRUE(reg.regularized_curvature());
    const Vec y = reg.start_point();
    (void)reg.eval_ce(y); // the driver evaluates the rows before the Hessian
    // h(x_entry) = |4 + 0.25 - 1| + |2.5 - 2| = 3.75 > 1, so mu = 1.
    Vec lambda_a(2), lambda_b(2);
    lambda_a << 0.7, -1.0;
    lambda_b << -0.3, 0.9;
    const SpMatRM Ha = reg.eval_hess(y, 1.0, lambda_a, Vec(0));
    const SpMatRM Hb = reg.eval_hess(y, 1.0, lambda_b, Vec(0));
    ASSERT_EQ(Ha.rows(), reg.n());
    EXPECT_EQ(Ha.nonZeros(), 2) << "the x-block diagonal and nothing on the slacks";
    EXPECT_DOUBLE_EQ(dense(Ha)(0, 0), 0.25);
    EXPECT_DOUBLE_EQ(dense(Ha)(1, 1), 1.0);
    EXPECT_EQ(dense(Ha), dense(Hb)) << "the multipliers are never read";
    EXPECT_EQ(reg.curvature_residual_evals(), 0) << "h came from the memo";
    // The exact wrapper's curvature at the same arguments is the circle's 2 lambda_0 I:
    // the regularized one is NOT it.
    const RestorationModel exact(model, x_entry, ev);
    EXPECT_FALSE(exact.regularized_curvature());
    EXPECT_DOUBLE_EQ(dense(exact.eval_hess(y, 1.0, lambda_a, Vec(0)))(0, 0), 1.4);
}

TEST(RestorationModelRegularized, MuIsTheViolationBelowOneAndVanishesWithIt) {
    // Near the circle-line h-minimizer h = 2 - sqrt(2) < 1, so mu = h exactly.
    InfeasibleCircleLineModel model;
    const double t = 1.0 / std::sqrt(2.0);
    Vec x(2);
    x << t, t;
    const NlpEval ev = eval_nlp(model, x);
    const RestorationModel reg(model, x, ev, true);
    const Vec y = reg.start_point();
    (void)reg.eval_ce(y);
    const double h = std::abs(ev.ce(0)) + std::abs(ev.ce(1));
    ASSERT_LT(h, 1.0);
    const SpMatRM H = reg.eval_hess(y, 1.0, Vec::Zero(2), Vec(0));
    EXPECT_DOUBLE_EQ(dense(H)(0, 0), h);
    EXPECT_DOUBLE_EQ(dense(H)(1, 1), h);

    // At a FEASIBLE point mu = 0, and the pattern is still the x-block diagonal
    // (nlp_model.h's STRUCTURAL PATTERN INVARIANCE).
    StalledValleyModel valley;
    Vec xf(2);
    xf << 0.0, 0.0;
    const NlpEval evf = eval_nlp(valley, xf);
    ASSERT_EQ(evf.ce(0), 0.0);
    const RestorationModel regf(valley, xf, evf, true);
    const Vec yf = regf.start_point();
    (void)regf.eval_ce(yf);
    const SpMatRM Hf = regf.eval_hess(yf, 1.0, Vec::Constant(1, 5.0), Vec(0));
    EXPECT_EQ(Hf.nonZeros(), 2);
    EXPECT_EQ(dense(Hf).norm(), 0.0) << "no curvature at a feasible point";
}

TEST(RestorationModelRegularized, ReadsHFromTheLastTwoEvaluatedPointsAndCountsEveryOtherRead) {
    InfeasibleCircleLineModel model;
    Vec x_entry(2);
    x_entry << 0.5, 0.25;
    const NlpEval ev = eval_nlp(model, x_entry);
    const RestorationModel reg(model, x_entry, ev, true);
    Vec y1 = reg.start_point(), y2 = y1, y3 = y1;
    y2(0) = 0.4;
    y3(0) = 0.3;
    // Never evaluated: h is read by the wrapper itself, and counted.
    (void)reg.eval_hess(y1, 1.0, Vec::Zero(2), Vec(0));
    EXPECT_EQ(reg.curvature_residual_evals(), 1);
    // The iterate and a trial are both remembered.
    (void)reg.eval_ce(y1);
    (void)reg.eval_ce(y2);
    (void)reg.eval_hess(y1, 1.0, Vec::Zero(2), Vec(0));
    (void)reg.eval_hess(y2, 1.0, Vec::Zero(2), Vec(0));
    EXPECT_EQ(reg.curvature_residual_evals(), 1);
    // A third point displaces the oldest.
    (void)reg.eval_ce(y3);
    (void)reg.eval_hess(y1, 1.0, Vec::Zero(2), Vec(0));
    EXPECT_EQ(reg.curvature_residual_evals(), 2);
    // And the memo's value is the model's: the same Hessian either way.
    const RestorationModel fresh(model, x_entry, ev, true);
    EXPECT_EQ(dense(fresh.eval_hess(y3, 1.0, Vec::Zero(2), Vec(0))),
              dense(reg.eval_hess(y3, 1.0, Vec::Zero(2), Vec(0))));
}

// ONE VALUES QUERY PER POINT WITH BOTH ROW KINDS: a point whose
// equality and inequality rows are both missing from the memo is read through eval_ce AND
// eval_ci, and charged once; a point missing only one block is charged once too.
TEST(RestorationModelRegularized, ChargesOneValuesQueryPerPointWhateverBlocksItReads) {
    MixedScaleRowsModel model;
    Vec x_entry(2);
    x_entry << 0.0, 0.0;
    const RestorationModel reg(model, x_entry, eval_nlp(model, x_entry), true);
    ASSERT_EQ(reg.me(), 1);
    ASSERT_EQ(reg.mi(), 1);
    Vec y1 = reg.start_point(), y2 = y1;
    y1(0) = 0.5;
    y2(0) = 0.25;
    (void)reg.eval_hess(y1, 1.0, Vec::Zero(1), Vec::Zero(1));
    EXPECT_EQ(reg.curvature_residual_evals(), 1) << "both blocks read, one query";
    (void)reg.eval_ce(y2); // the equality rows in hand, the inequality rows not
    (void)reg.eval_hess(y2, 1.0, Vec::Zero(1), Vec::Zero(1));
    EXPECT_EQ(reg.curvature_residual_evals(), 2) << "one block read, one query";
    (void)reg.eval_ci(y2);
    (void)reg.eval_hess(y2, 1.0, Vec::Zero(1), Vec::Zero(1));
    EXPECT_EQ(reg.curvature_residual_evals(), 2) << "both blocks in hand, no query";
}

TEST(RestorationModelRegularized, OffIsTheWrapperThatShips) {
    InfeasibleCircleLineModel model;
    Vec x_entry(2);
    x_entry << 2.0, 0.5;
    const NlpEval ev = eval_nlp(model, x_entry);
    const RestorationModel shipped(model, x_entry, ev);
    const RestorationModel off(model, x_entry, ev, false);
    const Vec y = shipped.start_point();
    Vec lambda(2);
    lambda << 0.7, -1.0;
    EXPECT_EQ(off.start_point(), y);
    EXPECT_EQ(dense(off.eval_hess(y, 1.0, lambda, Vec(0))),
              dense(shipped.eval_hess(y, 1.0, lambda, Vec(0))));
    EXPECT_EQ(off.eval_hess(y, 1.0, lambda, Vec(0)).nonZeros(),
              shipped.eval_hess(y, 1.0, lambda, Vec(0)).nonZeros());
    EXPECT_EQ(off.curvature_residual_evals(), 0);
}

// =========================================================================
// THE ENTRY RULE (SqpOptions::max_restoration_entries). A later
// restoration request is serviced below the cap and only after the main loop
// has accepted a step since the previous resume. RunawayValleyModel is the
// fixture the once-per-solve rule was written for: restoration recovers a
// feasible point and the unbounded objective walks the loop back out to the
// next stall, so every serviced request is followed by another.
// =========================================================================

static void run_a_second_request_after_progress_is_serviced_only_above_a_cap_of_one(
    hven::linear::DensePolicy policy) {
    for (const Index cap : {Index{1}, Index{2}, Index{3}}) {
        SCOPED_TRACE(fmt::format("max_restoration_entries = {}", cap));
        RunawayValleyModel model;
        SqpOptions opts = with_sqp_walk();
        opts.linear.dense_policy = policy;
        opts.trust_region_initial = 8.0;
        opts.common.max_iterations = 200;
        opts.advanced.max_restoration_entries = cap;
        FunnelLog log;
        record_funnel_into(opts, &log);
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
        // The first phase resumes and the loop makes progress before asking again; the
        // second request is refused at a cap of one and serviced above it. On this
        // fixture the second phase itself ends without a point inside feas_tol (its
        // sub-solve numerical_error), so the solve ends there whatever the cap.
        // THAT ENDING IS A KNOWN DEFECT, pinned as what happens and not as what should. The row's
        // gradient (2000 x0, 1) vanishes nowhere, so a violated point can always be improved; the
        // sub-solve stops half way (violation 1.198 to 0.367) because it asks for a restoration of
        // its own, which is always refused inside a phase. The word is honest, the solve is lost.
        // A repair of the phase changes the two expectations on `resumes` and `status`.
#if HVEN_TEST_ROUTE_REFERENCE
        const bool fast_dense =
            hven::test_support::kSaferFast && policy == hven::linear::DensePolicy::kAuto && cap > 1;
        EXPECT_GT(sol.counters.steps_accepted, 1) << "the resumed loop made real progress";
        EXPECT_EQ(sol.counters.restoration_entries, cap == 1 ? 1 : 2);
        if (fast_dense) {
            EXPECT_GE(log.resumes.size(), 1u);
            EXPECT_LE(static_cast<Index>(log.resumes.size()), cap);
            EXPECT_TRUE(sol.status == SolveStatus::kOptimal ||
                        sol.status == SolveStatus::kNumericalError)
                << sol.message;
        } else {
            EXPECT_EQ(log.resumes.size(), 1u);
            EXPECT_EQ(sol.status, SolveStatus::kNumericalError);
        }
#else
        // The number of serviced entries and the ending are a route (macOS: 2 resumes and
        // kOptimal at a cap of one's neighbours -- the better outcome): recorded, not pinned.
        // PORTABLE: the cap itself -- no more phases than the cap, whatever the route -- and an
        // honest status for a FEASIBLE NLP (never kInfeasible).
        hven::test_support::record_off_reference_route(
            fmt::format("entries_cap{}", cap),
            fmt::format("resumes={} entries={} steps_accepted={} status={}", log.resumes.size(),
                        sol.counters.restoration_entries, sol.counters.steps_accepted,
                        static_cast<int>(sol.status)));
        EXPECT_LE(sol.counters.restoration_entries, cap);
        EXPECT_LE(static_cast<Index>(log.resumes.size()), cap);
        EXPECT_NE(sol.status, SolveStatus::kInfeasible);
#endif
        if (sol.status == SolveStatus::kOptimal) {
            // A kOptimal on the valley is a KKT point of the NLP, checked against the model
            // itself (the objective is not convex here, so no objective comparison).
            const hven::test_support::NlpKktResidual chk =
                hven::test_support::self_check_kkt(model, sol, opts.common.feasibility_tol);
            EXPECT_LE(chk.stationarity, 10.0 * opts.common.optimality_tol);
            EXPECT_LE(chk.primal, 10.0 * opts.common.feasibility_tol);
            EXPECT_LE(chk.dual_sign, 1e-9);
        }
        EXPECT_FALSE(sol.infeasibility_certified) << "the NLP is feasible: no claim is made";
        EXPECT_LT(sol.counters.major_iters + sol.counters.restoration_iters,
                  opts.common.max_iterations);
    }
}

TEST(SqpSolverRestorationEntries, ASecondRequestAfterProgressIsServicedOnlyAboveACapOfOne) {
    run_a_second_request_after_progress_is_serviced_only_above_a_cap_of_one(
        hven::linear::DensePolicy::kNever);
}

// The same fixture on the default (kAuto, the dense arm), with the same readings. Built with
// fast-math, the Release dense arm alone came out of the second phase and ended kOptimal, on the
// last digits; Debug and the sparse arm never did.
TEST(SqpSolverRestorationEntries, ASecondRequestAfterProgressIsServicedOnlyAboveACapOfOneDenseArm) {
    run_a_second_request_after_progress_is_serviced_only_above_a_cap_of_one(
        hven::linear::DensePolicy::kAuto);
}

// THE RE-BASED FUNNEL WIDTH ON A SECOND RESUME. RunawayValleyModel
// with a ten-times steeper valley wall (c = x1 + 1e4 x0^2) and a ten-times weaker pull
// (f's x1 coefficient -1): restoration resumes, the loop runs out to the next stall, and the
// second phase resumes too. Each resume re-bases the funnel from the width it FOUND, KLV
// Algorithm 2: tau = (1 - kappa) h_restored + kappa tau_prev -- never the Eq. (9) reset.
// (The recorder is a decorator, so the driver's FunnelStrategy-only hooks -- the
// rejected-step retraction -- do not reach it; the figures below are this run's own.)
class SteepRunawayValleyModel final : public RunawayValleyModel {
  public:
    double eval_f(const Vec &x) const override {
        return -1.0 * x(1) - 0.01 * x(0) + 0.0005 * (x(0) * x(0) + x(1) * x(1));
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(2);
        g << 0.001 * x(0) - 0.01, 0.001 * x(1) - 1.0;
        return g;
    }
    Vec eval_ce(const Vec &x) const override {
        Vec c(1);
        c << x(1) + 1.0e4 * x(0) * x(0);
        return c;
    }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &lambda_e,
                      const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale * 0.001 + lambda_e(0) * 2.0e4;
        h.insert(1, 1) = obj_scale * 0.001;
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &x) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 2);
        j.insert(0, 0) = 2.0e4 * x(0);
        j.insert(0, 1) = 1.0;
        j.makeCompressed();
        return j;
    }
};

TEST(SqpSolverRestorationEntries, TheSecondResumeReBasesTheFunnelFromTheWidthItFound) {
    SteepRunawayValleyModel model;
    SqpOptions opts;
    opts.trust_region_initial = 8.0;
    opts.common.max_iterations = 300;
    ASSERT_EQ(opts.advanced.max_restoration_entries, 10);
    FunnelLog log;
    record_funnel_into(opts, &log);
    const SqpResult sol =
        SqpSolver(opts).solve(hven::detail::problem_ref(model), (model).start_point());
    ASSERT_EQ(sol.counters.restoration_entries, 2);
    ASSERT_EQ(log.resumes.size(), 2u) << "both phases resumed";
    ASSERT_EQ(log.resets.size(), 1u) << "and neither through reset()";
    for (std::size_t k = 0; k < 2; ++k) {
        SCOPED_TRACE(k);
        ASSERT_TRUE(std::isfinite(log.width_before_resume[k]));
        EXPECT_LE(log.resumes[k], opts.common.feasibility_tol);
        EXPECT_DOUBLE_EQ(log.width_after_resume[k],
                         (1.0 - detail::kFunnelKappa) * log.resumes[k] +
                             detail::kFunnelKappa * log.width_before_resume[k]);
    }
    // The second re-base starts from the width the resumed loop carried to its next stall.
    EXPECT_LE(log.width_before_resume[1], log.width_after_resume[0]);
    EXPECT_EQ(sol.status, SolveStatus::kOptimal) << "OBSERVED. MKL, clang++, Release.";
}

TEST(RestorationEntriesOption, RefusesANegativeCountByNameAndValue) {
    SqpOptions o;
    for (const Index bad : {Index{-1}, Index{-7}}) {
        o.advanced.max_restoration_entries = bad;
        try {
            SqpSolver driver(o);
            FAIL() << "accepted " << bad;
        } catch (const std::invalid_argument &e) {
            EXPECT_NE(std::string(e.what()).find("max_restoration_entries"), std::string::npos)
                << e.what();
            EXPECT_NE(std::string(e.what()).find(fmt::format("({})", bad)), std::string::npos)
                << e.what();
        }
    }
    o.advanced.max_restoration_entries = 0; // the IPM's floor: 0 refuses restoration
    EXPECT_NO_THROW(SqpSolver{o});
    o.advanced.max_restoration_entries = 1;
    EXPECT_NO_THROW(SqpSolver{o});
    o.advanced.restoration_curvature = static_cast<SqpRestorationCurvature>(3);
    try {
        SqpSolver driver(o);
        FAIL() << "accepted the count sentinel";
    } catch (const std::invalid_argument &e) {
        EXPECT_NE(std::string(e.what()).find("restoration_curvature"), std::string::npos)
            << e.what();
    }
}

TEST(SqpSolverRestorationEntries, ACapOfZeroRefusesTheFirstRequest) {
    RunawayValleyModel model;
    SqpOptions opts;
    opts.trust_region_initial = 8.0;
    opts.common.max_iterations = 200;
    opts.advanced.max_restoration_entries = 0;
    SqpSolver driver(opts);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
    EXPECT_EQ(sol.counters.restoration_entries, 0);
    EXPECT_EQ(sol.counters.restoration_iters, 0);
    EXPECT_EQ(sol.status, SolveStatus::kNumericalError);
    EXPECT_EQ(sol.stop_reason, StopReason::kRestorationRefused);
}

TEST(RestorationEntriesOption, BothFieldsCarryADumpLineInDeclarationPosition) {
    SqpOptions o;
    o.advanced.restoration_curvature = SqpRestorationCurvature::kModel;
    o.advanced.max_restoration_entries = 3;
    std::ostringstream os;
    dump_options(o, os);
    const std::string text = os.str();
    EXPECT_NE(text.find("restoration_curvature = kModel\n"), std::string::npos) << text;
    EXPECT_NE(text.find("max_restoration_entries = 3\n"), std::string::npos) << text;
    EXPECT_LT(text.find("max_lbfgs_full_memory_dimension"), text.find("restoration_curvature"));
    EXPECT_LT(text.find("restoration_curvature"), text.find("max_restoration_entries"));
    EXPECT_LT(text.find("max_restoration_entries"), std::string::npos)
        << "the common block is first since M8 AP-2 B3";
}

// A WORK LIMIT THAT BINDS INSIDE THE RESTORATION SUB-SOLVE. The sub-solve is
// handed what is left of the solve's own factorization ceiling, so a ceiling that the
// parent has not yet reached at the request can still be spent inside the phase. The
// verdict then propagates: the sub-status and the parent's status are both kWorkLimit, the
// phase's point is reported without a certificate, and the solve never reaches its free
// answer. The ceiling is found by scanning down from the free run's total; the premise (some
// ceiling lands inside the phase) is asserted on the reference build and recorded off it.
TEST(SqpSolverRestorationExcursion, AWorkLimitBindingInsideTheSubSolvePropagates) {
    InfeasibleCircleLineModel model;
    SqpOptions opts;
    opts.advanced.equality_basis = false;
    opts.common.max_iterations = 200;
    opts.advanced.qp_failure_step = false;
    const auto solve = [&](const SqpOptions &o) {
        return SqpSolver(o).solve(hven::detail::problem_ref(model), model.start_point());
    };
    const SqpResult free_run = solve(opts);
#if HVEN_TEST_ROUTE_REFERENCE
    ASSERT_EQ(free_run.status, SolveStatus::kInfeasible);
    ASSERT_EQ(free_run.counters.restoration_entries, 1);
#else
    if (free_run.status != SolveStatus::kInfeasible || free_run.counters.restoration_entries != 1) {
        hven::test_support::record_off_reference_route(
            "work_limit_in_sub_solve_free",
            fmt::format("status={} restoration_entries={}", static_cast<int>(free_run.status),
                        free_run.counters.restoration_entries));
        return;
    }
#endif
    const Index total = free_run.counters.factorizations;
    ASSERT_GT(total, 1);

    bool found = false;
    for (Index limit = total - 1; limit >= 0 && !found; --limit) {
        SqpOptions limited = opts;
        limited.common.max_factorizations = limit;
        const SqpResult r = solve(limited);
        if (r.counters.restoration_entries < 1 ||
            r.counters.diagnostics.restoration_sub_status != RestorationSubStatus::kWorkLimit) {
            continue;
        }
        found = true;
        EXPECT_EQ(r.status, SolveStatus::kWorkLimit) << "limit " << limit;
        EXPECT_FALSE(r.infeasibility_certified) << "a cut-off phase cannot certify";
        EXPECT_TRUE(r.x.allFinite());
        EXPECT_GE(r.counters.factorizations, limit);
        EXPECT_LT(r.counters.factorizations, total);
    }
#if HVEN_TEST_ROUTE_REFERENCE
    EXPECT_TRUE(found) << "no ceiling below " << total << " bound inside the sub-solve";
#else
    if (!found) {
        hven::test_support::record_off_reference_route("work_limit_in_sub_solve_scan",
                                                       fmt::format("total={}", total));
    }
#endif
}

// DENSE-ARM TWIN of SqpSolverRestoration.AlgebraModeDivergenceIsANonUniqueSubproblemOptimum.
// On the dense arm the two algebras do NOT diverge: both land on the open-relaxation LP face
// x0 + x1 = 2 at (1.875, 0.125), 6e-9 (Release) / 1e-9 (Debug) apart -- the diagnosis's reading
// (regularization-defined terminal point; no dense inertia mis-report). Part (b), the fragility
// half, holds unchanged. Exact readings on the reference build; elsewhere the route is recorded
// and the structural face-or-diagonal contract of the kNever test's off-reference arm is asserted.
TEST(SqpSolverRestoration, AlgebraModeDivergenceIsANonUniqueSubproblemOptimumDenseArm) {
    Vec x_border(2), x_refac(2);
    for (const auto algebra :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        InfeasibleCircleLineModel model;
        SqpOptions opts = with_sqp_walk();
        opts.linear.dense_policy = hven::linear::DensePolicy::kAuto;
        opts.advanced.equality_basis = false;
        opts.qp.independent_working_set = false;
        opts.common.max_iterations = 2;
        opts.qp.working_set_algebra = algebra;
        opts.advanced.qp_failure_step = false;
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
#if HVEN_TEST_ROUTE_REFERENCE
        EXPECT_EQ(hven::detail::engine_rows(sol).lambda_e(0), 0.0)
            << "an open elastic relaxation carries no multipliers";
        EXPECT_EQ(sol.counters.restoration_entries, 0);
#else
        hven::test_support::record_off_reference_route(
            std::string("algebra_divergence_dense_") +
                (algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize"),
            fmt::format("lambda_e0={:.17g} restoration_entries={} x=({:.17g},{:.17g})",
                        hven::detail::engine_rows(sol).lambda_e(0),
                        sol.counters.restoration_entries, sol.x(0), sol.x(1)));
#endif
        (algebra == QpWorkingSetAlgebra::kSchurBorder ? x_border : x_refac) = sol.x;
    }
#if HVEN_TEST_ROUTE_REFERENCE
    for (const Vec *x : {&x_border, &x_refac}) {
        EXPECT_NEAR((*x)(0) + (*x)(1), 2.0, 1e-12) << "the open-relaxation LP face";
        EXPECT_NEAR((*x)(0), 1.875, 1e-6);
        EXPECT_NEAR((*x)(1), 0.125, 1e-6);
    }
    EXPECT_LT((x_border - x_refac).lpNorm<Eigen::Infinity>(), 1e-6)
        << "the two modes agree on the dense arm (the kNever arm's 1e-3 separation is gone)";
#else
    for (const Vec *x : {&x_border, &x_refac}) {
        EXPECT_TRUE(std::abs((*x)(0) + (*x)(1) - 2.0) <= 1e-12 ||
                    std::abs((*x)(0) - (*x)(1)) <= 1e-8)
            << "iterate (" << (*x)(0) << ", " << (*x)(1)
            << ") is on neither the face nor the diagonal";
    }
#endif
    // (b) FRAGILITY, as the kNever test: both modes certify the same point.
    for (const auto algebra :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        SCOPED_TRACE(algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize");
        InfeasibleCircleLineModel model(2.0, 1.999999);
        SqpOptions opts = with_sqp_walk();
        opts.linear.dense_policy = hven::linear::DensePolicy::kAuto;
        opts.advanced.equality_basis = false;
        opts.common.max_iterations = 200;
        opts.qp.working_set_algebra = algebra;
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
        EXPECT_EQ(sol.status, SolveStatus::kInfeasible);
        EXPECT_TRUE(hven::test_support::stationary_and_unproved(sol));
        const double t = 1.0 / std::sqrt(2.0);
        EXPECT_NEAR(sol.x(0), t, 1e-5);
        EXPECT_NEAR(sol.x(1), t, 1e-5);
        EXPECT_GT(sol.counters.major_iters, 10);
    }
}

// DENSE-ARM TWIN of SqpSolverRadius.TheElasticExhaustionPreemptsTheRadiusFloorOnThisModel.
// On the dense arm the radius DOES grind: the last funnel verdict is kReject (the floor escalated
// an ordinary rejection, route (3)), the radius ends within one halving of the floor, and the
// floor is a real knob (a floor three orders higher saves 10 majors). That is the fixture's
// original docstring reading, restored. MEASURED (kAuto, off-diagonal start, funnel recorded):
//   floor 1e-5: Release 35 majors / Debug 38, last radius 1.5258789e-5, 5 phase iterations
//   floor 1e-2: Release 25 majors / Debug 28, last radius 0.015625,     5 phase iterations
// Exact readings on the reference build; elsewhere recorded, with the contract (verdict, the
// certificate, the floor held) asserted.
TEST(SqpSolverRadius, TheElasticExhaustionPreemptsTheRadiusFloorOnThisModelDenseArm) {
    struct Run {
        double tr_min;
        Index majors = 0;
        double last_radius = 0.0;
    };
    std::vector<Run> runs{{1e-5}, {1e-2}};
    for (Run &run : runs) {
        SCOPED_TRACE(fmt::format("trust_region_min {:g}", run.tr_min));
        InfeasibleCircleLineModel model(1.0, 0.0);
        SqpOptions opts = with_sqp_walk();
        opts.linear.dense_policy = hven::linear::DensePolicy::kAuto;
        opts.trust_region_min = run.tr_min;
        FunnelLog log;
        record_funnel_into(opts, &log);
        SqpSolver driver(opts);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
        run.majors = sol.counters.major_iters;
        ASSERT_FALSE(sol.history.empty());
        run.last_radius = sol.history.back().sqp->trust_radius;
        ASSERT_FALSE(log.verdict.empty());
#if HVEN_TEST_ROUTE_REFERENCE
        EXPECT_EQ(std::count(log.verdict.begin(), log.verdict.end(), StepVerdict::kRestore), 0)
            << "the funnel's own signature never fires; the driver's floor raised the request";
        EXPECT_EQ(log.verdict.back(), StepVerdict::kReject)
            << "the floor escalated an ordinary rejection";
        EXPECT_TRUE(log.resumes.empty())
            << "this fixture is infeasible; there is nothing to resume to";
        // The floor was REACHED and not overshot: the last radius is within one halving of it.
        EXPECT_GE(run.last_radius, opts.trust_region_min);
        EXPECT_LT(run.last_radius * 0.5, opts.trust_region_min)
            << "the radius stopped above the floor: the elastic tier pre-empted it";
        if (hven::test_support::kSaferFast && run.tr_min == 1e-5) {
            EXPECT_LE(std::abs(sol.counters.restoration_iters - 5), 1);
        } else {
            EXPECT_EQ(sol.counters.restoration_iters, 5);
        }
#else
        hven::test_support::record_off_reference_route(
            fmt::format("radius_floor_dense_tr_min_{:g}", run.tr_min),
            fmt::format("restore_verdicts={} last_verdict={} resumes={} last_radius={:.17g} "
                        "majors={}",
                        std::count(log.verdict.begin(), log.verdict.end(), StepVerdict::kRestore),
                        static_cast<int>(log.verdict.back()), log.resumes.size(), run.last_radius,
                        run.majors));
#endif
        for (const IterationRecord &h : sol.history) {
            EXPECT_GE(h.sqp->trust_radius, opts.trust_region_min) << "trial " << h.iteration;
        }
        EXPECT_EQ(sol.status, SolveStatus::kInfeasible);
        EXPECT_TRUE(hven::test_support::stationary_and_unproved(sol));
        const SubgradientCertificate c = check_certificate(model, sol, opts.common.feasibility_tol);
        EXPECT_NEAR(c.h, 2.0 - std::sqrt(2.0), 1e-6);
        EXPECT_LE(c.stationarity, opts.common.optimality_tol);
        EXPECT_LE(c.selector, 1e-9);
    }
    // (3) the knob bites: the higher floor saves majors. On the reference host it saves exactly 10,
    // the ten halvings between the two last radii (2^-16 and 2^-6); the majors on each side of
    // that follow the rounding (Release 37 -> 27, Debug 38 -> 28; 35 -> 25 under fast-math) and
    // are asserted on the build they were read on (route_reference.h).
    EXPECT_LT(runs[1].majors, runs[0].majors);
    switch (hven::test_support::rounding_column()) {
    case hven::test_support::RoundingColumn::kRelease:
        if (hven::test_support::kSaferFast) {
            EXPECT_LE(std::abs(runs[0].majors - 37), 2);
            EXPECT_LE(std::abs(runs[1].majors - 27), 2);
        } else {
            EXPECT_EQ(runs[0].majors, 37);
            EXPECT_EQ(runs[1].majors, 27);
        }
        break;
    case hven::test_support::RoundingColumn::kDebug:
        EXPECT_EQ(runs[0].majors, 38);
        EXPECT_EQ(runs[1].majors, 28);
        break;
    case hven::test_support::RoundingColumn::kNone:
        break;
    }
#if HVEN_TEST_ROUTE_REFERENCE
    EXPECT_EQ(runs[0].majors - runs[1].majors, 10);
    EXPECT_EQ(runs[0].last_radius, 1.52587890625e-05);
    EXPECT_EQ(runs[1].last_radius, 0.015625);
#else
    hven::test_support::record_off_reference_route(
        "radius_floor_dense_majors",
        fmt::format("floor_1e-5={} floor_1e-2={}", runs[0].majors, runs[1].majors));
#endif
}

HVEN_SUPPRESS_DEPRECATED_END

// ===========================================================================
// TU-0: SqpAdvancedOptions::restoration_elastic_seed
// ===========================================================================
//
// At false the elastic exhaustion site offers no candidate: the phase starts from the requesting
// iterate and the guard has nothing to take, so `restoration_seed_used` never reads true on a row
// that site raised. The trial-site offer is unchanged by the option. On the default configuration
// the circle-line model's single restoration entry is raised at the elastic site and its offer is
// taken (a route reading: reference build only); the answer is the certified kInfeasible either
// way, on every build.
TEST(SqpSolverRestorationSeed, TheElasticSiteOfferIsGatedByTheOption) {
    for (const QpMode mode : kSeedModes) {
        SCOPED_TRACE(seed_mode_name(mode));
        Index seeded[2] = {-1, -1};
        for (const bool offer : {true, false}) {
            InfeasibleCircleLineModel model;
            SqpOptions opts = with_sqp_walk();
            opts.advanced.elastic_funnel_restoration =
                false; // resto-slow: pins the exhaustion route
            opts.qp_mode = mode;
            opts.common.max_iterations = 200;
            opts.advanced.restoration_elastic_seed = offer;
            const SqpResult sol =
                SqpSolver(opts).solve(hven::detail::problem_ref(model), (model).start_point());
            seeded[offer ? 1 : 0] = seeded_rows(sol);
            EXPECT_EQ(SolveStatus::kInfeasible, sol.status);
            EXPECT_TRUE(hven::test_support::stationary_and_unproved(sol));
            EXPECT_EQ(1, sol.counters.restoration_entries);
            EXPECT_NEAR(sol.x(0), 1.0 / std::sqrt(2.0), 1e-5);
        }
        // The walk's reading is the reference route's; the SSN and IPQP kernels' readings are
        // recorded (whether the guard takes the offer is a margin, and theirs flips with the
        // dense kernels MKL picks).
#if HVEN_TEST_ROUTE_REFERENCE
        if (mode == QpMode::kWalk) {
            EXPECT_EQ(1, seeded[1]) << "the default takes the elastic offer";
            EXPECT_EQ(0, seeded[0]) << "the offer is not made at the elastic site";
        } else {
            hven::test_support::record_off_reference_route(
                std::string("elastic_seed_offer_") + seed_mode_name(mode),
                fmt::format("seeded_on={} seeded_off={}", seeded[1], seeded[0]));
        }
#else
        hven::test_support::record_off_reference_route(
            std::string("elastic_seed_offer_") + seed_mode_name(mode),
            fmt::format("seeded_on={} seeded_off={}", seeded[1], seeded[0]));
#endif
    }
}
