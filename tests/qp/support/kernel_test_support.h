// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// A linearly constrained problem with its storage, shared by the tests of the QP kernel's
// feasibility phases.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <hven/detail/qp/kernel/feasibility_kernel.h>

#include "qp/support/basis_test_support.h"
#include "qp/support/cert_exact_oracle.h"

namespace hven::kernel_test {

using detail::basis::Index;

inline constexpr double kInf = std::numeric_limits<double>::infinity();

// ---- the acceptance of a feasible end, in exact arithmetic, without a function of the kernel ----

// A row at a point: a'x, |a|'|x|, |a|_1 and the number of nonzeros.
struct ExactRow {
    cert_oracle::Dyadic activity = cert_oracle::dy_zero();
    cert_oracle::Dyadic weighted = cert_oracle::dy_zero();
    cert_oracle::Dyadic sum = cert_oracle::dy_zero();
    std::int64_t terms = 0;
    void add(double a, double x) {
        using namespace cert_oracle;
        if (a != 0.0) {
            const Dyadic p = dy_mul(decode(a), decode(x));
            activity = dy_add(activity, p);
            weighted = dy_add(weighted, dy_abs(p));
            sum = dy_add(sum, dy_abs(decode(a)));
            ++terms;
        }
    }
    // side - a'x, or a'x - side.
    cert_oracle::Dyadic violation(double side, bool below) const {
        const cert_oracle::Dyadic beyond = cert_oracle::dy_sub(activity, cert_oracle::decode(side));
        return below ? cert_oracle::dy_neg(beyond) : beyond;
    }
    // The sign of v - L, L = tolerance + gamma (|a|'|x| + |side|) + (n + |a|_1) eta with gamma =
    // k u / (1 - k u), k = n + 1. Both are multiplied by 2^53 (1 - k u) = 2^53 - k.
    int against_limit(const cert_oracle::Dyadic &v, double side, double tolerance) const {
        using namespace cert_oracle;
        const auto k = static_cast<double>(terms + 1);
        const Dyadic rest = decode(0x1p53 - k);
        const Dyadic underflow =
            dy_mul(dy_add(decode(static_cast<double>(terms)), sum), decode(0x1p-1074));
        const Dyadic rounding = dy_mul(decode(k), dy_add(weighted, dy_abs(decode(side))));
        return dy_cmp(dy_mul(v, rest),
                      dy_add(dy_mul(dy_add(decode(tolerance), underflow), rest), rounding));
    }
};

inline std::vector<ExactRow> exact_rows(const detail::kernel::KernelInput &in,
                                        const std::vector<double> &x) {
    std::vector<ExactRow> out(static_cast<std::size_t>(in.a.rows));
    for (std::size_t j = 0; j < x.size(); ++j) {
        for (Index t = in.a.col_start[j]; t < in.a.col_start[j + 1]; ++t) {
            const auto k = static_cast<std::size_t>(t);
            out[static_cast<std::size_t>(in.a.row_index[k])].add(in.a.values[k], x[j]);
        }
    }
    return out;
}

// Whether x is acceptable as a feasible end. Every bound holds exactly, also that of the trust
// region, and no side of a row is exceeded by more than its limit (ExactRow). A crossed pair has
// both sides at its midpoint, or is the range between the two once it was opened. With
// crossed_rows_as_two a crossed row has the caller's two sides, and each has to be met.
inline bool accepts(const detail::kernel::KernelInput &in, const std::vector<double> &x,
                    const std::vector<detail::kernel::SnappedPair> &snapped = {},
                    bool crossed_rows_as_two = false) {
    using namespace cert_oracle;
    struct Pair {
        double lower;
        double upper;
        double centre;
    };
    const auto sides = [&](double lower, double upper, Index label) -> Pair {
        if (lower <= upper) {
            const double l = lower <= -in.infinite_bound ? -kInf : lower;
            const double u = upper >= in.infinite_bound ? kInf : upper;
            return {l, u, std::min(std::max(0.0, l), u)};
        }
        const bool opened =
            std::any_of(snapped.begin(), snapped.end(), [&](const detail::kernel::SnappedPair &s) {
                return s.label == label && s.opened;
            });
        const double middle = std::min(std::max(0.5 * lower + 0.5 * upper, upper), lower);
        return opened ? Pair{upper, lower, middle} : Pair{middle, middle, middle};
    };
    const auto finite = [](double v) { return v > -kInf && v < kInf; };
    for (std::size_t j = 0; j < x.size(); ++j) {
        const Pair b = sides(in.lower[j], in.upper[j], static_cast<Index>(j));
        if (!(b.lower <= x[j] && x[j] <= b.upper)) {
            return false;
        }
        if (finite(in.trust_radius) &&
            dy_cmp(dy_abs(dy_sub(decode(x[j]), decode(b.centre))), decode(in.trust_radius)) > 0) {
            return false;
        }
    }
    const std::vector<ExactRow> rows = exact_rows(in, x);
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const double l = in.row_lower[i];
        const double u = in.row_upper[i];
        const Pair b = crossed_rows_as_two && l > u
                           ? Pair{l, u, 0.0}
                           : sides(l, u, in.a.cols + static_cast<Index>(i));
        for (const bool below : {true, false}) {
            const double side = below ? b.lower : b.upper;
            if (finite(side) && rows[i].against_limit(rows[i].violation(side, below), side,
                                                      in.feasibility_tolerance) > 0) {
                return false;
            }
        }
    }
    return true;
}

