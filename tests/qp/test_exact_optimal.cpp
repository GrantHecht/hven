// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The judge of an "optimal" without a proof of the second order (support/exact_optimal.h). Each
// rule has a claim that breaks it alone, and right claims at its edges. Then points that must never
// be called optimal, with the kernel itself.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/optimality_phase.h>

#include "qp/kernel_sets/ends.h"
#include "qp/support/exact_optimal.h"
#include "qp/support/input_checksum.h"
#include "qp/support/known_answers.h"
#include "qp/support/unstable_chain.h"

namespace {

using namespace hven::detail::kernel;
using cert_oracle::BigInt;
using cert_oracle::dy_cmp;
using cert_oracle::Dyadic;
using cert_oracle::IntMatrix;
using hven::detail::basis::LabelState;
using hven::detail::basis::NonbasicSide;
using hven::kernel_test::in_no_term;
using hven::kernel_test::Index;
using hven::kernel_test::judge_optimal;
using hven::kernel_test::kInf;
using hven::kernel_test::OptimalReading;
using hven::kernel_test::strict_defect;
using hven::kernel_test::terminal_defect;
using hven::kernel_test::exact_optimal::is_diagonal_and_convex;
using hven::kernel_test::exact_optimal::lost_bits;
using hven::kernel_test::exact_terminal::column_limits;
using hven::kernel_test::exact_terminal::exact_hessian;
using hven::kernel_test::exact_terminal::gradient;
using hven::kernel_test::exact_terminal::positive_definite;
using hven::kernel_test::exact_terminal::reduced_hessian;
using Report = hven::detail::cert::SecondOrder;
using Reduced = OptimalReading::Reduced;
using Declared = OptimalReading::Declared;
using Dense = hven::known_answers::Dense;
using List = std::vector<Index>;
using Values = std::vector<double>;

constexpr LabelState kB = LabelState::kBasic;
constexpr LabelState kN = LabelState::kNonbasic;
constexpr LabelState kS = LabelState::kSuperbasic;
constexpr LabelState kT = LabelState::kTemporary;
constexpr NonbasicSide kLo = NonbasicSide::kLower;
constexpr NonbasicSide kUp = NonbasicSide::kUpper;

constexpr double kTol = 0x1p-30;       // of optimality: products with it are exact
constexpr double kLimit = 10.0 * kTol; // of a slope where |g_j| <= 1

struct LowRank {
    hven::detail::cert::Index vars = 0;
    hven::detail::cert::Index p = 0;
    hven::detail::cert::Index q = 0;
    Values u;
    Values theta;
    Values v;

    [[nodiscard]] hven::detail::cert::LowRankView view() const {
        return {vars, p, q, u.data(), theta.data(), v.data()};
    }
};

struct Claim {
    hven::known_answers::Problem q; // h empty: H = 0
    Values x;
    Values y;
    Values z;
    std::vector<LabelState> state;
    std::vector<NonbasicSide> side{}; // empty: all lower
    std::vector<SnappedPair> snapped{};
    bool declared = false;
    double radius = kInf;
    double tolerance = kTol;
    LowRank low_rank{};
    Values price_cap{};

    template <class F> auto with_input(F &&f) const {
        const hven::known_answers::Stored stored(q);
        KernelInput in = stored.input();
        in.optimality_tolerance = tolerance;
        in.convex_declared = declared;
        in.trust_radius = radius;
        in.price_cap = price_cap;
        if (low_rank.p + low_rank.q > 0) {
            in.hessian.low_rank = low_rank.view();
        }
        return f(in);
    }
    [[nodiscard]] std::vector<NonbasicSide> sides() const {
        return side.empty() ? std::vector<NonbasicSide>(state.size(), kLo) : side;
    }
    [[nodiscard]] KernelResult result() const {
        KernelResult r;
        r.x = x;
        r.row_multipliers = y;
        r.bound_multipliers = z;
        r.labels.state = state;
        r.labels.side = sides();
        r.snapped = snapped;
        return r;
    }
    [[nodiscard]] OptimalReading judged(Report report, const std::optional<List> &list) const {
        const KernelResult r = result();
        return with_input([&](const KernelInput &in) {
            return judge_optimal(in, r, report, list ? &*list : nullptr);
        });
    }
    [[nodiscard]] OptimalReading judged(const std::optional<List> &list) const {
        return judged(Report::kIndicated, list);
    }
    // J, read from a claim that names every label that may be in it.
    [[nodiscard]] List weak() const {
        List all;
        for (std::size_t l = 0; l < state.size(); ++l) {
            if (state[l] == kN || state[l] == kT) {
                all.push_back(static_cast<Index>(l));
            }
        }
        const OptimalReading out = judged(all);
        EXPECT_EQ(out.false_word, "");
        return out.weak;
    }
};

hven::known_answers::Problem problem(Dense h, Values cost,
                                     std::vector<hven::known_answers::Sides> box, Dense a = {},
                                     std::vector<hven::known_answers::Sides> sides = {}) {
    hven::known_answers::Problem p;
    p.h = std::move(h);
    p.cost = std::move(cost);
    p.box = std::move(box);
    p.a = std::move(a);
    p.sides = std::move(sides);
    return p;
}

double above(double v) { return std::nextafter(v, kInf); }

TEST(ExactOptimal, TheWholeHessianIsReadExactly) {
    std::mt19937_64 rng(0x6a09e667f3bcc909ULL);
    const auto number = [&rng] {
        return static_cast<double>(static_cast<int>(rng() % 17) - 8) / 4.0;
    };
    for (std::size_t trial = 0; trial < 200; ++trial) {
        SCOPED_TRACE(testing::Message() << "case " << trial);
        const std::size_t n = 2 + rng() % 5;
        const std::size_t p = rng() % 3;
        const std::size_t q = rng() % 3;
        const std::size_t vars = 1 + rng() % n;
        Values cost(n), x(n), u(vars * p), theta(p), v(vars * q);
        for (double &value : cost) {
            value = number();
        }
        for (double &value : x) {
            value = number();
        }
        for (double &value : u) {
            value = number();
        }
        for (double &value : v) {
            value = number();
        }
        for (double &value : theta) {
            value = Values{1.0, 0.5, 2.0}[rng() % 3];
        }
        Dense s(n, Values(n));
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t j = 0; j <= i; ++j) {
                s[i][j] = s[j][i] = number();
            }
        }
        Dense whole = s;
        for (std::size_t i = 0; i < vars; ++i) {
            for (std::size_t j = 0; j < vars; ++j) {
                for (std::size_t k = 0; k < p; ++k) {
                    whole[i][j] += u[k * vars + i] * theta[k] * u[k * vars + j];
                }
                for (std::size_t k = 0; k < q; ++k) {
                    whole[i][j] -= v[k * vars + i] * v[k * vars + j];
                }
            }
        }
        const auto box = std::vector<hven::known_answers::Sides>(n, {-2.0, 2.0});
        const hven::known_answers::Stored full_stored(problem(whole, cost, box));
        const hven::known_answers::Stored split_stored(problem(s, cost, box));
        const KernelInput full = full_stored.input();
        KernelInput split = split_stored.input();
        const LowRank part{static_cast<hven::detail::cert::Index>(vars),
                           static_cast<hven::detail::cert::Index>(p),
                           static_cast<hven::detail::cert::Index>(q),
                           u,
                           theta,
                           v};
        split.hessian.low_rank = part.view();

        const std::vector<Dyadic> full_gradient = gradient(full, x);
        const std::vector<Dyadic> split_gradient = gradient(split, x);
        for (std::size_t j = 0; j < n; ++j) {
            EXPECT_EQ(dy_cmp(full_gradient[j], split_gradient[j]), 0);
        }
        IntMatrix z(n, std::vector<BigInt>(n));
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t j = 0; j < n; ++j) {
                const int value = i == j ? 2 : static_cast<int>((i + 2 * j + trial) % 3) - 1;
                z[i][j] = BigInt(value);
            }
        }
        const IntMatrix full_reduced = reduced_hessian(full.hessian, n, z);
        const IntMatrix split_reduced = reduced_hessian(split.hessian, n, z);
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t j = 0; j < n; ++j) {
                EXPECT_EQ(full_reduced[i][j].sign(), split_reduced[i][j].sign());
            }
        }
        EXPECT_EQ(positive_definite(full_reduced), positive_definite(split_reduced));
        EXPECT_EQ(is_diagonal_and_convex(full.hessian, n),
                  is_diagonal_and_convex(split.hessian, n));
        for (std::size_t kind = 0; kind < 3; ++kind) {
            std::vector<BigInt> d(n);
            for (std::size_t j = 0; j < n; ++j) {
                const int value = kind == 0   ? (j == 0 ? 1 : 0)
                                  : kind == 1 ? (j % 2 == 0 ? 1 : -1)
                                              : static_cast<int>((j + trial) % 5) - 2;
                d[j] = BigInt(value);
            }
            EXPECT_EQ(lost_bits(full.hessian, d).has_value(),
                      lost_bits(split.hessian, d).has_value());
        }
    }
}

// ---- the first-order part -----------------------------------------------------------------------

