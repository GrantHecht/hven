// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The QP kernel's data: what is refused, what crossed bounds become, the box, and the scaled copy.

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/kernel_problem.h>

#include "qp/support/kernel_test_support.h"

namespace {

using namespace hven::detail::kernel;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();

Qp two_by_two() {
    return Qp({{1.0, 2.0}, {0.0, 3.0}}, {{-1.0, 1.0}, {2.0, 2.0}}, {{0.0, 1.0}, {-5.0, kInf}});
}

// The Hessian [[2, 1], [1, 3]].
struct Hessian {
    hven::detail::cert::Index order = 2;
    std::vector<hven::detail::cert::Index> outer{0, 2, 4};
    std::vector<hven::detail::cert::Index> inner{0, 1, 0, 1};
    std::vector<double> values{2.0, 1.0, 1.0, 3.0};
    bool no_inner = false;
    hven::detail::cert::SymCsrView view() const {
        return {order, outer.data(), no_inner ? nullptr : inner.data(), values.data()};
    }
};

struct Case {
    const char *part; // of the message
    std::function<void(Qp &, Hessian &, KernelInput &)> spoil;
};

TEST(KernelProblem, RefusesInvalidDataAndNamesIt) {
    const std::vector<Case> cases{
        {"variable 1", [](Qp &q, Hessian &, KernelInput &) { q.lower[1] = kNan; }},
        {"variable 0", [](Qp &q, Hessian &, KernelInput &) { q.upper[0] = kNan; }},
        {"variable 1", [](Qp &q, Hessian &, KernelInput &) { q.lower[1] = kInf; }},
        {"variable 1", [](Qp &q, Hessian &, KernelInput &) { q.upper[1] = -kInf; }},
        {"row 0", [](Qp &q, Hessian &, KernelInput &) { q.row_lower[0] = kNan; }},
        {"row 0", [](Qp &q, Hessian &, KernelInput &) { q.row_upper[0] = -kInf; }},
        {"row 1", [](Qp &q, Hessian &, KernelInput &) { q.row_lower[1] = q.row_upper[1] = 1e30; }},
        {"row 0", [](Qp &q, Hessian &, KernelInput &) { q.row_lower[0] = 1e21; }},
        {"row 0", [](Qp &q, Hessian &, KernelInput &) { q.row_upper[0] = -1e20; }},
        {"variable 0", [](Qp &q, Hessian &, KernelInput &) { q.lower[0] = q.upper[0] = 1e21; }},
        {"variable 1", [](Qp &q, Hessian &, KernelInput &) { q.lower[1] = 1e20; }},
        {"variable 1", [](Qp &q, Hessian &, KernelInput &) { q.upper[1] = -1e21; }},
        {"row 1, column 1", [](Qp &q, Hessian &, KernelInput &) { q.a.value[2] = kNan; }},
        {"row 0, column 0", [](Qp &q, Hessian &, KernelInput &) { q.a.value[0] = kInf; }},
        {"row 0, column 1", [](Qp &q, Hessian &, KernelInput &) { q.a.row[2] = 0; }},
        {"row 2 of 2", [](Qp &q, Hessian &, KernelInput &) { q.a.row[2] = 2; }},
        {"variable 1", [](Qp &q, Hessian &, KernelInput &) { q.cost[1] = -kInf; }},
        {"trust radius", [](Qp &, Hessian &, KernelInput &in) { in.trust_radius = -1.0; }},
        {"trust radius", [](Qp &, Hessian &, KernelInput &in) { in.trust_radius = kNan; }},
        {"feasibility tolerance",
         [](Qp &, Hessian &, KernelInput &in) { in.feasibility_tolerance = 0.0; }},
        {"feasibility tolerance",
         [](Qp &, Hessian &, KernelInput &in) { in.feasibility_tolerance = kNan; }},
        {"optimality tolerance",
         [](Qp &, Hessian &, KernelInput &in) { in.optimality_tolerance = kInf; }},
        {"optimality tolerance",
         [](Qp &, Hessian &, KernelInput &in) { in.optimality_tolerance = kNan; }},
        {"infinite bound", [](Qp &, Hessian &, KernelInput &in) { in.infinite_bound = 0.0; }},
        {"infinite bound", [](Qp &, Hessian &, KernelInput &in) { in.infinite_bound = kNan; }},
        {"symmetric in row 0, column 1",
         [](Qp &, Hessian &h, KernelInput &) { h.values[1] = std::nextafter(1.0, 2.0); }},
        {"row 1, column 1", [](Qp &, Hessian &h, KernelInput &) { h.values[3] = kNan; }},
        {"row 0 of H is not sorted",
         [](Qp &, Hessian &h, KernelInput &) { std::swap(h.inner[0], h.inner[1]); }},
        {"row 1 of H is not sorted", [](Qp &, Hessian &h, KernelInput &) { h.inner[3] = 0; }},
        {"H is of order 3, expected 2", [](Qp &, Hessian &h, KernelInput &) { h.order = 3; }},
        {"the first row of H starts at 1", [](Qp &, Hessian &h, KernelInput &) { h.outer[0] = 1; }},
        {"row 0 of H ends before it starts",
         [](Qp &, Hessian &h, KernelInput &) { h.outer[1] = -1; }},
        {"H has 4 entries but no index or value array",
         [](Qp &, Hessian &h, KernelInput &) { h.no_inner = true; }},
        {"row 0 of H has an entry in column 2 of 2",
         [](Qp &, Hessian &h, KernelInput &) { h.inner[1] = 2; }},
        {"symmetric in row 0, column 1", // one triangle
         [](Qp &, Hessian &h, KernelInput &) {
             h.outer = {0, 2, 3};
             h.inner = {0, 1, 1};
             h.values = {2.0, 1.0, 3.0};
         }},
    };
    for (std::size_t c = 0; c < cases.size(); ++c) {
        Qp q = two_by_two();
        Hessian h;
        KernelInput scalars;
        cases[c].spoil(q, h, scalars);
        KernelInput in = q.input();
        in.hessian = h.view();
        in.trust_radius = scalars.trust_radius;
        in.feasibility_tolerance = scalars.feasibility_tolerance;
        in.optimality_tolerance = scalars.optimality_tolerance;
        in.infinite_bound = scalars.infinite_bound;
        try {
            (void)read_problem(in);
            ADD_FAILURE() << "case " << c << " was accepted";
        } catch (const std::invalid_argument &e) {
            EXPECT_NE(std::string(e.what()).find(cases[c].part), std::string::npos)
                << "case " << c << ": " << e.what();
        }
    }
    const Qp q = two_by_two();
    const Hessian h;
    KernelInput in = q.input();
    in.hessian = h.view();
    EXPECT_EQ(read_problem(in).crossed, -1);
}

TEST(KernelProblem, PriceCapsAreCheckedAndCopied) {
    Qp q = two_by_two();
    KernelInput in = q.input();
    const std::vector<double> caps{kInf, 2.0};
    in.price_cap = caps;
    ProblemReading reading;
    ProblemBuffers work;
    read_problem(in, false, reading, work);
    EXPECT_EQ(reading.problem.price_cap, caps);
    const std::vector<double> none;
    in.price_cap = none;
    read_problem(in, false, reading, work);
    EXPECT_TRUE(reading.problem.price_cap.empty());

    const std::vector<std::pair<std::vector<double>, std::string>> bad{
        {{1.0}, "expected 2"},     {{1.0, kNan}, "column 1"}, {{1.0, 0.0}, "column 1"},
        {{1.0, -0.5}, "column 1"}, {{-1.0, 1.0}, "column 0"},
    };
    for (const auto &[cap, part] : bad) {
        in.price_cap = cap;
        try {
            (void)read_problem(in);
            ADD_FAILURE() << part << " was accepted";
        } catch (const std::invalid_argument &error) {
            EXPECT_NE(std::string(error.what()).find(part), std::string::npos) << error.what();
        }
    }
}

TEST(KernelProblem, SidesBeyondTheInfiniteBoundDoNotExist) {
    Qp q = two_by_two();
    q.lower[0] = -1e20;
    q.upper[0] = 0.9e20;
    q.row_upper[0] = 1e20;
    const KernelProblem p = read_problem(q.input()).problem;
    EXPECT_EQ(p.lower[0], -kInf);
    EXPECT_EQ(p.verifier_lower[0], -kInf);
    EXPECT_EQ(p.upper[0], 0.9e20);
    EXPECT_EQ(p.upper[2], kInf);
    EXPECT_EQ(p.verifier_row_upper[0], kInf);
    EXPECT_EQ(p.delta_upper[0], 0.0);
    EXPECT_EQ(p.bounds, 2);
}

TEST(KernelProblem, ReportsTheFirstPairCrossedByMoreThanTheTolerance) {
    Qp q = two_by_two();
    q.row_lower[0] = 1.0 + 1e-8;
    EXPECT_EQ(read_problem(q.input()).crossed, 2);
    q.lower[1] = std::nextafter(1e7, kInf);
    q.upper[1] = 1e7;
    EXPECT_EQ(read_problem(q.input()).crossed, 1);
}

TEST(KernelProblem, ANearPairBecomesOneValue) {
    Qp q = two_by_two();
    q.lower[0] = 1.0;
    q.upper[0] = 1.0 - 0x1p-31;
    q.row_lower[0] = 3.0;
    q.row_upper[0] = 3.0 - 0x1p-31;
    const ProblemReading r = read_problem(q.input());
    ASSERT_EQ(r.crossed, -1);
    const KernelProblem &p = r.problem;
    ASSERT_EQ(p.snapped.size(), 2U);
    EXPECT_EQ(p.snapped[0].label, 0);
    EXPECT_EQ(p.snapped[0].value, 1.0 - 0x1p-32);
    EXPECT_EQ(p.snapped[0].above_upper, 0x1p-32);
    EXPECT_EQ(p.snapped[0].below_lower, 0x1p-32);
    EXPECT_EQ(p.lower[0], p.snapped[0].value);
    EXPECT_EQ(p.upper[0], p.snapped[0].value);
    // The certificate is read against the whole gap.
    EXPECT_EQ(p.verifier_lower[0], q.upper[0]);
    EXPECT_EQ(p.verifier_upper[0], q.lower[0]);
    EXPECT_EQ(p.snapped[1].label, 2);
    EXPECT_TRUE(p.fixed(2));
    EXPECT_EQ(p.verifier_row_lower[0], q.row_upper[0]);
    EXPECT_EQ(p.verifier_row_upper[0], q.row_lower[0]);
    EXPECT_TRUE(p.trust_region_pins.empty());
}

TEST(KernelProblem, TheTrustRegionCutsTheBox) {
    Qp q = two_by_two();
    q.lower = {0.0, 2.0};
    q.upper = {1.0, kInf};
    KernelInput in = q.input();
    in.trust_radius = 0.5;
    const KernelProblem p = read_problem(in).problem;
    EXPECT_EQ(p.upper[0], 0.5);
    EXPECT_EQ(p.upper[1], 2.5);
    EXPECT_EQ(p.bound_upper[0], 1.0);
    EXPECT_TRUE(p.trust_region_pins.empty());

    q.upper[1] = 2.0; // fixed by its own bounds
    in = q.input();
    in.trust_radius = 0.0;
    const KernelProblem pinned = read_problem(in).problem;
    EXPECT_EQ(pinned.upper[0], 0.0);
    EXPECT_EQ(pinned.trust_region_pins, (std::vector<Index>{0}));
}

TEST(KernelProblem, RowsAreScaledByPowersOfTwoAndZerosDropped) {
    Qp q({{3.0, 4.0}, {0.0, 0.25}}, {{-kInf, 10.0}, {-1.0, 8.0}}, {{0.0, 1.0}, {0.0, 1.0}});
    q.a = {}; // from_rows stores no zeros
    q.a.m = 2;
    q.a.n = 2;
    q.a.start = {0, 2, 4};
    q.a.row = {1, 0, 1, 0};
    q.a.value = {0.0, 3.0, 0.25, 4.0};
    const KernelProblem p = read_problem(q.input()).problem;
    EXPECT_EQ(p.exponent, (std::vector<int>{-3, 1}));
    EXPECT_EQ(p.col_start, (std::vector<Index>{0, 1, 3}));
    EXPECT_EQ(p.row_index, (std::vector<Index>{0, 0, 1}));
    EXPECT_EQ(p.values, (std::vector<double>{0.375, 0.5, 0.5}));
    EXPECT_EQ(p.row_start, (std::vector<Index>{0, 2, 3}));
    EXPECT_EQ(p.col_index, (std::vector<Index>{0, 1, 1}));
    EXPECT_EQ(p.row_values, (std::vector<double>{0.375, 0.5, 0.5}));
    EXPECT_EQ(p.upper[2], 1.25);
    EXPECT_EQ(p.lower[3], -2.0);
    // ftol max(1, |side|), scaled like the row.
    EXPECT_DOUBLE_EQ(p.delta_upper[0], 1.25e-9);
    EXPECT_EQ(p.delta_lower[0], 0.0);
    EXPECT_DOUBLE_EQ(p.delta_lower[1], 2e-9);
    EXPECT_DOUBLE_EQ(p.delta_upper[1], 16e-9);
    EXPECT_EQ(p.rows_off_scale, 0);
}

// Without a limit of its own every finite side exists.
TEST(KernelProblem, TheInfiniteBoundCanBeInfinite) {
    Qp q = two_by_two();
    q.lower[0] = q.upper[0] = 1e21;
    KernelInput in = q.input();
    in.infinite_bound = kInf;
    const KernelProblem p = read_problem(in).problem;
    EXPECT_EQ(p.lower[0], 1e21);
    EXPECT_EQ(p.upper[0], 1e21);
}

// At the opening nothing is scaled again, so the scale must do for the two sides, not only for the
// value between them. The larger side would overflow at the scale the value permits.
TEST(KernelProblem, ASnappedRowIsScaledForItsWholeRange) {
    Qp q({{1e-3}}, {{0x1p1023, 0x1.8p1022}}, {{0.0, 1.0}});
    KernelInput in = q.input();
    in.infinite_bound = kInf;
    in.feasibility_tolerance = 0x1p1021;
    const ProblemReading r = read_problem(in);
    ASSERT_EQ(r.crossed, -1);
    ASSERT_EQ(r.problem.snapped.size(), 1U);
    EXPECT_TRUE(std::isfinite(std::ldexp(q.row_lower[0], r.problem.exponent[0])));
}

TEST(KernelProblem, OpeningGivesBackTheWholeRange) {
    Qp q = two_by_two();
    q.lower[0] = 1.0;
    q.upper[0] = 1.0 - 0x1p-31;
    q.row_lower[0] = 3.0;
    q.row_upper[0] = 3.0 - 0x1p-31;
    KernelProblem p = read_problem(q.input()).problem;
    EXPECT_EQ(open_snapped(p), (std::vector<Index>{0, 2}));
    EXPECT_EQ(p.lower[0], q.upper[0]);
    EXPECT_EQ(p.upper[0], q.lower[0]);
    const int k = p.exponent[0];
    EXPECT_EQ(p.lower[2], std::ldexp(q.row_upper[0], k));
    EXPECT_EQ(p.upper[2], std::ldexp(3.0, k));
    EXPECT_DOUBLE_EQ(p.delta_lower[0], std::ldexp(1e-9 * q.row_upper[0], k));
    EXPECT_DOUBLE_EQ(p.delta_upper[0], std::ldexp(3e-9, k));
    EXPECT_TRUE(p.snapped[0].opened);
    EXPECT_TRUE(p.snapped[1].opened);
}

// The trust region is around the value the variable has had, and may leave nothing to open.
TEST(KernelProblem, OpeningStaysInTheTrustRegion) {
    Qp q({{1.0}}, {{-kInf, 1.0}}, {{0.0, -0x1p-31}});
    KernelInput in = q.input();
    in.trust_radius = 0x1p-34;
    KernelProblem p = read_problem(in).problem;
    EXPECT_EQ(open_snapped(p), (std::vector<Index>{0}));
    EXPECT_EQ(p.lower[0], -0x1p-32 - 0x1p-34);
    EXPECT_EQ(p.upper[0], -0x1p-32 + 0x1p-34);
    EXPECT_EQ(p.verifier_lower[0], -0x1p-31); // a certificate is still read against all of it
    EXPECT_EQ(p.verifier_upper[0], 0.0);
    in.trust_radius = 0.0;
    p = read_problem(in).problem;
    EXPECT_TRUE(open_snapped(p).empty());
    EXPECT_FALSE(p.snapped[0].opened);
    EXPECT_TRUE(p.fixed(0));
}

// The low-rank part is validated as CheckedHessian does, copied, and dropped when it is absent.
TEST(KernelProblem, ALowRankHessianIsCheckedCopiedAndDropped) {
    const Qp q = two_by_two();
    const Hessian h;
    const std::array<double, 4> u{0.5, -0.25, 0.25, 0.75};
    const std::array<double, 2> theta{1.0, 2.0};
    const std::array<double, 4> v{0.25, 0.5, -0.5, 0.25};
    KernelInput in = q.input();
    in.hessian = h.view();
    in.hessian.low_rank = {2, 2, 2, u.data(), theta.data(), v.data()};
    ProblemReading reading;
    ProblemBuffers work;
    read_problem(in, false, reading, work);
    ASSERT_EQ(reading.crossed, -1);
    const KernelProblem &p = reading.problem;
    const hven::detail::cert::SymCsrView view = p.hessian();
    EXPECT_EQ(view.low_rank.vars, 2);
    EXPECT_EQ(view.low_rank.p, 2);
    EXPECT_EQ(view.low_rank.q, 2);
    EXPECT_EQ(view.low_rank.u, p.hessian_u.data());
    EXPECT_EQ(view.low_rank.theta, p.hessian_theta.data());
    EXPECT_EQ(view.low_rank.v, p.hessian_v.data());
    EXPECT_EQ(p.hessian_u, (std::vector<double>{u.begin(), u.end()}));
    EXPECT_EQ(p.hessian_theta, (std::vector<double>{theta.begin(), theta.end()}));
    EXPECT_EQ(p.hessian_v, (std::vector<double>{v.begin(), v.end()}));

    in.hessian.low_rank = {};
    read_problem(in, false, reading, work);
    const hven::detail::cert::SymCsrView none = reading.problem.hessian();
    EXPECT_EQ(none.low_rank.vars, 0);
    EXPECT_EQ(none.low_rank.p, 0);
    EXPECT_EQ(none.low_rank.q, 0);
    EXPECT_TRUE(reading.problem.hessian_u.empty());
    EXPECT_TRUE(reading.problem.hessian_theta.empty());
    EXPECT_TRUE(reading.problem.hessian_v.empty());
}

TEST(KernelProblem, ALowRankHessianThatIsNotUsableIsRefused) {
    const Qp q = two_by_two();
    const Hessian h;
    std::array<double, 4> u{0.5, -0.25, 0.25, 0.75};
    std::array<double, 2> theta{1.0, 2.0};
    std::array<double, 4> v{0.25, 0.5, -0.5, 0.25};
    const auto refused = [&](hven::detail::cert::LowRankView lr, const char *part) {
        KernelInput in = q.input();
        in.hessian = h.view();
        in.hessian.low_rank = lr;
        try {
            (void)read_problem(in);
            ADD_FAILURE() << part << " was accepted";
        } catch (const std::invalid_argument &e) {
            EXPECT_NE(std::string(e.what()).find(part), std::string::npos) << e.what();
        }
    };
    refused({-1, 0, 0, nullptr, nullptr, nullptr}, "low-rank sizes");
    refused({2, -1, 0, nullptr, nullptr, nullptr}, "low-rank sizes");
    refused({2, 0, -1, nullptr, nullptr, nullptr}, "low-rank sizes");
    refused({3, 0, 0, nullptr, nullptr, nullptr}, "acts on 3");
    refused({2, 1, 0, nullptr, theta.data(), nullptr}, "no u or theta");
    refused({2, 1, 0, u.data(), nullptr, nullptr}, "no u or theta");
    refused({2, 0, 1, nullptr, nullptr, nullptr}, "no v");
    theta[1] = 0.0;
    refused({2, 2, 0, u.data(), theta.data(), nullptr}, "theta");
    theta[1] = -1.0;
    refused({2, 2, 0, u.data(), theta.data(), nullptr}, "theta");
    theta[1] = std::numeric_limits<double>::quiet_NaN();
    refused({2, 2, 0, u.data(), theta.data(), nullptr}, "theta");
    theta[1] = 2.0;
    u[2] = std::numeric_limits<double>::infinity();
    refused({2, 2, 0, u.data(), theta.data(), nullptr}, "low-rank u");
    u[2] = 0.25;
    v[1] = -std::numeric_limits<double>::infinity();
    refused({2, 2, 1, u.data(), theta.data(), v.data()}, "low-rank v");
    v[1] = 0.5;
    refused({2, hven::detail::cert::kMaxCertTerms, 0, nullptr, nullptr, nullptr}, "too large");
}

TEST(KernelProblem, TheSmallestToleranceIsThatOfAFiniteSide) {
    const Qp q = two_by_two(); // the rows' sides are -1, 1 and 2, 2
    const KernelProblem p = read_problem(q.input()).problem;
    EXPECT_DOUBLE_EQ(p.smallest_tolerance(),
                     std::min(std::ldexp(1e-9, p.exponent[0]), std::ldexp(2e-9, p.exponent[1])));
    const Qp one_sided({{1.0}}, {{-kInf, 1.0}}, {{0.0, 1.0}});
    EXPECT_EQ(read_problem(one_sided.input()).problem.smallest_tolerance(), 0x1p-1 * 1e-9);
    const Qp none({{1.0}}, {{-kInf, kInf}}, {{0.0, 1.0}});
    EXPECT_EQ(read_problem(none.input()).problem.smallest_tolerance(), 0.0);
}

} // namespace
