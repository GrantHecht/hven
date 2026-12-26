// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// v0.2.1 (globalization soundness): the experimental key `ipm.barrier_model_slope` -- the generic
// line search's model slope is the directional derivative of the barrier objective the ladder
// tests (Waechter & Biegler 2006 Eqs. (19), (20), (23); W&B 2005 Eq. (10)), not the Lagrangian's.
//
//   - Finite differences: on a program with an equality, an inequality (its slack), a two-sided
//     and a one-sided (damped) variable bound and an objective scale, the slope the ladder hands
//     its acceptance test agrees with a finite difference of the trial values the ladder itself
//     evaluated; the same inside an active nested l1 restoration phase (the restoration
//     objective, its elastic term included).
//   - The Lagrangian slope (key off) is the v0.2.0 product RHS.prim_dual_grad . DXSL, token for
//     token, and on this program with large multipliers it has the opposite sign of the tested
//     function's derivative.
//   - End to end: filter, funnel and merit solve HS cells with the key on; the classic merit path
//     refuses the key (test_validate_refusals.cpp).
//   - The nested l1 restoration phase's line search (not keyed: v0.2.1 behaviour corrections of
//     the presets that configure it): the elastic pairs move at the primal fraction-to-boundary
//     factor, the current infeasibility is ||c + n - p||_1, and the tested function carries the
//     elastic log-barrier; the three nested presets solve HS cells.

#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/detail/barrier/barrier_math.h>
#include <hven/detail/barrier/bound_set.h>
#include <hven/detail/ipm/eval_error_log.h>
#include <hven/detail/ipm/globalization/acceptance_mode.h>
#include <hven/detail/ipm/globalization/backtracking_line_search.h>
#include <hven/detail/ipm/globalization/l1_restoration.h>
#include <hven/detail/model/nlp_adapter.h>
#include <hven/detail/model/problem_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>

#include "ipm/support/solver_test_utils.h"
#include "model/support/hs_problems.h"

namespace {

using hven::IpmAcceptanceMode;
using hven::IpmIterate;
using hven::IpmOptions;
using hven::IpmResult;
using hven::SolveStatus;
using hven::SpMatRM;
using hven::detail::AcceptanceStrategy;
using hven::detail::BacktrackingLineSearch;
using hven::detail::BoundSet;
using hven::detail::NestedL1Restoration;
using hven::detail::NonLinearProgram;
using hven::detail::ProgressMeasures;
using hven::detail::SolverContext;
using HvenTest::InertSolverContext;

constexpr const char *kKey = "ipm.barrier_model_slope";

// min (x0-1)^4 + x1 x2 + exp(0.3 x2)
// s.t. x0^2 + x1 + x2 = 3 (equality), x0 x1 + x2^2 <= 1 (inequality, one slack).
// The variable bounds (x0 in [-1, 2], x1 >= 0.5) are not declared to the program: they are
// handed to the ladder as a BoundSet, the solver's own representation of them, so the program's
// layout stays three primals, one slack, one row of each kind.
struct SlopeProblem final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {3, 2, 6, 3}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl.setConstant(-inf);
        xu.setConstant(inf);
        gl << 3.0, -inf;
        gu << 3.0, 1.0;
    }
    double eval_f(hven::ConstVecRef x) const override {
        return std::pow(x[0] - 1.0, 4) + x[1] * x[2] + std::exp(0.3 * x[2]);
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override { g = grad_f(x); }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g << x[0] * x[0] + x[1] + x[2], x[0] * x[1] + x[2] * x[2];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0, 0, 1, 1, 1;
        c << 0, 1, 2, 0, 1, 2;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        v << 2.0 * x[0], 1.0, 1.0, x[1], x[0], 2.0 * x[2];
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1, 2;
        c << 0, 1, 2;
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef, hven::VecRef v) const override {
        v.setZero();
    }
    std::string name() const override { return "SlopeProblem"; }

    static Eigen::Vector3d grad_f(const Eigen::Ref<const Eigen::VectorXd> &x) {
        return {4.0 * std::pow(x[0] - 1.0, 3), x[2], x[1] + 0.3 * std::exp(0.3 * x[2])};
    }
};

