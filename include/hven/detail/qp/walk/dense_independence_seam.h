// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief TEST SEAM (HVEN_TESTING only; docs/testing.md, "Seam tests"): the observation points of
/// the metric-free independence test (dense_independence.h), so the seam executable can check
/// every verdict and every pass against a dense-SVD oracle it computes itself. Nothing here exists
/// in the production library.

#ifdef HVEN_TESTING

#include <functional>

#include <hven/core/types.h>
#include <hven/detail/qp/walk/dense_independence.h>

namespace hven::detail::testing {

struct QpIndepSeam {
    /// After every reading of a candidate: the explicit A' of the set it was read against (n_F x m,
    /// the normalized working rows on the free columns), the candidate on F, the reading.
    static inline thread_local std::function<void(const Mat &, const Vec &, const IndepReading &)>
        on_test{};
    /// At every pass top the dense path holds after its reading: the explicit A' of the set the
    /// pass solves on, the pass's minor number, and whether the factor is DEGRADED (its set then
    /// certified only above kDenseFloorTol).
    static inline thread_local std::function<void(const Mat &, Index, bool)> on_pass{};
    static void reset() {
        on_test = nullptr;
        on_pass = nullptr;
    }
};

} // namespace hven::detail::testing

#endif // HVEN_TESTING