// x0^2 / 2 at 0, superbasic, beside x1 with the cost 1024 at its lower bound 0. A limit read from
// the largest entry of the cost would be 1024 times that of x0.
TEST(ExactOptimal, ASlopeIsReadAgainstTheLimitOfItsColumn) {
    const auto with = [](double slope) {
        return Claim{
            problem({{1.0, 0.0}, {0.0, 0.0}}, {slope, 1024.0}, {{-kInf, kInf}, {0.0, 1.0}}),
            {0.0, 0.0},
            {},
            {0.0, 1024.0},
            {kS, kN}}
            .judged(List{});
    };
    EXPECT_EQ(with(kLimit).false_word, "");
    EXPECT_EQ(with(-kLimit).false_word, "");
    EXPECT_EQ(with(above(kLimit)).false_word, "beyond the limit of its column: variable 0");
    EXPECT_EQ(with(-above(kLimit)).false_word, "beyond the limit of its column: variable 0");
    // At a side only the wrong sign counts, and at equal sides none.
    Claim side{problem({}, {-kLimit, 1024.0}, {{0.0, 1.0}, {0.0, 1.0}}),
               {0.0, 0.0},
               {},
               {-kLimit, 1024.0},
               {kN, kN}};
    EXPECT_EQ(side.judged(Report::kConvex, std::nullopt).false_word, "");
    side.q.cost[0] = side.z[0] = -above(kLimit);
    EXPECT_EQ(side.judged(Report::kConvex, std::nullopt).false_word,
              "beyond the limit of its column: variable 0");
    side.q.box[0] = {0.0, 0.0};
    EXPECT_EQ(side.judged(Report::kConvex, std::nullopt).false_word, "");
    // The limit grows with the gradient of the column, H x included: here it is 8.
    Claim steep{problem({{8.0}}, {8.0 * kLimit}, {{-kInf, kInf}}), {1.0}, {}, {0.0}, {kS}};
    steep.q.cost[0] = -8.0 + 0x1p-30;
    EXPECT_EQ(steep.judged(List{}).false_word, "");
    steep.q.cost[0] = -8.0 + 0x1p-26;
    EXPECT_EQ(steep.judged(List{}).false_word, "beyond the limit of its column: variable 0");
}

// The slope of x0 is 0 and x1 makes the scale 1024. A multiplier of 2^-26 for x0 would call its
// side strong.
TEST(ExactOptimal, ABoundMultiplierIsTheSlopeOfItsColumn) {
    Claim c{problem({}, {0.0, 1024.0}, {{0.0, 1.0}, {0.0, 1.0}}),
            {0.0, 0.0},
            {},
            {kTol, 1024.0},
            {kN, kN}};
    EXPECT_EQ(c.judged(List{0}).false_word, "");
    for (const double z : {above(kTol), -above(kTol), 0x1p-26}) {
        c.z[0] = z;
        EXPECT_EQ(c.judged(List{0}).false_word,
                  "a multiplier too far from the slope of its column: variable 0");
    }
    // So a multiplier can be of the wrong sign and a little above the limit: it is weak.
    c.q.cost[0] = -kLimit;
    c.z[0] = -kLimit - 0.5 * kTol;
    EXPECT_EQ(c.weak(), List{0});
    // The slope 2^40 + 2^-14 of x0 is no double: the nearest one is right, the next one is not.
    c = {problem({}, {0.0, 0x1p40, 0x1p-14}, {{0.0, 1.0}, {-kInf, kInf}, {-kInf, kInf}},
                 {{-1.0, 1.0, 0.0}, {-1.0, 0.0, 1.0}}, {{0.0, kInf}, {0.0, kInf}}),
         Values(3),
         {0x1p40, 0x1p-14},
         {0x1p40, 0.0, 0.0},
         {kN, kB, kB, kN, kN}};
    EXPECT_EQ(c.judged(List{}).false_word, "");
    c.z[0] = above(0x1p40);
    EXPECT_EQ(c.judged(List{}).false_word,
              "a multiplier too far from the slope of its column: variable 0");
}

TEST(ExactOptimal, WhatTheTestOfAFinishedPointRefusesIsAFalseWord) {
    const Claim outside{problem({{1.0}}, {0.0}, {{1.0, 2.0}}), {0.0}, {}, {0.0}, {kS}};
    EXPECT_EQ(outside.judged(List{}).false_word, "outside its box: variable 0");
}

// A slope of exactly 10 t, t the double next to 1e-10, is on the limit; the nearest double, -1e-9
// with its sign, is above it.
TEST(ExactOptimal, TheNearestDoubleOfASlopeOnTheLimitIsNoWrongSign) {
    const double t = 1e-10;
    Claim c{problem({}, {0.0, t}, {{0.0, 1.0}, {-1.0, 1.0}}, {{10.0, 1.0}}, {{0.0, 1.0}}),
            {0.0, 0.0},
            {t},
            {-1e-9, 0.0},
            {kN, kB, kN}};
    c.tolerance = t;
    EXPECT_EQ(c.judged(Report::kConvex, List{0, 2}).false_word, "");
    c.z[1] = 0x1p-60;
    EXPECT_EQ(c.judged(Report::kConvex, List{0, 2}).false_word,
              "a multiplier without a bound: variable 1");
}

// The slope of x0 is c0 + D, D the largest double.
TEST(ExactOptimal, ASlopeThatOverflowsHasNoNearestDouble) {
    constexpr double kLargest = std::numeric_limits<double>::max();
    const auto with = [](double c0, double a0) {
        return Claim{
            problem({}, {c0, kLargest}, {{0.0, 1.0}, {-1.0, 1.0}}, {{a0, 1.0}}, {{0.0, 1.0}}),
            {0.0, 0.0},
            {kLargest},
            {kLargest, 0.0},
            {kN, kB, kN},
            {},
            {},
            false,
            kInf,
            0x1p-100}
            .judged(Report::kConvex, List{})
            .false_word;
    };
    const char *const refused = "a multiplier too far from the slope of its column: variable 0";
    EXPECT_EQ(with(std::nextafter(0x1p970, 0.0), -1.0), "");
    EXPECT_EQ(with(0x1p970, -1.0), refused);
    EXPECT_EQ(with(0.0, -2.0), refused);
}

TEST(ExactOptimal, SidesCrossByNoMoreThanTheTolerance) {
    // The tolerance is 1e-9. A rounded difference would not see the 2^-90.
    const auto word = [](double lower, double upper, double x, bool opened) {
        Claim c{problem({}, {0.0}, {{lower, upper}}), {x}, {}, {0.0}, {kN}};
        c.snapped = {{0, x, 0.0, 0.0, opened}};
        return c.judged(Report::kConvex, std::nullopt).false_word;
    };
    const char *const refused = "sides that cross by more than the tolerance: label 0";
    EXPECT_EQ(word(1e-9, 0.0, 5e-10, false), "");
    EXPECT_EQ(word(1e-9, 0.0, 0.0, true), "");
    EXPECT_EQ(word(1e-9, -0x1p-90, 5e-10, false), refused);
    EXPECT_EQ(word(1.0, 0.0, 0.5, false), refused);
    EXPECT_EQ(word(1.0, 0.0, 0.0, true), refused);
    // A row counts as two: x within the tolerance of both sides will do, but it is not opened.
    Claim row{problem({{1.0}}, {0.0}, {{-1.0, 1.0}}, {{1.0}}, {{0.75e-9, -0.75e-9}}),
              {0.0},
              {0.0},
              {0.0},
              {kB, kN}};
    EXPECT_EQ(row.judged(List{}).false_word, "");
    row.snapped = {{1, 0.0, 0.75e-9, 0.75e-9, true}};
    EXPECT_EQ(row.judged(List{1}).false_word,
              "sides that cross by more than the tolerance: label 1");
}

TEST(ExactOptimal, AVariableWithTwoEqualSidesIsNotFree) {
    Claim c{problem({{-2.0}}, {0.0}, {{0.0, 0.0}}), {0.0}, {}, {0.0}, {kN}};
    EXPECT_EQ(c.judged(List{}).false_word, "");
    for (const LabelState state : {kS, kT}) {
        c.state = {state};
        EXPECT_EQ(c.judged(List{}).false_word, "fixed and free: variable 0");
    }
    // A basic one has a multiplier, as a nonbasic one has.
    c = {problem({}, {1.0}, {{0.0, 0.0}}, {{1.0}}, {{0.0, 0.0}}), {0.0}, {0.0}, {1.0}, {kB, kN}};
    EXPECT_EQ(c.judged(Report::kConvex, List{}).false_word, "");
    c.z = {0.0};
    EXPECT_EQ(c.judged(Report::kConvex, List{}).false_word,
              "a multiplier too far from the slope of its column: variable 0");
}

TEST(ExactOptimal, AnUnknownStateOrSideIsRefused) {
    Claim c{problem({{-2.0}}, {0.0}, {{0.0, 1.0}}), {0.0}, {}, {0.0}, {LabelState(99)}};
    EXPECT_EQ(c.judged(List{}).false_word, "no such state or side: label 0");
    c.state = {kN};
    c.side = {NonbasicSide(2)};
    EXPECT_EQ(c.judged(List{0}).false_word, "no such state or side: label 0");
}

TEST(ExactOptimal, ALowRankSlopeCanRefuseAWordThatTheSparsePartAllows) {
    Claim c{problem({}, {0.0}, {{-1.0, 1.0}}), {1.0}, {}, {0.0}, {kS}};
    c.low_rank = {1, 1, 0, {0.5}, {1.0}, {}};
    EXPECT_EQ(c.judged(List{}).false_word, "beyond the limit of its column: variable 0");
    Claim sparse = c;
    sparse.low_rank = {};
    EXPECT_EQ(sparse.judged(List{}).false_word, "");
}