// What is true of every end, against the data. Empty if all of it is.
inline std::string end_defect(const detail::kernel::KernelInput &in,
                              const detail::kernel::KernelResult &r,
                              bool crossed_rows_as_two = true) {
    using namespace cert_oracle;
    const auto &c = r.counters;
    if (r.status == detail::kernel::KernelStatus::kFeasible) {
        if (!accepts(in, r.x, r.snapped, crossed_rows_as_two)) {
            return "a feasible end that is not acceptable";
        }
        if (r.rows_beyond_tol != 0) {
            return "a feasible end that reports a row beyond its limit";
        }
    }
    // row_violation_abs is checked below.
    if ((r.status == detail::kernel::KernelStatus::kFeasible ||
         r.status == detail::kernel::KernelStatus::kOptimal) &&
        (r.row_violation_abs > in.feasibility_tolerance || r.within_rounding_only != 0)) {
        return "an answer that misses a row by more than the tolerance";
    }
    if (r.optimality.releases_unpaid != 0 || r.phase1_ledger.unpaid != 0) {
        return "a release that the ledger refuses";
    }
    if (c.rows_released < 0 || c.rows_released > 1 || c.rows_unmet_kept > c.rows_released) {
        return "more than one release or return";
    }
    if (c.final_corrections_repaired > c.final_corrections) {
        return "more corrections repaired than made";
    }
    if (c.rows_unmet_kept !=
        c.rows_unmet_kept_returned + c.rows_unmet_kept_barred + c.rows_unmet_kept_refused) {
        return "the returns do not add up";
    }
    const auto &m = r.row_sides;
    if (m.moved < 0 || m.moved > 1 || m.undone > m.moved ||
        m.moved != m.moved_feasible + m.moved_certified + m.moved_undecided) {
        return "the moves of the row sides do not add up";
    }
    if (c.clamped_points < 0 || c.clamped_points > 1 + m.moved ||
        c.clamped_points != c.clamped_points_feasible + c.clamped_points_too_far +
                                c.clamped_points_end_point + c.clamped_points_rows) {
        return "the readings of the clamped point do not add up";
    }
    const bool undecided = r.reason == detail::kernel::KernelReason::kInfeasibleUncertified ||
                           (r.reason == detail::kernel::KernelReason::kBasis &&
                            r.basis_reason == detail::basis::BasisReason::kNonfiniteSolve);
    if (c.clamped_points_feasible > 0
            ? r.status != detail::kernel::KernelStatus::kFeasible &&
                  r.reason != detail::kernel::KernelReason::kFeasibilityUncertified
            : (c.clamped_points > m.moved && !undecided) || c.clamped_variables != 0) {
        return "an end that does not fit the reading of the clamped point";
    }
    if (r.reason == detail::kernel::KernelReason::kInfeasibleUncertified &&
        c.clamped_points != 1 + m.moved) {
        return "an end without a verdict that did not test the clamped point";
    }
    if (r.rows_beyond_tol >= 0) {
        Dyadic largest = dy_zero();
        const std::vector<ExactRow> rows = exact_rows(in, r.x);
        for (std::size_t i = 0; i < rows.size(); ++i) {
            for (const bool below : {true, false}) {
                const double side = below ? in.row_lower[i] : in.row_upper[i];
                if (side > -in.infinite_bound && side < in.infinite_bound) {
                    const Dyadic v = rows[i].violation(side, below);
                    largest = dy_cmp(largest, v) < 0 ? v : largest;
                }
            }
        }
        if (r.row_violation_abs < kInf && // the smallest double that is not below it
            (dy_cmp(decode(r.row_violation_abs), largest) < 0 ||
             (r.row_violation_abs > 0.0 &&
              dy_cmp(decode(std::nextafter(r.row_violation_abs, 0.0)), largest) >= 0))) {
            return "the reported violation is not the largest one";
        }
    }
    return {};
}

// Zero cost, no Hessian.
struct Qp {
    basis_test::Problem a;
    std::vector<double> row_lower;
    std::vector<double> row_upper;
    std::vector<double> lower;
    std::vector<double> upper;
    std::vector<double> cost;

