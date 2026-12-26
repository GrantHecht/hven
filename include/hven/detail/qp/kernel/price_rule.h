// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstdint>
#include <span>

#include <hven/detail/qp/kernel/basis_layer.h>

/// @file
/// @brief The weights by which the optimality phase of the QP kernel compares the multipliers of
/// sides it may release: |multiplier| / weight, the largest first (price_order.h).
///
/// Multiplier and weight come from the same stored matrix, so a common factor of all rows, or the
/// unit of one variable, does not change the choice. The weights depend on the matrix alone and
/// stay fixed for a solve. They order the candidates and do nothing else; in particular they are no
/// remedy against cycling.

namespace hven::detail::kernel {

enum class PriceRule : std::uint8_t {
    kColumnNorm,   ///< the 2-norm of the label's column; 1 for a slack, that of its column -e_i
    kLargestPrice, ///< 1 for every label. For tests and measurements
};

/// The weights of all labels, the structurals first, from the norms of cert::column_norm_bounds. A
/// norm that is not finite or not > 0 gives the weight 1; returned is how many did. That weight is
/// not a norm: the error bound of a multiplier needs the number before.
/// @throws std::invalid_argument if there are more norms than weights.
[[nodiscard]] basis::Index price_weights(PriceRule rule, std::span<const double> norm,
                                         std::span<double> weight);

} // namespace hven::detail::kernel