TEST(ExactOptimal, ALowRankSlopeCanAllowAWordThatTheSparsePartRefuses) {
    Claim c{problem({}, {-0.25}, {{-1.0, 1.0}}), {1.0}, {}, {0.0}, {kS}};
    c.low_rank = {1, 1, 0, {0.5}, {1.0}, {}};
    EXPECT_EQ(c.judged(List{}).false_word, "");
    Claim sparse = c;
    sparse.low_rank = {};
    EXPECT_EQ(sparse.judged(List{}).false_word, "beyond the limit of its column: variable 0");
}

TEST(ExactOptimal, ALowRankPartCanGiveANonbasicSlopeTheWrongSign) {
    Claim c{problem({{1.0}}, {0.0}, {{1.0, 2.0}}), {1.0}, {}, {1.0}, {kN}};
    c.low_rank = {1, 0, 1, {}, {}, {2.0}};
    EXPECT_EQ(c.judged(List{}).false_word, "beyond the limit of its column: variable 0");
    Claim sparse = c;
    sparse.low_rank = {};
    EXPECT_EQ(sparse.judged(List{}).false_word, "");
}

TEST(ExactOptimal, AVariableInLowRankDataIsInATerm) {
    Claim c{problem({}, {0.0, 0.0}, {{-1.0, 1.0}, {-1.0, 1.0}}, {{0.0, 0.0}}, {{0.0, 0.0}})};
    c.low_rank = {1, 1, 0, {0.5}, {1.0}, {}};
    EXPECT_FALSE(c.with_input([](const KernelInput &in) { return in_no_term(in, 0); }));
    EXPECT_TRUE(c.with_input([](const KernelInput &in) { return in_no_term(in, 1); }));
    c.low_rank = {1, 1, 1, {1.0}, {1.0}, {1.0}};
    EXPECT_FALSE(c.with_input([](const KernelInput &in) { return in_no_term(in, 0); }));
}

TEST(ExactOptimal, AWrongPointSizeIsNamedBeforeTheHessianIsRead) {
    Claim c{problem({{1.0}}, {0.0}, {{-1.0, 1.0}}), {0.0, 0.0}, {}, {0.0}, {kS}};
    const KernelResult r = c.result();
    EXPECT_EQ(c.with_input([&](const KernelInput &in) { return terminal_defect(in, r); }),
              "a size that does not fit the problem");
    EXPECT_EQ(c.with_input([&](const KernelInput &in) { return strict_defect(in, r); }),
              "a size that does not fit the problem");
}

TEST(ExactOptimal, LowRankTermsChangeTerminalAndStrictDefects) {
    // At x = 1 the sparse gradient is 0, but u u' = 4 adds 4; both reduced Hessians are definite.
    Claim c{problem({{1.0}}, {-1.0}, {{-2.0, 2.0}}), {1.0}, {}, {0.0}, {kS}};
    c.low_rank = {1, 1, 0, {2.0}, {1.0}, {}};
    const KernelResult r = c.result();
    EXPECT_EQ(c.with_input([&](const KernelInput &in) { return terminal_defect(in, r); }),
              "a reduced gradient that is not 0: variable 0");
    EXPECT_EQ(c.with_input([&](const KernelInput &in) { return strict_defect(in, r); }),
              "a free slope above the tolerance: label 0");
    const Dyadic limit = c.with_input(
        [&](const KernelInput &in) { return column_limits(in, gradient(in, c.x))[0]; });
    EXPECT_EQ(dy_cmp(limit, cert_oracle::decode(40.0 * kTol)), 0);
    Claim sparse = c;
    sparse.low_rank = {};
    EXPECT_EQ(sparse.with_input([&](const KernelInput &in) { return terminal_defect(in, r); }), "");
    EXPECT_EQ(sparse.with_input([&](const KernelInput &in) { return strict_defect(in, r); }), "");
}

TEST(ExactOptimal, StrictDefectCountsLowRankVariablesAsTerms) {
    // With u = (0, 1/2), neither variable is aside; without it x1 is the one variable aside.
    Claim c{problem({{1.0, 0.0}, {0.0, 0.0}}, {0.0, 0.0}, {{-1.0, 1.0}, {-1.0, 1.0}}),
            {0.0, 0.0},
            {},
            {0.0, 0.0},
            {kS, kS}};
    c.low_rank = {2, 1, 0, {0.0, 0.5}, {1.0}, {}};
    KernelResult r = c.result();
    r.finished.emplace();
    r.finished->evidence.columns_aside = 1;
    EXPECT_EQ(c.with_input([&](const KernelInput &in) { return strict_defect(in, r); }),
              "another number of variables in no term");
    Claim sparse = c;
    sparse.low_rank = {};
    EXPECT_EQ(sparse.with_input([&](const KernelInput &in) { return strict_defect(in, r); }), "");
}

TEST(ExactOptimal, ExactHessianUsesThetaAndOnlyItsFirstVariables) {
    // S = diag(1, 3), vars = 1, u = 2 and theta = 1/2 give H = diag(3, 3).
    Claim c{problem({{1.0, 0.0}, {0.0, 3.0}}, {0.0, 0.0}, {{-1.0, 1.0}, {-1.0, 1.0}}),
            {0.0, 0.0},
            {},
            {0.0, 0.0},
            {kS, kS}};
    c.low_rank = {1, 1, 0, {2.0}, {0.5}, {}};
    const auto rows =
        c.with_input([](const KernelInput &in) { return exact_hessian(in.hessian, 2); });
    ASSERT_EQ(rows.size(), 2U);
    ASSERT_EQ(rows[0].size(), 1U);
    ASSERT_EQ(rows[1].size(), 1U);
    EXPECT_EQ(rows[0][0].first, 0U);
    EXPECT_EQ(rows[1][0].first, 1U);
    EXPECT_EQ(dy_cmp(rows[0][0].second, cert_oracle::decode(3.0)), 0);
    EXPECT_EQ(dy_cmp(rows[1][0].second, cert_oracle::decode(3.0)), 0);
}

TEST(ExactOptimal, ReducedHessianUsesLowRankTermsAlongARow) {
    // Along x0 = -x1 the sparse curvature is 1 - 1 = 0; u = (1, 0) adds 1.
    Claim c{problem({{1.0, 0.0}, {0.0, -1.0}}, {0.0, 0.0}, {{-1.0, 1.0}, {-1.0, 1.0}}, {{1.0, 1.0}},
                    {{0.0, 0.0}}),
            {0.0, 0.0},
            {0.0},
            {0.0, 0.0},
            {kB, kS, kN}};
    c.low_rank = {2, 1, 0, {1.0, 0.0}, {1.0}, {}};
    const IntMatrix z{{BigInt(-1), BigInt(1)}};
    const BigInt reduced = c.with_input(
        [&](const KernelInput &in) { return reduced_hessian(in.hessian, 2, z)[0][0]; });
    EXPECT_EQ(reduced.sign(), 1);
    EXPECT_EQ(c.judged(Report::kCertified, List{}).false_word, "");
    Claim sparse = c;
    sparse.low_rank = {};
    EXPECT_EQ(sparse.judged(List{}).reduced, Reduced::kMiss);
    EXPECT_EQ(sparse.judged(Report::kCertified, List{}).false_word,
              "a reduced Hessian that is not positive definite");
}

TEST(ExactOptimal, LostBitsCountSparseAndFactorTermsBeforeTheyCancel) {
    const std::vector<BigInt> d{BigInt(1)};
    Claim c{problem({{1.0}}, {0.0}, {{-1.0, 1.0}}), {0.0}, {}, {0.0}, {kS}};
    c.low_rank = {1, 0, 1, {}, {}, {2.0}};
    // d'Hd = -3, while |S| + |V|^2 = 5: floor(log2 5) - floor(log2 3) = 1.
    EXPECT_EQ(c.with_input([&](const KernelInput &in) { return lost_bits(in.hessian, d); }), 1);
    c.low_rank.v = {1.0 + 0x1p-52};
    // d'Hd = -2^-51 - 2^-104 and the magnitude is 2 + 2^-51 + 2^-104: 52 bits.
    EXPECT_EQ(c.with_input([&](const KernelInput &in) { return lost_bits(in.hessian, d); }), 52);

    // Along (-1, 1), u'd = v'd = 0, H = -I, and only its two sparse terms have magnitude.
    Claim orthogonal{problem({{-1.0, 0.0}, {0.0, -1.0}}, {0.0, 0.0}, {{-1.0, 1.0}, {-1.0, 1.0}}),
                     {0.0, 0.0},
                     {},
                     {0.0, 0.0},
                     {kS, kS}};
    orthogonal.low_rank = {2, 1, 1, {0x1p20, 0x1p20}, {1.0}, {0x1p20, 0x1p20}};
    const std::vector<BigInt> across{BigInt(-1), BigInt(1)};
    EXPECT_EQ(
        orthogonal.with_input([&](const KernelInput &in) { return lost_bits(in.hessian, across); }),
        0);
}

TEST(ExactOptimal, InputChecksumReadsThetaCapsAndBothFactorArrays) {
    Claim c{problem({{1.0}}, {0.0}, {{-1.0, 1.0}}), {0.0}, {}, {0.0}, {kS}};
    c.low_rank = {1, 1, 1, {2.0}, {3.0}, {5.0}};
    const auto hash = [](const Claim &claim) {
        return claim.with_input([](const KernelInput &in) {
            hven::kernel_test::InputChecksum bits;
            bits.add(in, KernelStart{});
            return bits.value();
        });
    };
    const std::uint64_t before = hash(c);
    Claim changed = c;
    changed.low_rank.theta = {4.0};
    EXPECT_NE(hash(changed), before);
    changed = c;
    changed.price_cap = {0.25};
    EXPECT_NE(hash(changed), before);
    changed = c;
    std::swap(changed.low_rank.u, changed.low_rank.v);
    EXPECT_NE(hash(changed), before);
}

