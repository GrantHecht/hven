// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// A workspace keeps memory from solve to solve and nothing else: with one that other problems have
// used, larger and smaller ones, some without an answer and some left by an exception, a solve does
// what it does with a new one, to the bit and in every event of its trace.

#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <random>
#include <stdexcept>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/optimality_phase.h>

#include "qp/support/kernel_test_support.h"

namespace {

using namespace hven::detail::kernel;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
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
Problem make(std::uint64_t seed, int n, int m) {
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

struct Solved {
    std::vector<std::uint64_t> trace;
    KernelResult r;
};

std::vector<std::uint64_t> bits(const std::vector<double> &v) {
    std::vector<std::uint64_t> out;
    for (const double x : v) {
        out.push_back(std::bit_cast<std::uint64_t>(x));
    }
    return out;
}

// With a new basis layer, so that the workspace is all that is left of another solve.
Solved solve(const Problem &p, const KernelStart &start, KernelWorkspace *work) {
    Solved out;
    KernelOptions o;
    o.trace = [&out](const TraceEvent &e) {
        for (const Index i : {static_cast<Index>(e.kind), e.iteration, e.step, e.label}) {
            out.trace.push_back(static_cast<std::uint64_t>(i));
        }
        out.trace.push_back(std::bit_cast<std::uint64_t>(e.value));
    };
    hven::detail::basis::BasisLayer layer(o.basis);
    out.r = work != nullptr ? minimize(p.input(), start, o, layer, *work)
                            : minimize(p.input(), start, o, layer);
    return out;
}

void expect_same(const Solved &a, const Solved &b) {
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
    }
}

// Leaves the workspace at the `events`-th event of a solve. False: the solve has fewer.
bool leave_by_exception(const Problem &p, KernelWorkspace &work, int events) {
    struct Left : std::runtime_error {
        using std::runtime_error::runtime_error;
    };
    KernelOptions o;
    o.trace = [&events](const TraceEvent &) {
        if (--events == 0) {
            throw Left("the caller leaves");
        }
    };
    hven::detail::basis::BasisLayer layer(o.basis);
    try {
        (void)minimize(p.input(), {}, o, layer, work);
    } catch (const Left &) {
        return true;
    }
    return false;
}

TEST(KernelWorkspace, NoResultDependsOnWhatItHeldBefore) {
    KernelWorkspace work;
    int answers = 0;
    int others = 0;
    for (std::uint64_t seed = 1; seed <= 60; ++seed) {
        const int n = 1 + static_cast<int>(seed * 7 % 9);
        const Problem a = make(seed, n, static_cast<int>(seed * 5 % 7));
        const Problem b = make(seed + 1000, 10 - n, static_cast<int>(seed * 3 % 6));
        SCOPED_TRACE(seed);

        const Solved a_alone = solve(a, {}, nullptr);
        const Solved b_alone = solve(b, {}, nullptr);
        Solved first = solve(a, {}, &work);
        expect_same(a_alone, first);
        KernelStart seeded{StartKind::kSeeded, first.r.x, first.r.labels};
        KernelStart warm{StartKind::kWarm, first.r.x, first.r.labels};
        work.take_back(std::move(first.r));
        expect_same(b_alone, solve(b, {}, &work));
        expect_same(a_alone, solve(a, {}, &work));
        // Left at an event of the start, of the loop or of the end.
        for (const int events : {1, 5, 17, 60}) {
            (void)leave_by_exception(b, work, events);
            expect_same(a_alone, solve(a, {}, &work));
        }
        if (!seeded.labels.state.empty()) {
            expect_same(solve(a, seeded, nullptr), solve(a, seeded, &work));
            expect_same(solve(a, warm, nullptr), solve(a, warm, &work));
        }
        ++(a_alone.r.status == KernelStatus::kOptimal ? answers : others);
    }
    // Both kinds of end have been before another solve.
    EXPECT_GT(answers, 10);
    EXPECT_GT(others, 0);
}

TEST(KernelWorkspace, AnInputThatIsRefusedLeavesNothing) {
    KernelWorkspace work;
    const Problem a = make(3, 5, 4);
    const Solved alone = solve(a, {}, nullptr);
    Problem bad = make(4, 8, 6);
    bad.values.back() = std::numeric_limits<double>::quiet_NaN(); // found after the matrix
    for (int k = 0; k < 2; ++k) {
        EXPECT_THROW((void)solve(bad, {}, &work), std::invalid_argument);
        expect_same(alone, solve(a, {}, &work));
    }
    Problem worse = make(5, 8, 6);
    worse.qp.row_lower.back() = kInf;
    EXPECT_THROW((void)solve(worse, {}, &work), std::invalid_argument);
    expect_same(alone, solve(a, {}, &work));
}

TEST(KernelWorkspace, AnExceptionInTheTraceLeavesTheSolve) {
    KernelWorkspace work;
    EXPECT_TRUE(leave_by_exception(make(3, 5, 4), work, 1));
}

} // namespace
