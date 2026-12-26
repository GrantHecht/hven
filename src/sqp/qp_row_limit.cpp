// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The row limit of a kernel QP; see qp_row_limit.h.

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

#include <fmt/format.h>

#include <hven/detail/sqp/qp_row_limit.h>

namespace hven::detail {

double row_rounding(const SpMatRM &J, Index i, const Vec &size, double rhs) {
    constexpr double kUnitRoundoff = 0.5 * std::numeric_limits<double>::epsilon();
    double sum = std::abs(rhs);
    Index terms = 0;
    for (SpMatRM::InnerIterator it(J, i); it; ++it) {
        if (it.value() != 0.0) {
            sum += std::abs(it.value()) * size(it.col());
            ++terms;
        }
    }
    return static_cast<double>(terms + 2) * kUnitRoundoff * sum;
}

double qp_row_limit(const QpRowLimitInputs &in) {
    if (!in.scaling.active) {
        return in.qp_feasibility_tol;
    }
    const QpProblem &qp = in.qp;
    if (in.x.size() != qp.n()) {
        throw std::invalid_argument(
            fmt::format("qp_row_limit: x has size {}, expected {}", in.x.size(), qp.n()));
    }
    const double delta_min = in.feasibility_tol * std::min(1.0, in.scaling.row_min());
    Vec size(qp.n());
    for (Index j = 0; j < qp.n(); ++j) {
        const double reach =
            std::min(in.radius, std::max(std::abs(qp.lower(j)), std::abs(qp.upper(j))));
        size(j) = std::abs(in.x(j)) + reach;
    }
    double floor = 0.0;
    for (Index i = 0; i < qp.me(); ++i) {
        floor = std::max(floor, row_rounding(qp.Ae, i, size, in.rung ? qp.be(i) : 0.0));
    }
    for (Index i = 0; i < qp.mi(); ++i) {
        floor = std::max(floor, row_rounding(qp.Ai, i, size, in.rung ? qp.bi(i) : 0.0));
    }
    return std::min(in.qp_feasibility_tol, std::max(delta_min / 10.0, floor));
}

CallerRowUnits caller_row_units(const ProblemScaling &scaling, const std::vector<Index> *retained) {
    CallerRowUnits units;
    if (!scaling.active) {
        return units;
    }
    const Index me =
        retained != nullptr ? static_cast<Index>(retained->size()) : scaling.eq_rows.size();
    units.eq.resize(me);
    for (Index k = 0; k < me; ++k) {
        const Index row = retained != nullptr ? (*retained)[static_cast<std::size_t>(k)] : k;
        units.eq(k) = std::min(1.0, scaling.eq_rows(row));
    }
    units.ineq = scaling.ineq_rows.cwiseMin(1.0);
    return units;
}

} // namespace hven::detail