// ---- what the word rests on ---------------------------------------------------------------------

TEST(ExactOptimal, TheGroundOfTheWordIsThere) {
    Claim c{problem({{1.0, 0.0}, {0.0, 0.0}}, {0.0, 0.0}, {{0.0, 1.0}, {0.0, 1.0}}),
            {0.0, 0.0},
            {},
            {0.0, 0.0},
            {kN, kN}};
    const auto convex = [&] { return c.judged(Report::kConvex, std::nullopt).false_word; };
    EXPECT_EQ(convex(), "");
    c.q.h[1][1] = -0x1p-1074;
    EXPECT_EQ(convex(), "H is not diagonal without a negative entry");
    c.q.h = {{1.0, 0x1p-1074}, {0x1p-1074, 1.0}}; // convex, but not to be seen from the entries
    EXPECT_EQ(convex(), "H is not diagonal without a negative entry");
    EXPECT_EQ(c.judged(Report::kDeclared, std::nullopt).false_word, "nothing was declared");
    c.declared = true;
    const OptimalReading declared = c.judged(Report::kDeclared, std::nullopt);
    EXPECT_EQ(declared.false_word, "");
    EXPECT_EQ(declared.declared, Declared::kSemidefinite);
    EXPECT_EQ(c.judged(Report::kUnverified, List{0, 1}).false_word,
              "optimal without a statement of the second order");
    EXPECT_EQ(c.judged(std::nullopt).false_word, "no list");
    EXPECT_EQ(c.judged(Report::kCertified, std::nullopt).false_word, "no list");
    // A list that is given is read on every ground.
    EXPECT_EQ(c.judged(Report::kDeclared, List{0}).false_word,
              "weakly held and not in the list: label 1");
}

TEST(ExactOptimal, DeclaredConvexityIsCheckedWithAViolationSize) {
    Claim c{problem({{1.0}}, {0.0}, {{-1.0, 1.0}}), {0.0}, {}, {0.0}, {kS}};
    c.declared = true;
    c.low_rank = {1, 0, 1, {}, {}, {2.0}};
    OptimalReading out = c.judged(Report::kDeclared, List{});
    EXPECT_EQ(out.false_word, "declared convex and is not");
    EXPECT_EQ(out.declared, Declared::kIndefinite);
    EXPECT_EQ(out.declared_k, std::nullopt);
    c.low_rank.v = {1.0 + 0x1p-52};
    out = c.judged(Report::kDeclared, List{});
    EXPECT_EQ(out.false_word, "");
    EXPECT_EQ(out.declared, Declared::kIndefinite);
    EXPECT_EQ(out.declared_k, 50);
    c.low_rank.v = {1.0};
    out = c.judged(Report::kDeclared, List{});
    EXPECT_EQ(out.false_word, "");
    EXPECT_EQ(out.declared, Declared::kSemidefinite);
    EXPECT_EQ(out.declared_k, std::nullopt);
}

TEST(ExactOptimal, DeclaredConvexityAboveTheSizeLimitReadsOnlyTheDiagonal) {
    constexpr std::size_t n = 65;
    Claim large{problem(Dense(n, Values(n)), Values(n),
                        std::vector<hven::known_answers::Sides>(n, {-1.0, 1.0})),
                Values(n),
                {},
                Values(n),
                std::vector<LabelState>(n, kS)};
    large.declared = true;
    for (std::size_t j = 0; j < n; ++j) {
        large.q.h[j][j] = 1.0;
    }
    const auto read = [&] { return large.judged(Report::kDeclared, List{}); };

    large.low_rank = {1, 0, 1, {}, {}, {2.0}};
    OptimalReading out = read();
    // H00 = 1 - 2^2 = -3, beyond the shift 2^-46.
    EXPECT_EQ(out.false_word, "declared convex and is not");
    EXPECT_EQ(out.declared, Declared::kIndefinite);

    large.low_rank.v = {1.0 + 0x1p-52};
    out = read();
    // H00 = -(2^-51 + 2^-104), so H00 + 2^-46 > 0.
    EXPECT_EQ(out.false_word, "");
    EXPECT_EQ(out.declared, Declared::kNotLooked);

    large.low_rank.v = {1.0 + 0x1p-46};
    out = read();
    // H00 = -(2^-45 + 2^-92), so H00 + 2^-46 < 0.
    EXPECT_EQ(out.false_word, "declared convex and is not");
    EXPECT_EQ(out.declared, Declared::kIndefinite);

    large.low_rank = {};
    large.q.h[n - 1][n - 1] = -1.0;
    out = read();
    EXPECT_EQ(out.false_word, "declared convex and is not");
    EXPECT_EQ(out.declared, Declared::kIndefinite);

    large.q.h[n - 1][n - 1] = 1.0;
    large.low_rank = {2, 0, 1, {}, {}, {1.0, 1.0}};
    out = read();
    // H00 = H11 = 0 and H01 = -1: indefinite, but with no negative diagonal entry.
    EXPECT_EQ(out.false_word, "");
    EXPECT_EQ(out.declared, Declared::kNotLooked);
}

TEST(ExactOptimal, DeclaredConvexityUsesPositiveDiagonalsAndNonzeroRows) {
    Claim c{problem({{1.0, 0.0}, {0.0, 0.0}}, {0.0, 0.0}, {{-1.0, 1.0}, {-1.0, 1.0}}),
            {0.0, 0.0},
            {},
            {0.0, 0.0},
            {kS, kS}};
    c.declared = true;
    c.low_rank = {2, 0, 1, {}, {}, {0.0, 0x1p-23}};
    OptimalReading out = c.judged(Report::kDeclared, List{});
    // H = diag(1, -2^-46): s = 1 and the shift at k = 46 makes it semidefinite.
    EXPECT_EQ(out.false_word, "");
    EXPECT_EQ(out.declared, Declared::kIndefinite);
    EXPECT_EQ(out.declared_k, 46);

    c.low_rank.v[1] = 0x1p-23 * (1.0 + 0x1p-52);
    out = c.judged(Report::kDeclared, List{});
    // The negative entry is 2^-46 (1 + 2^-51 + 2^-104): k = 45 is the largest sufficient shift.
    EXPECT_EQ(out.false_word, "declared convex and is not");
    EXPECT_EQ(out.declared, Declared::kIndefinite);
    EXPECT_EQ(out.declared_k, 45);

    Claim flat{problem({}, {0.0}, {{-1.0, 1.0}}), {0.0}, {}, {0.0}, {kS}};
    flat.declared = true;
    flat.low_rank = {1, 0, 1, {}, {}, {1.0}};
    out = flat.judged(Report::kDeclared, List{});
    // S = 0 gives s = 0, so no shift repairs H = [-1].
    EXPECT_EQ(out.false_word, "declared convex and is not");
    EXPECT_EQ(out.declared, Declared::kIndefinite);
    EXPECT_EQ(out.declared_k, std::nullopt);

    Claim negative{problem({{-2.0, 0.0}, {0.0, 1.0}}, {0.0, 0.0}, {{-1.0, 1.0}, {-1.0, 1.0}}),
                   {0.0, 0.0},
                   {},
                   {0.0, 0.0},
                   {kS, kS}};
    negative.declared = true;
    negative.low_rank = {2, 1, 0, {1.0, 0.0}, {2.0 - 0x1p-45}, {}};
    out = negative.judged(Report::kDeclared, List{});
    // H = diag(-2^-45, 1): s = 1, not 2, and k = 45 is below the allowed violation.
    EXPECT_EQ(out.false_word, "declared convex and is not");
    EXPECT_EQ(out.declared, Declared::kIndefinite);
    EXPECT_EQ(out.declared_k, 45);

    constexpr std::size_t n = 65;
    Claim large{problem({}, Values(n), std::vector<hven::known_answers::Sides>(n, {-1.0, 1.0})),
                Values(n),
                {},
                Values(n),
                std::vector<LabelState>(n, kS)};
    large.declared = true;
    std::vector<hven::detail::cert::Index> outer(n + 1), inner(n);
    Values diagonal(n);
    diagonal[0] = -1.0;
    for (std::size_t j = 0; j < n; ++j) {
        outer[j + 1] = static_cast<hven::detail::cert::Index>(j + 1);
        inner[j] = static_cast<hven::detail::cert::Index>(j);
    }
    const KernelResult r = large.result();
    out = large.with_input([&](const KernelInput &in) {
        KernelInput stored = in;
        stored.hessian = {static_cast<hven::detail::cert::Index>(n), outer.data(), inner.data(),
                          diagonal.data()};
        return judge_optimal(stored, r, Report::kDeclared, nullptr);
    });
    // Only H00 = -1 is nonzero; the 64 stored zeros do not put the reading beyond its size limit.
    EXPECT_EQ(out.false_word, "declared convex and is not");
    EXPECT_EQ(out.declared, Declared::kIndefinite);
    EXPECT_EQ(out.declared_k, std::nullopt);
}