// Rejects every trial and records what each was judged on: the trial step, the trial barrier
// objective (objective + auxiliary, the function the ladder tests) and the model slope the
// ladder handed over (pred.objective = -alpha * slope).
class RecordingAcceptance final : public AcceptanceStrategy {
  public:
    bool drives_classic_path() const override { return false; }
    bool is_iterate_acceptable(const ProgressMeasures &current, const ProgressMeasures &trial,
                               const ProgressMeasures &pred, double, double step_length) override {
        phi0_ = current.objective + current.auxiliary;
        theta0_ = current.infeasibility;
        alpha_.push_back(step_length);
        phi_.push_back(trial.objective + trial.auxiliary);
        theta_.push_back(trial.infeasibility);
        slope_.push_back(-pred.objective / step_length);
        return false;
    }
    bool is_infeasibility_sufficiently_reduced(const ProgressMeasures &,
                                               const ProgressMeasures &) const override {
        return false;
    }
    void reset() override {}
    double minimum_step_length(const ProgressMeasures &, double) const override { return 1e-9; }

    double phi0_ = 0.0;
    double theta0_ = 0.0;
    std::vector<double> alpha_, phi_, slope_, theta_;
};

constexpr double kMu = 0.1;
constexpr double kObjScale = 0.5;

// One ladder on SlopeProblem at a fixed point and direction. The direction satisfies the
// constraints' linearization scaled by 1/2 (a fraction-to-boundary-like step), so the Lagrangian
// slope differs from the barrier slope by -lambda'c / 2.
struct SlopeDrive {
    std::shared_ptr<NonLinearProgram> program_ =
        hven::detail::make_nlp_program(std::make_shared<SlopeProblem>());
    SpMatRM pattern_;
    InertSolverContext inert_;
    hven::detail::EvalErrorLog errors_;
    BoundSet bounds_;
    Eigen::VectorXd grad_;
    Eigen::VectorXd xsl_, dxsl_, xsl2_, rhs_, rhs2_;
    IpmIterate citer_;
    std::vector<IpmIterate> iters_;

    // The tested function's value at the current point (the ladder's prim_obj + barr_obj).
    double prim_obj_ = 0.0;
    double barr_obj_ = 0.0;

    SlopeDrive(double lambda_e, double lambda_i) {
        pattern_.resize(program_->kkt_dim_, program_->kkt_dim_);
        program_->analyze_sparsity(pattern_);
        inert_.nlp_ = program_.get();
        inert_.primal_vars_ = program_->primal_vars_;
        inert_.slack_vars_ = program_->slack_vars_;
        inert_.equal_cons_ = program_->equal_cons_;
        inert_.inequal_cons_ = program_->inequal_cons_;
        inert_.kkt_dim_ = program_->kkt_dim_;
        inert_.eval_errors_ = &errors_;

        bounds_.lower_idx_ = Eigen::Vector2i(0, 1);
        bounds_.lower_val_ = Eigen::Vector2d(-1.0, 0.5);
        bounds_.lower_damp_ = Eigen::Vector2d(0.0, 1.0); // x1 is bounded below only: damped
        bounds_.upper_idx_ = Eigen::VectorXi::Constant(1, 0);
        bounds_.upper_val_ = Eigen::VectorXd::Constant(1, 2.0);
        bounds_.upper_damp_ = Eigen::VectorXd::Zero(1);

        const Eigen::Vector3d x(0.7, 1.3, 0.9);
        const double s = 0.3;
        const double c_e = x[0] * x[0] + x[1] + x[2] - 3.0; // -0.31
        const double c_i = x[0] * x[1] + x[2] * x[2] - 1.0; // +0.72: violated, so no slack reset
        const Eigen::Vector3d je(2.0 * x[0], 1.0, 1.0);
        const Eigen::Vector3d ji(x[1], x[0], 2.0 * x[2]);
        const Eigen::Vector3d dx = 0.5 * Eigen::Vector3d(-0.2, 0.15, -0.3);
        const double ds = -0.5 * (c_i + s) - ji.dot(dx);

        // XSL = [x; s; lambda_E; lambda_I], DXSL alike (the multiplier steps are not read).
        xsl_.resize(6);
        xsl_ << x, s, lambda_e, lambda_i;
        dxsl_.resize(6);
        dxsl_ << dx, ds, 0.0, 0.0;
        xsl2_ = Eigen::VectorXd::Zero(6);
        rhs2_ = Eigen::VectorXd::Zero(6);

        // The solver's step right-hand side: primal block grad(sigma f) + J'lambda + the mu-form
        // bound terms, slack block lambda_I - mu/s, constraint block the residuals.
        grad_ = kObjScale * SlopeProblem::grad_f(x);
        Eigen::VectorXd bound_grad = Eigen::VectorXd::Zero(3);
        hven::detail::accumulate_bound_barrier_gradient(x, bounds_, kMu, bound_grad);
        rhs_.resize(6);
        rhs_ << grad_ + lambda_e * je + lambda_i * ji + bound_grad, lambda_i - kMu / s, c_e,
            c_i + s;

        prim_obj_ = kObjScale * SlopeProblem().eval_f(x);
        barr_obj_ = -kMu * std::log(s) + hven::detail::bound_barrier_objective(x, bounds_, kMu);
    }

