// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// sqp.trust_region_reset (experimental key 19): every major iteration starts with a radius of at
// least Delta0 = max(trust_region_min, 0.1 * trust_region_initial), the start-of-iteration reset
// of Fletcher-Leyffer-Toint 2002 (Fig. 2) and Kiessling-Leyffer-Vanaret (Algorithm 3). The
// reset is the driver's, not the acceptance test's, so it is pinned under both a funnel (the
// shipped strategy) and a filter (FLT02's, a test strategy below).
//
// THE FIXTURE. A decorator rejects the first kForcedRejections trials outright, so the first
// major shrinks the radius from 1 to 2^-5 before its strategy judges anything; the trial at 2^-5
// is then judged on its merits and accepted. Without the reset the second major starts at that
// radius (2^-5, or 2^-4 after the growth rule), below Delta0 = 0.1; with it, at Delta0 or above.

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/compiler.h>
#include <hven/core/types.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/detail/warmstart/sqp_warm_access.h>
#include <hven/experimental/options.h>
#include <hven/sqp/sqp_solver_types.h>

#include "model/support/hs_problems.h"

HVEN_SUPPRESS_DEPRECATED_BEGIN

using namespace hven;
using hven::test_support::make_hs;

namespace {

constexpr int kForcedRejections = 5;
constexpr double kDelta0 = 0.1; // max(trust_region_min, 0.1 * trust_region_initial) at 1.0

// FLT02's filter (Section 2, Fig. 2) as a GlobalizationStrategy: a trial is acceptable to the
// filter and to (h_k, f_k) when, against every entry, h <= beta h_j or f <= f_j - gamma h
// (Eq. (2.6)); an f-type step (pred > 0) must also pass the sufficient reduction test
// (Eq. (2.8)); an h-type acceptance (pred <= 0) enters (h_k, f_k) into the filter. Initialized
// with the upper bound (u, -inf), u = 1e4 max(1, h0).
class TestFilter final : public GlobalizationStrategy {
  public:
    void reset(double h0) override {
        entries_.clear();
        entries_.emplace_back(1e4 * std::max(1.0, h0), -std::numeric_limits<double>::infinity());
    }
    StepVerdict judge(const StepContext &c) override {
        if (!std::isfinite(c.f_new) || !std::isfinite(c.h_new)) {
            return StepVerdict::kReject;
        }
        auto acceptable_to = [&](double hj, double fj) {
            return c.h_new <= kBeta * hj || c.f_new <= fj - kGamma * c.h_new;
        };
        if (!acceptable_to(c.h_old, c.f_old)) {
            return StepVerdict::kReject;
        }
        for (const auto &[hj, fj] : entries_) {
            if (!acceptable_to(hj, fj)) {
                return StepVerdict::kReject;
            }
        }
        if (c.pred_df > 0.0) {
            return c.f_old - c.f_new >= kSigma * c.pred_df ? StepVerdict::kAcceptObjectiveStep
                                                           : StepVerdict::kReject;
        }
        entries_.emplace_back(c.h_old, c.f_old);
        return StepVerdict::kAcceptFeasibilityStep;
    }

  private:
    static constexpr double kBeta = 0.99;
    static constexpr double kGamma = 0.01;
    static constexpr double kSigma = 0.1;
    std::vector<std::pair<double, double>> entries_;
};

// Rejects the first `n` trials it is asked to judge, then defers to `inner`.
class RejectFirst final : public GlobalizationStrategy {
  public:
    RejectFirst(std::unique_ptr<GlobalizationStrategy> inner, int n)
        : inner_(std::move(inner)), left_(n) {}
    void reset(double h0) override { inner_->reset(h0); }
    void resume_from_restoration(double h) override { inner_->resume_from_restoration(h); }
    StepVerdict judge(const StepContext &c) override {
        if (left_ > 0) {
            --left_;
            return StepVerdict::kReject;
        }
        return inner_->judge(c);
    }
    RejectCause last_reject_cause() const override { return inner_->last_reject_cause(); }

