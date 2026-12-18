// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// v0.2.1: the experimental `ipm.slack_multiplier_clamp`. Waechter & Biegler 2006 Eq. (16) holds
// the multiplier of EVERY bounded quantity within [mu/(kappa_sigma d), kappa_sigma mu/d] of its
// distance d after each step -- Ipopt's correct_bound_multiplier treats z_L, z_U, v_L and v_U
// alike, at one mu. Off the key hven clamps only the variable-bound multipliers; on it, the
// inequality-slack multipliers and, inside a nested l1 phase, the elastic multipliers too.

#include <cmath>
#include <limits>
#include <memory>
#include <string>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/detail/barrier/bound_set.h>
#include <hven/detail/ipm/globalization/l1_restoration.h>
#include <hven/detail/model/nlp_adapter.h>
#include <hven/detail/model/problem_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>
#include <hven/warmstart/warm_start.h>

#include "support/ipm_v020_search.h"

namespace {

using hven::IpmOptions;
using hven::IpmResult;
using hven::SolveStatus;

constexpr double kFarSlack = 1.0e12;

// min (x - 2)^2  s.t.  x <= 1e12,  x <= 5. No variable bounds: v0.2.0 clamps nothing here. The
// first row's slack is ~1e12 for the whole solve, so a seeded multiplier of 1e6 (the seed cap)
// starts its product at ~1e18; the dual fraction-to-boundary rule keeps at least (1 - tau) of
// the multiplier per step, so after the first step the product is still ~1e16 -- above
// kappa_sigma * 1e3 = 1e13, the largest bound the clamp can take (the free-mode clip mu is capped
// at 1e3, the monotone one is the barrier parameter).
struct SlackClampFarRow final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {1, 2, 2, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -inf;
        xu << inf;
        gl << -inf, -inf;
        gu << kFarSlack, 5.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return (x[0] - 2.0) * (x[0] - 2.0); }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g << 2.0 * (x[0] - 2.0);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g << x[0], x[0]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 0;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v << 1.0, 1.0; }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v << 2.0 * obj_factor;
    }
    std::string name() const override { return "SlackClampFarRow"; }
};

// The v0.2.0 search with the key off (the key is on by default since 0.2.1, together with the rest
// of the new search); a case sets the key on itself.
IpmOptions slack_clamp_base_options() {
    IpmOptions o = hven::test_support::ipm_v020_search();
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.phases = {hven::IpmPhase::kOptimize};
    return o;
}

// The largest slack complementarity product |lambda_j| (gu_j - g_j(x)) (both rows are g = x) at
// each of the first iterations' events (index = event number; event 0 is the start).
std::vector<double> slack_clamp_products(const IpmOptions &o, IpmResult &result) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<SlackClampFarRow>());
    const Eigen::Vector2d lambda(1.0e6, 1.0);
    const hven::WarmStart seed = hven::WarmStart::seed(
        hven::detail::problem_ref(*program), Eigen::VectorXd(), lambda, Eigen::VectorXd());
    hven::IpmSolver solver(o);
    std::vector<double> products;
    const Eigen::Vector2d gu(kFarSlack, 5.0);
    solver.set_iteration_callback(
        [&](const hven::IterationEvent &e) {
            double worst = 0.0;
            for (int j = 0; j < 2; j++)
                worst = std::max(worst, std::abs(e.lambda[j]) * (gu[j] - e.x[0]));
            products.push_back(worst);
            return hven::CallbackAction::kContinue;
        },
        hven::IterationPayload::kAll);
    result =
        solver.solve(hven::detail::problem_ref(*program), Eigen::VectorXd::Constant(1, 0.0), seed);
    return products;
}

TEST(SlackMultiplierClamp, TheSlackProductsStayWithinKappaSigmaOfTheClipMu) {
    const double bound = hven::detail::kKappaSigma * 1.0e3;
    IpmOptions off = slack_clamp_base_options();
    off.common.max_iterations = 3;
    IpmOptions on = off;
    on.experimental.set("ipm.slack_multiplier_clamp", "true");

    IpmResult r_off, r_on;
    const std::vector<double> p_off = slack_clamp_products(off, r_off);
    const std::vector<double> p_on = slack_clamp_products(on, r_on);
    ASSERT_GE(p_off.size(), 2U) << r_off.message;
    ASSERT_GE(p_on.size(), 2U) << r_on.message;
    // Non-vacuous: the seed reached the solver, and off the key the product after the first step
    // is outside every bound the clamp could hold it to.
    EXPECT_GT(p_off[0], 1.0e17);
    EXPECT_GT(p_on[0], 1.0e17);
    EXPECT_GT(p_off[1], 10.0 * bound);
    // On the key every committed iterate is within the bound (1 % allowance for g(x) against the
    // solver's own slack).
    for (size_t k = 1; k < p_on.size(); k++)
        EXPECT_LE(p_on[k], 1.01 * bound) << "event " << k;
}