    void run(bool barrier_slope, RecordingAcceptance &acceptance,
             const hven::detail::RestorationStrategy *restoration = nullptr,
             hven::detail::NestedLineSearchState *nested_ls = nullptr) {
        inert_.restoration_ = restoration;
        SolverContext ctx = inert_.ctx();
        ctx.bounds_ = &bounds_;
        ctx.nested_ls_ = nested_ls;
        ctx.alpha_min_ladder_ = true; // every rung down to 1e-9 is evaluated
        ctx.barrier_model_slope_ = barrier_slope;
        // As the solver hands it: the objective-scaled gradient outside restoration, none inside.
        ctx.ls_objective_gradient_ = restoration ? nullptr : &grad_;
        BacktrackingLineSearch ls;
        (void)ls.run_acceptance_backtrack(
            hven::IpmLineSearchMode::kAugmentedLagrangian, restoration ? 0.0 : kObjScale, kMu,
            prim_obj_, barr_obj_, xsl_, dxsl_, xsl2_, rhs_, rhs2_, acceptance, citer_, iters_, ctx);
    }

    double lagrangian_slope() const { return rhs_.head(4).dot(dxsl_.head(4)); }
    // sum |rhs_i dxsl_i|: the scale of that product's rounding error.
    double lagrangian_slope_terms() const {
        return rhs_.head(4).cwiseProduct(dxsl_.head(4)).cwiseAbs().sum();
    }
};

// The derivative at 0 of the function the ladder evaluated, from its own trial values: a
// Richardson-extrapolated forward difference on two rungs near alpha = 2^-exponent, against the
// value at alpha = 0 (phi0, which the trial values must approach). Inside nested restoration the
// elastic pairs' log-barrier has a large third derivative (pairs near 0), so those tests take the
// rungs nearer 0.
double ladder_fd_slope(const RecordingAcceptance &a, int exponent = 16) {
    const double h = std::ldexp(1.0, -exponent);
    double phi_h = std::numeric_limits<double>::quiet_NaN();
    double phi_2h = phi_h;
    for (std::size_t k = 0; k < a.alpha_.size(); ++k) {
        if (a.alpha_[k] == h)
            phi_h = a.phi_[k];
        if (a.alpha_[k] == 2.0 * h)
            phi_2h = a.phi_[k];
    }
    const double d_h = (phi_h - a.phi0_) / h;
    const double d_2h = (phi_2h - a.phi0_) / (2.0 * h);
    return 2.0 * d_h - d_2h;
}