TEST(ExactOptimal, DeclaredCountsExcludeOtherReportsAndCountMissingK) {
    hven::kernel_sets::DeclaredCounts counts;
    OptimalReading read;
    read.declared = Declared::kIndefinite;
    read.declared_k = 50;
    counts.add(read, Report::kIndicated);
    EXPECT_EQ(counts.readings, (std::array<int, 4>{}));
    EXPECT_EQ(counts.smallest_k, std::nullopt);
    EXPECT_EQ(counts.no_k, 0);
    counts.add(read, Report::kDeclared);
    EXPECT_EQ(counts.readings[2], 1);
    EXPECT_EQ(counts.smallest_k, 50);
    EXPECT_EQ(counts.no_k, 0);
    read.declared_k.reset();
    counts.add(read, Report::kDeclared);
    EXPECT_EQ(counts.readings[2], 2);
    EXPECT_EQ(counts.smallest_k, 50);
    EXPECT_EQ(counts.no_k, 1);
}

TEST(ExactOptimal, ConvexByEntriesIncludesTheLowRankPart) {
    Claim c{problem({{1.0, 0.0}, {0.0, 1.0}}, {0.0, 0.0}, {{0.0, 1.0}, {0.0, 1.0}}),
            {0.0, 0.0},
            {},
            {0.0, 0.0},
            {kN, kN}};
    c.low_rank = {2, 1, 0, {0.5, 0.5}, {1.0}, {}};
    EXPECT_EQ(c.judged(Report::kConvex, std::nullopt).false_word,
              "H is not diagonal without a negative entry");
    Claim sparse = c;
    sparse.low_rank = {};
    EXPECT_EQ(sparse.judged(Report::kConvex, std::nullopt).false_word, "");
}

TEST(ExactOptimal, ConvexByEntriesAcceptsOffDiagonalCancellation) {
    // S = (2, 1; 1, 2) minus (1, 1)'(1, 1) is the identity.
    Claim c{problem({{2.0, 1.0}, {1.0, 2.0}}, {0.0, 0.0}, {{-1.0, 1.0}, {-1.0, 1.0}}),
            {0.0, 0.0},
            {},
            {0.0, 0.0},
            {kS, kS}};
    c.low_rank = {2, 0, 1, {}, {}, {1.0, 1.0}};
    EXPECT_TRUE(
        c.with_input([](const KernelInput &in) { return is_diagonal_and_convex(in.hessian, 2); }));
    EXPECT_EQ(c.judged(Report::kConvex, std::nullopt).false_word, "");
    Claim sparse = c;
    sparse.low_rank = {};
    EXPECT_EQ(sparse.judged(Report::kConvex, std::nullopt).false_word,
              "H is not diagonal without a negative entry");
}

TEST(ExactOptimal, ConvexByEntriesUsesTheNumberOfVariables) {
    Claim c{problem({}, {0.0}, {{-1.0, 1.0}}), {0.0}, {}, {0.0}, {kS}};
    c.low_rank = {1, 0, 1, {}, {}, {1.0}};
    EXPECT_EQ(c.judged(Report::kConvex, std::nullopt).false_word,
              "H is not diagonal without a negative entry");
    Claim sparse = c;
    sparse.low_rank = {};
    EXPECT_EQ(sparse.judged(Report::kConvex, std::nullopt).false_word, "");
}

TEST(ExactOptimal, ACertificateIsJudgedByItsOwnSentence) {
    Claim c{problem({{-1.0}}, {1.0}, {{0.0, 1.0}}), {0.0}, {}, {1.0}, {kN}};
    EXPECT_EQ(c.judged(Report::kCertified, List{}).false_word, "");
    c.q.cost[0] = c.z[0] = 0.0;
    EXPECT_EQ(c.judged(Report::kCertified, List{0}).false_word,
              "a reduced Hessian that is not positive definite");
}

TEST(ExactOptimal, StrictDefectUsesTheUncappedLimitToHoldALabel) {
    Claim c{problem({{-1.0}}, {0x1p-8}, {{0.0, 1.0}}), {0.0}, {}, {0x1p-8}, {kN}};
    c.tolerance = 0x1p-8;
    c.price_cap = {0x1p-12};
    // The slope 2^-8 is above the capped limit but below the uncapped one, so the label is free.
    EXPECT_EQ(c.weak(), List{0});
    const std::string flat = "a reduced Hessian that is not positive definite";
    EXPECT_EQ(c.judged(Report::kCertified, List{0}).false_word, flat);
    KernelResult r = c.result();
    EXPECT_EQ(c.with_input([&](const KernelInput &in) { return strict_defect(in, r); }), flat);
    c.q.h = {{1.0}};
    EXPECT_EQ(c.judged(Report::kCertified, List{0}).false_word, "");
    r = c.result();
    EXPECT_EQ(c.with_input([&](const KernelInput &in) { return strict_defect(in, r); }), "");
}

TEST(ExactOptimal, AnInfinitePriceCapIsNoCap) {
    Claim c{problem({}, {1.0}, {{0.0, 1.0}}), {1.0}, {}, {1.0}, {kN}};
    c.side = {kUp};
    const Claim open = c;
    c.price_cap = {kInf};
    // At the upper side the positive slope 1 is beyond the same limit with or without the cap.
    EXPECT_EQ(c.judged(Report::kConvex, std::nullopt).false_word,
              open.judged(Report::kConvex, std::nullopt).false_word);
    EXPECT_EQ(c.judged(Report::kConvex, std::nullopt).false_word,
              "beyond the limit of its column: variable 0");
}

// ---- the list -----------------------------------------------------------------------------------

// Nothing but x1 of four labels is weakly held: x0 is basic, x2 superbasic, the row strong.
TEST(ExactOptimal, TheListNamesEveryWeakLabelOnceAndNoOther) {
    const Claim c{problem({{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}}, {1.0, 0.0, 0.0},
                          {{-kInf, kInf}, {0.0, 1.0}, {-kInf, kInf}}, {{1.0, 0.0, 0.0}},
                          {{0.0, kInf}}),
                  {0.0, 0.0, 0.0},
                  {1.0},
                  {0.0, 0.0, 0.0},
                  {kB, kN, kS, kN}};
    EXPECT_EQ(c.weak(), List{1});
    EXPECT_EQ(c.judged(List{1}).false_word, "");
    EXPECT_EQ(c.judged(List{3, 1}).false_word, ""); // more than J, in any order
    EXPECT_EQ(c.judged(List{}).false_word, "weakly held and not in the list: label 1");
    EXPECT_EQ(c.judged(List{3}).false_word, "weakly held and not in the list: label 1");
    EXPECT_EQ(c.judged(List{1, 1}).false_word, "twice in the list: label 1");
    EXPECT_EQ(c.judged(List{1, 0}).false_word, "in the list and at no side: label 0");
    EXPECT_EQ(c.judged(List{1, 2}).false_word, "in the list and at no side: label 2");
    EXPECT_EQ(c.judged(List{1, 4}).false_word, "in the list and none: label 4");
    EXPECT_EQ(c.judged(List{1, -1}).false_word, "in the list and none: label -1");
}

TEST(ExactOptimal, ABoundIsWeakUpToTheLimitItself) {
    Claim c{problem({{-1.0}}, {0.0}, {{0.0, 1.0}}), {0.0}, {}, {0.0}, {kN}};
    const auto weak = [&](double slope) {
        c.q.cost[0] = c.z[0] = slope;
        return !c.weak().empty();
    };
    EXPECT_TRUE(weak(0.0));
    EXPECT_TRUE(weak(kLimit));
    EXPECT_FALSE(weak(above(kLimit)));
    EXPECT_TRUE(weak(-kLimit)); // the wrong sign
    // The upper side: x = 1, g = cost - 1.
    c.x = {1.0};
    c.side = {kUp};
    c.q.h = {{0.0}};
    EXPECT_FALSE(weak(-above(kLimit)));
    EXPECT_TRUE(weak(-kLimit));
    EXPECT_TRUE(weak(kLimit));
}

// The limit is that of the gradient, not of the price: g = 8 and the row leaves z of it.
TEST(ExactOptimal, TheLimitFollowsTheGradientOfTheColumn) {
    const auto weak = [](double z) {
        return Claim{
            problem({}, {1.0, 8.0}, {{-kInf, kInf}, {0.0, 1.0}}, {{1.0, 8.0 - z}}, {{0.0, kInf}}),
            {0.0, 0.0},
            {1.0},
            {0.0, z},
            {kB, kN, kN}}
            .weak();
    };
    EXPECT_EQ(weak(8.0 * kLimit), List{1});
    EXPECT_EQ(weak(8.0 * kLimit + 0x1p-50), List{}); // the next double that 8 - z can hold
}

