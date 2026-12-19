// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// qp_problem.cpp -- the QP tier's boundary check on a problem's values
// (detail/qp/qp_problem.h, QpProblem::validate_values), shared by the three engines' entries.

#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

#include <fmt/format.h>

#include <hven/detail/qp/qp_problem.h>

namespace hven::detail {

namespace {

void check_matrix_values(const SpMatRM &m, const char *entry, const char *name) {
    for (Index r = 0; r < m.outerSize(); ++r) {
        for (SpMatRM::InnerIterator it(m, r); it; ++it) {
            if (!std::isfinite(it.value())) {
                throw std::invalid_argument(
                    fmt::format("{}: qp.{} has a non-finite entry {} at (row={}, col={}); every "
                                "stored value of H, Ae and Ai must be finite",
                                entry, name, it.value(), it.row(), it.col()));
            }
        }
    }
}

void check_vector_values(const Vec &v, const char *entry, const char *name) {
    for (Index i = 0; i < v.size(); ++i) {
        if (!std::isfinite(v(i))) {
            throw std::invalid_argument(fmt::format(
                "{}: qp.{}({}) = {} is not finite; every entry of g, be and bi must be finite",
                entry, name, i, v(i)));
        }
    }
}

} // namespace

void QpProblem::validate_values(const char *entry) const {
    check_matrix_values(H, entry, "H");
    check_matrix_values(Ae, entry, "Ae");
    check_matrix_values(Ai, entry, "Ai");
    check_vector_values(g, entry, "g");
    check_vector_values(be, entry, "be");
    check_vector_values(bi, entry, "bi");
    constexpr double kInf = std::numeric_limits<double>::infinity();
    for (Index i = 0; i < lower.size(); ++i) {
        const double lo = lower(i);
        const double up = upper(i);
        if (std::isnan(lo) || std::isnan(up)) {
            throw std::invalid_argument(fmt::format(
                "{}: variable {}'s bound is NaN (lower={}, upper={})", entry, i, lo, up));
        }
        if (lo == kInf) {
            throw std::invalid_argument(
                fmt::format("{}: qp.lower({}) is +inf, a bound no finite point satisfies (an "
                            "absent lower bound is -inf)",
                            entry, i));
        }
        if (up == -kInf) {
            throw std::invalid_argument(
                fmt::format("{}: qp.upper({}) is -inf, a bound no finite point satisfies (an "
                            "absent upper bound is +inf)",
                            entry, i));
        }
    }
}

void validate_bound_states(const std::vector<BoundState> &states, const char *entry) {
    for (std::size_t i = 0; i < states.size(); ++i) {
        const auto v = static_cast<long long>(states[i]);
        if (v < static_cast<long long>(BoundState::kFree) ||
            v > static_cast<long long>(BoundState::kFixed)) {
            throw std::invalid_argument(
                fmt::format("{}[{}] ({}) is not a BoundState enumerator", entry, i, v));
        }
    }
}

} // namespace hven::detail
