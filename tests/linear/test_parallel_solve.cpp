// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// A solve with one right-hand side on a factorization made for several threads. With MKL 2026.2
// its parallel form was observed to be wrong on the matrix below, on 4 and 6 threads, with no
// error code; hven asks for the serial form unless the caller chose otherwise.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#if !defined(__APPLE__)
#include <mkl_service.h>
#endif

#include <hven/core/types.h>
#include <hven/linear/symmetric_factor.h>

#include "support/mkl_threading.h"

namespace {

using hven::Index;
using hven::SpMatRM;
using hven::Vec;
using hven::linear::FactorizeOutcome;
using hven::linear::SymmetricFactor;

constexpr int kScenarios = 913;
constexpr int kOwn = 2;    // values of one scenario
constexpr int kShared = 2; // values common to all scenarios
constexpr int kPrimal = kScenarios * kOwn + kShared;

// The upper triangle of [I J'; J 0], one row of J per scenario over its own and the shared values.
// The first entry of a row is always there, each other one with probability 0.15. The numbers come
// from a 64-bit xorshift, so the matrix is the same everywhere.
SpMatRM scenario_kkt() {
    std::uint64_t state = 0x9E3779B97F4A7C15ULL * (41186 + 1);
    const auto uniform = [&state] {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        return static_cast<double>(state >> 11) * 0x1p-53;
    };
    for (int i = 0; i < 20; ++i) {
        uniform();
    }
    const int n = kPrimal + kScenarios;
    std::vector<Eigen::Triplet<double>> entries;
    for (int i = 0; i < n; ++i) {
        entries.emplace_back(i, i, i < kPrimal ? 1.0 : 0.0);
    }
    for (int e = 0; e < kScenarios; ++e) {
        const std::array<int, kOwn + kShared> columns = {kOwn * e, kOwn * e + 1, kPrimal - 2,
                                                         kPrimal - 1};
        for (int i = 0; i < kOwn + kShared; ++i) {
            const double value = 2.0 * uniform() - 1.0;
            if (i != 0 && uniform() < 0.85) {
                continue;
            }
            entries.emplace_back(columns[i], kPrimal + e, value);
        }
    }
    SpMatRM K(n, n);
    K.setFromTriplets(entries.begin(), entries.end());
    K.makeCompressed();
    return K;
}

// A vector of random signs and magnitudes in [1/2, 1), from a hash of the index.
Vec test_vector(Index n) {
    Vec v(n);
    for (Index i = 0; i < n; ++i) {
        std::uint64_t z = (static_cast<std::uint64_t>(i) + 1) * 0x9E3779B97F4A7C15ULL;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        z ^= z >> 31;
        const double magnitude = 0.5 + 0.5 * static_cast<double>(z >> 12) * 0x1p-52;
        v[i] = (z & 1) != 0 ? -magnitude : magnitude;
    }
    return v;
}

// ||b - K x|| / (||K|| ||x|| + ||b||) in the maximum norm, K given by its upper triangle.
double backward_error(const SpMatRM &K, const Vec &b, const Vec &x) {
    const Vec r = b - K.selfadjointView<Eigen::Upper>() * x;
    Vec row_sums = Vec::Zero(K.rows());
    for (Index i = 0; i < K.outerSize(); ++i) {
        for (SpMatRM::InnerIterator it(K, i); it; ++it) {
            row_sums[it.row()] += std::abs(it.value());
            if (it.row() != it.col()) {
                row_sums[it.col()] += std::abs(it.value());
            }
        }
    }
    return r.lpNorm<Eigen::Infinity>() /
           (row_sums.maxCoeff() * x.lpNorm<Eigen::Infinity>() + b.lpNorm<Eigen::Infinity>());
}

#if !defined(__APPLE__)
// MKL must be given the count asked for, on any machine.
class MklDynamicOff {
  public:
    MklDynamicOff() : dynamic_(mkl_get_dynamic()) { mkl_set_dynamic(0); }
    ~MklDynamicOff() { mkl_set_dynamic(dynamic_); }
    MklDynamicOff(const MklDynamicOff &) = delete;
    MklDynamicOff &operator=(const MklDynamicOff &) = delete;

  private:
    int dynamic_;
};
#endif

// On Accelerate the count asked for does not reach the sparse factorization, so the three rounds do
// the same work there. Observed on an M1 Pro with macOS 27.2: largest backward error 4.2e-15. The
// last digits differ from process to process unless VECLIB_MAXIMUM_THREADS is set.
TEST(SymmetricFactorParallelSolve, ASingleRightHandSideIsRightOnEveryThreadCount) {
#if !defined(__APPLE__)
    const MklDynamicOff dynamic_off;
#endif
    const SpMatRM K = scenario_kkt();
    const Vec b = K.selfadjointView<Eigen::Upper>() * test_vector(K.rows());
    for (const int threads : {1, 4, 6}) {
        SCOPED_TRACE(threads);
        SymmetricFactor::Options opts;
        opts.threads = threads;
#if !defined(__APPLE__)
        // The interior-point engine's settings, on which the matrix came out wrong.
        opts.ordering = SymmetricFactor::Options::Ordering::kNestedDissection;
        opts.weighted_matching = true;
        opts.pivot_strategy = SymmetricFactor::Options::PivotStrategy::kTwoByTwo;
#endif
        SymmetricFactor factor{opts};
        factor.analyze(K);
        const FactorizeOutcome outcome = factor.factorize(K);
        ASSERT_EQ(outcome.status, FactorizeOutcome::Status::kOk);
        EXPECT_EQ(outcome.inertia.positive, kPrimal);
        EXPECT_EQ(outcome.inertia.negative, kScenarios);
        Vec x(K.rows());
        factor.solve(b, x);
        EXPECT_LT(backward_error(K, b, x), 1e-12);
#if !defined(__APPLE__)
        // An adopter reports the count the session runs on, which Pardiso is given.
        EXPECT_EQ(SymmetricFactor::adopt(factor.share()).threads(),
                  HVEN_TEST_MKL_SEQUENTIAL ? 1 : threads);
#endif
    }
}

} // namespace
