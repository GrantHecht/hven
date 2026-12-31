// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// kernel_repeat_support.h -- random QPs and the comparison of two solves to the bit and event by
// event, for the tests that a solve does not depend on the ones before it.

#include <bit>
#include <cstddef>
#include <cstdint>
#include <random>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/optimality_phase.h>

#include "qp/support/kernel_test_support.h"
#include "qp/support/same_members.h"

namespace hven::kernel_test::repeat {

using namespace hven::detail::kernel;
namespace basis = hven::detail::basis;
namespace hc = hven::detail::cert;

struct Problem {
    Qp qp;
    std::vector<hc::Index> outer;
    std::vector<hc::Index> inner;
    std::vector<double> values;

    [[nodiscard]] KernelInput input() const {
        KernelInput in = qp.input();
        in.hessian = {static_cast<hc::Index>(outer.size()) - 1, outer.data(), inner.data(),
                      values.data()};
        return in;
    }
};

// m rows, each an equality, a range or one-sided, and a dense H that is indefinite as a rule. The
// box is finite: nothing is unbounded.
inline Problem make(std::uint64_t seed, int n, int m) {
    std::mt19937_64 rng(seed);
    const auto number = [&rng] { return static_cast<double>(rng() % 2001) / 256.0 - 3.90625; };
    std::vector<std::vector<double>> rows;
    std::vector<Qp::Sides> sides;
    for (int i = 0; i < m; ++i) {
        std::vector<double> row;
        double at_centre = 0.0;
        for (int j = 0; j < n; ++j) {
            row.push_back(rng() % 3 == 0 ? 0.0 : number());
            at_centre += 0.25 * row.back();
        }
        rows.push_back(row);
        switch (rng() % 3) {
        case 0:
            sides.push_back({at_centre, at_centre});
            break;
        case 1:
            sides.push_back({at_centre - 1.0, at_centre + 0.5});
            break;
        default:
            sides.push_back({-kInf, at_centre - 0.125});
        }
    }
    Problem p{Qp{rows, sides, std::vector<Qp::Sides>(static_cast<std::size_t>(n), {-4.0, 4.0})},
              {0},
              {},
              {}};
    for (double &c : p.qp.cost) {
        c = number();
    }
    std::vector<double> h(static_cast<std::size_t>(n) * static_cast<std::size_t>(n));
    const auto entry = [&h, n](int i, int j) -> double & {
        return h[static_cast<std::size_t>(i) * static_cast<std::size_t>(n) +
                 static_cast<std::size_t>(j)];
    };
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < i; ++j) {
            entry(i, j) = entry(j, i) = 0.25 * number();
        }
        entry(i, i) = number() + 3.0;
    }
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < n; ++j) {
            p.inner.push_back(j);
            p.values.push_back(entry(i, j));
        }
        p.outer.push_back(static_cast<hc::Index>(p.values.size()));
    }
    return p;
}

// Variable 0 is put in no term of p: no cost, and a stored 0 for each of its entries of H and of
// the rows.
inline Problem with_an_empty_column(Problem p) {
    p.qp.cost[0] = 0.0;
    for (auto t = p.qp.a.start[0]; t < p.qp.a.start[1]; ++t) {
        p.qp.a.value[static_cast<std::size_t>(t)] = 0.0;
    }
    const std::size_t n = p.outer.size() - 1;
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = 0; j < n; ++j) {
            if (i == 0 || j == 0) {
                p.values[i * n + j] = 0.0;
            }
        }
    }
    return p;
}

struct Solved {
    std::vector<std::uint64_t> trace;
    KernelResult r;
};

inline std::vector<std::uint64_t> bits(const std::vector<double> &v) {
    std::vector<std::uint64_t> out;
    for (const double x : v) {
        out.push_back(std::bit_cast<std::uint64_t>(x));
    }
    return out;
}

// On `layer`, which holds no solve or one that `start` is from.
inline Solved solve_on(basis::BasisLayer &layer, const Problem &p, const KernelStart &start,
                       KernelWorkspace *work, KernelOptions o = {}) {
    Solved out;
    o.trace = [&out](const TraceEvent &e) {
        for (const Index i : {static_cast<Index>(e.kind), e.iteration, e.step, e.label}) {
            out.trace.push_back(static_cast<std::uint64_t>(i));
        }
        out.trace.push_back(std::bit_cast<std::uint64_t>(e.value));
    };
    out.r = work != nullptr ? minimize(p.input(), start, o, layer, *work)
                            : minimize(p.input(), start, o, layer);
    return out;
}

// With a new basis layer, so that the workspace is all that is left of another solve.
inline Solved solve(const Problem &p, const KernelStart &start, KernelWorkspace *work) {
    basis::BasisLayer layer;
    return solve_on(layer, p, start, work);
}

