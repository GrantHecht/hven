// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// What the basis factorization (hven/detail/qp/kernel/basis_factor.h) assumes about the vendored
// sparse LU, each assumption with a test: the meaning of its statuses, which columns it flags,
// the order of its exported factors, determinism, and that an overflow inside an elimination is a
// status of its own that leaves no factors.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <lusol/lusol.hpp>

#include "qp/support/basis_test_support.h"

namespace {

using hven::basis_test::Draw;
using hven::basis_test::Index;
using hven::basis_test::Problem;
using hven::basis_test::random_problem;
using lusol::FactorStatus;
using lusol::Pivoting;
using lusol::UpdateStatus;

lusol::CscView<Index> view(const Problem &p) { return {p.m, p.n, p.start, p.row, p.value}; }

FactorStatus factorize(lusol::Factorization &f, const Problem &p,
                       const std::vector<Index> &labels) {
    return f.factorize(view(p), lusol::ColumnSelection<Index>{labels, -1.0});
}

lusol::Options working_options(Pivoting piv = Pivoting::kPartial) {
    lusol::Options o;
    o.pivoting = piv;
    o.factor_tolerance = piv == Pivoting::kPartial ? 3.99 : 2.5;
    o.update_tolerance = 3.99;
    o.density_dense = 0.6;
    return o;
}

lusol::Options rank_options() {
    lusol::Options o = working_options(Pivoting::kRook);
    o.keep_factors = false;
    return o;
}

// m distinct random labels, slacks first in row order.
std::vector<Index> random_labels(Draw &draw, const Problem &p) {
    std::vector<Index> all(static_cast<std::size_t>(p.m + p.n));
    for (std::size_t k = 0; k < all.size(); ++k) {
        all[k] = static_cast<Index>(k);
    }
    for (std::size_t k = all.size() - 1; k > 0; --k) {
        const Index other = draw.below(static_cast<Index>(k) + 1);
        std::swap(all[k], all[static_cast<std::size_t>(other)]);
    }
    all.resize(static_cast<std::size_t>(p.m));
    std::sort(all.begin(), all.end());
    const auto first_slack = std::lower_bound(all.begin(), all.end(), p.n);
    std::rotate(all.begin(), first_slack, all.end());
    return all;
}

Problem dense(const std::vector<std::vector<double>> &rows) { return Problem::from_rows(rows); }

std::vector<Index> all_structurals(const Problem &p) {
    std::vector<Index> l(static_cast<std::size_t>(p.n));
    for (std::size_t j = 0; j < l.size(); ++j) {
        l[j] = static_cast<Index>(j);
    }
    return l;
}

void expect_no_factors(const lusol::Factorization &f) {
    EXPECT_FALSE(f.has_factors());
    EXPECT_FALSE(f.has_pivot_order());
    EXPECT_THROW((void)f.singularities(), std::logic_error);
}

TEST(BasisLuAssumptions, OkMeansFullRankAndFlagsArePositionsOfThePivotOrder) {
    Draw draw(11);
    int singular = 0;
    int regular = 0;
    for (int trial = 0; trial < 400; ++trial) {
        const Index m = 3 + draw.below(8);
        const Problem p = random_problem(draw, m, 2 * m, 30);
        const std::vector<Index> labels = random_labels(draw, p);
        for (const bool rank_object : {false, true}) {
            lusol::Factorization f(rank_object ? rank_options() : working_options());
            const FactorStatus st = factorize(f, p, labels);
            const auto flags = f.singularities();
            const Index slacks = f.statistics().slacks;
            const Index jumin = f.statistics().min_diagonal_column;
            const auto q = f.column_order();
            const auto r = f.row_order();
            if (st == FactorStatus::kOk) {
                ++regular;
                EXPECT_EQ(f.rank(), m);
                EXPECT_TRUE(flags.empty());
            } else {
                ++singular;
                ASSERT_EQ(st, FactorStatus::kSingular);
                EXPECT_FALSE(flags.empty());
            }
            Index kernel_slacks = 0;
            for (const Index l : labels) {
                kernel_slacks += l >= p.n ? 1 : 0;
            }
            EXPECT_GE(slacks, kernel_slacks);
            // Every kernel slack is among the leading pivots.
            for (Index k = slacks; k < m; ++k) {
                EXPECT_LT(labels[static_cast<std::size_t>(q[static_cast<std::size_t>(k)])], p.n);
            }
            std::vector<char> row_seen(static_cast<std::size_t>(m), 0);
            for (const auto &s : flags) {
                EXPECT_EQ(s.column, q[static_cast<std::size_t>(s.position)]);
                EXPECT_EQ(s.row, r[static_cast<std::size_t>(s.position)]);
                EXPECT_LT(labels[static_cast<std::size_t>(s.column)], p.n);
                // The new slack duplicates no kernel slack, and no other new one.
                EXPECT_EQ(std::count(labels.begin(), labels.end(), p.slack(s.row)), 0);
                EXPECT_EQ(row_seen[static_cast<std::size_t>(s.row)]++, 0);
            }
            if (jumin >= 0) {
                const auto k = std::find(q.begin(), q.end(), jumin) - q.begin();
                EXPECT_GE(k, slacks);
                EXPECT_LT(k, f.rank());
            } else {
                EXPECT_EQ(f.statistics().u_diagonal_min, 0.0);
            }
        }
    }
    EXPECT_GT(singular, 50);
    EXPECT_GT(regular, 50);
}

TEST(BasisLuAssumptions, ExportedFactorsReproduceTheBasisInPivotOrder) {
    Draw draw(12);
    int checked = 0;
    for (int trial = 0; trial < 200; ++trial) {
        const Index m = 2 + draw.below(9);
        const auto n = static_cast<std::size_t>(m);
        const Problem p = random_problem(draw, m, 2 * m, 45);
        const std::vector<Index> labels = random_labels(draw, p);
        lusol::Factorization f(working_options());
        if (factorize(f, p, labels) != FactorStatus::kOk) {
            continue;
        }
        ++checked;
        ASSERT_EQ(f.l_size(), f.l_initial_size());
        std::vector<Index> pinv(n);
        std::vector<Index> qinv(n);
        for (std::size_t k = 0; k < n; ++k) {
            pinv[static_cast<std::size_t>(f.row_order()[k])] = static_cast<Index>(k);
            qinv[static_cast<std::size_t>(f.column_order()[k])] = static_cast<Index>(k);
        }
        std::vector<double> lower(n * n, 0.0);
        std::vector<double> upper(n * n, 0.0);
        Index last = 0;
        for (Index t = 0; t < f.l_size(); ++t) {
            const lusol::LEntry e = f.l_entry(t);
            const Index i = pinv[static_cast<std::size_t>(e.row)];
            const Index k = pinv[static_cast<std::size_t>(e.pivot_row)];
            EXPECT_GT(i, k);
            EXPECT_GE(k, last);
            last = k;
            lower[static_cast<std::size_t>(i) * n + static_cast<std::size_t>(k)] -= e.value;
        }
        for (std::size_t k = 0; k < n; ++k) {
            lower[k * n + k] = 1.0;
            const lusol::URow u = f.u_row(static_cast<Index>(k));
            EXPECT_EQ(u.column, f.column_order()[k]);
            upper[k * n + k] = u.diagonal;
            for (std::size_t t = 0; t < u.columns.size(); ++t) {
                const Index c = qinv[static_cast<std::size_t>(u.columns[t])];
                EXPECT_GT(c, static_cast<Index>(k));
                upper[k * n + static_cast<std::size_t>(c)] = u.values[t];
            }
        }
        const std::vector<double> b = p.basis(labels);
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t j = 0; j < n; ++j) {
                double s = 0.0;
                for (std::size_t k = 0; k < n; ++k) {
                    s += lower[i * n + k] * upper[k * n + j];
                }
                const auto col = static_cast<std::size_t>(f.column_order()[j]);
                const auto row = static_cast<std::size_t>(f.row_order()[i]);
                EXPECT_NEAR(s, b[col * n + row], 1e-11);
            }
        }
    }
    EXPECT_GT(checked, 60);
}