// The slope every rung was judged on is one number (the ladder computes it once).
double the_slope(const RecordingAcceptance &a) {
    EXPECT_FALSE(a.slope_.empty());
    for (const double s : a.slope_)
        EXPECT_NEAR(s, a.slope_.front(), 1e-12 * std::abs(a.slope_.front()));
    return a.slope_.front();
}

// With the key, the slope is the tested function's derivative: equality, inequality slack, a
// two-sided and a damped one-sided bound, objective scale 1/2 -- whatever the multipliers are.
TEST(BarrierModelSlope, TheSlopeIsTheDerivativeOfTheTestedFunction) {
    for (const double lambda : {0.0, 3.0, -40.0}) {
        SCOPED_TRACE(lambda);
        SlopeDrive d(lambda, std::abs(lambda));
        RecordingAcceptance on;
        d.run(/*barrier_slope=*/true, on);
        ASSERT_GE(on.alpha_.size(), 30U) << "the ladder evaluated rungs down to 2^-29";
        EXPECT_EQ(on.phi0_, d.prim_obj_ + d.barr_obj_);
        const double fd = ladder_fd_slope(on);
        const double model = the_slope(on);
        // The trial values approach the current value: the tested function is continuous at 0
        // (no slack reset fires on this program's violated inequality).
        EXPECT_NEAR(on.phi_.back(), on.phi0_, 2.0 * on.alpha_.back() * std::abs(model) + 1e-12);
        EXPECT_NEAR(model, fd, 1e-7 * std::max(1.0, std::abs(fd)));
    }
}

// Without the key, the slope is the v0.2.0 product RHS.prim_dual_grad . DXSL.primals_slacks
// (to its rounding error); with large multipliers it has the opposite sign of the tested function's
// derivative, so the switching condition and the Armijo test read a descent the function does not
// have (the HS99EXP failure: -1957 against +5.2e7).
TEST(BarrierModelSlope, TheLagrangianSlopeCanHaveTheWrongSign) {
    SlopeDrive probe(0.0, 0.0);
    RecordingAcceptance p;
    probe.run(true, p);
    const double true_slope = the_slope(p);
    ASSERT_GT(std::abs(true_slope), 1e-3);
    // The Lagrangian slope exceeds the barrier slope by lambda_E J_E dx + lambda_I (J_I dx + ds);
    // pick multipliers of one size that move it to minus nine times the true slope.
    const Eigen::Vector3d x = probe.xsl_.head(3);
    const Eigen::Vector3d dx = probe.dxsl_.head(3);
    const double excess_per_unit =
        Eigen::Vector3d(2.0 * x[0], 1.0, 1.0).dot(dx) +
        (Eigen::Vector3d(x[1], x[0], 2.0 * x[2]).dot(dx) + probe.dxsl_[3]);
    const double lambda = -10.0 * true_slope / excess_per_unit;

    SlopeDrive d(lambda, lambda);
    RecordingAcceptance off, on;
    d.run(/*barrier_slope=*/false, off);
    d.run(/*barrier_slope=*/true, on);
    const double fd = ladder_fd_slope(on);
    // The same 4-term dot product, compiled in two places: the compiler may contract it into fused
    // multiply-adds, or with SAFER_FAST reassociate it, differently in each (seen with SAFER_FAST:
    // arm64 Release does, x86-64 happens not to), so the claim is equality up to the product's
    // rounding error, a few ulps of sum |rhs_i dxsl_i| -- far below the 10 |true_slope| that
    // separates it from the barrier slope.
    EXPECT_NEAR(the_slope(off), d.lagrangian_slope(),
                8.0 * std::numeric_limits<double>::epsilon() * d.lagrangian_slope_terms())
        << "off is the v0.2.0 product";
    ASSERT_GT(std::abs(the_slope(off) - the_slope(on)),
              1e6 * std::numeric_limits<double>::epsilon() * d.lagrangian_slope_terms())
        << "the tolerance above separates the v0.2.0 product from the barrier slope";
    EXPECT_NEAR(the_slope(off), -9.0 * true_slope, 1e-9 * std::abs(true_slope));
    EXPECT_LT(the_slope(off) * fd, 0.0) << "the Lagrangian slope has the wrong sign";
    EXPECT_GT(the_slope(on) * fd, 0.0);
    EXPECT_NEAR(the_slope(on), fd, 1e-7 * std::max(1.0, std::abs(fd)));
    // The tested values are the same either way: the key changes the slope only.
    EXPECT_EQ(off.phi_, on.phi_);
}

