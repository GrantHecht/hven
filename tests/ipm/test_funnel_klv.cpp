// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// v0.2.1: the funnel under the experimental `ipm.line_search_alpha_min` follows
// Kiessling-Leyffer-Vanaret 2026 (Algorithms 2 and 4): the switching condition Eq. (10) on the full
// direction, the width kept across barrier-parameter events, and the restoration exit test
// h <= beta min(tau, h(x_resto)). The filter is untouched.

#include <gtest/gtest.h>

#include <hven/detail/ipm/globalization/filter_acceptance.h>
#include <hven/detail/ipm/globalization/funnel_acceptance.h>

#include "ipm/support/progress_measures_test_utils.h"

namespace {

using hven::detail::FilterAcceptance;
using hven::detail::FunnelAcceptance;
using HvenTest::pm;

} // namespace

// Eq. (10) has no theta_min gate and no step length: at h = 0.5 (above theta_min = 1e-4) with
// grad phi' d = -1, m_f(d) = 1 >= 0.999 * 0.25, so the trial is f-type and the Armijo test
// refuses its rise in phi. W&B 2006 (19) is never tested above theta_min: the same trial is
// h-type and passes h <= beta tau (0.49 <= 0.9999).
TEST(FunnelKlv, TheSwitchingConditionIsEquationTenOnTheFullDirection) {
    const auto current = pm(0.5, 1.0, 0.0);
    const auto trial = pm(0.49, 1.5, 0.0);
    FunnelAcceptance plain, klv;
    klv.set_published_width_update(true);
    EXPECT_TRUE(plain.is_iterate_acceptable(current, trial, pm(0.0, 0.25, 0.0), 1.0, 0.25));
    EXPECT_FALSE(klv.is_iterate_acceptable(current, trial, pm(0.0, 0.25, 0.0), 1.0, 0.25));
    // The step length cancels: the same direction at alpha = 1e-6 (m = 1e-6) is still f-type.
    FunnelAcceptance klv_short;
    klv_short.set_published_width_update(true);
    EXPECT_FALSE(klv_short.is_iterate_acceptable(current, trial, pm(0.0, 1e-6, 0.0), 1.0, 1e-6));
    // Below delta h^2 the trial is h-type: m_f(d) = 0.2 < 0.24975.
    FunnelAcceptance klv_h;
    klv_h.set_published_width_update(true);
    EXPECT_TRUE(klv_h.is_iterate_acceptable(current, trial, pm(0.0, 0.2, 0.0), 1.0, 1.0));
    // The filter reads W&B 2006 (19) whatever the funnel does.
    FilterAcceptance filter_plain, filter_key;
    filter_key.set_published_width_update(true);
    EXPECT_EQ(filter_plain.is_iterate_acceptable(current, trial, pm(0.0, 0.25, 0.0), 1.0, 0.25),
              filter_key.is_iterate_acceptable(current, trial, pm(0.0, 0.25, 0.0), 1.0, 0.25));
}

// KLV 2026 Eq. (9) with Table 1's tau_bar = 100 and kappa_bar = 1.25 under the key (Uno's option
// defaults 1 and 1.5 off it). At a feasible start (theta_0 = 0) the width is 100, not 1: a trial at
// h = 50 is inside it (h-type, 50 <= beta 100). HS84 and HS85 start feasible; with a width of 1 the
// line search held every iterate on the funnel's edge at steps of alpha ~ 1e-5 to the iteration
// limit (the filter's theta_max there is 1e4).
TEST(FunnelKlv, TheInitialWidthIsTableOnes) {
    FunnelAcceptance plain, klv;
    klv.set_published_width_update(true);
    EXPECT_FALSE(plain.is_iterate_acceptable(pm(0.0, 0.0, 0.0), pm(50.0, 0.0, 0.0),
                                             pm(0.0, 0.0, 0.0), 1.0, 1.0));
    EXPECT_DOUBLE_EQ(plain.funnel_width(), 1.0);
    EXPECT_TRUE(klv.is_iterate_acceptable(pm(0.0, 0.0, 0.0), pm(50.0, 0.0, 0.0), pm(0.0, 0.0, 0.0),
                                          1.0, 1.0));
    // The h-type accept moved tau by Eq. (13): 0.5 * 50 + 0.5 * 100.
    EXPECT_DOUBLE_EQ(klv.funnel_width(), 75.0);
    // Above tau_bar / kappa_bar = 80 the factor governs: theta_0 = 400 -> tau = 500.
    FunnelAcceptance klv_far;
    klv_far.set_published_width_update(true);
    EXPECT_FALSE(klv_far.is_iterate_acceptable(pm(400.0, 0.0, 0.0), pm(600.0, 0.0, 0.0),
                                               pm(0.0, 0.0, 0.0), 1.0, 1.0));
    EXPECT_DOUBLE_EQ(klv_far.funnel_width(), 500.0);
}