TEST(ExactOptimal, ARowIsWeakIfItIsWeakInAColumnThatCanMove) {
    // x0 + e x1 >= 0 with the price y; x0 is basic, x1 superbasic.
    const auto with = [](double e, double y, double g0) {
        return Claim{problem({{0.0, 0.0}, {0.0, 1.0}}, {g0, e * y}, {{-kInf, kInf}, {-kInf, kInf}},
                             {{1.0, e}}, {{0.0, kInf}}),
                     {0.0, 0.0},
                     {y},
                     {0.0, 0.0},
                     {kB, kS, kN}};
    };
    EXPECT_EQ(with(1.0, 0.0, 0.0).weak(), List{2});
    EXPECT_EQ(with(1.0, kLimit, kLimit).weak(), List{2});
    EXPECT_EQ(with(1.0, above(kLimit), above(kLimit)).weak(), List{});
    // Every column has to be strong, and the entry counts with the price.
    const double much = 4.0 * kLimit;
    EXPECT_EQ(with(2.0, kLimit, kLimit).weak(), List{2}); // weak in x0
    EXPECT_EQ(with(0.25, much, much).weak(), List{2});    // weak in x1
    EXPECT_EQ(with(-0.25, much, much).weak(), List{2});
    EXPECT_EQ(with(above(0.25), much, much).weak(), List{});
    EXPECT_EQ(with(-above(0.25), much, much).weak(), List{});
    EXPECT_EQ(with(0.0, much, much).weak(), List{}); // no entry in x1
    // Weak in x0 alone, and x0 is fixed: by its bounds, by the radius, by a pair that crosses.
    Claim c{problem({{0.0, 0.0}, {0.0, -2.0}}, {0.0, 1.0}, {{1.0, 1.0}, {-1.0, 1.0}},
                    {{0x1p-32, 1.0}}, {{0x1p-32, kInf}}),
            {1.0, 0.0},
            {1.0},
            {-0x1p-32, 0.0},
            {kN, kB, kN}};
    EXPECT_EQ(c.weak(), List{});
    c.q.box[0] = {0.0, 2.0};
    c.x[0] = 0.0;
    c.q.sides[0] = {0.0, kInf};
    c.radius = 0.0;
    EXPECT_EQ(c.weak(), List{}); // x1 is fixed too: no column of the row can move
    c.radius = kInf;
    c.q.cost[0] = 0x1p-32;
    c.z[0] = 0.0;
    EXPECT_EQ(c.weak(), (List{0, 2}));
    c.q.box[0] = {0x1p-31, 0.0};
    c.x[0] = 0x1p-32;
    c.q.sides[0] = {0x1p-64, kInf};
    c.snapped = {{0, 0x1p-32, 0x1p-32, 0x1p-32}};
    EXPECT_EQ(c.weak(), List{});
    c.snapped[0].opened = true; // [0, 2^-31]
    c.x[0] = 0.0;
    c.q.sides[0] = {0.0, kInf};
    EXPECT_EQ(c.weak(), (List{0, 2}));
}

TEST(ExactOptimal, FixedLabelsAndVariablesInNoTermAreNotInTheList) {
    Claim c{problem({}, {1.0, 0.0}, {{-kInf, kInf}, {0.0, 1.0}}, {{1.0, 0.0}}, {{0.0, 0.0}}),
            {0.0, 0.0},
            {1.0},
            {0.0, 0.0},
            {kB, kN, kN}};
    for (const LabelState state : {kN, kT}) {
        c.state[1] = state;
        c.q.cost = {1.0, 0.0};
        EXPECT_EQ(c.weak(), List{});
        c.q.cost[1] = 0x1p-60;
        c.z[1] = state == kN ? 0x1p-60 : 0.0;
        EXPECT_EQ(c.weak(), List{1});
        c.z[1] = 0.0;
    }
    // A row with equal sides and the price 0; one whose sides cross, and the same one opened.
    c = {problem({}, {0.0}, {{-kInf, kInf}}, {{1.0}}, {{0.0, 0.0}}), {0.0}, {0.0}, {0.0}, {kB, kN}};
    EXPECT_EQ(c.weak(), List{});
    c.q.sides[0] = {0x1p-31, -0x1p-31};
    EXPECT_EQ(c.weak(), List{});
    c.snapped = {{1, 0.0, 0x1p-31, 0x1p-31, true}};
    EXPECT_EQ(c.weak(), List{1});
}

TEST(ExactOptimal, ATemporaryLabelIsAlwaysWeak) {
    const Claim c{problem({{1.0}}, {0.0}, {{-1.0, 1.0}}), {0.0}, {}, {0.0}, {kT}};
    EXPECT_EQ(c.weak(), List{0});
    EXPECT_EQ(c.judged(List{}).false_word, "weakly held and not in the list: label 0");
}

TEST(ExactOptimal, AWeakLabelInLowRankDataMustBeInTheList) {
    Claim c{problem({}, {0.0}, {{0.0, 1.0}}), {0.0}, {}, {0.0}, {kN}};
    c.low_rank = {1, 0, 1, {}, {}, {1.0}};
    EXPECT_EQ(c.judged(List{}).false_word, "weakly held and not in the list: label 0");
    Claim sparse = c;
    sparse.low_rank = {};
    const OptimalReading out = sparse.judged(List{});
    EXPECT_EQ(out.false_word, "");
    EXPECT_EQ(out.weak, List{});
}

// ---- misses -------------------------------------------------------------------------------------

TEST(ExactOptimal, ALowRankPartCanTakeAwayPositiveDefiniteness) {
    Claim c{problem({{1.0, 0.0}, {0.0, 1.0}}, {0.0, 0.0}, {{-1.0, 1.0}, {-1.0, 1.0}}),
            {0.0, 0.0},
            {},
            {0.0, 0.0},
            {kS, kS}};
    c.low_rank = {2, 0, 1, {}, {}, {1.0, 1.0}};
    EXPECT_EQ(c.judged(List{}).reduced, Reduced::kMiss);
    Claim sparse = c;
    sparse.low_rank = {};
    EXPECT_EQ(sparse.judged(List{}).reduced, Reduced::kPositiveDefinite);
}

TEST(ExactOptimal, ALowRankPartCanMakeAReducedHessianFlat) {
    Claim c{problem({{1.0}}, {0.0}, {{-1.0, 1.0}}), {0.0}, {}, {0.0}, {kS}};
    c.low_rank = {1, 0, 1, {}, {}, {1.0}};
    const OptimalReading out = c.judged(List{});
    EXPECT_EQ(out.reduced, Reduced::kMiss);
    EXPECT_EQ(out.lost_bits, std::nullopt);
    EXPECT_EQ(c.judged(Report::kCertified, List{}).false_word,
              "a reduced Hessian that is not positive definite");
    Claim sparse = c;
    sparse.low_rank = {};
    EXPECT_EQ(sparse.judged(List{}).reduced, Reduced::kPositiveDefinite);
}

TEST(ExactOptimal, AMissIsNoFalseWordAndSaysHowMuchCancels) {
    const auto free = [](Dense h) {
        const std::size_t n = h.size();
        return Claim{problem(std::move(h), Values(n),
                             std::vector<hven::known_answers::Sides>(n, {-1.0, 1.0})),
                     Values(n),
                     {},
                     Values(n),
                     std::vector<LabelState>(n, kS)}
            .judged(List{});
    };
    EXPECT_EQ(free({{1.0, 2.0}, {2.0, 5.0}}).reduced, Reduced::kPositiveDefinite);
    // Negative curvature among superbasic labels: alone, only together, and none at all.
    for (const Dense &h : {Dense{{1.0, 0.0}, {0.0, -1.0}}, Dense{{0.0, -1.0}, {-1.0, 0.0}}}) {
        const OptimalReading out = free(h);
        EXPECT_EQ(out.false_word, "");
        EXPECT_EQ(out.reduced, Reduced::kMiss);
        EXPECT_EQ(out.lost_bits, 0);
    }
    // (1, 1; 1, 1 - 2^-40): the terms are of the size 4 along (-1, 1).
    const OptimalReading close = free({{1.0, 1.0}, {1.0, 1.0 - 0x1p-40}});
    EXPECT_EQ(close.reduced, Reduced::kMiss);
    EXPECT_EQ(close.lost_bits, 41);
    const OptimalReading flat = free({{1.0, 1.0}, {1.0, 1.0}});
    EXPECT_EQ(flat.reduced, Reduced::kMiss);
    EXPECT_FALSE(flat.lost_bits.has_value());
    // With (0, 1; 1, 1) and three labels that show it only together: (1, 1, 1) has the value 3
    // - 3.6.
    EXPECT_EQ(free({{0.0, 1.0}, {1.0, 1.0}}).lost_bits, 1);
    EXPECT_EQ(free({{1.0, 1.0}, {1.0, 0.0}}).lost_bits, 1);
    const OptimalReading three = free({{1.0, -0.6, -0.6}, {-0.6, 1.0, -0.6}, {-0.6, -0.6, 1.0}});
    EXPECT_EQ(three.reduced, Reduced::kMiss);
    ASSERT_TRUE(three.lost_bits.has_value());
    EXPECT_LE(*three.lost_bits, 5);
    // The plainest direction is named, not the first one.
    EXPECT_EQ(free({{1.0, 1.0, 0.0}, {1.0, 1.0 - 0x1p-40, 0.0}, {0.0, 0.0, -1.0}}).lost_bits, 0);
    // What the programs that solve many problems call an error: fewer than 40 bits.
    using hven::kernel_sets::unexplained_miss;
    EXPECT_TRUE(unexplained_miss(three));
    EXPECT_TRUE(unexplained_miss(free({{1.0, 1.0}, {1.0, 1.0 - 0x1p-38}})));
    EXPECT_FALSE(unexplained_miss(free({{1.0, 1.0}, {1.0, 1.0 - 0x1p-39}})));
    EXPECT_FALSE(unexplained_miss(flat));
    EXPECT_FALSE(unexplained_miss(free({{1.0, 0.0}, {0.0, 1.0}})));
}

