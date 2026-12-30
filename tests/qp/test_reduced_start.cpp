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

#include <hven/detail/linear/dense_cholesky.h>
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

// The ordinary dense solve of m u = b, by Gaussian elimination with partial pivoting.
Values solve_dense(Dense m, Values b) {
    const std::size_t n = m.size();
    for (std::size_t k = 0; k < n; ++k) {
        std::size_t p = k;
        for (std::size_t i = k + 1; i < n; ++i) {
            if (std::abs(m[i][k]) > std::abs(m[p][k])) {
                p = i;
            }
        }
        std::swap(m[k], m[p]);
        std::swap(b[k], b[p]);
        for (std::size_t i = k + 1; i < n; ++i) {
            const double f = m[i][k] / m[k][k];
            for (std::size_t j = k; j < n; ++j) {
                m[i][j] -= f * m[k][j];
            }
            b[i] -= f * b[k];
        }
    }
    for (std::size_t k = n; k-- > 0;) {
        for (std::size_t j = k + 1; j < n; ++j) {
            b[k] -= m[k][j] * b[j];
        }
        b[k] /= m[k][k];
    }
    return b;
}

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

// The labels a start may take: 13'500'000 / candidates, where that is less than the room.
TEST_F(ReducedStartTest, TheLimitOfTheStart) {
    EXPECT_EQ(hven::detail::kernel::start_limit(3000, 1), 3000);
    EXPECT_EQ(hven::detail::kernel::start_limit(3000, 4500), 3000);
    EXPECT_EQ(hven::detail::kernel::start_limit(3000, 6000), 2250);
    EXPECT_EQ(hven::detail::kernel::start_limit(3000, 20000), 675);
    EXPECT_EQ(hven::detail::kernel::start_limit(2, 5), 2);
    EXPECT_EQ(hven::detail::kernel::start_limit(0, 5), 0);
    EXPECT_EQ(hven::detail::kernel::start_limit(3000, 0), 3000);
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

// The reduced Hessian whole, from its Cholesky factor, and by the choice of labels: the same
// numbers.
TEST_F(ReducedStartTest, StartWholeAfterTheCholesky) {
    Draw draw(20261229);
    for (const Index n : {5, 40, 150}) {
        SCOPED_TRACE(n);
        const std::size_t un = at(n);
        Dense g(un, Values(un));
        for (Values &row : g) {
            for (double &v : row) {
                v = static_cast<double>(draw.below(7) - 3) * 0.25;
            }
        }
        hven::Mat m = hven::Mat::Zero(n, n);
        for (Index j = 0; j < n; ++j) {
            for (Index i = 0; i < n; ++i) {
                double s = i == j ? 1.0 : 0.0;
                for (std::size_t k = 0; k < un; ++k) {
                    s += g[k][at(i)] * g[k][at(j)];
                }
                m(i, j) = s;
            }
        }
        hven::Mat chol = m;
        ASSERT_EQ(hven::linear::dense_cholesky(chol, 0), 0);
        Values diagonal(un);
        Labels all(un);
        for (std::size_t j = 0; j < un; ++j) {
            diagonal[j] = m(at(j), at(j));
            all[j] = static_cast<Index>(j);
        }
        const Values r(chol.data(), chol.data() + un * un);
        ReducedFactor whole(n);
        ASSERT_TRUE(whole.start_whole(r, diagonal, all));
        const Values flat(m.data(), m.data() + un * un);
        PartialCholesky p(diagonal, n);
        while (p.next() >= 0) {
            const std::size_t c = at(p.next());
            (void)p.take(std::span<const double>(flat).subspan(c * un, un));
        }
        ASSERT_EQ(p.stop(), Stop::kNoCandidate);
        ReducedFactor today(n);
        today.start(p, all);
        const auto check = [&](const ReducedFactor &f) {
            const Labels labs(f.labels().begin(), f.labels().end());
            double worst = 0.0;
            for (Index j = 0; j < f.size(); ++j) {
                for (Index i = 0; i <= j; ++i) {
                    double sum = 0.0;
                    for (Index t = 0; t <= i; ++t) {
                        sum += f.entry(t, i) * f.entry(t, j);
                    }
                    const double mij = m(labs[at(i)], labs[at(j)]);
                    const double scale =
                        std::sqrt(m(labs[at(i)], labs[at(i)]) * m(labs[at(j)], labs[at(j)]));
                    worst = std::max(worst, std::abs(sum - mij) / scale);
                }
            }
            EXPECT_LE(worst, 1e-12);
        };
        check(whole);
        check(today);
        Values b(un);
        for (double &v : b) {
            v = static_cast<double>(draw.below(9) - 4);
        }
        Values u_whole = b;
        whole.solve(u_whole);
        Values u_today(un);
        {
            Values rhs(un);
            const Labels labs(today.labels().begin(), today.labels().end());
            for (std::size_t k = 0; k < un; ++k) {
                rhs[k] = b[at(labs[k])];
            }
            today.solve(rhs);
            for (std::size_t k = 0; k < un; ++k) {
                u_today[at(labs[k])] = rhs[k];
            }
        }
        for (std::size_t k = 0; k < un; ++k) {
            EXPECT_NEAR(u_whole[k], u_today[k], 1e-9);
        }
    }
}

// A reduced Hessian that is not diagonal and has distinct labels: the whole factor gives it back
// when multiplied by itself, and solves a system as the ordinary way does.
TEST_F(ReducedStartTest, AWholeStartIsTheReducedHessianAndSolvesIt) {
    OneRow c;
    c.h = Hessian(
        {{1.0, 0.0, 0.0, 0.0}, {0.0, 4.0, 0.0, 0.0}, {0.0, 0.0, 9.0, 0.0}, {0.0, 0.0, 0.0, 16.0}});
    ReducedFactor factor(3);
    const Labels candidates{1, 2, 3};
    const CheckedHessian checked(c.h.view());
    const ReducedStart s =
        start_reduced_factor({c.t.p.m, c.t.p.start, c.t.p.row, c.t.p.value}, checked, candidates,
                             *c.solver, factor, nullptr, std::nullopt, true);
    ASSERT_EQ(s.reason, ReducedReason::kNone);
    ASSERT_TRUE(s.whole);
    EXPECT_FALSE(s.whole_refused);
    ASSERT_TRUE(factor.stands());
    ASSERT_EQ(labels(factor), candidates);
    const Dense m{{5.0, 1.0, 1.0}, {1.0, 10.0, 1.0}, {1.0, 1.0, 17.0}};
    double worst = 0.0;
    for (Index j = 0; j < factor.size(); ++j) {
        for (Index i = 0; i <= j; ++i) {
            double sum = 0.0;
            for (Index t = 0; t <= i; ++t) {
                sum += factor.entry(t, i) * factor.entry(t, j);
            }
            worst = std::max(worst, std::abs(sum - m[at(i)][at(j)]));
        }
    }
    EXPECT_LE(worst, 1e-12);
    const Values b{1.0, -2.0, 0.5};
    const Values ordinary = solve_dense(m, b);
    Values by_factor = b;
    factor.solve(by_factor);
    for (std::size_t k = 0; k < by_factor.size(); ++k) {
        EXPECT_NEAR(by_factor[k], ordinary[k], 1e-12);
    }
}

// An indefinite reduced Hessian: the way formed at once is refused, and the choice of labels gives
// the same factor, bit for bit.
TEST_F(ReducedStartTest, AWholeStartThatIsRefusedGivesTheSameFactor) {
    const Index n = 101;
    const std::size_t un = at(n);
    Dense dense(un, Values(un, 0.0));
    for (Index j = 0; j < n; ++j) {
        dense[at(j)][at(j)] = j + 1 == n ? -1.0 : 2.0;
    }
    Labels all(un);
    for (std::size_t j = 0; j < un; ++j) {
        all[j] = static_cast<Index>(j);
    }
    const Labels starts(un + 1, 0);
    Never solver;
    const Hessian h(dense);
    const CheckedHessian checked(h.view());
    ReducedFactor plain(n);
    const ReducedStart without =
        start_reduced_factor({0, starts, {}, {}}, checked, all, solver, plain);
    ReducedFactor whole(n);
    const ReducedStart with = start_reduced_factor({0, starts, {}, {}}, checked, all, solver, whole,
                                                   nullptr, std::nullopt, true);
    EXPECT_EQ(with.reason, without.reason);
    EXPECT_EQ(with.label, without.label);
    EXPECT_EQ(with.stop, without.stop);
    EXPECT_FALSE(without.whole);
    EXPECT_FALSE(without.whole_refused);
    EXPECT_FALSE(with.whole);
    EXPECT_TRUE(with.whole_refused);
    EXPECT_EQ(labels(whole), labels(plain));
    for (Index j = 0; j < plain.size(); ++j) {
        for (Index i = 0; i <= j; ++i) {
            EXPECT_EQ(whole.entry(i, j), plain.entry(i, j));
        }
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

// Without rows both halves of M are equal bit by bit: where the whole matrix is definite beyond
// its margin, every pivot passes with the same condition.
TEST_F(ReducedStartTest, WithoutRowsEveryPivotPassesWhereItIsDefinite) {
    constexpr std::size_t n = 8;
    const Labels all{0, 1, 2, 3, 4, 5, 6, 7};
    const Labels starts(n + 1, 0);
    const hven::detail::cert::SparseColumns a{0, starts, {}, {}};
    Never solver;
    Draw draw(20261230);
    int definite = 0;
    int not_definite = 0;
    for (int round = 0; round < 400; ++round) {
        SCOPED_TRACE(round);
        Dense dense(n, Values(n, 0.0));
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t j = i; j < n; ++j) {
                const double v = static_cast<double>(draw.below(7) - 3);
                dense[i][j] = v;
                dense[j][i] = v;
            }
        }
        const double d = static_cast<double>(4 + draw.below(11));
        for (std::size_t i = 0; i < n; ++i) {
            dense[i][i] += d;
        }
        const Hessian stored(dense);
        const CheckedHessian checked(stored.view());
        for (const double condition : {1.0, 1e10, 1e13, 1e14}) {
            SCOPED_TRACE(condition);
            const ReducedDefinite whole =
                reduced_definite_at_once(a, checked, all, solver, nullptr, condition);
            ASSERT_EQ(whole.reason, ReducedReason::kNone);
            if (!whole.definite) {
                ++not_definite;
                continue;
            }
            ++definite;
            ReducedFactor factor(n);
            const ReducedStart s =
                start_reduced_factor(a, checked, all, solver, factor, nullptr, condition);
            EXPECT_EQ(s.reason, ReducedReason::kNone);
            EXPECT_EQ(s.stop, Stop::kNoCandidate);
            EXPECT_EQ(factor.size(), static_cast<Index>(n));
        }
    }
    EXPECT_GE(definite, 50);
    EXPECT_GE(not_definite, 50);
}

// The whole matrix has M11 = 496 u, M22 = 220 u, M12 = 0 and errors 494.8 u, 219.9 u.
// The other way reads M21 = -8 u: after label 1, the pivot of label 2 is 219.87 u, below its
// error. Rounding makes the two halves of M different.
TEST_F(ReducedStartTest, ThePivotsCanMissWhatTheWholeMatrixShows) {
    const Scene t{Problem::from_rows({{1.0, 1.5, 1.0 + 0x1p-52, 0.0}})};
    BasisLayer layer;
    std::vector<S> seed(5, S::kNonbasic);
    seed[0] = S::kBasic;
    ASSERT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
    LayerSolver solver(layer, t.point());
    const hven::detail::cert::SparseColumns a{t.p.m, t.p.start, t.p.row, t.p.value};
    const Labels candidates{1, 2};
    const Hessian h(Dense{{3.0, 0.0, 0.0, 0.0},
                          {0.0, -6.75 + 496 * 0x1p-53, -(4.5 + 16 * 0x1p-53), 0.0},
                          {0.0, -(4.5 + 16 * 0x1p-53), -3.0 + 204 * 0x1p-53, 0.0},
                          {0.0, 0.0, 0.0, 0.24}});
    const CheckedHessian checked(h.view());
    const ReducedDefinite whole =
        reduced_definite_at_once(a, checked, candidates, solver, nullptr, 1.0);
    EXPECT_EQ(whole.reason, ReducedReason::kNone);
    EXPECT_TRUE(whole.definite);

    ReducedFactor factor(2);
    const ReducedStart s =
        start_reduced_factor(a, checked, candidates, solver, factor, nullptr, 1.0);
    EXPECT_EQ(s.reason, ReducedReason::kNone);
    EXPECT_EQ(s.stop, Stop::kPivot);
    EXPECT_EQ(factor.size(), 1);
    EXPECT_EQ(labels(factor), Labels{1});
}

// With z = (2, 2, 2, 1), the fma sum of z'Hz in variable order overflows at 1.6e308 +
// 1.6e308. The column entry, summed over the rows, is 1.6e308 - 1.6e308 + 1.6e308.
TEST_F(ReducedStartTest, AnInfiniteDiagonalSumIsNotDefinite) {
    const Scene t{
        Problem::from_rows({{1.0, 0.0, 0.0, -2.0}, {0.0, 0.0, 1.0, -2.0}, {0.0, 1.0, 0.0, -2.0}})};
    BasisLayer layer;
    std::vector<S> seed(7, S::kNonbasic);
    std::fill_n(seed.begin(), 3, S::kBasic);
    ASSERT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
    LayerSolver solver(layer, t.point());
    const hven::detail::cert::SparseColumns a{t.p.m, t.p.start, t.p.row, t.p.value};
    const Labels candidates{3};
    const Hessian h(Dense{{4e307, 0.0, 0.0, 0.0},
                          {0.0, 4e307, 0.0, 0.0},
                          {0.0, 0.0, -4e307, 0.0},
                          {0.0, 0.0, 0.0, 1.0}});
    const CheckedHessian checked(h.view());
    const ReducedDefinite whole =
        reduced_definite_at_once(a, checked, candidates, solver, nullptr, 1.0);
    EXPECT_EQ(whole.reason, ReducedReason::kNone);
    EXPECT_FALSE(whole.definite);

    ReducedFactor factor(1);
    const ReducedStart s =
        start_reduced_factor(a, checked, candidates, solver, factor, nullptr, 1.0);
    EXPECT_EQ(s.reason, ReducedReason::kNone);
    EXPECT_EQ(s.stop, Stop::kNoCandidate); // it is not offered
    EXPECT_EQ(factor.size(), 0);
}

// One row x0 + x1 = 0, x0 basic, H = 1: z = (-1, 1), M = 2, and
// error = 10 u condition (1 + 1) 1^2 = 20 u condition; at 2^50 it is 2.5 > M.
TEST_F(ReducedStartTest, DefiniteAtOnceOfOneLabelFollowsTheCondition) {
    const Scene t{Problem::from_rows({{1.0, 1.0}})};
    BasisLayer layer;
    ASSERT_EQ(layer
                  .start(t.p.view(), t.box(), std::vector<S>{S::kBasic, S::kNonbasic, S::kNonbasic},
                         t.point())
                  .event,
              LayerEvent::kDone);
    LayerSolver solver(layer, t.point());
    const Hessian h(Dense{{1.0, 0.0}, {0.0, 1.0}});
    const CheckedHessian checked(h.view());
    const hven::detail::cert::SparseColumns a{t.p.m, t.p.start, t.p.row, t.p.value};
    const Labels candidates{1};
    for (const auto &[condition, definite] : {std::pair{1.0, true}, std::pair{0x1p50, false}}) {
        SCOPED_TRACE(condition);
        const ReducedDefinite whole =
            reduced_definite_at_once(a, checked, candidates, solver, nullptr, condition);
        EXPECT_EQ(whole.reason, ReducedReason::kNone);
        EXPECT_EQ(whole.definite, definite);
        EXPECT_EQ(whole.columns, 1);
        ReducedFactor factor(1);
        const ReducedStart s =
            start_reduced_factor(a, checked, candidates, solver, factor, nullptr, condition);
        EXPECT_EQ(s.reason, ReducedReason::kNone);
        EXPECT_EQ(s.stop, definite ? Stop::kNoCandidate : Stop::kPivot);
        EXPECT_EQ(factor.size(), definite ? 1 : 0);
        EXPECT_EQ(s.columns, definite ? 2 : 1);
    }
}

// With x0 basic, z = (1/3, 1): M = 15/9 + h11 and its estimated error is 10 u (15 - h11).
// At the first h11, the two computed entries of M lie on opposite sides of that error.
TEST_F(ReducedStartTest, TheSmallerDiagonalEntryDecides) {
    const Scene t{Problem::from_rows({{3.0, -1.0}})};
    BasisLayer layer;
    ASSERT_EQ(layer
                  .start(t.p.view(), t.box(), std::vector<S>{S::kBasic, S::kNonbasic, S::kNonbasic},
                         t.point())
                  .event,
              LayerEvent::kDone);
    LayerSolver solver(layer, t.point());
    const hven::detail::cert::SparseColumns a{t.p.m, t.p.start, t.p.row, t.p.value};
    const Labels candidates{1};
    struct Result {
        ReducedDefinite whole;
        ReducedStart start;
        Index size;
    };
    const auto run = [&](double last) {
        const Hessian h(Dense{{15.0, 0.0}, {0.0, last}});
        const CheckedHessian checked(h.view());
        const ReducedDefinite whole =
            reduced_definite_at_once(a, checked, candidates, solver, nullptr, 1.0);
        ReducedFactor factor(1);
        const ReducedStart s =
            start_reduced_factor(a, checked, candidates, solver, factor, nullptr, 1.0);
        return Result{whole, s, factor.size()};
    };

    for (const auto &[last, definite] :
         {std::pair{-1.666666666666648, false}, std::pair{-1.6666666666666, true}}) {
        SCOPED_TRACE(last);
        const Result r = run(last);
        EXPECT_EQ(r.whole.reason, ReducedReason::kNone);
        EXPECT_EQ(r.start.reason, ReducedReason::kNone);
        EXPECT_EQ(r.whole.definite, definite);
        EXPECT_EQ(r.start.stop, definite ? Stop::kNoCandidate : Stop::kPivot);
        EXPECT_EQ(r.size, definite ? 1 : 0);
    }

    for (const double toward : {-kInf, kInf}) {
        double last = -1.666666666666648;
        for (int step = 0; step < 100; ++step) {
            last = std::nextafter(last, toward);
            SCOPED_TRACE(last);
            const Result r = run(last);
            ASSERT_EQ(r.whole.reason, ReducedReason::kNone);
            ASSERT_EQ(r.start.reason, ReducedReason::kNone);
            if (r.whole.definite) {
                EXPECT_EQ(r.start.stop, Stop::kNoCandidate);
                EXPECT_EQ(r.size, 1);
            }
        }
    }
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
