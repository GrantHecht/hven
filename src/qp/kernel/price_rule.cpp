// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// price_rule.cpp -- detail/qp/kernel/price_rule.h.

#include <algorithm>
#include <cstddef>
#include <stdexcept>

#include <fmt/format.h>

#include <hven/detail/core/finite_screen.h>
#include <hven/detail/qp/kernel/price_rule.h>

#include "build_mode.h"

namespace hven::detail::kernel {

basis::Index price_weights(PriceRule rule, std::span<const double> norm, std::span<double> weight) {
    if (norm.size() > weight.size()) {
        throw std::invalid_argument(
            fmt::format("QP kernel: {} column norms, {} weights", norm.size(), weight.size()));
    }
    std::fill(weight.begin(), weight.end(), 1.0);
    basis::Index reset = 0;
    if (rule == PriceRule::kColumnNorm) {
        for (std::size_t j = 0; j < norm.size(); ++j) {
            if (is_finite(norm[j]) && norm[j] > 0.0) {
                weight[j] = norm[j];
            } else {
                ++reset;
            }
        }
    }
    return reset;
}

} // namespace hven::detail::kernel