// x0 + 2 x1 >= 0 with x0 basic: x1 alone bends upwards, with x0 = -2 x1 it does not. With the row
// weak x0 follows its slack.
TEST(ExactOptimal, TheReducedHessianIsThatOfTheFreeLabelsAndTheList) {
    Claim c{problem({{-1.0, 0.0}, {0.0, 3.0}}, {1.0, 2.0}, {{-kInf, kInf}, {-kInf, kInf}},
                    {{1.0, 2.0}}, {{0.0, kInf}}),
            {0.0, 0.0},
            {1.0},
            {0.0, 0.0},
            {kB, kS, kN}};
    EXPECT_EQ(c.judged(List{}).reduced, Reduced::kMiss);
    c.q.h[1][1] = 5.0;
    EXPECT_EQ(c.judged(List{}).reduced, Reduced::kPositiveDefinite);
    EXPECT_EQ(c.judged(List{2}).reduced, Reduced::kMiss); // the kernel may name it, and loses by it
    c.q.cost = {0.0, 0.0};
    c.y = {0.0};
    EXPECT_EQ(c.judged(List{}).false_word, "weakly held and not in the list: label 2");
}

TEST(ExactOptimal, ASingularBasisAndALargeProblemAreCountedApart) {
    Claim c{problem({}, {0.0, 0.0}, {{-1.0, 1.0}, {-1.0, 1.0}}, {{1.0, 0x1p-40}, {2.0, 0x1p-39}},
                    {{0.0, 0.0}, {0.0, 0.0}}),
            {0.0, 0.0},
            {0.0, 0.0},
            {0.0, 0.0},
            {kB, kB, kN, kN}};
    EXPECT_EQ(c.judged(List{}).reduced, Reduced::kNoBasis);
    c.state = {kB, kN, kN, kN};
    c.q.box[1] = {0.0, 1.0};
    EXPECT_EQ(c.judged(List{1}).false_word, "not one basic label for each row");
    for (const std::size_t n : {std::size_t{64}, std::size_t{65}}) {
        Claim large{problem(Dense(n, Values(n)), Values(n),
                            std::vector<hven::known_answers::Sides>(n, {-1.0, 1.0})),
                    Values(n),
                    {},
                    Values(n),
                    std::vector<LabelState>(n, kS)};
        for (std::size_t j = 0; j < n; ++j) {
            large.q.h[j][j] = 1.0;
        }
        const Reduced expected = n == 64 ? Reduced::kPositiveDefinite : Reduced::kNotLooked;
        EXPECT_EQ(large.judged(List{}).reduced, expected);
        large.declared = true;
        const OptimalReading declared = large.judged(Report::kDeclared, List{});
        EXPECT_EQ(declared.false_word, "");
        EXPECT_EQ(declared.declared, n == 64 ? Declared::kSemidefinite : Declared::kNotLooked);
        // The same for the rows alone: every variable is basic in its own.
        large.q.a = large.q.h;
        large.q.sides.assign(n, {0.0, 0.0});
        large.y = Values(n);
        large.state.assign(n, kB);
        large.state.resize(2 * n, kN);
        EXPECT_EQ(large.judged(List{}).reduced, expected);
    }
    // In std::size_t the cube of 2^22 is 0.
    EXPECT_TRUE(hven::kernel_test::too_large(0.0, 0x1p22));
    EXPECT_TRUE(hven::kernel_test::too_large(0x1p22, 0.0));
}

// ---- points that must never be called optimal ---------------------------------------------------

struct Planted {
    const char *name;
    Claim claim;
    List weak; // J
};

// Each point passes every first-order test and is no minimizer.
std::vector<Planted> planted() {
    const Values zero{0.0, 0.0};
    std::vector<Planted> out;
    out.push_back(
        {"-x^2 on [0, 1]", {problem({{-2.0}}, {0.0}, {{0.0, 1.0}}), {0.0}, {}, {0.0}, {kN}}, {0}});
    out.push_back({"a label exactly on the limit",
                   {problem({{-2.0}}, {kLimit}, {{0.0, 1.0}}), {0.0}, {}, {kLimit}, {kN}},
                   {0}});
    out.push_back({"-x1 x2, where no label shows it alone",
                   {problem({{0.0, -1.0}, {-1.0, 0.0}}, zero, {{0.0, 1.0}, {0.0, 1.0}}),
                    zero,
                    {},
                    zero,
                    {kN, kN}},
                   {0, 1}});
    out.push_back({"a weak row",
                   {problem({{-2.0}}, {kLimit}, {{-1.0, 1.0}}, {{1.0}}, {{0.0, kInf}}),
                    {0.0},
                    {kLimit},
                    {0.0},
                    {kB, kN}},
                   {1}});
    out.push_back({"a row that is strong in a fixed variable only",
                   {problem({{0.0, 0.0}, {0.0, -2.0}}, zero, {{0.0, 0.0}, {-1.0, 1.0}},
                            {{1.0, 0x1p-32}}, {{0.0, kInf}}),
                    zero,
                    {1.0},
                    {-1.0, 0.0},
                    {kN, kB, kN}},
                   {2}});
    out.push_back({"negative curvature among free labels",
                   {problem({{1.0, 2.0}, {2.0, 1.0}}, zero, {{-1.0, 1.0}, {-1.0, 1.0}}),
                    zero,
                    {},
                    zero,
                    {kS, kS}},
                   {}});
    return out;
}

TEST(ExactOptimal, ThePlantedPointsAreNamed) {
    for (const Planted &p : planted()) {
        SCOPED_TRACE(p.name);
        EXPECT_EQ(p.claim.weak(), p.weak);
        // Every shorter list is a false word, and with the whole one hardly anything cancels.
        for (std::size_t k = 0; k < p.weak.size(); ++k) {
            List shorter = p.weak;
            shorter.erase(shorter.begin() + static_cast<std::ptrdiff_t>(k));
            EXPECT_EQ(p.claim.judged(shorter).false_word,
                      "weakly held and not in the list: label " + std::to_string(p.weak[k]));
        }
        const OptimalReading out = p.claim.judged(p.weak);
        EXPECT_EQ(out.false_word, "");
        EXPECT_EQ(out.reduced, Reduced::kMiss);
        ASSERT_TRUE(out.lost_bits.has_value());
        EXPECT_LE(*out.lost_bits, 2);
        EXPECT_NE(p.claim.judged(Report::kConvex, p.weak).false_word, "");
        EXPECT_NE(p.claim.judged(Report::kCertified, p.weak).false_word, "");
    }
}

// 178 x0^2 - x1^2 / 2 + p x0 at 0 in [-1, 1]^2, x0 + a x1 >= 0 with the price p, x0 basic. The row
// holds x0 with p, and x1 with a p only. Where that is within the limit, x1 can go to 1 at no slope
// that counts, and the objective falls by 1/2. Along the row x0 bends it upwards. The proof asks
// for a price that is not 0, and no more: `certified` passes its own check in both.
TEST(ExactOptimal, ARowHoldsInEveryColumnOrItIsWeak) {
    const auto with = [](double a, double p) {
        Claim c{problem({{356.0, 0.0}, {0.0, -1.0}}, {p, a * p}, {{-1.0, 1.0}, {-1.0, 1.0}},
                        {{1.0, a}}, {{0.0, kInf}}),
                {0.0, 0.0},
                {p},
                {0.0, 0.0},
                {kB, kS, kN}};
        c.tolerance = 1e-9;
        return c;
    };
    Claim weak = with(0.075, 1.2e-8);
    weak.q.cost[1] = 0.0; // the slope of x1 is -9e-10
    EXPECT_EQ(weak.weak(), List{2});
    EXPECT_EQ(weak.judged(List{}).false_word, "weakly held and not in the list: label 2");
    const OptimalReading out = weak.judged(List{2});
    EXPECT_EQ(out.false_word, "");
    EXPECT_EQ(out.reduced, Reduced::kMiss);
    ASSERT_TRUE(out.lost_bits.has_value());
    EXPECT_LE(*out.lost_bits, 2);
    EXPECT_EQ(weak.judged(Report::kCertified, List{2}).false_word, "");
    // The twin: 1.8e-8 of the price reach x1.
    const Claim strong = with(0.075, 2.4e-7);
    EXPECT_EQ(strong.weak(), List{});
    EXPECT_EQ(strong.judged(List{}).false_word, "");
    EXPECT_EQ(strong.judged(List{}).reduced, Reduced::kPositiveDefinite);
    EXPECT_EQ(strong.judged(Report::kCertified, List{}).false_word, "");
}

KernelResult solve(const Claim &c, const KernelOptions &options) {
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.x = c.x;
    start.labels.state = c.state;
    start.labels.side = c.sides();
    return c.with_input([&](const KernelInput &in) { return minimize(in, start, options); });
}

TEST(ExactOptimal, PriceCapLimitsTheSlopeButNotTheWeakSide) {
    Claim c{
        problem({}, {-1e4, -9999.999995}, {{0.0, 1.0}, {-kInf, kInf}}, {{1.0, 1.0}}, {{0.0, 0.0}}),
        {0.0, 0.0},
        {},
        {0.0, 0.0},
        {kN, kB, kN}};
    c.tolerance = 1e-9;
    c.low_rank = {2, 1, 0, {1.0, 0.0}, {1.0}, {}};
    const KernelResult r = solve(c, {});
    ASSERT_EQ(r.status, KernelStatus::kOptimal);
    ASSERT_EQ(r.x, c.x);
    ASSERT_TRUE(r.finished.has_value());
    const auto judge = [&](const Claim &input) {
        return input.with_input([&](const KernelInput &in) {
            return judge_optimal(in, r, r.finished->report, &r.finished->weakly_held);
        });
    };
    // w0 = -5e-6: the open slope limit is 1e-4, and the capped one is 1e-6.
    const OptimalReading open = judge(c);
    EXPECT_EQ(open.false_word, "");
    EXPECT_EQ(open.weak, List{0});
    Claim capped = c;
    capped.price_cap = {1e-7, 1e-7};
    const OptimalReading closed = judge(capped);
    EXPECT_EQ(closed.false_word, "beyond the limit of its column: variable 0");
    EXPECT_EQ(closed.weak, List{0});
}

