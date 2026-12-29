// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// Which labels the first factor takes: by hand on small problems, and against the same choice from
// the whole matrix on random ones.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/reduced_start.h>

#include "qp/support/reduced_run_test_support.h"

namespace {

using namespace hven::reduced_run_test;
using hven::basis_test::Draw;
using hven::basis_test::Scene;
using hven::detail::basis::BasisLayer;
using hven::detail::basis::LayerEvent;
using hven::detail::cert::CheckedHessian;
using hven::detail::cert::PartialCholesky;
using hven::detail::cert::ReducedFactor;
using Labels = std::vector<Index>;
using Stop = PartialCholesky::Stop;
using S = hven::detail::basis::LabelState;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

class ReducedStartTest : public ::testing::Test {
  protected:
    void SetUp() override {
        if (!hven::detail::cert::FpEnvGuard::supported()) {
            GTEST_SKIP() << "no guard for this environment";
        }
    }
};

Labels labels(const ReducedFactor &f) { return {f.labels().begin(), f.labels().end()}; }

// For problems without rows: any use of it ends the test.
class Never final : public BasisSolver {
  public:
    std::span<const Index> labels() const override { throw std::logic_error("labels"); }
    BasisSigma sigma() const override { throw std::logic_error("sigma"); }
    Answer solve(std::span<const double> /*rhs*/, std::span<double> /*x*/) override {
        throw std::logic_error("solve");
    }
    Answer solve_transpose(std::span<const double> /*c*/, std::span<double> /*y*/) override {
        throw std::logic_error("solve_transpose");
    }
};

// Free variables without a row, all of them candidates.
ReducedStart start_free(const Dense &h, ReducedFactor &factor) {
    Labels all(h.size());
    for (std::size_t j = 0; j < all.size(); ++j) {
        all[j] = static_cast<Index>(j);
    }
    const Labels starts(h.size() + 1, 0);
    Never solver;
    const Hessian stored(h);
    const CheckedHessian checked(stored.view());
    return start_reduced_factor({0, starts, {}, {}}, checked, all, solver, factor);
}

// 100 u = 2^-46.4 is the limit beside an entry of 1.
TEST_F(ReducedStartTest, WhereItStops) {
    const auto two = [](double first, double second) {
        ReducedFactor factor(2);
        const ReducedStart s = start_free({{first, 0.0}, {0.0, second}}, factor);
        EXPECT_EQ(s.reason, ReducedReason::kNone);
        EXPECT_TRUE(factor.stands());
        return std::pair{labels(factor), s.stop};
    };
    EXPECT_EQ(two(1.0, 0x1p-40), (std::pair{Labels{0, 1}, Stop::kNoCandidate}));
    EXPECT_EQ(two(1.0, 0x1p-50), (std::pair{Labels{0, 1}, Stop::kNoCandidate})); // its own entry
    EXPECT_EQ(two(0x1p-50, 1.0), (std::pair{Labels{1, 0}, Stop::kNoCandidate}));
    EXPECT_EQ(two(0x1p-50, 0x1p-50), (std::pair{Labels{0, 1}, Stop::kNoCandidate}));
    EXPECT_EQ(two(-1.0, -1.0), (std::pair{Labels{}, Stop::kPivot}));
    EXPECT_EQ(two(-1.0, 2.0), (std::pair{Labels{1}, Stop::kPivot}));
}

// (2, 1; 1, 2) and a variable whose column is the sum of the other two.
TEST_F(ReducedStartTest, WhatIsLeftOfAPivotCounts) {
    ReducedFactor factor(3);
    const ReducedStart s = start_free({{2.0, 1.0, 3.0}, {1.0, 2.0, 3.0}, {3.0, 3.0, 6.0}}, factor);
    EXPECT_EQ(s.stop, Stop::kPivot);
    EXPECT_EQ(labels(factor), (Labels{2, 0})); // the pivots 6, 1/2, 1/2, and then 0
    EXPECT_EQ(s.columns, 5);
}

TEST_F(ReducedStartTest, RoomForFewer) {
    for (const Index room : {0, 1, 2}) {
        ReducedFactor factor(room);
        const ReducedStart s =
            start_free({{1.0, 0.0, 0.0}, {0.0, 4.0, 0.0}, {0.0, 0.0, 9.0}}, factor);
        EXPECT_EQ(s.stop, Stop::kLimit);
        EXPECT_EQ(labels(factor), (std::vector<Labels>{{}, {2}, {2, 1}}[at(room)]));
        EXPECT_EQ(s.columns, 3 + room);
    }
}

// Then no solve is made. An older factor goes in every case.
TEST_F(ReducedStartTest, WithoutAnEntryOfHOrWithoutACandidate) {
    ReducedFactor factor(2);
    ASSERT_TRUE(factor.append(7, Values{1.0}));
    ReducedStart s = start_free({{0.0, 0.0}, {0.0, 0.0}}, factor);
    EXPECT_EQ(s.reason, ReducedReason::kNone);
    EXPECT_EQ(s.stop, Stop::kPivot);
    EXPECT_EQ(s.columns, 0);
    EXPECT_EQ(factor.size(), 0);
    ASSERT_TRUE(factor.append(7, Values{1.0}));
    s = start_free({}, factor);
    EXPECT_EQ(s.stop, Stop::kNoCandidate);
    EXPECT_EQ(factor.size(), 0);
    EXPECT_TRUE(factor.stands());
}

// ---- with a basis ------------------------------------------------------------------------------

// The row x0 + x1 + x2 + x3 with x0 basic, H = diag(1, 4, 9, 4), so that
// M = diag(4, 9, 4) + 1 in every entry. The slack is label 4.
struct OneRow {
    Scene t{Problem::from_rows({{1.0, 1.0, 1.0, 1.0}})};
    Hessian h{
        {{1.0, 0.0, 0.0, 0.0}, {0.0, 4.0, 0.0, 0.0}, {0.0, 0.0, 9.0, 0.0}, {0.0, 0.0, 0.0, 4.0}}};
    BasisLayer layer;
    std::optional<LayerSolver> solver;
    OneRow() {
        std::vector<S> seed(5, S::kNonbasic);
        seed[0] = S::kBasic;
        EXPECT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
        solver.emplace(layer, t.point());
    }
    ReducedStart start(const Labels &candidates, BasisSolver &by, ReducedFactor &factor) const {
        const CheckedHessian checked(h.view());
        return start_reduced_factor({t.p.m, t.p.start, t.p.row, t.p.value}, checked, candidates, by,
                                    factor);
    }
};

// The second of three candidates has a direction that is not finite: the others are taken, the
// first of the equal pivots first.
TEST_F(ReducedStartTest, ACandidateThatIsNotFinite) {
    for (const double bad : {kNaN, kInf}) {
        OneRow c;
        Hooked solver(*c.solver,
                      [&](int call, std::span<double> x) -> std::optional<BasisSolver::Answer> {
                          x[0] = call == 1 ? bad : x[0];
                          return std::nullopt;
                      });
        ReducedFactor factor(3);
        const ReducedStart s = c.start({1, 2, 3}, solver, factor);
        EXPECT_EQ(s.reason, ReducedReason::kNone);
        EXPECT_EQ(s.stop, Stop::kNoCandidate);
        EXPECT_EQ(labels(factor), (Labels{1, 3}));
    }
    // The same for the columns: the direction of label 2 when it is formed the second time, and the
    // solution of its solve with B'; and the direction of label 1 after label 2 was taken.
    for (const int when : {3, 4, 5}) {
        SCOPED_TRACE(when);
        OneRow c;
        int calls = 0;
        Hooked solver(*c.solver,
                      [&](int call, std::span<double> x) -> std::optional<BasisSolver::Answer> {
                          x[0] = call == when ? kNaN : x[0];
                          calls = call + 1;
                          return std::nullopt;
                      });
        ReducedFactor factor(3);
        const ReducedStart s = c.start({1, 2, 3}, solver, factor);
        EXPECT_EQ(s.reason, ReducedReason::kNone);
        EXPECT_EQ(labels(factor), when == 5 ? (Labels{2, 3}) : (Labels{1, 3}));
        EXPECT_EQ(calls, when == 4 ? 9 : 8); // no solve with B' for a direction that is not finite
    }
}

TEST_F(ReducedStartTest, ASolveWithoutASolution) {
    using A = BasisSolver::Answer;
    for (const auto &[answer, reason] :
         {std::pair{A::kFailed, ReducedReason::kSolveFailed},
          std::pair{A::kBasisChanged, ReducedReason::kBasisChanged}}) {
        const A given = answer;
        for (int when = 0; when < 7; ++when) { // two candidates, and two solves for each one taken
            SCOPED_TRACE(when);
            OneRow c;
            Hooked solver(*c.solver, [&](int call, std::span<double>) {
                return call == when ? std::optional(given) : std::nullopt;
            });
            ReducedFactor factor(3);
            ASSERT_TRUE(factor.append(1, Values{1.0}));
            const ReducedStart s = c.start({1, 2}, solver, factor);
            if (when == 6) {
                EXPECT_EQ(s.reason, ReducedReason::kNone);
                EXPECT_EQ(labels(factor), (Labels{2, 1}));
                EXPECT_EQ(s.columns, 4);
                continue;
            }
            EXPECT_EQ(s.reason, reason);
            EXPECT_EQ(s.label, when == 0 || when > 3 ? 1 : 2);
            EXPECT_EQ(labels(factor), Labels{1}); // what it was
            EXPECT_EQ(factor.entry(0, 0), 1.0);
        }
    }
}

// The row x0 - 2 x1 with x0 basic and H = diag(1, 1): z = (2, 1), the pivot is 5, and the error
// that is estimated for it is 10 u condition (1 + 1) 2^2.
TEST_F(ReducedStartTest, AnEntryWithinItsEstimatedErrorIsNotTaken) {
    const Scene t{Problem::from_rows({{1.0, -2.0}})};
    BasisLayer layer;
    ASSERT_EQ(layer
                  .start(t.p.view(), t.box(), std::vector<S>{S::kBasic, S::kNonbasic, S::kNonbasic},
                         t.point())
                  .event,
              LayerEvent::kDone);
    LayerSolver solver(layer, t.point());
    const Hessian h({{1.0, 0.0}, {0.0, 1.0}});
    const CheckedHessian checked(h.view());
    const double limit = 5.0 / (80.0 * 0x1p-53);
    for (const auto &[condition, taken] : {std::pair{std::optional<double>{}, true},
                                           {1.0, true},
                                           {0.999 * limit, true},
                                           {1.001 * limit, false},
                                           {kInf, false},
                                           {kNaN, false}}) {
        SCOPED_TRACE(condition.value_or(-1.0));
        ReducedFactor factor(1);
        const ReducedStart s = start_reduced_factor({t.p.m, t.p.start, t.p.row, t.p.value}, checked,
                                                    Labels{1}, solver, factor, nullptr, condition);
        EXPECT_EQ(s.reason, ReducedReason::kNone);
        EXPECT_EQ(s.stop, taken ? Stop::kNoCandidate : Stop::kPivot);
        EXPECT_EQ(factor.size(), taken ? 1 : 0);
    }
}

TEST_F(ReducedStartTest, WrongInputIsRefused) {
    OneRow c;
    ReducedFactor factor(3);
    const auto refused = [&](const Labels &candidates) {
        EXPECT_THROW((void)c.start(candidates, *c.solver, factor), std::invalid_argument);
    };
    refused({2, 1});
    refused({1, 1});
    refused({0});
    refused({-1});
    refused({5});
    const Hessian small({{1.0}});
    EXPECT_THROW((void)start_reduced_factor({c.t.p.m, c.t.p.start, c.t.p.row, c.t.p.value},
                                            CheckedHessian(small.view()), Labels{1}, *c.solver,
                                            factor),
                 std::invalid_argument);
}

// ---- against the whole matrix ------------------------------------------------------------------

TEST_F(ReducedStartTest, RandomProblems) {
    Draw draw(165);
    int fewer = 0;
    for (int round = 0; round < 300; ++round) {
        SCOPED_TRACE(round);
        const Index m = 1 + draw.below(3);
        const Index n = m + 2 + draw.below(4);
        Dense rows(at(m), Values(at(n)));
        for (Index i = 0; i < m; ++i) {
            for (Index j = 0; j < n; ++j) {
                rows[at(i)][at(j)] = static_cast<double>(draw.below(5) - 2) + (i == j ? 9.0 : 0.0);
            }
        }
        const Scene t(Problem::from_rows(rows));
        std::vector<S> seed(at(n + m), S::kNonbasic);
        std::fill_n(seed.begin(), m, S::kBasic);
        BasisLayer layer;
        ASSERT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
        LayerSolver solver(layer, t.point());
        Labels candidates;
        for (Index l = m; l < n + m; ++l) {
            if (draw.below(4) != 0) {
                candidates.push_back(l);
            }
        }
        const Dense dense = random_hessian(draw, at(n)); // definite, singular or neither
        const Hessian h(dense);
        const CheckedHessian checked(h.view());
        const hven::detail::cert::SparseColumns a{t.p.m, t.p.start, t.p.row, t.p.value};
        const Index room = 1 + draw.below(6);
        ReducedFactor factor(room);
        const ReducedStart s = start_reduced_factor(a, checked, candidates, solver, factor);
        ASSERT_EQ(s.reason, ReducedReason::kNone);
        ASSERT_TRUE(factor.stands());

        const std::size_t k = candidates.size();
        const ReducedRun run = run_reduced_hessian(a, checked, candidates, solver);
        const Values matrix = stored_matrix(run.in_units);
        Values diagonal(k);
        for (std::size_t j = 0; j < k; ++j) {
            diagonal[j] = matrix[j * (k + 1)];
        }
        PartialCholesky choice(diagonal, room);
        while (choice.next() >= 0) {
            const std::size_t c = at(choice.next());
            (void)choice.take(std::span<const double>(matrix).subspan(c * k, k));
        }
        ReducedFactor whole(room);
        whole.start(choice, candidates);
        // A pivot that is 0 but for rounding can fall on either side of the limit, and so can the
        // order of two that are equal. What both have taken by then is the same.
        Labels in_order = labels(factor);
        Labels expected = labels(whole);
        if (in_order == expected) {
            EXPECT_EQ(s.stop, choice.stop());
            for (Index j = 0; j < factor.size(); ++j) {
                for (Index i = 0; i <= j; ++i) {
                    EXPECT_NEAR(factor.entry(i, j), whole.entry(i, j), 1e-9);
                }
            }
        } else {
            ++fewer;
        }
        EXPECT_EQ(s.columns, h.values.empty() ? 0 : static_cast<Index>(k) + factor.size());
    }
    EXPECT_LE(fewer, 15);
}

// A low-rank part alone makes H have an entry, and the start forms the same factor as its full
// matrix.
TEST_F(ReducedStartTest, ALowRankPartCountsAsAnEntry) {
    const Labels starts(3, 0);
    const Hessian sparse(Dense{{0.0, 0.0}, {0.0, 0.0}});
    hven::detail::cert::SymCsrView view = sparse.view();
    const std::array<double, 4> u{1.0, 0.0, 0.0, 1.0};
    const std::array<double, 2> theta{1.0, 1.0};
    view.low_rank = {2, 2, 0, u.data(), theta.data(), nullptr};
    const CheckedHessian checked(view);
    ReducedFactor factor(2);
    Never solver;
    const ReducedStart low =
        start_reduced_factor({0, starts, {}, {}}, checked, Labels{0, 1}, solver, factor);
    EXPECT_EQ(low.reason, ReducedReason::kNone);
    EXPECT_EQ(low.stop, Stop::kNoCandidate);
    EXPECT_EQ(labels(factor), (Labels{0, 1}));
    EXPECT_GT(low.columns, 0);

    const Hessian full(Dense{{1.0, 0.0}, {0.0, 1.0}});
    const CheckedHessian checked_full(full.view());
    ReducedFactor whole(2);
    const ReducedStart same =
        start_reduced_factor({0, starts, {}, {}}, checked_full, Labels{0, 1}, solver, whole);
    EXPECT_EQ(same.reason, low.reason);
    EXPECT_EQ(same.stop, low.stop);
    EXPECT_EQ(same.columns, low.columns);
    EXPECT_EQ(labels(whole), labels(factor));
}

// The low-rank part adds to the estimated error of a diagonal entry. u theta u' - v v' is 0 here,
// but its magnitudes make the estimate exceed the pivot; without it the sparse part alone stays
// below the pivot and the label is taken.
TEST_F(ReducedStartTest, ALowRankPartCountsInTheEstimatedError) {
    const Hessian sparse(Dense{{1.0}});
    const std::array<double, 1> u{1.0};
    const std::array<double, 1> theta{1.0};
    const std::array<double, 1> v{1.0};
    hven::detail::cert::SymCsrView with_low = sparse.view();
    with_low.low_rank = {1, 1, 1, u.data(), theta.data(), v.data()};
    const double condition = 1.0 / (12.0 * 0x1p-53);
    const Labels starts(2, 0);
    Never solver;

    ReducedFactor low_factor(1);
    const ReducedStart low =
        start_reduced_factor({0, starts, {}, {}}, CheckedHessian(with_low), Labels{0}, solver,
                             low_factor, nullptr, condition);
    EXPECT_EQ(low.reason, ReducedReason::kNone);
    EXPECT_EQ(low.stop, Stop::kPivot);
    EXPECT_EQ(low_factor.size(), 0);

    ReducedFactor sparse_factor(1);
    const ReducedStart plain =
        start_reduced_factor({0, starts, {}, {}}, CheckedHessian(sparse.view()), Labels{0}, solver,
                             sparse_factor, nullptr, condition);
    EXPECT_EQ(plain.reason, ReducedReason::kNone);
    EXPECT_EQ(plain.stop, Stop::kNoCandidate);
    EXPECT_EQ(sparse_factor.size(), 1);
}

} // namespace
