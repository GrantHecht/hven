// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstdint>

#include <hven/linear/symmetric_factor.h>

namespace hven::detail {

// Dense when the dimension is within a limit and the dense triangle n(n+1)/2 is within an
// allowance plus a weight times the stored entries. Each platform's numbers were timed on
// that platform. On Accelerate (an Apple M1 Pro) the time measured was that of 1, 10 and 50
// factorizations of one pattern, not that of whole solves, and 2000 is the largest dimension
// timed, not a crossover that was found.
constexpr hven::linear::FactorArm ipm_auto_factor_arm(std::int64_t dimension,
                                                      std::int64_t entries) {
    using hven::linear::FactorArm;
#ifdef USE_ACCELERATE_SPARSE
    constexpr std::int64_t kDimensionLimit = 2000;
    constexpr std::int64_t kDenseEntryAllowance = 500;
    constexpr std::int64_t kSparseEntryWeight = 4;
#else
    constexpr std::int64_t kDimensionLimit = 220;
    constexpr std::int64_t kDenseEntryAllowance = 3300;
    constexpr std::int64_t kSparseEntryWeight = 3;
#endif
    if (dimension < 0 || dimension > kDimensionLimit) {
        return FactorArm::kSparse;
    }
    const std::int64_t excess = dimension * (dimension + 1) / 2 - kDenseEntryAllowance;
    // Compare entry counts directly to avoid overflowing when weighting a large count.
    return excess <= 0 || entries >= (excess + kSparseEntryWeight - 1) / kSparseEntryWeight
               ? FactorArm::kDense
               : FactorArm::kSparse;
}

} // namespace hven::detail