inline void expect_same(const Solved &a, const Solved &b) {
    EXPECT_EQ(a.trace, b.trace);
    EXPECT_EQ(a.r.status, b.r.status);
    EXPECT_EQ(a.r.reason, b.r.reason);
    EXPECT_EQ(a.r.basis_reason, b.r.basis_reason);
    EXPECT_EQ(a.r.iterations, b.r.iterations);
    EXPECT_EQ(a.r.labels.state, b.r.labels.state);
    EXPECT_EQ(a.r.labels.side, b.r.labels.side);
    EXPECT_EQ(a.r.held_by, b.r.held_by);
    EXPECT_EQ(a.r.superbasics, b.r.superbasics);
    EXPECT_EQ(a.r.rows_beyond_tol, b.r.rows_beyond_tol);
    EXPECT_EQ(a.r.within_rounding_only, b.r.within_rounding_only);
    EXPECT_EQ(a.r.endpoint_passed, b.r.endpoint_passed);
    EXPECT_EQ(a.r.row_violation_row, b.r.row_violation_row);
    EXPECT_EQ(bits({a.r.row_violation_abs, a.r.end_residual, a.r.end_tolerance}),
              bits({b.r.row_violation_abs, b.r.end_residual, b.r.end_tolerance}));
    for (const auto member : {&KernelResult::x, &KernelResult::shift, &KernelResult::multipliers,
                              &KernelResult::row_multipliers, &KernelResult::bound_multipliers,
                              &KernelResult::tolerance_lower, &KernelResult::tolerance_upper}) {
        EXPECT_EQ(bits(a.r.*member), bits(b.r.*member));
    }
    ASSERT_EQ(a.r.finished.has_value(), b.r.finished.has_value());
    if (a.r.finished) {
        EXPECT_EQ(a.r.finished->report, b.r.finished->report);
        EXPECT_EQ(a.r.finished->search, b.r.finished->search);
        EXPECT_EQ(a.r.finished->weakly_held, b.r.finished->weakly_held);
    }
    // Every counter. KernelResult holds no time. Of `finished` only the report, the search and the
    // list of the weakly held labels are compared, not the readings of its tests (caps) or the
    // evidence of the second order.
    using test_support::expect_same_counts;
    expect_same_counts(a.r.counters, b.r.counters, "counters");
    expect_same_counts(a.r.row_sides, b.r.row_sides, "row_sides");
    expect_same_counts(a.r.proofs, b.r.proofs, "proofs");
    expect_same_counts(a.r.derived_sides, b.r.derived_sides, "derived_sides");
    expect_same_counts(a.r.phase1_ledger, b.r.phase1_ledger, "phase1_ledger");
    test_support::expect_same_members(test_support::members(a.r.optimality),
                                      test_support::members(b.r.optimality), "optimality");
    expect_same_counts(a.r.reduced, b.r.reduced, "reduced");
    expect_same_counts(a.r.search, b.r.search, "search");
    expect_same_counts(a.r.layer, b.r.layer, "layer");
    expect_same_counts(a.r.factor, b.r.factor, "factor");
    EXPECT_EQ(a.r.label, b.r.label);
    EXPECT_EQ(a.r.multiplier_state, b.r.multiplier_state);
    EXPECT_EQ(a.r.iteration_cap, b.r.iteration_cap);
    EXPECT_EQ(a.r.expand_step, b.r.expand_step);
    EXPECT_EQ(a.r.expand_length, b.r.expand_length);
    EXPECT_EQ(a.r.end_row, b.r.end_row);
    EXPECT_EQ(a.r.trust_region_pins, b.r.trust_region_pins);
    ASSERT_EQ(a.r.snapped.size(), b.r.snapped.size());
    for (std::size_t k = 0; k < a.r.snapped.size(); ++k) {
        const SnappedPair &s = a.r.snapped[k];
        const SnappedPair &t = b.r.snapped[k];
        EXPECT_EQ(s.label, t.label);
        EXPECT_EQ(bits({s.value, s.above_upper, s.below_lower}),
                  bits({t.value, t.above_upper, t.below_lower}));
        EXPECT_EQ(s.opened, t.opened);
    }
    ASSERT_EQ(a.r.replaced.has_value(), b.r.replaced.has_value());
    if (a.r.replaced) {
        EXPECT_EQ(a.r.replaced->status, b.r.replaced->status);
        EXPECT_EQ(a.r.replaced->reason, b.r.replaced->reason);
        EXPECT_EQ(a.r.replaced->basis_reason, b.r.replaced->basis_reason);
    }
    ASSERT_EQ(a.r.fall_since_left.has_value(), b.r.fall_since_left.has_value());
    if (a.r.fall_since_left) {
        EXPECT_EQ(bits({*a.r.fall_since_left}), bits({*b.r.fall_since_left}));
    }
    ASSERT_EQ(a.r.left_end.has_value(), b.r.left_end.has_value());
    if (a.r.left_end) {
        EXPECT_EQ(bits(a.r.left_end->x), bits(b.r.left_end->x));
        EXPECT_EQ(a.r.left_end->labels.state, b.r.left_end->labels.state);
        EXPECT_EQ(a.r.left_end->labels.side, b.r.left_end->labels.side);
        EXPECT_EQ(bits(a.r.left_end->row_multipliers), bits(b.r.left_end->row_multipliers));
        EXPECT_EQ(bits(a.r.left_end->bound_multipliers), bits(b.r.left_end->bound_multipliers));
    }
}

// Leaves the layer and the workspace at the `events`-th event of a solve. False: the solve has
// fewer.
inline bool leave_by_exception(const Problem &p, KernelWorkspace &work, int events,
                               basis::BasisLayer &layer) {
    struct Left : std::runtime_error {
        using std::runtime_error::runtime_error;
    };
    KernelOptions o;
    o.trace = [&events](const TraceEvent &) {
        if (--events == 0) {
            throw Left("the caller leaves");
        }
    };
    try {
        (void)minimize(p.input(), {}, o, layer, work);
    } catch (const Left &) {
        return true;
    }
    return false;
}

inline bool leave_by_exception(const Problem &p, KernelWorkspace &work, int events) {
    basis::BasisLayer layer;
    return leave_by_exception(p, work, events, layer);
}

} // namespace hven::kernel_test::repeat