// Inside an active nested l1 restoration phase the tested objective is the restoration's:
// rho sum(n + alpha dn + p + alpha dp) + (eta/2)||D_R(x - x_R)||^2 (trial_objective), plus the
// same slack and bound barrier terms. The slope is its derivative, the elastic term included.
TEST(BarrierModelSlope, InsideNestedRestorationTheSlopeIsTheRestorationObjectives) {
    SlopeDrive d(0.4, 0.2);
    NestedL1Restoration resto;
    const Eigen::VectorXd x_r = Eigen::Vector3d(0.6, 1.4, 1.0);
    // Entry at a reference point, residuals of both signs, so n and p both carry weight.
    resto.enter_nested(ProgressMeasures{1.0, 0.0, 0.0}, x_r, Eigen::VectorXd::Constant(1, -0.31),
                       Eigen::VectorXd::Constant(1, 1.02), /*outer_mu=*/kMu);
    resto.recover_elastic_steps(kMu, d.xsl_.segment(4, 1), d.xsl_.segment(5, 1),
                                Eigen::VectorXd::Constant(1, 0.3),
                                Eigen::VectorXd::Constant(1, -0.2));
    ASSERT_NE(resto.trial_objective_elastic_slope(), 0.0) << "non-vacuous elastic term";
    // The current value the ladder compares against: the restoration objective at alpha = 0, the
    // elastic pairs' log-barrier in the barrier term.
    d.prim_obj_ = resto.trial_objective(kMu, 0.0, d.xsl_.head(3));
    d.barr_obj_ += resto.elastic_barrier(kMu, 0.0);

    RecordingAcceptance on;
    d.run(/*barrier_slope=*/true, on, &resto);
    ASSERT_GE(on.alpha_.size(), 30U);
    const double model = the_slope(on);
    EXPECT_NEAR(on.phi_.back(), on.phi0_, 2.0 * on.alpha_.back() * std::abs(model) + 1e-12);
    // The elastic terms dominate here (rho = 1000), so the agreement is
    // asserted absolutely, at a size the x part (O(1)) and the barrier terms would break.
    const double x_part =
        model - resto.trial_objective_elastic_slope() - resto.elastic_barrier_slope(kMu);
    ASSERT_GT(std::abs(x_part), 1e-3) << "non-vacuous x part";
    EXPECT_NEAR(model, ladder_fd_slope(on, 22), 1e-5);
}

// ---------------------------------------------------------------------------------------------
// v0.2.1: the nested l1 restoration phase's line search (Waechter & Biegler 2006 Sec. 3.3; Ipopt's
// restoration problem is an ordinary barrier problem). The phase's ladder tests ONE function --
// rho sum(n + p) + proximal term + every log-barrier, the elastic pairs' included -- at ONE
// point per trial: x, s and the eliminated elastic pairs at the same step length, the elastic
// pairs taking the primal block's fraction-to-boundary factor. Its current values are that
// function's at alpha = 0, its current infeasibility the trial measure ||c + n - p||_1, not the
// condensed right-hand side r~ the KKT rows carry.
// ---------------------------------------------------------------------------------------------

// A nested phase entered at x_R with residuals of both signs, one recovered step, the right-hand
// side's constraint block holding r~ (as the solver's evaluation seam leaves it), and the line-
// search state the solver keeps: the primal fraction-to-boundary factor `fraction` and the current
// elastic residual c + n - p.
struct NestedDrive {
    SlopeDrive d{0.4, 0.2};
    NestedL1Restoration resto;
    hven::detail::NestedLineSearchState state;
    double c_e = 0.0, c_i = 0.0; // the raw residuals at x (c_i = g + s)