TEST(BasisLuAssumptions, SlacksGivenFirstAreNeverFlagged) {
    // x0 = e_0 and x1 = (0.1, 0.8); {x0, slack 0} is singular. Slack first: x0 is flagged. Slack
    // last, the library takes x0 for the row's slack and flags the kernel's slack.
    const Problem p = dense({{1.0, 0.1}, {0.0, 0.8}});
    for (const lusol::Options &o : {working_options(), rank_options()}) {
        lusol::Factorization f(o);
        ASSERT_EQ(factorize(f, p, {p.slack(0), 0}), FactorStatus::kSingular);
        ASSERT_EQ(f.singularities().size(), 1U);
        EXPECT_EQ(f.singularities()[0].column, 1);
        EXPECT_EQ(f.singularities()[0].row, 1);
        EXPECT_EQ(f.row_order()[0], 0);
        ASSERT_EQ(factorize(f, p, {0, p.slack(0)}), FactorStatus::kSingular);
        ASSERT_EQ(f.singularities().size(), 1U);
        EXPECT_EQ(f.singularities()[0].column, 1);
    }
    // (1, 1e-14) becomes a unit column once its small entry is dropped.
    const Problem d = dense({{1.0, 0.0}, {1e-14, 1.0}});
    lusol::Factorization f(working_options());
    ASSERT_EQ(factorize(f, d, {d.slack(0), 0}), FactorStatus::kSingular);
    EXPECT_EQ(f.singularities()[0].column, 1);
    ASSERT_EQ(factorize(f, d, {d.slack(1), 0}), FactorStatus::kOk);
    EXPECT_EQ(f.statistics().slacks, 2);
}

