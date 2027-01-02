// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// inf_norm.h -- largest-entry measures that keep a NaN.
//
// For a measure of error: with these helpers a NaN entry, at any place, makes the measure NaN, so
// a test written `measure <= tolerance` fails. Without them it can be lost: `std::max(a, b)`
// returns a where b is NaN, Eigen leaves `maxCoeff()` undefined on input with a NaN, and what
// `lpNorm<Infinity>()` then returns depends on the Eigen version. On input without a NaN these
// helpers equal the plain forms bit for bit.
//
// UNDER core/, NOT detail/, so every tier may include it. The namespace is
// `hven::detail`.

#include <Eigen/Core>

namespace hven::detail {

/// ||v||inf, NaN if any element of `v` is NaN, else +inf if any is infinite;
/// 0 for an empty `v`. One pass.
template <typename Derived>
inline typename Eigen::NumTraits<typename Derived::Scalar>::Real
nan_sticky_inf_norm(const Eigen::MatrixBase<Derived> &v) {
    if (v.size() == 0) {
        return 0;
    }
    return v.cwiseAbs().template maxCoeff<Eigen::PropagateNaN>();
}

/// std::max(a, b), except that a NaN in either argument is returned.
inline double nan_sticky_max(double a, double b) {
    if (b != b) {
        return b;
    }
    return (a < b) ? b : a;
}

/// std::min(a, b), except that a NaN in either argument is returned.
inline double nan_sticky_min(double a, double b) {
    if (b != b) {
        return b;
    }
    return (b < a) ? b : a;
}

} // namespace hven::detail
