// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <type_traits>

#include <hven/core/types.h>

namespace hven::detail {

/// The Hessian of the QP is H + u diag(theta) u' - v v' on the first `vars` variables.
/// A view: it owns nothing. `u` is vars x p, `theta` is p with every entry > 0, `v` is vars x q.
struct LowRankHessian {
    Index vars = 0;
    const Mat *u = nullptr;
    const Vec *theta = nullptr;
    const Mat *v = nullptr;

    LowRankHessian() = default;
    LowRankHessian(Index vars_, const Mat &u_, const Vec &theta_, const Mat &v_)
        : vars(vars_), u(&u_), theta(&theta_), v(&v_) {}
    template <class U, class T, class V>
        requires(std::is_rvalue_reference_v<U &&> || std::is_rvalue_reference_v<T &&> ||
                 std::is_rvalue_reference_v<V &&>)
    LowRankHessian(Index, U &&, T &&, V &&) = delete;
};

/// Checks @p h against the number of variables it acts on.
/// @throws std::invalid_argument on inconsistent sizes, theta <= 0, or non-finite entries.
void check_low_rank_hessian(const LowRankHessian &h);

/// Adds u (theta .* (u'x)) - v (v'x) to the first @p h.vars entries of @p hx.
void add_low_rank_product(const LowRankHessian &h, const Vec &x, Vec &hx);

/// Adds |u| (theta .* (|u|'|x|)) + |v| (|v|'|x|) to the first @p h.vars entries of @p m.
void add_low_rank_magnitudes(const LowRankHessian &h, const Vec &x, Vec &m);

} // namespace hven::detail