// Two nearly singular triangular matrices whose diagonals do not show it: no pivoting mode flags a
// column, so "nothing flagged" is no statement about the smallest singular value.
TEST(BasisLuAssumptions, NearSingularTrianglesAreFlaggedInNoPivotingMode) {
    struct Triangle {
        const char *name;
        std::size_t order;
        double c; // row i is s^i (0 .. 0 1 -c .. -c), s^2 + c^2 = 1, or s = 1 for c = 1
        double s;
    };
    for (const Triangle &t : {Triangle{"ones", 50, 1.0, 1.0},
                              Triangle{"Kahan", 120, 0.285, std::sqrt(1.0 - 0.285 * 0.285)}}) {
        SCOPED_TRACE(t.name);
        const std::size_t n = t.order;
        std::vector<std::vector<double>> rows(n, std::vector<double>(n, 0.0));
        double scale = 1.0;
        for (std::size_t i = 0; i < n; ++i, scale *= t.s) {
            rows[i][i] = scale;
            for (std::size_t j = i + 1; j < n; ++j) {
                rows[i][j] = -t.c * scale;
            }
        }
        // A witness: B x is about e_{n-1} for a huge x, so sigma_min <= |B x| / |x|.
        std::vector<double> x(n, 0.0);
        double norm_r = 0.0;
        double norm_x = 0.0;
        for (std::size_t i = n; i-- > 0;) {
            double sum = i + 1 == n ? 1.0 : 0.0;
            for (std::size_t j = i + 1; j < n; ++j) {
                sum -= rows[i][j] * x[j];
            }
            x[i] = sum / rows[i][i];
            norm_x = std::fmax(norm_x, std::fabs(x[i]));
        }
        for (std::size_t i = 0; i < n; ++i) {
            double sum = 0.0;
            for (std::size_t j = i; j < n; ++j) {
                sum += rows[i][j] * x[j];
            }
            norm_r += std::fabs(sum);
        }
        EXPECT_LT(norm_r / norm_x, 1e-13);

        const Problem p = dense(rows);
        for (const Pivoting piv : {Pivoting::kPartial, Pivoting::kRook, Pivoting::kComplete}) {
            SCOPED_TRACE(static_cast<int>(piv));
            lusol::Factorization f(working_options(piv));
            EXPECT_EQ(factorize(f, p, all_structurals(p)), FactorStatus::kOk);
            EXPECT_TRUE(f.singularities().empty());
            EXPECT_GT(f.statistics().u_diagonal_min, 1e-3);
        }
    }
}