// The 0.2.1 default holds the same bound (the key is on by default).
TEST(SlackMultiplierClamp, TheDefaultSearchHoldsTheBound) {
    const double bound = hven::detail::kKappaSigma * 1.0e3;
    IpmOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.phases = {hven::IpmPhase::kOptimize};
    o.common.max_iterations = 3;
    IpmResult r;
    const std::vector<double> p = slack_clamp_products(o, r);
    ASSERT_GE(p.size(), 2U) << r.message;
    EXPECT_GT(p[0], 1.0e17) << "non-vacuous: the seed reached the solver";
    for (size_t k = 1; k < p.size(); k++)
        EXPECT_LE(p[k], 1.01 * bound) << "event " << k;
}

TEST(SlackMultiplierClamp, OnTheKeyTheSeededSolveStillConverges) {
    IpmOptions on = slack_clamp_base_options();
    on.experimental.set("ipm.slack_multiplier_clamp", "true");
    IpmResult r;
    (void)slack_clamp_products(on, r);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_NEAR(r.x[0], 2.0, 1e-6);
}

// The elastic pairs of a nested l1 phase: the clamp holds every n z_n and p z_p product within
// [mu_clip / kappa_sigma, kappa_sigma mu_clip] and re-derives the condensation pivots.
TEST(SlackMultiplierClamp, TheElasticPairsAreClampedAndThePivotsFollow) {
    using hven::detail::NestedL1Restoration;
    using hven::detail::ProgressMeasures;
    const Eigen::Vector2d x(1.0, 2.0);
    Eigen::VectorXd eq(2), iq(1);
    eq << 0.3, -0.8;
    iq << 0.2;
    const ProgressMeasures ref{0.8, 1.0, 0.0};
    const double kappa = hven::detail::kKappaSigma;

    auto products = [](const NestedL1Restoration &r, double &lo, double &hi) {
        lo = std::numeric_limits<double>::infinity();
        hi = 0.0;
        auto fold = [&](const Eigen::VectorXd &v, const Eigen::VectorXd &z) {
            for (Eigen::Index i = 0; i < v.size(); i++) {
                lo = std::min(lo, v[i] * z[i]);
                hi = std::max(hi, v[i] * z[i]);
            }
        };
        fold(r.ec_n(), r.ec_zn());
        fold(r.ec_p(), r.ec_zp());
        fold(r.ic_n(), r.ic_zn());
        fold(r.ic_p(), r.ic_zp());
    };

    // Entry centres every elastic pair at resto_mu = 0.8.
    NestedL1Restoration down;
    down.enter_nested(ref, x, eq, iq, /*outer_mu=*/0.05);
    double lo = 0.0, hi = 0.0;
    products(down, lo, hi);
    ASSERT_NEAR(lo, 0.8, 1e-12);
    ASSERT_NEAR(hi, 0.8, 1e-12);
    const Eigen::VectorXd e_piv = down.e_pivots();
    const Eigen::VectorXd i_piv = down.i_pivots();

    // mu_clip = 1e-12: the upper bound kappa mu_clip = 1e-2 binds on every pair.
    down.clamp_elastic_multipliers(1.0e-12, kappa);
    products(down, lo, hi);
    EXPECT_NEAR(hi, kappa * 1.0e-12, 1e-14);
    EXPECT_NEAR(lo, kappa * 1.0e-12, 1e-14);
    // The pivots were re-derived from the clamped state.
    EXPECT_GT((down.e_pivots() - e_piv).cwiseAbs().maxCoeff(), 0.0);
    EXPECT_GT((down.i_pivots() - i_piv).cwiseAbs().maxCoeff(), 0.0);

    // mu_clip = 1e12: the lower bound mu_clip / kappa = 100 binds on every pair.
    NestedL1Restoration up;
    up.enter_nested(ref, x, eq, iq, /*outer_mu=*/0.05);
    up.clamp_elastic_multipliers(1.0e12, kappa);
    products(up, lo, hi);
    EXPECT_NEAR(lo, 1.0e12 / kappa, 1e-9);
    EXPECT_NEAR(hi, 1.0e12 / kappa, 1e-9);

    // mu_clip = 0.8 (the centred value): nothing binds, nothing moves.
    NestedL1Restoration same;
    same.enter_nested(ref, x, eq, iq, /*outer_mu=*/0.05);
    same.clamp_elastic_multipliers(0.8, kappa);
    NestedL1Restoration fresh;
    fresh.enter_nested(ref, x, eq, iq, /*outer_mu=*/0.05);
    EXPECT_EQ(same.ec_zn(), fresh.ec_zn());
    EXPECT_EQ(same.ec_zp(), fresh.ec_zp());
    EXPECT_EQ(same.ic_zn(), fresh.ic_zn());
    EXPECT_EQ(same.ic_zp(), fresh.ic_zp());
    EXPECT_EQ(same.e_pivots(), e_piv);
    EXPECT_EQ(same.i_pivots(), i_piv);
}

} // namespace
