// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The KKT layer asks the sparse solver of the factor it holds, not the build's: a factor that
// holds a double of another solver (linear/support/backend_double.h) gets that solver's failure
// class and its rule for what a failed factorization leaves behind, both unlike the build's.

#include <memory>

#include <gtest/gtest.h>

#include <hven/detail/kkt/kkt_factorization.h>

#include "linear/support/backend_double.h"
#include "linear/support/grid_control_kkt.h"

namespace hven::detail {

// KktFactorization's named friend, defined here.
struct KktFactorizationTestAccess {
    static std::shared_ptr<hven::linear::detail::FactorSession> &session(KktFactorization &kkt) {
        return hven::linear::detail::FactorAccess::session(kkt.factor_);
    }
};

} // namespace hven::detail

namespace {

using hven::detail::KktFactorization;
using hven::detail::KktFactorizationTestAccess;

TEST(FactorBackendDouble, TheKktLayerAsksTheSolverOfItsFactor) {
    // Large enough that the cost is some Mflops: it is reported in whole ones.
    const hven::SpMatRM K = hven::test::grid_control_kkt(64);
    for (const int code : {hven::test::kDoubleNumbersRefused, hven::test::kDoubleSolverFailed}) {
        SCOPED_TRACE(code);
        KktFactorization::Options opts;
        opts.dense_policy = hven::linear::DensePolicy::kNever;
#if !defined(__APPLE__)
        opts.collect_factor_mflops = true;
#endif
        KktFactorization kkt(opts);
        kkt.matrix() = K;
        kkt.compute();
        // The premise: there are counts and a size to lose.
        ASSERT_EQ(kkt.info(), Eigen::Success);
        ASSERT_GT(kkt.peigs(), 0);
        ASSERT_GT(kkt.neigs(), 0);
        ASSERT_GT(kkt.factor_mem(), 0);
#if !defined(__APPLE__)
        ASSERT_GE(kkt.factor_flops(), 3);
#endif
        const hven::Index size = kkt.factor_mem();
        const int flops = kkt.factor_flops();

        KktFactorizationTestAccess::session(kkt) =
            std::make_shared<hven::test::DoubleSession>(K.rows(), code);
        kkt.refactorize(KktFactorization::PatternCheck::kAssumeAnalyzed);

        EXPECT_EQ(kkt.info(), code == hven::test::kDoubleNumbersRefused ? Eigen::NumericalIssue
                                                                        : Eigen::InvalidInput);
        EXPECT_EQ(kkt.ppivs(), 0);
        if (hven::test::double_backend().failed_factorization_reads_zero) {
            EXPECT_EQ(kkt.peigs(), 0);
            EXPECT_EQ(kkt.neigs(), 0);
            EXPECT_EQ(kkt.factor_mem(), 0);
            EXPECT_EQ(kkt.factor_flops(), 0);
        } else {
            // The invalid counts as reported, and the metrics of the last success.
            EXPECT_LT(kkt.peigs(), 0);
            EXPECT_LT(kkt.neigs(), 0);
            EXPECT_EQ(kkt.factor_mem(), size);
            EXPECT_EQ(kkt.factor_flops(), flops);
        }
    }
}

} // namespace