TEST(BasisLuAssumptions, TheAllSlackBasisFactorizes) {
    const Problem p = dense({{2.0}, {3.0}, {5.0}});
    lusol::Factorization f(working_options());
    ASSERT_EQ(factorize(f, p, {p.slack(0), p.slack(1), p.slack(2)}), FactorStatus::kOk);
    EXPECT_EQ(f.statistics().min_diagonal_column, -1);
    EXPECT_EQ(f.statistics().u_diagonal_min, 0.0);
}

TEST(BasisLuAssumptions, UpdateStatuses) {
    const Problem eye = dense({{1.0, 0.0}, {0.0, 1.0}});
    lusol::Factorization f(working_options());
    ASSERT_EQ(factorize(f, eye, {0, 1}), FactorStatus::kOk);
    const auto singular = f.replace_column(1, std::vector<double>{1.0, 0.0});
    EXPECT_EQ(singular.status, UpdateStatus::kSingular);
    EXPECT_EQ(singular.rank_change, -1);
    EXPECT_THROW((void)f.singularities(), std::logic_error);

    ASSERT_EQ(factorize(f, eye, {0, 1}), FactorStatus::kOk);
    const auto rejected = f.replace_column(1, std::vector<double>{NAN, 0.0});
    EXPECT_EQ(rejected.status, UpdateStatus::kNonFiniteInput);
    EXPECT_TRUE(f.has_factors());
    EXPECT_EQ(f.statistics().updates, 0);
    // A misuse throws before anything changes.
    EXPECT_THROW((void)f.replace_column(5, std::vector<double>{1.0, 0.0}), std::invalid_argument);
    EXPECT_TRUE(f.has_factors());

    // A kOk update's diagonal is the new pivot of the replaced column.
    const Problem p = dense({{4.0, 1.0, 0.0}, {1.0, 3.0, 1.0}, {0.0, 1.0, 5.0}});
    ASSERT_EQ(factorize(f, p, {0, 1, 2}), FactorStatus::kOk);
    const auto ok = f.replace_column(1, std::vector<double>{1.0, 7.0, 2.0});
    ASSERT_EQ(ok.status, UpdateStatus::kOk);
    const auto q = f.column_order();
    const auto k = std::find(q.begin(), q.end(), Index{1}) - q.begin();
    EXPECT_EQ(ok.diagonal, f.pivot(k));
}

TEST(BasisLuAssumptions, TolerancesPersistIntoUpdates) {
    const Problem eye = dense({{1.0, 0.0}, {0.0, 1.0}});
    lusol::Options o = working_options();
    lusol::Factorization f(o);
    const std::vector<double> small{0.0, 1e-6};
    ASSERT_EQ(factorize(f, eye, {0, 1}), FactorStatus::kOk);
    EXPECT_EQ(f.replace_column(1, small).status, UpdateStatus::kOk);
    ASSERT_EQ(factorize(f, eye, {0, 1}), FactorStatus::kOk);
    o.singularity_tolerance = 1e-5;
    f.set_options(o);
    EXPECT_EQ(f.replace_column(1, small).status, UpdateStatus::kSingular);
}

TEST(BasisLuAssumptions, OnlyADeficientFactorizationCanAskToRefactorize) {
    // Full-rank chains never see kRefactorize; the library reserves it for deficient factors.
    Draw draw(13);
    int updates = 0;
    for (int trial = 0; trial < 300; ++trial) {
        const Index m = 3 + draw.below(6);
        const Problem p = random_problem(draw, m, 3 * m, 40);
        lusol::Factorization f(working_options());
        if (factorize(f, p, random_labels(draw, p)) != FactorStatus::kOk) {
            continue;
        }
        while (f.has_factors() && f.rank() == m && updates % 40 != 39) {
            const Index position = draw.below(m);
            std::vector<double> column(static_cast<std::size_t>(m));
            for (double &v : column) {
                const Index entry = draw.below(5);
                v = static_cast<double>(entry - 2);
            }
            EXPECT_NE(f.replace_column(position, column).status, UpdateStatus::kRefactorize);
            ++updates;
        }
        ++updates;
    }
    EXPECT_GT(updates, 500);
}