    struct Sides {
        double lower;
        double upper;
    };
    Qp(const std::vector<std::vector<double>> &rows, const std::vector<Sides> &row_sides,
       const std::vector<Sides> &box)
        : a(basis_test::Problem::from_rows(rows)), cost(box.size(), 0.0) {
        for (const Sides &s : row_sides) {
            row_lower.push_back(s.lower);
            row_upper.push_back(s.upper);
        }
        for (const Sides &s : box) {
            lower.push_back(s.lower);
            upper.push_back(s.upper);
        }
        if (rows.empty()) {
            a.n = static_cast<Index>(box.size());
            a.start.assign(box.size() + 1, 0);
        }
    }

    detail::kernel::KernelInput input() const {
        detail::kernel::KernelInput in;
        in.a = a.view();
        in.row_lower = row_lower;
        in.row_upper = row_upper;
        in.lower = lower;
        in.upper = upper;
        in.cost = cost;
        return in;
    }

    std::vector<double> activity(const std::vector<double> &x) const {
        std::vector<double> out(static_cast<std::size_t>(a.m), 0.0);
        for (std::size_t j = 0; j < x.size(); ++j) {
            for (Index t = a.start[j]; t < a.start[j + 1]; ++t) {
                out[static_cast<std::size_t>(a.row[static_cast<std::size_t>(t)])] +=
                    a.value[static_cast<std::size_t>(t)] * x[j];
            }
        }
        return out;
    }

    // Exactly: whether y proves that no point of the box meets every row within `tolerance`,
    //   min over the box of sum y_i a_i'x > sum_{y_i>0} y_i row_upper_i + sum_{y_i<0} y_i
    //   row_lower_i + sum |y_i| tolerance.
    // The caller's sides count, also where those of a row cross; the box has the range between two
    // crossed bounds. False if y weights a side that does not exist.
    bool proves_infeasible(const std::vector<double> &y, double tolerance = 1e-9) const {
        using namespace cert_oracle;
        const auto exists = [](double v) { return v > -kInf && v < kInf; };
        if (y.size() != row_lower.size()) {
            return false;
        }
        Dyadic gap = dy_zero();
        for (std::size_t i = 0; i < y.size(); ++i) {
            if (y[i] == 0.0) {
                continue;
            }
            const double side = y[i] > 0.0 ? row_upper[i] : row_lower[i];
            if (!exists(side)) {
                return false;
            }
            gap = dy_sub(gap, dy_mul(decode(y[i]), decode(side)));
            gap = dy_sub(gap, dy_mul(dy_abs(decode(y[i])), decode(tolerance)));
        }
        for (std::size_t j = 0; j < lower.size(); ++j) {
            Dyadic w = dy_zero();
            for (Index t = a.start[j]; t < a.start[j + 1]; ++t) {
                const auto k = static_cast<std::size_t>(t);
                const auto i = static_cast<std::size_t>(a.row[k]);
                w = dy_add(w, dy_mul(decode(a.value[k]), decode(y[i])));
            }
            if (dy_sign(w) == 0) {
                continue;
            }
            const double end =
                dy_sign(w) > 0 ? std::min(lower[j], upper[j]) : std::max(lower[j], upper[j]);
            if (!exists(end)) {
                return false;
            }
            gap = dy_add(gap, dy_mul(w, decode(end)));
        }
        return dy_sign(gap) > 0;
    }

    // With the bounds cut to the doubles within the radius of the value next to 0, or of the middle
    // of a crossed pair. An infeasible end is a statement about these.
    Qp within(double radius) const {
        using namespace cert_oracle;
        Qp out = *this;
        for (std::size_t j = 0; j < lower.size() && radius < kInf; ++j) {
            const double l = std::min(lower[j], upper[j]);
            const double u = std::max(lower[j], upper[j]);
            const double middle = 0.5 * l + 0.5 * u;
            const double centre = std::min(std::max(lower[j] > upper[j] ? middle : 0.0, l), u);
            const auto outside = [&](double end) {
                return dy_cmp(dy_abs(dy_sub(decode(end), decode(centre))), decode(radius)) > 0;
            };
            double lo = centre - radius;
            double up = centre + radius;
            lo = outside(lo) ? std::nextafter(lo, kInf) : lo;
            up = outside(up) ? std::nextafter(up, -kInf) : up;
            out.lower[j] = std::max(l, lo);
            out.upper[j] = std::min(u, up);
        }
        return out;
    }

    bool accepts(const std::vector<double> &x, double tolerance) const {
        detail::kernel::KernelInput in = input();
        in.feasibility_tolerance = tolerance;
        return kernel_test::accepts(in, x);
    }
};

inline std::vector<detail::kernel::TraceEvent>
events(const std::vector<detail::kernel::TraceEvent> &all, detail::kernel::TraceKind kind) {
    std::vector<detail::kernel::TraceEvent> out;
    std::copy_if(all.begin(), all.end(), std::back_inserter(out),
                 [&](const detail::kernel::TraceEvent &e) { return e.kind == kind; });
    return out;
}

} // namespace hven::kernel_test