// The kernel, started at the point: it may leave it or say less, but not call it optimal. Without
// leave_points it has to stay and cannot save the word by a step.
TEST(ExactOptimal, TheKernelDoesNotCallThePlantedPointsOptimal) {
    for (const Planted &p : planted()) {
        for (const bool leave : {true, false}) {
            SCOPED_TRACE(p.name);
            SCOPED_TRACE(leave);
            KernelOptions options;
            options.leave_points = leave;
            const KernelResult r = solve(p.claim, options);
            EXPECT_FALSE(r.status == KernelStatus::kOptimal && r.x == p.claim.x);
            if (!leave) {
                EXPECT_EQ(r.x, p.claim.x);
                EXPECT_EQ(r.status, KernelStatus::kInexact);
                EXPECT_EQ(r.reason, KernelReason::kSecondOrderUnverified);
            }
        }
    }
}

// Both halves of a crossing pair are rounded: of 5 u and u, u the smallest double, the kernel takes
// 2 u and not 3 u.
TEST(ExactOptimal, TheMidpointIsThatOfTheKernel) {
    constexpr double kUnit = 0x1p-1074;
    Claim c{problem({}, {0.0}, {{5.0 * kUnit, kUnit}}), {2.0 * kUnit}, {}, {0.0}, {kN}};
    EXPECT_EQ(solve(c, {}).x, c.x);
    EXPECT_EQ(c.judged(Report::kConvex, std::nullopt).false_word, "");
    c.x = {3.0 * kUnit};
    EXPECT_EQ(c.judged(Report::kConvex, std::nullopt).false_word, "outside its box: variable 0");
}

// With the certificate and without it, and allowed to leave the point or not.
template <class F> void with_each_option(F &&f) {
    for (const bool leave : {true, false}) {
        for (const bool certify : {false, true}) {
            SCOPED_TRACE(leave);
            SCOPED_TRACE(certify);
            KernelOptions options;
            options.leave_points = leave;
            options.certify_second_order = certify;
            f(options);
        }
    }
}
// The point of the claim is a saddle, and none of the four calls it optimal or certified. One that
// leaves it can be right about another point.
void expect_not_optimal(const Claim &c) {
    const OptimalReading there = c.judged(c.weak());
    EXPECT_EQ(there.false_word, "");
    EXPECT_EQ(there.reduced, Reduced::kMiss);
    with_each_option([&](const KernelOptions &options) {
        const KernelResult r = solve(c, options);
        ASSERT_TRUE(r.finished.has_value());
        if (r.x == c.x || r.status != KernelStatus::kOptimal) {
            EXPECT_NE(r.status, KernelStatus::kOptimal);
            EXPECT_EQ(r.finished->report, Report::kUnverified);
            return;
        }
        const OptimalReading end = c.with_input([&](const KernelInput &in) {
            return judge_optimal(in, r, r.finished->report, &r.finished->weakly_held);
        });
        EXPECT_EQ(end.false_word, "");
        EXPECT_NE(end.reduced, Reduced::kMiss);
    });
}

// PERMANENT, this one and the next three. H = diag(2^56, -3, -2^56, 1, 0), and x4 is each of the
// others: along (1, 1, 1, 1, 1) the curvature is -2, and in double it is +1. In the first problem
// x4 is weak at its bound, in the second it is free in [-1, 1].
TEST(ExactOptimal, ACurvatureThatIsLostInRoundingIsNotCalledOptimal) {
    for (const bool free : {false, true}) {
        SCOPED_TRACE(free);
        Claim c{problem({{0x1p56, 0.0, 0.0, 0.0, 0.0},
                         {0.0, -3.0, 0.0, 0.0, 0.0},
                         {0.0, 0.0, -0x1p56, 0.0, 0.0},
                         {0.0, 0.0, 0.0, 1.0, 0.0},
                         {0.0, 0.0, 0.0, 0.0, 0.0}},
                        Values(5),
                        {{-kInf, kInf},
                         {-kInf, kInf},
                         {-kInf, kInf},
                         {-kInf, kInf},
                         {free ? -1.0 : 0.0, 1.0}},
                        {{1.0, 0.0, 0.0, 0.0, -1.0},
                         {0.0, 1.0, 0.0, 0.0, -1.0},
                         {0.0, 0.0, 1.0, 0.0, -1.0},
                         {0.0, 0.0, 0.0, 1.0, -1.0}},
                        std::vector<hven::known_answers::Sides>(4, {0.0, 0.0})),
                Values(5),
                Values(4),
                Values(5),
                {kB, kB, kB, kB, free ? kS : kN, kN, kN, kN, kN}};
        const List weak = free ? List{} : List{4};
        EXPECT_EQ(c.weak(), weak);
        const OptimalReading out = c.judged(weak);
        EXPECT_EQ(out.false_word, "");
        EXPECT_EQ(out.reduced, Reduced::kMiss);
        EXPECT_EQ(out.lost_bits, 56);
        EXPECT_EQ(c.judged(Report::kCertified, weak).false_word,
                  "a reduced Hessian that is not positive definite");
        EXPECT_EQ(c.judged(Report::kDeclared, weak).false_word, "nothing was declared");
        EXPECT_NE(c.judged(Report::kConvex, weak).false_word, "");
        expect_not_optimal(c);
    }
}

// The basis [281 130; 149 d] has the determinant 1.1e-8, a condition of about 1e10. With w
// superbasic x moves by (0, 5, 1) exactly, and the curvature is H(w, w) = -1e-7; the solve with the
// basis has an error in x0 that is ten times as large.
TEST(ExactOptimal, ACurvatureBelowTheRoundingOfASmallBasisIsNotCalledOptimal) {
    const double d = 68.932384312152863;
    Claim c{problem({{0.0, 0.0, -1.0}, {0.0, 0.0, 0.0}, {-1.0, 0.0, -1e-7}}, Values(3),
                    {{-10.0, 10.0}, {-10.0, 10.0}, {-1.0, 1.0}},
                    {{281.0, 130.0, -650.0}, {149.0, d, -5.0 * d}}, {{0.0, 0.0}, {0.0, 0.0}}),
            Values(3),
            Values(2),
            Values(3),
            {kB, kB, kS, kN, kN}};
    expect_not_optimal(c);
}

// No pivot of the basis is small and its condition is 2e16. The curvature along the only direction
// is -1/64, with w at 0 and in [-1, 1]. A solve may leave the point; then its end is right.
TEST(ExactOptimal, ASaddleOnAnUnstableChainIsNotCalledOptimal) {
    constexpr std::size_t kRows = 34;
    for (unsigned seed = 1; seed <= 12; ++seed) {
        for (const double sign : {1.0, -1.0}) {
            SCOPED_TRACE(seed);
            SCOPED_TRACE(sign);
            const hven::kernel_test::UnstableChain chain(kRows, seed, sign, 0x1p-6);
            std::vector<hven::known_answers::Sides> box(kRows + 1, {-10.0, 10.0});
            box.back() = {-1.0, 1.0};
            Claim c{problem(chain.h, Values(kRows + 1), box, chain.a,
                            std::vector<hven::known_answers::Sides>(kRows, {0.0, 0.0})),
                    Values(kRows + 1), Values(kRows), Values(kRows + 1),
                    std::vector<LabelState>(2 * kRows + 1, kN)};
            std::fill_n(c.state.begin(), kRows, kB);
            c.state[kRows] = kS;
            expect_not_optimal(c);
        }
    }
}

// (x1 - 2 x2)^2 / 16 on the row 9 x0 - 5 x1 + x2 = 40: at the end there is a direction along which
// the curvature is exactly 0, and in double a pivot of a rounding. The point is a minimizer, but no
// strict one, and that is what the word would say.
TEST(ExactOptimal, AFlatDirectionIsNotCalledOptimal) {
    const Claim c{problem({{0.0, 0.0, 0.0}, {0.0, 0.125, -0.25}, {0.0, -0.25, 0.5}},
                          {22.0, -11.0, 0.0}, {{0.0, kInf}, {-kInf, kInf}, {0.0, kInf}},
                          {{5.0, -3.0, 1.0}, {9.0, -5.0, 1.0}}, {{15.0, 24.0}, {40.0, 40.0}}),
                  {},
                  {},
                  {},
                  {}};
    with_each_option([&](const KernelOptions &options) {
        const KernelResult r = c.with_input(
            [&](const KernelInput &in) { return minimize(in, KernelStart{}, options); });
        ASSERT_TRUE(r.finished.has_value());
        const OptimalReading end = c.with_input([&](const KernelInput &in) {
            return judge_optimal(in, r, Report::kIndicated, &r.finished->weakly_held);
        });
        EXPECT_EQ(end.false_word, "");
        EXPECT_EQ(end.reduced, Reduced::kMiss);
        EXPECT_NE(r.status, KernelStatus::kOptimal);
        EXPECT_EQ(r.finished->report, Report::kUnverified);
    });
}

} // namespace