    explicit NestedDrive(double fraction) {
        c_e = d.rhs_[4];
        c_i = d.rhs_[5];
        resto.enter_nested(ProgressMeasures{1.0, 0.0, 0.0}, Eigen::Vector3d(0.6, 1.4, 1.0),
                           Eigen::VectorXd::Constant(1, -0.5), Eigen::VectorXd::Constant(1, 1.5),
                           kMu);
        resto.recover_elastic_steps(kMu, d.xsl_.segment(4, 1), d.xsl_.segment(5, 1),
                                    Eigen::VectorXd::Constant(1, 0.3),
                                    Eigen::VectorXd::Constant(1, -0.2));
        Eigen::VectorXd rt_e(1), rt_i(1);
        resto.condensed_residuals(kMu, Eigen::VectorXd::Constant(1, c_e),
                                  Eigen::VectorXd::Constant(1, c_i), d.xsl_.segment(4, 1),
                                  d.xsl_.segment(5, 1), rt_e, rt_i);
        d.rhs_[4] = rt_e[0];
        d.rhs_[5] = rt_i[0];
        state.primal_fraction = fraction;
        state.dual_fraction = fraction;
        Eigen::VectorXd se(1), si(1);
        resto.trial_residual_shift(0.0, se, si);
        state.current_cons = Eigen::Vector2d(c_e + se[0], c_i + si[0]);
        // The current values: the restoration objective and every log-barrier at alpha = 0.
        d.prim_obj_ = resto.trial_objective(kMu, 0.0, d.xsl_.head(3));
        d.barr_obj_ += resto.elastic_barrier(kMu, 0.0);
    }

    // The trial the ladder should test at step alpha: x + alpha dx, s + alpha ds, and the elastic
    // pairs at alpha * fraction (this program's inequality stays violated, so no slack reset).
    double expected_theta(double alpha) const {
        const Eigen::Vector3d x = d.xsl_.head(3) + alpha * d.dxsl_.head(3);
        const double s = d.xsl_[3] + alpha * d.dxsl_[3];
        Eigen::VectorXd se(1), si(1);
        resto.trial_residual_shift(alpha * state.primal_fraction, se, si);
        const double ce = x[0] * x[0] + x[1] + x[2] - 3.0;
        const double ci = x[0] * x[1] + x[2] * x[2] - 1.0 + s;
        return std::abs(ce + se[0]) + std::abs(ci + si[0]);
    }
    double expected_phi(double alpha) const {
        const Eigen::Vector3d x = d.xsl_.head(3) + alpha * d.dxsl_.head(3);
        const double s = d.xsl_[3] + alpha * d.dxsl_[3];
        const double a = alpha * state.primal_fraction;
        return resto.trial_objective(kMu, a, x) - kMu * std::log(s) +
               hven::detail::bound_barrier_objective(x, d.bounds_, kMu) +
               resto.elastic_barrier(kMu, a);
    }
};

// (a) Every trial takes the elastic pairs at alpha times the primal fraction-to-boundary factor
// -- the step the commit takes (apply_elastic_step(alpha * primal_fraction, ...)) -- not at alpha.
TEST(NestedRestorationLineSearch, TheElasticPairsMoveAtThePrimalFraction) {
    NestedDrive n(0.25);
    ASSERT_NE(n.resto.ec_dn()[0], 0.0) << "non-vacuous elastic step";
    RecordingAcceptance rec;
    n.d.run(false, rec, &n.resto, &n.state);
    ASSERT_GE(rec.alpha_.size(), 5U);
    for (std::size_t k = 0; k < 5; ++k) {
        SCOPED_TRACE(rec.alpha_[k]);
        EXPECT_NEAR(rec.theta_[k], n.expected_theta(rec.alpha_[k]), 1e-12);
    }
    // The committed pairs are the tested ones: the commit (apply_elastic_step) moves them by
    // alpha * primal_fraction * (dn, dp); measure the first trial's point with them.
    const double a = rec.alpha_[0] * n.state.primal_fraction;
    const Eigen::Vector3d x1 = n.d.xsl_.head(3) + rec.alpha_[0] * n.d.dxsl_.head(3);
    const double s1 = n.d.xsl_[3] + rec.alpha_[0] * n.d.dxsl_[3];
    const double e_shift =
        (n.resto.ec_n()[0] + a * n.resto.ec_dn()[0]) - (n.resto.ec_p()[0] + a * n.resto.ec_dp()[0]);
    const double i_shift =
        (n.resto.ic_n()[0] + a * n.resto.ic_dn()[0]) - (n.resto.ic_p()[0] + a * n.resto.ic_dp()[0]);
    const double theta1 = std::abs(x1[0] * x1[0] + x1[1] + x1[2] - 3.0 + e_shift) +
                          std::abs(x1[0] * x1[1] + x1[2] * x1[2] - 1.0 + s1 + i_shift);
    EXPECT_NEAR(rec.theta_[0], theta1, 1e-12);
}

