// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The basis factorization of the QP kernel (hven/detail/qp/kernel/basis_factor.h) on real
// factorizations: the label maps and the slack-first order, acceptance and its rank evidence, the
// latched rank-revealing reading, checked solves, updates and the checked export. Reactions that
// need an answer the LU library does not give on demand are in seam/test_basis_factor_seams.cpp.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/basis_factor.h>

#include "qp/support/basis_test_support.h"

namespace {

using namespace hven::detail::basis;
using hven::basis_test::Data;
using hven::basis_test::Draw;
using hven::basis_test::Problem;
using hven::basis_test::random_problem;
using hven::basis_test::sigma_min_at_least;

using Labels = std::vector<Index>;

Labels labels_of(const BasisFactor &f) { return {f.labels().begin(), f.labels().end()}; }

// b = B x0 for integer x0 (exact).
std::vector<double> times(const Problem &p, const Labels &labels, const std::vector<double> &x0) {
    const std::vector<double> b = p.basis(labels);
    std::vector<double> r(labels.size(), 0.0);
    for (std::size_t k = 0; k < labels.size(); ++k) {
        for (std::size_t i = 0; i < labels.size(); ++i) {
            r[i] += b[k * labels.size() + i] * x0[k];
        }
    }
    return r;
}

std::vector<double> transpose_times(const Problem &p, const Labels &labels,
                                    const std::vector<double> &y0) {
    const std::vector<double> b = p.basis(labels);
    std::vector<double> r(labels.size(), 0.0);
    for (std::size_t k = 0; k < labels.size(); ++k) {
        for (std::size_t i = 0; i < labels.size(); ++i) {
            r[k] += b[k * labels.size() + i] * y0[i];
        }
    }
    return r;
}

Problem triangular_ones(Index m) {
    Problem p;
    p.m = m;
    p.n = m;
    for (Index j = 0; j < m; ++j) {
        for (Index i = 0; i <= j; ++i) {
            p.row.push_back(i);
            p.value.push_back(i == j ? 1.0 : -1.0);
        }
        p.start.push_back(static_cast<Index>(p.row.size()));
    }
    return p;
}

Labels structurals(const Problem &p) {
    Labels l(static_cast<std::size_t>(p.n));
    for (std::size_t j = 0; j < l.size(); ++j) {
        l[j] = static_cast<Index>(j);
    }
    return l;
}

TEST(BasisFactor, PutsSlacksFirstAndReportsTheReordering) {
    const Problem p = Problem::from_rows({{2.0, 1.0}, {1.0, 3.0}, {0.0, 1.0}, {1.0, 0.0}});
    const Data d(p);
    BasisFactor f;
    const Labels start{1, p.slack(3), 0, p.slack(0)};
    f.reset(p.view(), start);
    EXPECT_FALSE(f.usable());
    const BasisOutcome out = f.factorize(d.view());
    ASSERT_EQ(out.event, BasisEvent::kAccepted);
    EXPECT_EQ(labels_of(f), (Labels{p.slack(0), p.slack(3), 1, 0}));
    ASSERT_EQ(out.from_position, (Labels{3, 1, 0, 2}));
    for (std::size_t k = 0; k < 4; ++k) {
        EXPECT_EQ(f.labels()[k], start[static_cast<std::size_t>(out.from_position[k])]);
        EXPECT_EQ(f.position(f.labels()[k]), static_cast<Index>(k));
    }
    EXPECT_EQ(f.position(p.slack(1)), -1);
    EXPECT_TRUE(f.usable());
    EXPECT_EQ(f.evidence(), RankEvidence::kIndicated);
    EXPECT_EQ(f.counters().working_factorizations, 1);
    EXPECT_EQ(f.counters().rank_factorizations, 0);
}

TEST(BasisFactor, RejectsInconsistentInput) {
    const Problem p = Problem::from_rows({{1.0, 2.0}, {3.0, 4.0}});
    BasisFactor f;
    EXPECT_THROW(f.reset(p.view(), Labels{0}), std::invalid_argument);
    EXPECT_THROW(f.reset(p.view(), Labels{0, 0}), std::invalid_argument);
    EXPECT_THROW(f.reset(p.view(), Labels{0, 4}), std::invalid_argument);
    Problem bad = p;
    bad.value[1] = std::numeric_limits<double>::quiet_NaN();
    EXPECT_THROW(f.reset(bad.view(), Labels{0, 1}), std::invalid_argument);
    bad = p;
    bad.row[0] = 7;
    EXPECT_THROW(f.reset(bad.view(), Labels{0, 1}), std::invalid_argument);
    bad = p;
    bad.row[3] = 0; // column 1 twice in row 0, in a basis or not
    EXPECT_THROW(f.reset(bad.view(), Labels{0, 2}), std::invalid_argument);
    f.reset(p.view(), Labels{0, 1});
    const std::vector<double> short_vector(1, 0.0);
    EXPECT_THROW((void)f.factorize({short_vector, short_vector}), std::invalid_argument);
}

// The invariant of a chain of exchanges, checked after every one: the maps are inverse to each
// other, a caller's position vector follows the reorderings, and both solves agree with integer
// solutions of the basis named by the labels.
TEST(BasisFactor, AChainOfExchangesKeepsLabelsFactorsAndVectorsTogether) {
    Index exchanges = 0;
    Index reorderings = 0;
    Index estimates = 0;
    for (std::uint64_t seed = 1; seed <= 12; ++seed) {
        Draw draw(seed);
        const Index m = 6 + draw.below(7);
        const Problem p = random_problem(draw, m, 2 * m, 40);
        Data d(p);
        for (double &v : d.rhs) {
            v = static_cast<double>(draw.below(9));
        }
        for (double &v : d.cost) {
            v = static_cast<double>(draw.below(9));
        }
        BasisOptions o;
        o.max_updates = 7;
        BasisFactor f(o);
        Labels start;
        for (Index i = 0; i < m; ++i) {
            start.push_back(p.slack(m - 1 - i));
        }
        f.reset(p.view(), start);
        Labels carried = start; // a position-indexed vector of the caller's: the label itself
        const auto follow = [&](const BasisOutcome &out) {
            if (!out.from_position.empty()) {
                ++reorderings;
                Labels moved;
                for (const Index k : out.from_position) {
                    moved.push_back(carried[static_cast<std::size_t>(k)]);
                }
                carried = moved;
            }
        };
        for (int step = 0; step < 120; ++step) {
            if (f.refactorization_due()) {
                const BasisOutcome out = f.factorize(d.view());
                ASSERT_EQ(out.event, BasisEvent::kAccepted);
                follow(out);
                // sigma_min <= sqrt(m) sigma_ind, decided exactly with a rounding margin.
                const double bound = std::sqrt(static_cast<double>(m)) * f.sigma_ind();
                EXPECT_FALSE(sigma_min_at_least(p.basis(f.labels()), m, bound * 1.000001));
                ++estimates;
            }
            ASSERT_EQ(carried, labels_of(f));
            std::vector<double> x0(static_cast<std::size_t>(m));
            for (double &v : x0) {
                const Index entry = draw.below(19);
                v = static_cast<double>(entry - 9);
            }
            std::vector<double> x(x0.size());
            ASSERT_EQ(f.solve(d.view(), times(p, carried, x0), x).event, BasisEvent::kAccepted);
            std::vector<double> y(x0.size());
            ASSERT_EQ(f.solve_transpose(d.view(), transpose_times(p, carried, x0), y).event,
                      BasisEvent::kAccepted);
            for (std::size_t k = 0; k < x0.size(); ++k) {
                EXPECT_NEAR(x[k], x0[k], 1e-7);
                EXPECT_NEAR(y[k], x0[k], 1e-7);
                EXPECT_EQ(f.position(carried[k]), static_cast<Index>(k));
            }

            // An entering column, and a leaving position with a usable pivot.
            Index entering = draw.below(p.n + p.m);
            while (f.position(entering) >= 0) {
                entering = (entering + 1) % (p.n + p.m);
            }
            std::vector<double> column(static_cast<std::size_t>(m), 0.0);
            if (entering >= p.n) {
                column[static_cast<std::size_t>(entering - p.n)] = -1.0;
            } else {
                const auto j = static_cast<std::size_t>(entering);
                for (Index t = p.start[j]; t < p.start[j + 1]; ++t) {
                    column[static_cast<std::size_t>(p.row[static_cast<std::size_t>(t)])] =
                        p.value[static_cast<std::size_t>(t)];
                }
            }
            ASSERT_EQ(f.solve(d.view(), column, x).event, BasisEvent::kAccepted);
            Index at = draw.below(m);
            Index tries = 0;
            while (tries < m && std::abs(x[static_cast<std::size_t>(at)]) < 0.05) {
                at = (at + 1) % m;
                ++tries;
            }
            if (tries == m) {
                continue; // a zero column
            }
            const Index leaving = f.labels()[static_cast<std::size_t>(at)];
            const UpdateReport r = f.replace(leaving, entering);
            ASSERT_EQ(r.outcome, UpdateOutcome::kOk);
            EXPECT_EQ(f.position(leaving), -1);
            EXPECT_EQ(f.position(entering), at);
            EXPECT_EQ(f.evidence(), RankEvidence::kIndicated);
            carried[static_cast<std::size_t>(at)] = entering;
            ++exchanges;
        }
    }
    EXPECT_GE(exchanges, 1000);
    EXPECT_GE(reorderings, 50);
    EXPECT_GE(estimates, 100);
}

TEST(BasisFactor, TheInverseNormEstimateIsALowerBoundWithinReachOfTheNorm) {
    // Diagonal and small triangular bases whose inverse is known.
    const Problem p = Problem::from_rows({{0.5, 0.0, 0.0}, {0.0, 0.25, 0.0}, {0.0, 0.0, 2.0}});
    const Data d(p);
    BasisFactor f;
    f.reset(p.view(), structurals(p));
    ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
    EXPECT_DOUBLE_EQ(f.sigma_ind(), 0.25);
    EXPECT_DOUBLE_EQ(f.condition_estimate(), 2.0 * 4.0);
    double kappa = 0.0;
    ASSERT_TRUE(f.factor_condition(kappa));
    EXPECT_DOUBLE_EQ(kappa, 8.0);

    // ||B^-1||_1 = 2^(m-1) for the 1/-1 triangle.
    const Problem t = triangular_ones(20);
    const Data dt(t);
    f.reset(t.view(), structurals(t));
    ASSERT_EQ(f.factorize(dt.view()).event, BasisEvent::kAccepted);
    EXPECT_GE(f.sigma_ind(), 1.0 / 524288.0 * (1 - 1e-12));
    EXPECT_LE(f.sigma_ind(), 3.0 / 524288.0);
}

TEST(BasisFactor, TheInverseNormEstimateTriesAnAlternatingVector) {
    // B^-1 = I + 100 w z' with z = (0, 1, -1, 0) and w = (1, 0, 0, -1), both orthogonal to the
    // vector of ones: the method's iteration sees B^-1 e = e and a first column e_0, and stops
    // at 1.
    const Problem p = Problem::from_rows({{1.0, -100.0, 100.0, 0.0},
                                          {0.0, 1.0, 0.0, 0.0},
                                          {0.0, 0.0, 1.0, 0.0},
                                          {0.0, 100.0, -100.0, 1.0}});
    const Data d(p);
    BasisFactor f;
    f.reset(p.view(), structurals(p));
    ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
    EXPECT_NEAR(f.sigma_ind(), 0.01, 1e-12);
}

TEST(BasisFactor, TheNormsOfTheBasisFollowAnExchange) {
    const Problem p = Problem::from_rows({{1.0, 0.0, 8.0}, {0.0, 1.0, 0.0}});
    const Data d(p);
    BasisFactor f;
    f.reset(p.view(), Labels{0, 1});
    ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
    EXPECT_DOUBLE_EQ(f.condition_estimate(), 1.0);
    ASSERT_EQ(f.replace(0, 2).outcome, UpdateOutcome::kOk);
    ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
    EXPECT_DOUBLE_EQ(f.condition_estimate(), 8.0); // ||diag(8, 1)||_1 ||diag(1/8, 1)||_1
}

TEST(BasisFactor, AnUpdateAfterARaisedToleranceReadsTheOrdinaryOne) {
    const Problem p = Problem::from_rows({{1.0, 0.0, 1e-7}, {0.0, 1.0, 1.0}});
    const Data d(p);
    BasisFactor f;
    f.reset(p.view(), Labels{0, 1});
    ASSERT_EQ(f.reading(d.view(), 1e-5).event, BasisEvent::kAccepted);
    EXPECT_EQ(f.replace(0, 2).outcome, UpdateOutcome::kOk); // a diagonal of 1e-7
}

TEST(BasisFactor, AResidualThatOverflowsFailsItsTest) {
    // Back-substitution forms 1.7 - 0.95 - 0.95 = -0.2 (times 1e308): the solution is finite. The
    // residual of row 0 starts with 1.7 + 0.2, which is not.
    const Problem p = Problem::from_rows({{1.0, 1.0, 1.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}});
    const Data d(p);
    BasisFactor f;
    f.reset(p.view(), structurals(p));
    ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
    std::vector<double> x(3);
    const BasisOutcome out = f.solve(d.view(), std::vector<double>{1.7e308, 0.95e308, 0.95e308}, x);
    ASSERT_EQ(out.event, BasisEvent::kStatus);
    EXPECT_EQ(out.reason, BasisReason::kSolveResidual);
    EXPECT_EQ(f.counters().refinements, 0); // there is no residual to refine with
}

TEST(BasisFactor, AnUpdateLowersTheEstimateAndNeverRaisesIt) {
    const Problem p = Problem::from_rows({{1.0, 0.0, 0.01}, {0.0, 1.0, 0.0}});
    const Data d(p);
    BasisFactor f;
    f.reset(p.view(), Labels{0, 1});
    ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
    EXPECT_DOUBLE_EQ(f.sigma_ind(), 1.0);
    ASSERT_EQ(f.replace(0, 2).outcome, UpdateOutcome::kOk);
    EXPECT_DOUBLE_EQ(f.sigma_ind(), 0.01);
    ASSERT_EQ(f.replace(2, 0).outcome, UpdateOutcome::kOk);
    EXPECT_DOUBLE_EQ(f.sigma_ind(), 0.01);
    EXPECT_EQ(f.updates(), 2);
}

TEST(BasisFactor, ASingularBasisAsksForRepairOfAStructuralColumn) {
    // Columns 0 and 2 are equal; then a zero row.
    const Problem dup = Problem::from_rows({{1.0, 2.0, 1.0}, {3.0, 1.0, 3.0}, {2.0, 5.0, 2.0}});
    const Problem zero = Problem::from_rows({{1.0, 2.0, 1.0}, {0.0, 0.0, 0.0}, {2.0, 5.0, 1.0}});
    for (const Problem &p : {dup, zero}) {
        const Data d(p);
        BasisFactor f;
        f.reset(p.view(), structurals(p));
        const BasisOutcome out = f.factorize(d.view());
        ASSERT_EQ(out.event, BasisEvent::kRepair);
        EXPECT_EQ(out.cause, RepairCause::kSingular);
        ASSERT_EQ(out.removal.size(), 1U);
        EXPECT_LT(out.removal[0].label, p.n);
        EXPECT_FALSE(f.usable());
        EXPECT_EQ(f.evidence(), RankEvidence::kRefuted);
        // The working factorization, then one rank-revealing one, whatever it answers.
        EXPECT_EQ(f.counters().working_factorizations, 1);
        EXPECT_EQ(f.counters().rank_factorizations, 1);
        // The removal repairs it.
        Labels repaired = labels_of(f);
        std::replace(repaired.begin(), repaired.end(), out.removal[0].label,
                     p.slack(out.removal[0].row));
        f.set_basis(repaired);
        EXPECT_EQ(f.reading(d.view(), 3.7e-11).event, BasisEvent::kAccepted);
        EXPECT_TRUE(sigma_min_at_least(p.basis(f.labels()), p.m, 1e-6));
    }
}

// The flagged column's place in the pivot order is not its position in the basis.
TEST(BasisFactor, TheFlaggedColumnIsReadByItsPositionInTheBasis) {
    const Problem p = Problem::from_rows({{1.0, 1.0, 7.0}, {3.0, 3.0, 1.0}, {2.0, 2.0, 5.0}});
    const Data d(p);
    Labels order{0, 1, 2};
    do {
        BasisFactor f;
        f.reset(p.view(), order);
        const BasisOutcome out = f.factorize(d.view());
        ASSERT_EQ(out.event, BasisEvent::kRepair);
        ASSERT_EQ(out.removal.size(), 1U);
        EXPECT_NE(out.removal[0].label, 2); // columns 0 and 1 are the equal ones
    } while (std::next_permutation(order.begin(), order.end()));
}

TEST(BasisFactor, NearSingularityIsFlaggedAtThePublishedTolerance) {
    for (const auto &[gap, flagged] : {std::pair{0x1p-33, false}, std::pair{0x1p-36, true}}) {
        const Problem p = Problem::from_rows({{1.0, 1.0}, {1.0, 1.0 + gap}});
        const Data d(p);
        BasisFactor f;
        f.reset(p.view(), structurals(p));
        const BasisOutcome out = f.factorize(d.view());
        EXPECT_EQ(out.event, flagged ? BasisEvent::kRepair : BasisEvent::kAccepted);
    }
}

TEST(BasisFactor, AStructuralUnitColumnNeverDisplacesAKernelSlack) {
    // x0 = e_0. The chain [slack 1, x1] -> x0 in for slack 1 -> slack 0 in for x1 ends with
    // {x0, slack 0}, singular; the slack sits behind x0 in the positions.
    const Problem p = Problem::from_rows({{1.0, 0.1}, {0.0, 0.8}});
    const Data d(p);
    BasisFactor f;
    f.reset(p.view(), Labels{p.slack(1), 1});
    ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
    ASSERT_EQ(f.replace(p.slack(1), 0).outcome, UpdateOutcome::kOk);
    ASSERT_EQ(f.replace(1, p.slack(0)).outcome, UpdateOutcome::kSingular);
    EXPECT_EQ(labels_of(f), (Labels{0, p.slack(0)}));
    EXPECT_FALSE(f.usable());
    EXPECT_EQ(f.evidence(), RankEvidence::kRefuted);
    const BasisOutcome out = f.reading(d.view(), 3.7e-11);
    ASSERT_EQ(out.event, BasisEvent::kRepair);
    EXPECT_EQ(out.cause, RepairCause::kFlagged);
    EXPECT_EQ(out.removal, (std::vector<Removal>{{0, 1}}));
    EXPECT_EQ(f.counters().rank_factorizations, 1);
    EXPECT_EQ(f.counters().working_factorizations, 1); // the first one only
}

TEST(BasisFactor, AnAllSlackBasisHasNoConditionReading) {
    const Problem p = Problem::from_rows({{1.0, 5.0}, {2.0, 0.0}});
    const Data d(p);
    BasisFactor f;
    f.reset(p.view(), Labels{p.slack(1), p.slack(0)});
    ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
    double kappa = 0.0;
    EXPECT_FALSE(f.factor_condition(kappa));
    EXPECT_EQ(f.counters().rank_factorizations, 0);
    EXPECT_DOUBLE_EQ(f.sigma_ind(), 1.0);
}

TEST(BasisFactor, AnIllConditionedReadingCostsOneRankFactorizationPerBasisMatrix) {
    const Problem p = Problem::from_rows({{1.0, 0.0}, {0.0, 1e-3}});
    const Data d(p);
    BasisOptions o;
    o.tol.condition = 100.0;
    BasisFactor f(o);
    f.reset(p.view(), structurals(p));
    ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
    EXPECT_EQ(f.counters().rank_factorizations, 1);
    ASSERT_TRUE(f.latch().set);
    EXPECT_EQ(f.latch().outcome, LatchRecord::Outcome::kNothingFlagged);
    EXPECT_EQ(f.latch().jumin_label, 1);
    EXPECT_EQ(f.latch().jumin_row, 1);
    // The same label set again: the record answers.
    f.set_basis(Labels{1, 0});
    ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
    EXPECT_EQ(f.counters().rank_factorizations, 1);
    EXPECT_EQ(f.counters().br_latch_reused, 1);
    // An exchange clears it, and so does new data under the same labels.
    ASSERT_EQ(f.replace(0, p.slack(0)).outcome, UpdateOutcome::kOk);
    EXPECT_FALSE(f.latch().set);
    ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
    EXPECT_EQ(f.counters().rank_factorizations, 2);
    const Problem other = Problem::from_rows({{1.0, 0.0}, {0.0, 2e-3}});
    f.reset(other.view(), f.labels());
    EXPECT_FALSE(f.latch().set);
    ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
    EXPECT_EQ(f.counters().rank_factorizations, 3);
}

TEST(BasisFactor, LargeLegitimateBasicsCostOneRankFactorizationAndNoLadder) {
    const Problem p = Problem::from_rows({{0x1p-20, 0.0}, {0.0, 0x1p-20}});
    Data d(p);
    d.rhs = {1.0, 2.0};
    BasisFactor f;
    f.reset(p.view(), structurals(p));
    ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
    EXPECT_EQ(f.counters().rank_factorizations, 1);
    EXPECT_EQ(f.counters().ladder_steps, 0);
    EXPECT_EQ(f.reference_x(), 0x1p21);
    // The reference has moved: the same size is no longer growth.
    f.reset(p.view(), structurals(p));
    ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
    f.set_basis(structurals(p));
    const Index reused = f.counters().br_latch_reused;
    ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
    EXPECT_EQ(f.counters().br_latch_reused, reused);
}

// The 1/-1 triangle has an inverse of norm 2^(m-1). At 1025 the estimator's second solve
// overflows, at 1035 only the sum of a finite vector does, at 1100 the first solve does.
TEST(BasisFactor, AnOverflowingEstimateIsOneRankFactorizationAndNoEstimate) {
    for (const Index m : {Index{1025}, Index{1035}, Index{1100}}) {
        const Problem p = triangular_ones(m);
        Data d(p);
        for (Index i = 0; i < m; ++i) {
            d.rhs[static_cast<std::size_t>(i)] = static_cast<double>(2 - m + i);
        }
        BasisFactor f;
        f.reset(p.view(), structurals(p));
        const BasisOutcome out = f.factorize(d.view());
        ASSERT_EQ(out.event, BasisEvent::kAccepted) << m;
        EXPECT_EQ(f.sigma_ind(), 0.0) << m;
        EXPECT_EQ(f.condition_estimate(), std::numeric_limits<double>::infinity());
        EXPECT_EQ(f.counters().working_factorizations, 1) << m;
        EXPECT_EQ(f.counters().rank_factorizations, 1) << m;
        EXPECT_EQ(f.reference_x(), 1.0);
        // A decision's solve that overflows ends the solve, without another reading.
        const std::vector<double> ones(static_cast<std::size_t>(m), 1.0);
        std::vector<double> x(ones.size());
        const BasisOutcome solve = f.solve(d.view(), ones, x);
        if (m == 1100) {
            ASSERT_EQ(solve.event, BasisEvent::kStatus);
            EXPECT_EQ(solve.reason, BasisReason::kNonfiniteSolve);
            EXPECT_EQ(f.counters().nonfinite_solve, 1);
            EXPECT_EQ(f.counters().working_factorizations, 1);
            EXPECT_EQ(f.counters().rank_factorizations, 1);
        }
    }
}

// The same matrix at order 50 has sigma_min < 2^-48. The indicated lane sees that only where a
// solution grows, and the rank-revealing factorization it then asks for flags nothing.
TEST(BasisFactor, ANearSingularTriangleIsAcceptedAsIndicated) {
    const Problem p = triangular_ones(50);
    Data d(p);
    for (const bool grows : {false, true}) {
        SCOPED_TRACE(grows);
        d.rhs.back() = grows ? 1.0 : 0.0; // x_B = (2^48, .., 2, 1, 1)
        BasisFactor f;
        f.reset(p.view(), structurals(p));
        ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
        EXPECT_EQ(f.counters().rank_factorizations, grows ? 1 : 0);
        EXPECT_EQ(f.evidence(), RankEvidence::kIndicated);
        EXPECT_LT(f.sigma_ind(), 1e-13);
        EXPECT_FALSE(f.certified_bound().defined());
    }
}

TEST(BasisFactor, AnExchangeOnATinyPivotCanPassTheUpdatesTests) {
    // The library sees a diagonal of 6e-11, above its tolerance: only the caller knows that the
    // pivot 3e-11 was below its own. One reading on the new basis settles it.
    const Problem p = Problem::from_rows({{1.0, 1.0, 1.0}, {-1.0, 1.0, -1.0 + 6e-11}});
    const Data d(p);
    BasisFactor f;
    f.reset(p.view(), Labels{0, 1});
    ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
    ASSERT_EQ(f.replace(1, 2).outcome, UpdateOutcome::kOk);
    EXPECT_EQ(f.reading(d.view(), 3.7e-11).event, BasisEvent::kAccepted);
    EXPECT_EQ(f.counters().rank_factorizations, 1);
    EXPECT_EQ(f.counters().working_factorizations, 2);
    // On fresh accepted factors of this basis a second reading has nothing to do.
    EXPECT_EQ(f.reading(d.view(), 3.7e-11).event, BasisEvent::kAccepted);
    EXPECT_EQ(f.counters().rank_factorizations, 1);
    EXPECT_EQ(f.counters().working_factorizations, 2);
}

TEST(BasisFactor, AnOverflowingUpdateKeepsTheLabelsAndLeavesNoFactors) {
    const double huge = 1.7e308;
    const Problem p = Problem::from_rows({{1.0, huge, huge}, {0.0, huge, -huge}});
    const Data d(p);
    BasisFactor f;
    f.reset(p.view(), Labels{0, 1});
    const BasisOutcome out = f.factorize(d.view());
    if (out.event == BasisEvent::kAccepted) {
        EXPECT_EQ(f.replace(0, 2).outcome, UpdateOutcome::kNoFactors);
        EXPECT_EQ(labels_of(f), (Labels{0, 1}));
        EXPECT_FALSE(f.usable());
        EXPECT_EQ(f.counters().lu_nonfinite_update, 1);
    } else {
        FAIL() << "the starting basis is accepted: " << to_string(out.reason);
    }
}

TEST(BasisFactor, AnOverflowingUpdateNormCostsOneReadingAndRemovesNothing) {
    // The library calls the update singular because its norm overflows; the basis is not.
    const double large = 1.5e308;
    const Problem p =
        Problem::from_rows({{1.0, 0.0, 0.0, large}, {0.0, 1.0, 0.0, large}, {0.0, 0.0, 1.0, 0.0}});
    const Data d(p);
    BasisFactor f;
    f.reset(p.view(), Labels{0, 1, 2});
    ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
    const UpdateReport u = f.replace(0, 3);
    ASSERT_EQ(u.outcome, UpdateOutcome::kSingular);
    EXPECT_FALSE(std::isfinite(u.norm));
    EXPECT_EQ(f.evidence(), RankEvidence::kRefuted);
    EXPECT_EQ(f.reading(d.view(), 3.7e-11).event, BasisEvent::kAccepted);
    EXPECT_EQ(f.position(3), 0);
    EXPECT_EQ(f.evidence(), RankEvidence::kIndicated);

    // A bound proved meanwhile is kept, but only an accepted factorization ends the refutation.
    f.reset(p.view(), Labels{0, 1, 2});
    ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
    ASSERT_EQ(f.replace(0, 3).outcome, UpdateOutcome::kSingular);
    f.record_bound(0.5, 4.0);
    EXPECT_EQ(f.certified_bound().sigma_lo, 0.5);
    EXPECT_EQ(f.evidence(), RankEvidence::kRefuted);
    ASSERT_EQ(f.reading(d.view(), 3.7e-11).event, BasisEvent::kAccepted);
    EXPECT_EQ(f.evidence(), RankEvidence::kCertified);
}

// ---- the certified bound -----------------------------------------------------------------------

void expect_bound(const BasisFactor &f, BoundSource source, Index reading, double sigma_lo,
                  double phi_hi) {
    const CertifiedBound &b = f.certified_bound();
    EXPECT_EQ(b.source, source);
    EXPECT_EQ(b.reading, reading);
    EXPECT_EQ(b.sigma_lo, sigma_lo);
    EXPECT_EQ(b.phi_hi, phi_hi);
    EXPECT_TRUE(b.defined());
}

TEST(BasisFactor, TheCertifiedBoundBelongsToTheBasisMatrix) {
    // B = [x0 x1] has sigma_min 1.84 and an inverse of squared norm 14 / 36.
    const Problem p = Problem::from_rows({{2.0, 0.0, 1.0}, {1.0, 3.0, 0.0}});
    const Data d(p);
    BasisFactor f;
    f.reset(p.view(), Labels{0, 1});
    EXPECT_FALSE(f.certified_bound().defined());
    EXPECT_EQ(f.evidence(), RankEvidence::kNone);
    ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
    EXPECT_EQ(f.evidence(), RankEvidence::kIndicated);
    EXPECT_FALSE(f.certified_bound().defined());
    const double estimate = f.sigma_ind();

    f.record_bound(0.5, 8.0);
    expect_bound(f, BoundSource::kReading, 1, 0.5, 8.0);
    EXPECT_EQ(f.evidence(), RankEvidence::kCertified);
    EXPECT_EQ(f.sigma_ind(), estimate);
    // The better of two bounds, each number by itself, with the reading that gave sigma_lo.
    f.record_bound(0.25, 4.0);
    expect_bound(f, BoundSource::kReading, 1, 0.5, 4.0);
    f.record_bound(0.75, 100.0);
    expect_bound(f, BoundSource::kReading, 3, 0.75, 4.0);
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    for (const double bad : {0.0, -1.0, nan, inf}) {
        EXPECT_THROW(f.record_bound(bad, 1.0), std::invalid_argument);
        EXPECT_THROW(f.record_bound(1.0, bad), std::invalid_argument);
    }
    expect_bound(f, BoundSource::kReading, 3, 0.75, 4.0);
    EXPECT_EQ(f.counters().certified_readings, 3);

    // The same columns in another order, with new factors or none.
    f.set_basis(Labels{1, 0});
    EXPECT_FALSE(f.usable());
    expect_bound(f, BoundSource::kReading, 3, 0.75, 4.0);
    ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
    expect_bound(f, BoundSource::kReading, 3, 0.75, 4.0);
    // Another basis that is given up, after a bound for it was found: the old one comes back.
    f.try_basis(Labels{0, 2});
    EXPECT_FALSE(f.certified_bound().defined());
    f.record_bound(0.25, 7.0);
    expect_bound(f, BoundSource::kReading, 4, 0.25, 7.0);
    f.put_back();
    expect_bound(f, BoundSource::kReading, 3, 0.75, 4.0);

    // An exchange and new data end it.
    ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
    ASSERT_EQ(f.replace(1, 2).outcome, UpdateOutcome::kOk);
    EXPECT_FALSE(f.certified_bound().defined());
    EXPECT_EQ(f.evidence(), RankEvidence::kIndicated);
    f.record_bound(0.25, 7.0);
    f.reset(p.view(), f.labels());
    EXPECT_FALSE(f.certified_bound().defined());
}

TEST(BasisFactor, TheSlackBasisIsCertifiedWithoutAReading) {
    const Problem p = Problem::from_rows({{2.0}, {1.0}, {4.0}});
    const Data d(p);
    BasisFactor f;
    const Labels slacks{p.slack(0), p.slack(1), p.slack(2)};
    f.reset(p.view(), slacks);
    expect_bound(f, BoundSource::kSlackBasis, 0, 1.0, 3.0);
    ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
    expect_bound(f, BoundSource::kSlackBasis, 0, 1.0, 3.0);
    EXPECT_EQ(f.evidence(), RankEvidence::kCertified);
    f.record_bound(0.5, 5.0); // true and worse
    expect_bound(f, BoundSource::kSlackBasis, 0, 1.0, 3.0);
    ASSERT_EQ(f.replace(p.slack(1), 0).outcome, UpdateOutcome::kOk);
    EXPECT_FALSE(f.certified_bound().defined());
    ASSERT_EQ(f.replace(0, p.slack(1)).outcome, UpdateOutcome::kOk);
    expect_bound(f, BoundSource::kSlackBasis, 0, 1.0, 3.0);
    f.set_basis(Labels{p.slack(0), 0, p.slack(2)});
    EXPECT_FALSE(f.certified_bound().defined());
}

// The nucleus and the coupling are the basis without its slack columns, and the reading's solves
// give the rows of the nucleus's inverse.
TEST(BasisFactor, TheNucleusAndItsReadingSolves) {
    Draw draw(57);
    int read = 0;
    for (int trial = 0; trial < 60; ++trial) {
        SCOPED_TRACE(trial);
        const Index m = 2 + draw.below(6);
        const Problem p = random_problem(draw, m, m, 60);
        const Data d(p);
        // Row i is covered by its slack or gets structural i.
        Labels labels;
        for (Index i = 0; i < m; ++i) {
            const Index roll = draw.below(3);
            labels.push_back(roll == 0 ? p.slack(i) : i);
        }
        std::reverse(labels.begin(), labels.end());
        BasisFactor f;
        f.reset(p.view(), labels);
        const std::vector<double> b = p.basis(f.labels());
        const auto entry = [&](const std::vector<double> &matrix, Index row, Index position) {
            return matrix[static_cast<std::size_t>(position * m + row)];
        };
        const Nucleus u = f.nucleus();
        const std::size_t k = u.rows.size();
        ASSERT_EQ(u.positions.size(), k);
        ASSERT_EQ(u.start.size(), k + 1);
        EXPECT_EQ(static_cast<Index>(k) + u.slacks, m);
        EXPECT_TRUE(std::is_sorted(u.rows.begin(), u.rows.end()));
        EXPECT_TRUE(std::is_sorted(u.positions.begin(), u.positions.end()));
        for (const Index i : u.rows) {
            EXPECT_EQ(f.position(p.slack(i)), -1);
        }
        std::vector<double> coupling;
        for (std::size_t j = 0; j < k; ++j) {
            EXPECT_LT(f.labels()[static_cast<std::size_t>(u.positions[j])], p.n);
            std::vector<double> column(k, 0.0);
            for (std::ptrdiff_t t = u.start[j]; t < u.start[j + 1]; ++t) {
                column[static_cast<std::size_t>(u.row[static_cast<std::size_t>(t)])] =
                    u.value[static_cast<std::size_t>(t)];
            }
            for (std::size_t i = 0; i < k; ++i) {
                EXPECT_EQ(column[i], entry(b, u.rows[i], u.positions[j]));
            }
            for (Index i = 0; i < m; ++i) {
                if (f.position(p.slack(i)) >= 0 && entry(b, i, u.positions[j]) != 0.0) {
                    coupling.push_back(entry(b, i, u.positions[j]));
                }
            }
        }
        EXPECT_EQ(u.coupling, coupling);

        if (f.factorize(d.view()).event != BasisEvent::kAccepted) {
            continue;
        }
        ++read;
        const Nucleus now = f.nucleus(); // the positions have moved
        const std::vector<double> fresh = p.basis(f.labels());
        const Index solves = f.counters().solves;
        std::vector<double> y(static_cast<std::size_t>(m));
        for (std::size_t j = 0; j < k; ++j) {
            ASSERT_TRUE(f.reading_solve(now.positions[j], y));
            double scale = 1.0;
            for (const double v : y) {
                scale = std::fmax(scale, 10.0 * std::fabs(v));
            }
            for (std::size_t c = 0; c < k; ++c) {
                double product = 0.0;
                for (const Index i : now.rows) {
                    product += y[static_cast<std::size_t>(i)] * entry(fresh, i, now.positions[c]);
                }
                EXPECT_NEAR(product, c == j ? 1.0 : 0.0, 1e-12 * scale);
            }
        }
        EXPECT_EQ(f.counters().solves, solves);
        EXPECT_EQ(f.counters().reading_solves, static_cast<Index>(k));
    }
    EXPECT_GT(read, 20);
}

TEST(BasisFactor, ReadingSolvesHaveAWorkLimitAndNeedFactors) {
    const Problem p = Problem::from_rows({{2.0, 0.0}, {1.0, 3.0}});
    const Data d(p);
    BasisOptions o;
    o.reading_allowance = 5;
    BasisFactor f(o);
    f.reset(p.view(), Labels{0, 1});
    EXPECT_TRUE(f.reading_affordable(5));
    EXPECT_FALSE(f.reading_affordable(6));
    std::vector<double> y(2);
#ifdef NDEBUG
    EXPECT_FALSE(f.reading_solve(0, y));
    EXPECT_EQ(f.counters().lu_contract_violation, 1);
    EXPECT_EQ(f.counters().reading_solves, 0);
#else
    EXPECT_DEATH((void)f.reading_solve(0, y), "contract");
#endif
    ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
    EXPECT_THROW((void)f.reading_solve(2, y), std::invalid_argument);
    EXPECT_THROW((void)f.reading_solve(-1, y), std::invalid_argument);
    std::vector<double> small(1);
    EXPECT_THROW((void)f.reading_solve(0, small), std::invalid_argument);
    // One reading solve for every four others.
    ASSERT_GE(f.counters().solves, 4);
    Index allowed = 5 + f.counters().solves / 4;
    EXPECT_TRUE(f.reading_affordable(allowed));
    EXPECT_FALSE(f.reading_affordable(allowed + 1));
    for (int k = 0; k < 2; ++k) {
        ASSERT_TRUE(f.reading_solve(k, y));
        --allowed;
    }
    EXPECT_TRUE(f.reading_affordable(allowed));
    EXPECT_FALSE(f.reading_affordable(allowed + 1));

    o.certify_always = true;
    EXPECT_TRUE(BasisFactor(o).reading_affordable(1000000));
}

TEST(BasisFactor, TheStorageCapEndsTheSolveWithoutFactors) {
    Draw draw(21);
    const Problem p = random_problem(draw, 30, 30, 60);
    const Data d(p);
    BasisOptions o;
    o.max_storage = 40;
    BasisFactor f(o);
    f.reset(p.view(), structurals(p));
    const BasisOutcome out = f.factorize(d.view());
    ASSERT_EQ(out.event, BasisEvent::kStatus);
    EXPECT_EQ(out.reason, BasisReason::kLuOutOfStorage);
    EXPECT_FALSE(f.usable());
    EXPECT_EQ(f.counters().lu_out_of_storage, 1);
}

// A rank-deficient factorization is never updated; nor are factors that are gone.
TEST(BasisFactor, UpdatingADeficientOrMissingFactorizationIsADefect) {
    const Problem p = Problem::from_rows({{1.0, 1.0}, {0.0, 0.0}});
    const Data d(p);
    BasisFactor f;
    f.reset(p.view(), Labels{0, p.slack(1)});
    ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
    ASSERT_EQ(f.replace(p.slack(1), 1).outcome, UpdateOutcome::kSingular);
    const Labels before = labels_of(f);
#ifdef NDEBUG
    EXPECT_EQ(f.replace(1, p.slack(0)).outcome, UpdateOutcome::kContractViolation);
    EXPECT_EQ(labels_of(f), before);
    EXPECT_EQ(f.counters().lu_contract_violation, 1);
    std::vector<double> x(2);
    const std::vector<double> b(2, 1.0);
    const BasisOutcome out = f.solve(d.view(), b, x);
    EXPECT_EQ(out.event, BasisEvent::kStatus);
    EXPECT_EQ(out.reason, BasisReason::kLuContractViolation);
#else
    EXPECT_DEATH((void)f.replace(1, p.slack(0)), "contract");
#endif
}

TEST(BasisFactor, ReasonNamesAreTheCounterNames) {
    EXPECT_EQ(to_string(BasisReason::kNone), "none");
    EXPECT_EQ(to_string(BasisReason::kLuLadderExhausted), "lu_ladder_exhausted");
    EXPECT_EQ(to_string(BasisReason::kRepairBarred), "repair_barred");
    EXPECT_THROW((void)to_string(static_cast<BasisReason>(200)), std::invalid_argument);
}

// ---- the checked export ------------------------------------------------------------------------

TEST(BasisExport, MultipliesBackToTheBasisAndNeedsFreshFactors) {
    Draw draw(31);
    int checked = 0;
    for (int trial = 0; trial < 60; ++trial) {
        const Index m = 3 + draw.below(8);
        const auto n = static_cast<std::size_t>(m);
        const Problem p = random_problem(draw, m, m, 50);
        const Data d(p);
        BasisFactor f;
        Labels start = structurals(p);
        start[0] = p.slack(0);
        f.reset(p.view(), start);
        EXPECT_EQ(f.export_factors().status, ExportStatus::kNotFresh);
        if (f.factorize(d.view()).event != BasisEvent::kAccepted) {
            continue;
        }
        ++checked;
        const FactorExport e = f.export_factors();
        ASSERT_EQ(e.status, ExportStatus::kOk);
        const std::vector<double> b = p.basis(f.labels());
        for (std::size_t i = 0; i < n; ++i) {
            std::vector<double> row(n, 0.0);
            const auto add_upper = [&](std::size_t k, double scale) {
                for (Index t = e.upper.start[k]; t < e.upper.start[k + 1]; ++t) {
                    const auto s = static_cast<std::size_t>(t);
                    row[static_cast<std::size_t>(e.upper.column[s])] += scale * e.upper.value[s];
                }
            };
            add_upper(i, 1.0);
            for (Index t = e.lower.start[i]; t < e.lower.start[i + 1]; ++t) {
                const auto s = static_cast<std::size_t>(t);
                ASSERT_LT(e.lower.column[s], static_cast<Index>(i));
                add_upper(static_cast<std::size_t>(e.lower.column[s]), e.lower.value[s]);
            }
            for (std::size_t k = 0; k < n; ++k) {
                const auto col = static_cast<std::size_t>(e.column_order[k]);
                EXPECT_NEAR(row[k], b[col * n + static_cast<std::size_t>(e.row_order[i])], 1e-11);
            }
        }
        if (f.replace(p.slack(0), p.slack(0) == f.labels()[0] ? p.slack(0) + 1 : 0).outcome ==
            UpdateOutcome::kOk) {
            EXPECT_EQ(f.export_factors().status, ExportStatus::kNotFresh);
        }
    }
    EXPECT_GT(checked, 10);
}

RawFactors sound_factors() {
    // L = [1; 2 1; 0 3 1], U = [4 5 6; 7 8; 9], identity orders.
    RawFactors r;
    r.row_order = {0, 1, 2};
    r.column_order = {0, 1, 2};
    r.ops = {{1, 0, -2.0}, {2, 1, -3.0}};
    r.upper_start = {0, 3, 5, 6};
    r.upper_column = {0, 1, 2, 1, 2, 2};
    r.upper_value = {4.0, 5.0, 6.0, 7.0, 8.0, 9.0};
    return r;
}

TEST(BasisExport, EveryDefectOfTheFactorsIsRefused) {
    const FactorExport good = build_export(sound_factors());
    ASSERT_EQ(good.status, ExportStatus::kOk);
    EXPECT_EQ(good.lower.value, (std::vector<double>{2.0, 3.0}));

    const auto status_of = [](auto &&change) {
        RawFactors r = sound_factors();
        change(r);
        return build_export(r).status;
    };
    using R = RawFactors;
    const double inf = std::numeric_limits<double>::infinity();
    EXPECT_EQ(status_of([](R &r) { r.row_order[2] = 1; }), ExportStatus::kNotPermutation);
    EXPECT_EQ(status_of([](R &r) { r.column_order[0] = 3; }), ExportStatus::kNotPermutation);
    EXPECT_EQ(status_of([&](R &r) { r.upper_value[1] = inf; }), ExportStatus::kNonfinite);
    EXPECT_EQ(status_of([&](R &r) { r.ops[0].value = -inf; }), ExportStatus::kNonfinite);
    EXPECT_EQ(status_of([](R &r) { r.upper_value[3] = 0.0; }), ExportStatus::kNotTriangular);
    // The diagonal is not first, or not at its pivot column.
    EXPECT_EQ(status_of([](R &r) { std::swap(r.upper_column[0], r.upper_column[1]); }),
              ExportStatus::kNotTriangular);
    // An entry left of the diagonal.
    EXPECT_EQ(status_of([](R &r) { r.upper_column[4] = 0; }), ExportStatus::kNotTriangular);
    EXPECT_EQ(status_of([](R &r) { r.upper_column[4] = 9; }), ExportStatus::kNotTriangular);
    // An empty row.
    EXPECT_EQ(status_of([](R &r) { r.upper_start[2] = 3; }), ExportStatus::kNotTriangular);
    // An operation above the diagonal, and operations out of pivot order.
    EXPECT_EQ(status_of([](R &r) { std::swap(r.ops[0].row, r.ops[0].pivot_row); }),
              ExportStatus::kNotTriangular);
    EXPECT_EQ(status_of([](R &r) { std::swap(r.ops[0], r.ops[1]); }),
              ExportStatus::kOperationOrder);
    // Entries at one place are summed.
    RawFactors twice = sound_factors();
    twice.ops.insert(twice.ops.begin(), {1, 0, -1.0});
    EXPECT_EQ(build_export(twice).lower.value, (std::vector<double>{3.0, 3.0}));
}

} // namespace
