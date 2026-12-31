// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstdint>
#include <span>

/// @file
/// @brief The largest of a set of weighted amounts |a| / w, with a fixed rule for ties: the choice
/// of a pricing rule, the same on every platform and under every optimization.
///
/// A free function of a strict-FP translation unit under FpEnvGuard. The quotient and its
/// comparison stand there because scores can be infinite or 0, and under the ordinary flags a
/// quotient can be formed with the reciprocal of the weight, which can overflow where the quotient
/// does not.

namespace hven::detail::cert {

/// `amount` may be infinite, but is not a NaN; `weight` is finite and > 0; `key` decides between
/// equal scores.
struct WeightedAmount {
    double amount;
    double weight;
    std::int64_t key;
};

/// The position of the candidate with the largest |amount| / weight, rounded to nearest; among
/// equal scores the one with the smallest key; -1 if there are no candidates. Two infinite scores
/// are equal, and so are two that underflow to 0. There is an answer whenever there is a
/// candidate, and if no two keys are equal it does not depend on the order of the candidates.
[[nodiscard]] std::int64_t first_in_price_order(std::span<const WeightedAmount> candidates);

} // namespace hven::detail::cert
