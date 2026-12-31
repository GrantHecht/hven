// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

/// @file block_bounds.h
/// @brief A box around the solutions of a small square system that is known up to an error.

#pragma once

#include <span>

namespace hven::detail::cert {

/// Whether every x with
///   least_i - gamma_i (|D| |x|)_i <= (D x)_i <= most_i + gamma_i (|D| |x|)_i
/// for all i lies in a box that this could find: then [lower, upper] is one. D is `matrix`, by
/// rows, and `inverse` is any matrix C, by rows; the nearer to the inverse of D, the smaller the
/// box. With least_i, most_i in m_i +- rho_i and any vector z near C m,
///   |x - z| <= |C m - z| + |C| rho + E |x|,  E = |I - C D| + |C| diag(gamma) |D|,
/// which bounds the largest |x_j| if every row sum of E is below 1, and then each x_j. Every
/// operation is rounded so that the box can only be larger. False also if anything is not finite.
/// @throws std::invalid_argument if the sizes differ.
[[nodiscard]] bool bound_block(std::span<const double> matrix, std::span<const double> inverse,
                               std::span<const double> least, std::span<const double> most,
                               std::span<const double> gamma, std::span<double> lower,
                               std::span<double> upper);

} // namespace hven::detail::cert
