// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstdint>

#include <hven/linear/symmetric_factor.h>

namespace hven::detail {

// At these sizes dense factorization costs about n², while sparse cost grows with the
// stored entries. One analysis is shared by about ten or more factorizations.
// The crossover was timed with MKL only. Accelerate keeps its previous dimension limit.
constexpr hven::linear::FactorArm ipm_auto_factor_arm(std::int64_t dimension,
                                                      [[maybe_unused]] std::int64_t entries) {
    using hven::linear::FactorArm;
#ifdef USE_ACCELERATE_SPARSE
    constexpr std::int64_t kAccelerateDimensionLimit = 167;
    return dimension <= kAccelerateDimensionLimit ? FactorArm::kDense : FactorArm::kSparse;
#else
    constexpr std::int64_t kDimensionLimit = 220;
    constexpr std::int64_t kDenseEntryAllowance = 3300;
    constexpr std::int64_t kSparseEntryWeight = 3;
    if (dimension < 0 || dimension > kDimensionLimit) {
        return FactorArm::kSparse;
    }
    const std::int64_t excess = dimension * (dimension + 1) / 2 - kDenseEntryAllowance;
    // Compare entry counts directly to avoid overflowing when weighting a large count.
    return excess <= 0 || entries >= (excess + kSparseEntryWeight - 1) / kSparseEntryWeight
               ? FactorArm::kDense
               : FactorArm::kSparse;
#endif
}

} // namespace hven::detail
