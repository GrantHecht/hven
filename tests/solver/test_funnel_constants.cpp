// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// Each engine has its own funnel, with its own beta and kappa, in one namespace. This file
// includes both headers: it compiles only while the two sets have different names.

#include <gtest/gtest.h>

#include <hven/detail/ipm/globalization/funnel_acceptance.h>
#include <hven/detail/sqp/globalization/funnel.h>

TEST(FunnelConstants, EachEngineHasItsOwn) {
    EXPECT_EQ(hven::detail::kIpmFunnelBeta, 0.9999);
    EXPECT_EQ(hven::detail::kIpmFunnelKappa, 0.5);
    EXPECT_EQ(hven::detail::kFunnelBeta, 0.99);
    EXPECT_EQ(hven::detail::kFunnelKappa, 0.5);
}