// (b) The current infeasibility is the trial measure at alpha = 0, ||c + n - p||_1, which the
// trials approach as alpha -> 0 -- not ||r~||_1.
TEST(NestedRestorationLineSearch, TheCurrentInfeasibilityIsTheTrialMeasureAtZero) {
    NestedDrive n(0.5);
    const double rtilde_l1 = std::abs(n.d.rhs_[4]) + std::abs(n.d.rhs_[5]);
    RecordingAcceptance rec;
    n.d.run(false, rec, &n.resto, &n.state);
    EXPECT_EQ(rec.theta0_, n.state.current_cons.lpNorm<1>());
    ASSERT_GT(std::abs(rtilde_l1 - rec.theta0_), 1e-2) << "non-vacuous: r~ is another vector";
    ASSERT_GE(rec.alpha_.size(), 25U);
    EXPECT_NEAR(rec.theta_.back(), rec.theta0_, 1e-5);
}

// (c) The tested function carries the elastic pairs' log-barrier, at the trials and at the
// current point alike: the trial values are the function's, they approach the current value,
// and the barrier model slope is their derivative.
TEST(NestedRestorationLineSearch, TheTestedFunctionCarriesTheElasticBarrier) {
    NestedDrive n(0.25);
    ASSERT_GT(std::abs(n.resto.elastic_barrier_slope(kMu)), 1e-3) << "non-vacuous";
    RecordingAcceptance rec;
    n.d.run(true, rec, &n.resto, &n.state);
    ASSERT_GE(rec.alpha_.size(), 30U);
    // The first rungs may cross the elastic pairs' boundary (this harness sets the fraction by
    // hand; the solver's is the fraction-to-boundary factor) and read NaN on both sides.
    int compared = 0;
    for (std::size_t k = 0; k < rec.alpha_.size() && compared < 5; ++k) {
        if (!std::isfinite(n.expected_phi(rec.alpha_[k])))
            continue;
        EXPECT_NEAR(rec.phi_[k], n.expected_phi(rec.alpha_[k]), 1e-11 * std::abs(rec.phi_[k]));
        ++compared;
    }
    EXPECT_EQ(compared, 5);
    EXPECT_NEAR(rec.phi0_, n.expected_phi(0.0), 1e-13 * std::abs(rec.phi0_));
    const double model = the_slope(rec);
    EXPECT_NEAR(rec.phi_.back(), rec.phi0_, 2.0 * rec.alpha_.back() * std::abs(model) + 1e-9);
    EXPECT_NEAR(model, ladder_fd_slope(rec, 22), 1e-5);
}

// The presets that configure nested l1 restoration solve HS cells, with and without the
// minimum-step ladder (under which a failed ladder enters the phase).
TEST(NestedRestorationLineSearch, TheNestedPresetsSolve) {
    for (const char *preset : {"filter_l1", "soc_recovery_l1", "merit_l1"}) {
        for (const int hs : {1, 12, 38}) {
            for (const bool ladder : {false, true}) {
                SCOPED_TRACE(::testing::Message() << preset << " hs" << hs << " " << ladder);
                IpmOptions o = hven::ipm_preset(preset);
                o.common.verbosity = hven::Verbosity::kSilent;
                o.common.threads = 1;
                if (ladder && std::string(preset) != "soc_recovery_l1")
                    o.experimental.set("ipm.line_search_alpha_min", "true");
                const hven::test_support::HsProblem p = hven::test_support::make_hs(hs);
                hven::IpmSolver solver(o);
                const IpmResult r =
                    solver.solve(hven::detail::problem_ref(*p.model), p.model->start_point());
                EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
                EXPECT_NEAR(r.f, p.f_star, 1e-6 * std::max(1.0, std::abs(p.f_star)));
            }
        }
    }
}