TEST(BasisLuAssumptions, AnOverflowIsItsOwnStatusAndLeavesNoFactors) {
    const double big = 1e308;
    const Problem p = dense({{big, big}, {big, -big}});
    for (const Pivoting piv : {Pivoting::kPartial, Pivoting::kRook}) {
        lusol::Factorization f(working_options(piv));
        EXPECT_EQ(factorize(f, p, {0, 1}), FactorStatus::kNonFiniteFactors);
        expect_no_factors(f);
    }
    const double huge = 1.7e308;
    const Problem u = dense({{1.0, huge}, {0.0, huge}});
    lusol::Factorization f(working_options());
    ASSERT_EQ(factorize(f, u, {0, 1}), FactorStatus::kOk);
    EXPECT_EQ(f.replace_column(0, std::vector<double>{huge, -huge}).status,
              UpdateStatus::kNonFiniteFactors);
    expect_no_factors(f);

    const double large = 1.5e308;
    const Problem four = dense({{1.0, -0.25, 1.0, large},
                                {0.0, 1.0, 4.0, large},
                                {0.0, 0.0, 1.0, large},
                                {0.0, 0.0, 0.0, large}});
    for (const double tolerance : {3.99, 10.0}) {
        lusol::Options o = working_options();
        o.update_tolerance = tolerance;
        lusol::Factorization g(o);
        ASSERT_EQ(factorize(g, four, {0, 1, 2, 3}), FactorStatus::kOk);
        EXPECT_EQ(g.replace_column(0, std::vector<double>{3.0, 0.0, 1.0, 0.0}).status,
                  UpdateStatus::kNonFiniteFactors);
        expect_no_factors(g);
    }
}

TEST(BasisLuAssumptions, AnOverflowingNormIsReportedAsSingularNeverAsOk) {
    // The diagonal is finite, only the sum of magnitudes overflows, and the matrix is nonsingular.
    const Problem eye = dense({{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}});
    const double large = 1.5e308;
    lusol::Factorization f(working_options());
    ASSERT_EQ(factorize(f, eye, {0, 1, 2}), FactorStatus::kOk);
    const auto r = f.replace_column(0, std::vector<double>{large, large, 0.0});
    EXPECT_EQ(r.status, UpdateStatus::kSingular);
    EXPECT_EQ(r.diagonal, large);
    EXPECT_TRUE(std::isinf(r.norm));
}

// Matrices whose overflow reaches the dense phase of the elimination: once a source of
// out-of-range reads, on fresh and on reused objects.
std::vector<Problem> dense_phase_overflows() {
    const double big = 1e308;
    std::vector<Problem> cases;
    cases.push_back(dense({{1.0, big, 1.0}, {-1.0, big, -1.0}, {0.0, 1.0, 1.0}}));
    cases.push_back(dense({{0.0, 1.05e308, -2.0, 1.28e308},
                           {0.0, 1.06e308, 2.0, 0.0},
                           {2.0, 1.23e308, 0.0, -3.0},
                           {-1.0, 0.0, 1.4300000000000003e308, 0.0}}));
    cases.push_back(dense({{0.0, 0.0, 0.0, 0.0, 1.0899999999999998e308, -8.1e307, 0.0},
                           {0.0, 2.0, 0.0, 9.6e307, -6.8e307, -3.0, 0.0},
                           {0.0, 0.0, 0.0, 3.0, 0.0, 0.0, 2.0},
                           {0.0, 0.0, -1.0, 0.0, 3.0, 1.22e308, 0.0},
                           {0.0, -8.200000000000001e307, 0.0, 1.19e308, 5.4e307, 0.0, 0.0},
                           {-5.8e307, -1.08e308, 3.0, 1.21e308, 0.0, -1.0, -6.4e307},
                           {1.0, -3.0, 0.0, 0.0, 0.0, 0.0, 0.0}}));
    return cases;
}

