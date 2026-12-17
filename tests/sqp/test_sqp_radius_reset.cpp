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

} // namespace

HVEN_SUPPRESS_DEPRECATED_END