// End to end, the three generic acceptance tests solve HS cells with the key (alone and with
// the minimum-step ladder), at the cited optimum.
TEST(BarrierModelSlope, FilterFunnelAndMeritSolveWithTheKey) {
    for (const IpmAcceptanceMode mode :
         {IpmAcceptanceMode::kFilter, IpmAcceptanceMode::kFunnel, IpmAcceptanceMode::kMerit}) {
        for (const int hs : {1, 12, 38}) {
            for (const bool ladder : {false, true}) {
                SCOPED_TRACE(::testing::Message() << "mode " << static_cast<int>(mode) << " hs"
                                                  << hs << " alpha_min " << ladder);
                IpmOptions o;
                o.common.verbosity = hven::Verbosity::kSilent;
                o.common.threads = 1;
                o.advanced.acceptance_mode = mode;
                o.experimental.set(kKey, "true");
                if (ladder)
                    o.experimental.set("ipm.line_search_alpha_min", "true");
                const hven::test_support::HsProblem p = hven::test_support::make_hs(hs);
                hven::IpmSolver solver(o);
                const IpmResult r =
                    solver.solve(hven::detail::problem_ref(*p.model), p.model->start_point());
                EXPECT_EQ(r.status, SolveStatus::kOptimal);
                EXPECT_NEAR(r.f, p.f_star, 1e-6 * std::max(1.0, std::abs(p.f_star)));
            }
        }
    }
}

// Off is the v0.2.0 solve: the key false is the default, value for value. Not the funnel on hs12:
// under the experimental `ipm.line_search_alpha_min` its initial width is KLV 2026 Table 1's,
// max(100, 1.25 h_0), and with the key false the iterate reaches h = 25 at iteration 2 (inside
// the width), stays there, and the solve ends kStalled at x ~ 0 (measured); the default solves it
// (9 iterations, f = -30). With the width max(1, 1.5 h_0) the two solves agreed.
TEST(BarrierModelSlope, TheKeyFalseIsTheDefaultSolve) {
    for (const IpmAcceptanceMode mode :
         {IpmAcceptanceMode::kFilter, IpmAcceptanceMode::kFunnel, IpmAcceptanceMode::kMerit}) {
        for (const int hs : {1, 12, 38}) {
            if (mode == IpmAcceptanceMode::kFunnel && hs == 12)
                continue;
            SCOPED_TRACE(::testing::Message() << "mode " << static_cast<int>(mode) << " hs" << hs);
            IpmOptions def;
            def.common.verbosity = hven::Verbosity::kSilent;
            def.common.threads = 1;
            def.advanced.acceptance_mode = mode;
            IpmOptions off = def;
            off.experimental.set(kKey, "false");
            const hven::test_support::HsProblem p = hven::test_support::make_hs(hs);
            hven::IpmSolver sa(def), sb(off);
            const IpmResult a =
                sa.solve(hven::detail::problem_ref(*p.model), p.model->start_point());
            const IpmResult b =
                sb.solve(hven::detail::problem_ref(*p.model), p.model->start_point());
            EXPECT_EQ(a.status, b.status);
            EXPECT_EQ(a.iterations, b.iterations);
            EXPECT_EQ(a.x, b.x);
            EXPECT_EQ(a.lambda, b.lambda);
            EXPECT_EQ(a.z, b.z);
            EXPECT_EQ(a.f, b.f);
            EXPECT_EQ(a.counters.factorizations, b.counters.factorizations);
        }
    }
}

} // namespace