// Theorem 1 reads a width that never grows over the run, and Uno keeps it at every reset: under
// the key a barrier-parameter event (reset()) keeps tau, where the v0.2.0 funnel re-derives it as
// max(1, 1.5 theta). Off the key from theta_0 = 0.5 (tau = 1) an h-type step to 0.3 and a reset
// re-derive tau = 1; under it theta_0 = 0.5 gives tau = 100, the step to 0.3 sets tau = 50.15 by
// Eq. (13), reset() keeps 50.15, and a phase boundary re-derives 100.
TEST(FunnelKlv, TheWidthIsKeptAcrossBarrierParameterEvents) {
    FunnelAcceptance plain, klv;
    klv.set_published_width_update(true);
    for (FunnelAcceptance *f : {&plain, &klv}) {
        ASSERT_TRUE(f->is_iterate_acceptable(pm(0.5, 0.0, 0.0), pm(0.3, 0.0, 0.0),
                                             pm(0.0, 0.0, 0.0), 1.0, 1.0));
        f->reset();
        // A rejected trial (outside any width here) after the event, to run the lazy init.
        EXPECT_FALSE(f->is_iterate_acceptable(pm(0.3, 0.0, 0.0), pm(500.0, 0.0, 0.0),
                                              pm(0.0, 0.0, 0.0), 1.0, 1.0));
    }
    EXPECT_DOUBLE_EQ(plain.funnel_width(), 1.0);
    EXPECT_DOUBLE_EQ(klv.funnel_width(), 0.5 * 0.3 + 0.5 * 100.0);
    klv.reset_phase();
    EXPECT_FALSE(klv.is_iterate_acceptable(pm(0.3, 0.0, 0.0), pm(500.0, 0.0, 0.0),
                                           pm(0.0, 0.0, 0.0), 1.0, 1.0));
    EXPECT_DOUBLE_EQ(klv.funnel_width(), 100.0);
}

// The restoration exit of KLV 2026 Algorithm 2 is h <= beta min(tau, h(x_resto)): with the stashed
// width tau and h(x_resto) = 2 tau, h = 0.99995 tau is inside the width but not beta inside it
// (tau = 1 off the key, 100 under it).
TEST(FunnelKlv, TheRestorationExitIsBetaInsideTheWidth) {
    FunnelAcceptance plain, klv;
    klv.set_published_width_update(true);
    for (FunnelAcceptance *f : {&plain, &klv}) {
        EXPECT_FALSE(f->is_iterate_acceptable(pm(0.5, 0.0, 0.0), pm(500.0, 0.0, 0.0),
                                              pm(0.0, 0.0, 0.0), 1.0, 1.0));
        f->notify_switch_to_feasibility(pm(0.5, 0.0, 0.0));
    }
    ASSERT_DOUBLE_EQ(plain.stashed_funnel_width(), 1.0);
    ASSERT_DOUBLE_EQ(klv.stashed_funnel_width(), 100.0);
    EXPECT_TRUE(
        plain.is_infeasibility_sufficiently_reduced(pm(2.0, 0.0, 0.0), pm(0.99995, 0.0, 0.0)));
    EXPECT_FALSE(
        klv.is_infeasibility_sufficiently_reduced(pm(200.0, 0.0, 0.0), pm(99.995, 0.0, 0.0)));
    EXPECT_TRUE(
        klv.is_infeasibility_sufficiently_reduced(pm(200.0, 0.0, 0.0), pm(99.98, 0.0, 0.0)));
}