TEST(BasisLuAssumptions, AnOverflowInTheDensePhaseIsReportedOnFreshAndReusedObjects) {
    Draw draw(14);
    std::vector<std::vector<double>> warm(40, std::vector<double>(40));
    for (std::size_t i = 0; i < 40; ++i) {
        for (std::size_t j = 0; j < 40; ++j) {
            const Index entry = draw.below(2001);
            warm[i][j] = static_cast<double>(entry - 1000) / 100.0 + (i == j ? 300.0 : 0.0);
        }
    }
    const Problem filler = dense(warm);
    for (const Problem &p : dense_phase_overflows()) {
        for (const double density : {0.5, 0.01}) { // 0.5: the library's default
            lusol::Options o;
            o.density_dense = density;
            for (const bool reused : {false, true}) {
                lusol::Factorization f(o);
                if (reused) {
                    ASSERT_EQ(factorize(f, filler, all_structurals(filler)), FactorStatus::kOk);
                }
                const FactorStatus first = factorize(f, p, all_structurals(p));
                if (density == 0.5) {
                    EXPECT_EQ(first, FactorStatus::kNonFiniteFactors);
                    expect_no_factors(f);
                }
                EXPECT_EQ(factorize(f, p, all_structurals(p)), first);
            }
        }
    }
}

TEST(BasisLuAssumptions, FactorsAreBitIdenticalOnFreshAndReusedObjects) {
    Draw draw(15);
    lusol::Factorization reused(working_options());
    int compared = 0;
    for (int trial = 0; trial < 100; ++trial) {
        const Index m = 4 + draw.below(12);
        const Problem p = random_problem(draw, m, 2 * m, 50);
        const std::vector<Index> labels = random_labels(draw, p);
        lusol::Factorization fresh(working_options());
        const FactorStatus st = factorize(fresh, p, labels);
        ASSERT_EQ(factorize(reused, p, labels), st);
        ASSERT_EQ(fresh.l_size(), reused.l_size());
        for (Index t = 0; t < fresh.l_size(); ++t) {
            ASSERT_EQ(fresh.l_entry(t).value, reused.l_entry(t).value);
            ASSERT_EQ(fresh.l_entry(t).row, reused.l_entry(t).row);
        }
        for (Index k = 0; k < fresh.rank(); ++k) {
            const lusol::URow a = fresh.u_row(k);
            const lusol::URow b = reused.u_row(k);
            ASSERT_EQ(a.diagonal, b.diagonal);
            ASSERT_TRUE(
                std::equal(a.values.begin(), a.values.end(), b.values.begin(), b.values.end()));
        }
        ++compared;
    }
    EXPECT_EQ(compared, 100);
}

TEST(BasisLuAssumptions, ATransposedBasisWithSuperbasicsReportsItsPivotRows) {
    Draw draw(16);
    int full = 0;
    int deficient = 0;
    for (int trial = 0; trial < 120; ++trial) {
        const Index m = 3 + draw.below(5);
        // The rows of W' are the columns of [B S].
        const Problem wt = random_problem(draw, m + 3, m, 25);
        lusol::Factorization f(rank_options());
        const FactorStatus st = f.factorize(view(wt));
        EXPECT_EQ(st == FactorStatus::kOk, f.rank() == m && f.singularities().size() == 3U);
        (st == FactorStatus::kOk ? full : deficient) += 1;
        if (st != FactorStatus::kOk) {
            continue;
        }
        // The pivot rows form a nonsingular m x m matrix.
        std::vector<double> square;
        for (Index k = 0; k < m; ++k) {
            const Index r = f.row_order()[static_cast<std::size_t>(k)];
            for (Index j = 0; j < m; ++j) {
                double v = 0.0;
                for (Index t = wt.start[static_cast<std::size_t>(j)];
                     t < wt.start[static_cast<std::size_t>(j) + 1]; ++t) {
                    if (wt.row[static_cast<std::size_t>(t)] == r) {
                        v = wt.value[static_cast<std::size_t>(t)];
                    }
                }
                square.push_back(v);
            }
        }
        EXPECT_TRUE(hven::basis_test::sigma_min_at_least(square, m, 1e-9));
    }
    EXPECT_GT(full, 10);
    EXPECT_GT(deficient, 10);
}

TEST(BasisLuAssumptions, TheStorageCapIsAStatus) {
    Draw draw(17);
    const Problem p = random_problem(draw, 30, 30, 60);
    lusol::Options o = working_options();
    o.storage.max_length = 40;
    lusol::Factorization f(o);
    EXPECT_EQ(factorize(f, p, all_structurals(p)), FactorStatus::kOutOfStorage);
    expect_no_factors(f);
}

} // namespace