  private:
    std::unique_ptr<GlobalizationStrategy> inner_;
    int left_;
};

enum class Strategy { kFunnel, kFilter };

SqpOptions options(Strategy s, bool reset) {
    SqpOptions o;
    o.trust_region_initial = 1.0;
    o.common.max_iterations = 100;
    o.experimental.set<experimental::SqpTrustRegionReset>(reset);
    o.advanced.make_strategy = [s]() -> std::unique_ptr<GlobalizationStrategy> {
        std::unique_ptr<GlobalizationStrategy> inner;
        if (s == Strategy::kFunnel) {
            inner = std::make_unique<FunnelStrategy>();
        } else {
            inner = std::make_unique<TestFilter>();
        }
        return std::make_unique<RejectFirst>(std::move(inner), kForcedRejections);
    };
    return o;
}

bool accepted(const IterationRecord &r) {
    return r.sqp && r.sqp->verdict &&
           (*r.sqp->verdict == StepVerdict::kAcceptObjectiveStep ||
            *r.sqp->verdict == StepVerdict::kAcceptFeasibilityStep);
}

// The radius each major after the first starts at. A history row records the radius as the
// step's verdict left it (`IterationRecord::sqp->trust_radius`: the next trial's), so it is the
// radius on each accepted top-level row.
std::vector<double> start_radii(const SqpResult &sol) {
    std::vector<double> out;
    for (const IterationRecord &r : sol.history) {
        if (r.sqp && r.sqp->depth == 0 && accepted(r)) {
            out.push_back(r.sqp->trust_radius);
        }
    }
    return out;
}

class RadiusReset : public ::testing::TestWithParam<Strategy> {};

// HS6 (one equality) and HS76 (linear inequalities and bounds), from their published starts.
TEST_P(RadiusReset, EveryMajorStartsAtOrAboveDelta0AndTheCarriedRadiusDoesNot) {
    for (const int number : {6, 76}) {
        const auto p = make_hs(number);
        const SqpResult off = SqpSolver(options(GetParam(), false))
                                  .solve(detail::problem_ref(*p.model), p.model->start_point());
        const SqpResult on = SqpSolver(options(GetParam(), true))
                                 .solve(detail::problem_ref(*p.model), p.model->start_point());
        for (const SqpResult *s : {&off, &on}) {
            ASSERT_EQ(s->status, SolveStatus::kOptimal) << "HS" << number;
            EXPECT_NEAR(s->f, p.f_star, 1e-6 * std::max(1.0, std::fabs(p.f_star))) << number;
        }
        // OFF: the second major inherits the forced-down radius, 2^-5 grown once to 2^-4 (the
        // step at 2^-5 binds and agrees with its model): the gap the key closes.
        const std::vector<double> r_off = start_radii(off);
        ASSERT_FALSE(r_off.empty()) << number;
        EXPECT_DOUBLE_EQ(r_off.front(), std::ldexp(1.0, 1 - kForcedRejections)) << "HS" << number;
        EXPECT_LT(r_off.front(), kDelta0) << "HS" << number << ": the carried radius";
        // ON: no major starts below Delta0.
        const std::vector<double> r_on = start_radii(on);
        ASSERT_FALSE(r_on.empty()) << number;
        EXPECT_DOUBLE_EQ(r_on.front(), kDelta0) << "HS" << number;
        for (const double r : r_on) {
            EXPECT_GE(r, kDelta0) << "HS" << number;
        }
    }
}

INSTANTIATE_TEST_SUITE_P(Strategies, RadiusReset,
                         ::testing::Values(Strategy::kFunnel, Strategy::kFilter),
                         [](const auto &i) {
                             return std::string(i.param == Strategy::kFunnel ? "Funnel" : "Filter");
                         });

// A warm-started radius is a carried radius too: under the key the first major starts at Delta0
// or above, without it at the ingested value.
TEST(RadiusResetWarm, AWarmRadiusBelowDelta0IsRaisedOnlyUnderTheKey) {
    const auto p = make_hs(6);
    for (const bool reset : {false, true}) {
        SqpOptions o;
        o.trust_region_initial = 1.0;
        o.experimental.set<experimental::SqpTrustRegionReset>(reset);
        SqpSolver driver(o);
        const SqpResult cold = driver.solve(detail::problem_ref(*p.model), p.model->start_point());
        ASSERT_EQ(cold.status, SolveStatus::kOptimal);
        detail::SqpWarmState w = detail::SqpWarmAccess::state(cold.sqp_warm_start);
        w.x = p.model->start_point();
        w.tr_radius = 1e-3;
        const SqpResult warm = driver.solve(detail::problem_ref(*p.model), p.model->start_point(),
                                            detail::SqpWarmAccess::wrap(w));
        ASSERT_EQ(warm.counters.start_level_used, StartLevel::kWarm);
        ASSERT_FALSE(warm.history.empty());
        const double r0 = warm.history.front().sqp->trust_radius;
        if (reset) {
            EXPECT_DOUBLE_EQ(r0, kDelta0);
        } else {
            EXPECT_DOUBLE_EQ(r0, 1e-3);
        }
    }
}

// ---- sqp.trust_region_shrink_to_step (experimental key 22) ---------------------------------
//
// KLV Sec. 2.3.1: a rejected trial shrinks the radius "to a value smaller than min(Delta,
// ||d||inf)"; hven without the key halves Delta whether or not the step was bound by it.
//
// THE FIXTURE. min 0.5 ((x0 - 1)^2 + (x1 - 0.5)^2) s.t. x0 + x1 = 1.5 from (0, 0): the
// subproblem is the problem itself, so for any Delta >= 1 its step is d = (1, 0.5), ||d||inf = 1,
// and the first trial is the solution. RejectFirst rejects the first trials outright.
class ShiftedQuadraticModel final : public hven::detail::NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override {
        return 0.5 * ((x(0) - 1.0) * (x(0) - 1.0) + (x(1) - 0.5) * (x(1) - 0.5));
    }
    Vec eval_grad(const Vec &x) const override {
        return (Vec(2) << x(0) - 1.0, x(1) - 0.5).finished();
    }
    Vec eval_ce(const Vec &x) const override { return (Vec(1) << x(0) + x(1) - 1.5).finished(); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double s, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = s;
        h.insert(1, 1) = s;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override {
        SpMatRM j(1, 2);
        j.insert(0, 0) = 1.0;
        j.insert(0, 1) = 1.0;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return Vec::Zero(2); }

  private:
    Vec lo_ = Vec::Constant(2, -1e20);
    Vec up_ = Vec::Constant(2, 1e20);
};

SqpOptions shrink_options(Strategy s, bool shrink_to_step, int rejections) {
    SqpOptions o;
    o.trust_region_initial = 8.0;
    o.common.max_iterations = 200;
    o.experimental.set<experimental::SqpTrustRegionShrinkToStep>(shrink_to_step);
    o.advanced.make_strategy = [s, rejections]() -> std::unique_ptr<GlobalizationStrategy> {
        std::unique_ptr<GlobalizationStrategy> inner;
        if (s == Strategy::kFunnel) {
            inner = std::make_unique<FunnelStrategy>();
        } else {
            inner = std::make_unique<TestFilter>();
        }
        return std::make_unique<RejectFirst>(std::move(inner), rejections);
    };
    return o;
}

// The radius each top-level rejection leaves (the rejected row's trust_radius); with
// `until_restoration`, only those before the first restoration resume (the floor's first request).
std::vector<double> rejection_radii(const SqpResult &sol, bool until_restoration = false) {
    std::vector<double> out;
    for (const IterationRecord &r : sol.history) {
        if (r.sqp && r.sqp->depth == 0 && r.sqp->verdict == StepVerdict::kReject) {
            // A restoration hand-back resumes at a LARGER radius: the first cycle ends there.
            if (until_restoration && !out.empty() && r.sqp->trust_radius > out.back()) {
                break;
            }
            out.push_back(r.sqp->trust_radius);
        }
    }
    return out;
}

class RadiusShrinkToStep : public ::testing::TestWithParam<Strategy> {};

// Two forced rejections at Delta = 8 of the step ||d||inf = 1. Off: 8 -> 4 -> 2, both radii above
// the step, so the second trial re-solves the same d. On: min(8, 1)/2 = 0.5, then the step at 0.5
// binds (||d||inf = 0.5) and the second rejection leaves 0.25.
TEST_P(RadiusShrinkToStep, ARejectionShrinksBelowTheRejectedStepOnlyUnderTheKey) {
    const ShiftedQuadraticModel m;
    for (const bool on : {false, true}) {
        const SqpResult sol = SqpSolver(shrink_options(GetParam(), on, 2))
                                  .solve(detail::problem_ref(m), m.start_point());
        ASSERT_EQ(sol.status, SolveStatus::kOptimal) << on;
        EXPECT_NEAR(sol.x(0), 1.0, 1e-8) << on;
        EXPECT_NEAR(sol.x(1), 0.5, 1e-8) << on;
        const std::vector<double> r = rejection_radii(sol);
        ASSERT_EQ(r.size(), 2u) << on;
        if (on) {
            EXPECT_NEAR(r[0], 0.5, 1e-9);
            EXPECT_NEAR(r[1], 0.25, 1e-9);
        } else {
            EXPECT_DOUBLE_EQ(r[0], 4.0);
            EXPECT_DOUBLE_EQ(r[1], 2.0);
        }
    }
}

// Every top-level trial rejected, up to the floor's first restoration request: the key removes
// exactly the three re-solves at Delta = 4, 2, 1, where the step did not bind; from Delta = 0.5 on
// the step binds, the two radius sequences coincide, and the floor is requested at the same radius
// -- the shrink to the step norm does not bring the floor forward. (After restoration hands a
// different point back the two arms' steps differ, so only the first cycle is compared; both arms
// end the same way.)
TEST_P(RadiusShrinkToStep, AlwaysRejectedReachesTheSameFloorWithThreeFewerResolves) {
    const ShiftedQuadraticModel m;
    const SqpResult off = SqpSolver(shrink_options(GetParam(), false, 1 << 20))
                              .solve(detail::problem_ref(m), m.start_point());
    const SqpResult on = SqpSolver(shrink_options(GetParam(), true, 1 << 20))
                             .solve(detail::problem_ref(m), m.start_point());
    EXPECT_EQ(on.status, off.status);
    EXPECT_EQ(on.counters.diagnostics.trust_region_floor_exits,
              off.counters.diagnostics.trust_region_floor_exits);
    const std::vector<double> r_off = rejection_radii(off, true);
    const std::vector<double> r_on = rejection_radii(on, true);
    ASSERT_GE(r_off.size(), 4u);
    ASSERT_EQ(r_on.size() + 3, r_off.size());
    EXPECT_EQ(r_off[0], 4.0);
    EXPECT_EQ(r_on[0], 0.5);
    for (std::size_t i = 0; i < r_on.size(); ++i) {
        EXPECT_EQ(r_on[i], r_off[i + 3]) << i;
    }
    // The floor: the last radius of the cycle, at which the shrink would cross trust_region_min.
    EXPECT_LT(0.5 * r_on.back(), SqpOptions{}.trust_region_min);
    EXPECT_GE(r_on.back(), SqpOptions{}.trust_region_min);
}

INSTANTIATE_TEST_SUITE_P(Strategies, RadiusShrinkToStep,
                         ::testing::Values(Strategy::kFunnel, Strategy::kFilter),
                         [](const auto &i) {
                             return std::string(i.param == Strategy::kFunnel ? "Funnel" : "Filter");
                         });

} // namespace

HVEN_SUPPRESS_DEPRECATED_END
