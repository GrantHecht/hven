// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The directions of the optimality phase. The small examples have answers that were worked out by
// hand; the random ones are tested by what defines a direction: the rows, the reduced gradient and
// the conjugacy.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/optimality_ratio.h>
#include <hven/detail/qp/kernel/search_direction.h>

#include "qp/support/reduced_run_test_support.h"

namespace {

using namespace hven::reduced_run_test;
using hven::basis_test::Draw;
using hven::basis_test::Scene;
using hven::detail::basis::BasisLayer;
using hven::detail::basis::LayerEvent;
using hven::detail::cert::ReducedFactor;
using R = DirectionReason;
using S = hven::detail::basis::LabelState;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

class SearchDirection : public ::testing::Test {
  protected:
    void SetUp() override {
        if (!hven::detail::cert::FpEnvGuard::supported()) {
            GTEST_SKIP() << "no guard for this environment";
        }
    }
};

// A problem on the real basis layer, with the factor of the labels `reduced`.
struct Case {
    Scene t;
    Hessian h;
    BasisLayer layer;
    std::optional<LayerSolver> solver;
    ReducedFactor factor{8};

    Case(const Dense &rows, const Dense &hessian, const std::vector<Index> &basic,
         const std::vector<Index> &reduced)
        : t(Problem::from_rows(rows)), h(hessian) {
        std::vector<S> seed(at(t.p.n + t.p.m), S::kNonbasic);
        for (const Index l : basic) {
            seed[at(l)] = S::kBasic;
        }
        EXPECT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
        solver.emplace(layer, t.point());
        for (const Index l : reduced) { // the labels first, then the factor for all of them
            (void)factor.append(l, Values(at(factor.size()) + 1, 1.0));
        }
        if (!reduced.empty()) {
            const ReducedRun run = run_reduced_hessian(a(), h.view(), reduced, *solver);
            EXPECT_TRUE(factor.make(stored_matrix(run.in_units)));
        }
    }
    [[nodiscard]] hven::detail::cert::SparseColumns a() const {
        return {t.p.m, t.p.start, t.p.row, t.p.value};
    }
    [[nodiscard]] DirectionSystem system() { return system(*solver); }
    [[nodiscard]] DirectionSystem system(BasisSolver &other) {
        return {a(), h.view(), factor, other};
    }
    // The solution of B'z = e at the position of l.
    [[nodiscard]] Values row_of(Index l) {
        Values c(at(t.p.n + t.p.m), 0.0);
        Values z(at(t.p.m));
        c[at(l)] = 1.0;
        EXPECT_EQ(solver->solve_transpose(c, z), BasisSolver::Answer::kSolved);
        return z;
    }
    // The rates of the rows, summed.
    [[nodiscard]] Values rates(const Values &d) const {
        Values out(at(t.p.m), 0.0);
        for (Index j = 0; j < t.p.n; ++j) {
            for (Index k = t.p.start[at(j)]; k < t.p.start[at(j) + 1]; ++k) {
                out[at(t.p.row[at(k)])] += t.p.value[at(k)] * d[at(j)];
            }
        }
        return out;
    }
    [[nodiscard]] double curvature(const Values &d, const Values &e) const {
        const auto v = h.view();
        double sum = 0.0;
        for (Index i = 0; i < v.n; ++i) {
            for (Index k = v.outer[i]; k < v.outer[i + 1]; ++k) {
                sum += d[at(i)] * v.values[k] * e[at(v.inner[k])];
            }
        }
        return sum;
    }
};

void expect_near(const Values &found, const Values &expected) {
    ASSERT_EQ(found.size(), expected.size());
    for (std::size_t k = 0; k < found.size(); ++k) {
        EXPECT_NEAR(found[k], expected[k], 0x1p-50) << "entry " << k;
    }
}

// ---- by hand -----------------------------------------------------------------------------------

// The row x0 + x1 + x2 with its slack basic; M is the part of H at x0 and x1.
Case three_free(double h02, double h12) {
    return {{{1.0, 1.0, 1.0}}, {{1.0, 0.0, h02}, {0.0, 4.0, h12}, {h02, h12, 9.0}}, {3}, {0, 1}};
}

TEST_F(SearchDirection, ABasicSlack) {
    Case c = three_free(1.0, 2.0);
    Values d(4, 7.0);
    // M u = (2, -8).
    ASSERT_EQ(newton_direction(c.system(), Values{-2.0, 8.0, 5.0, 6.0}, d), R::kNone);
    EXPECT_EQ(d, (Values{2.0, -2.0, 0.0, 0.0}));
    ASSERT_EQ(released_direction(c.system(), 2, 1.0, d), R::kNone);
    EXPECT_EQ(d, (Values{0.0, 0.0, 1.0, 1.0}));
    // Z'H p = (1, 2), so w = (-1, -1/2).
    ASSERT_EQ(make_conjugate(c.system(), 2, d), R::kNone);
    EXPECT_EQ(d, (Values{-1.0, -0.5, 1.0, -0.5}));

    // x1 stops: r = (0, 1/4, 0, 1/4) and d' = d + 2 r. H d' is 0 at x0.
    Values past = d;
    ASSERT_EQ(direction_past_side(c.system(), 2, 1, {}, past), R::kNone);
    EXPECT_EQ(past, (Values{-1.0, 0.0, 1.0, 0.0}));
    // The row stops: r = (1, 1/4, 0, 5/4) and d' = d + 2/5 r. H d' = (2/5, 2/5, .) has no part
    // along (1, -1).
    past = d;
    ASSERT_EQ(direction_past_side(c.system(), 2, 3, c.row_of(3), past), R::kNone);
    expect_near(past, {-0.6, -0.4, 1.0, 0.0});
    EXPECT_EQ(past[2], 1.0);
    EXPECT_EQ(past[3], 0.0);
}

// M = diag(1, 4), d = p: with a = (1, 1, 1) the change along a itself, d - (1/2) (1, 1), would not
// be conjugate to (1, -1).
TEST_F(SearchDirection, TheChangeAtANewSideGoesThroughTheFactor) {
    Case c = three_free(0.0, 0.0);
    Values d(4);
    ASSERT_EQ(released_direction(c.system(), 2, 1.0, d), R::kNone);
    ASSERT_EQ(make_conjugate(c.system(), 2, d), R::kNone);
    ASSERT_EQ(direction_past_side(c.system(), 2, 3, c.row_of(3), d), R::kNone);
    expect_near(d, {-0.8, -0.2, 1.0, 0.0});
}

// Along r the row has the rate 2^-120, and the largest entry of r is 2^-60.
TEST_F(SearchDirection, ARateThatIsNoise) {
    const Dense h{{1.0, 0.0, 0.0}, {0.0, 4.0, 0.0}, {0.0, 0.0, 9.0}};
    const Values d{0.0, 0.0, 1.0, 1.0};
    for (const double entry : {0x1p-60, 0.0}) { // 0: no label of the factor moves the row at all
        Case c({{entry, 0.0, 1.0}}, h, {3}, {0, 1});
        Values past = d;
        EXPECT_EQ(direction_past_side(c.system(), 2, 3, c.row_of(3), past), R::kVanishes);
        EXPECT_EQ(past, d);
    }
    // The rate 1 of x0 itself, beside a slack that changes by 2^60: that counts too.
    Case c({{0x1p60, 1.0, 1.0}}, h, {3}, {0});
    Values past{1.0, 0.0, 1.0, 1.0};
    EXPECT_EQ(direction_past_side(c.system(), 2, 0, {}, past), R::kVanishes);
    EXPECT_EQ(past, (Values{1.0, 0.0, 1.0, 1.0}));
}

// The row 2 x0 + x1 + 4 x2 = 0 with x0 basic, so that H at x0 comes in through the basic part.
struct BasicVariable : Case {
    explicit BasicVariable(const std::vector<Index> &reduced)
        : Case({{2.0, 1.0, 4.0}}, {{4.0, 0.0, 0.0}, {0.0, 1.0, 1.0}, {0.0, 1.0, 1.0}}, {0},
               reduced) {}
};

TEST_F(SearchDirection, ABasicVariable) {
    BasicVariable c({1}); // Z = (-1/2, 1, 0), M = 2
    Values d(4);
    ASSERT_EQ(newton_direction(c.system(), Values{9.0, 4.0, 9.0, 9.0}, d), R::kNone);
    expect_near(d, {1.0, -2.0, 0.0, 0.0});
    // x2 released downwards: H p = (8, -1, -1), y = 4, Z'H p = -5.
    ASSERT_EQ(released_direction(c.system(), 2, -1.0, d), R::kNone);
    EXPECT_EQ(d, (Values{2.0, 0.0, -1.0, 0.0}));
    ASSERT_EQ(make_conjugate(c.system(), 2, d), R::kNone);
    expect_near(d, {0.75, 2.5, -1.0, 0.0});
    // x0 stops: r = (1/8, -1/4, 0, 0).
    ASSERT_EQ(direction_past_side(c.system(), 2, 0, c.row_of(0), d), R::kNone);
    expect_near(d, {0.0, 4.0, -1.0, 0.0});
    EXPECT_EQ(d[0], 0.0);
}

TEST_F(SearchDirection, ASlackThatMoves) {
    BasicVariable c({1});
    Values d(4);
    ASSERT_EQ(released_direction(c.system(), 3, 1.0, d), R::kNone);
    EXPECT_EQ(d, (Values{0.5, 0.0, 0.0, 1.0}));
    ASSERT_EQ(make_conjugate(c.system(), 3, d), R::kNone); // H p = (2, 0, 0), y = 1
    expect_near(d, {0.25, 0.5, 0.0, 1.0});

    BasicVariable s({3}); // Z = (1/2, 0, 0, 1), M = 1
    ASSERT_EQ(newton_direction(s.system(), Values{9.0, 9.0, 9.0, 3.0}, d), R::kNone);
    expect_near(d, {-1.5, 0.0, 0.0, -3.0});
    ASSERT_EQ(released_direction(s.system(), 1, 1.0, d), R::kNone);
    EXPECT_EQ(d, (Values{-0.5, 1.0, 0.0, 0.0}));
    ASSERT_EQ(make_conjugate(s.system(), 1, d), R::kNone); // y = -1, w = 1
    expect_near(d, {0.0, 1.0, 0.0, 1.0});
    ASSERT_EQ(direction_past_side(s.system(), 1, 3, {}, d), R::kNone); // r = (1/2, 0, 0, 1)
    expect_near(d, {-0.5, 1.0, 0.0, 0.0});
}

// ---- by what defines a direction ---------------------------------------------------------------

double largest(const Values &v) {
    double out = 0.0;
    for (const double e : v) {
        out = std::max(out, std::abs(e));
    }
    return out;
}

TEST_F(SearchDirection, RandomProblems) {
    Draw draw(20261222);
    int past_basic = 0;
    int past_factored = 0;
    for (int round = 0; round < 300; ++round) {
        SCOPED_TRACE(round);
        const Index m = 1 + draw.below(3);
        const Index n = m + 3 + draw.below(3);
        Dense rows(at(m), Values(at(n)));
        for (Index i = 0; i < m; ++i) {
            for (Index j = 0; j < n; ++j) {
                rows[at(i)][at(j)] = static_cast<double>(draw.below(5) - 2) + (i == j ? 9.0 : 0.0);
            }
        }
        Dense g(at(n), Values(at(n)));
        for (Values &r : g) {
            for (double &v : r) {
                v = static_cast<double>(draw.below(5) - 2);
            }
        }
        Dense h(at(n), Values(at(n), 0.0)); // g'g + 1
        for (std::size_t i = 0; i < at(n); ++i) {
            for (std::size_t j = 0; j < at(n); ++j) {
                h[i][j] = i == j ? 1.0 : 0.0;
                for (std::size_t k = 0; k < at(n); ++k) {
                    h[i][j] += g[k][i] * g[k][j];
                }
            }
        }
        std::vector<Index> basic;
        for (Index i = 0; i < m; ++i) {
            basic.push_back(i);
        }
        // Two or three labels in the factor and one that moves, structurals and slacks.
        std::vector<Index> others;
        for (Index l = m; l < n + m; ++l) {
            others.insert(others.begin() + draw.below(static_cast<Index>(others.size()) + 1), l);
        }
        const Index q = others.back();
        const std::vector<Index> reduced(others.begin(), others.begin() + 2 + draw.below(2));
        Case c(rows, h, basic, reduced);
        const std::size_t total = at(n + m);
        const auto expect_rows = [&](const Values &d) {
            const Values rate = c.rates(d);
            for (std::size_t i = 0; i < at(m); ++i) {
                EXPECT_NEAR(rate[i], d[at(n) + i], 1e-12 * (1.0 + largest(d))) << "row " << i;
            }
        };
        std::vector<Values> z; // the null-space columns
        for (const Index l : reduced) {
            const ReducedFactor none(1);
            z.emplace_back(total);
            ASSERT_EQ(released_direction({c.a(), c.h.view(), none, *c.solver}, l, 1.0, z.back()),
                      R::kNone);
            expect_rows(z.back());
        }

        Values multiplier(total);
        for (double &v : multiplier) {
            v = static_cast<double>(draw.below(9) - 4);
        }
        Values d(total);
        ASSERT_EQ(newton_direction(c.system(), multiplier, d), R::kNone);
        expect_rows(d);
        for (std::size_t k = 0; k < z.size(); ++k) {
            EXPECT_NEAR(c.curvature(z[k], d), -multiplier[at(reduced[k])], 1e-9);
        }

        const double entry = draw.below(2) == 0 ? 1.0 : -1.0;
        ASSERT_EQ(released_direction(c.system(), q, entry, d), R::kNone);
        ASSERT_EQ(make_conjugate(c.system(), q, d), R::kNone);
        expect_rows(d);
        EXPECT_EQ(d[at(q)], entry);
        for (const Index l : others) {
            if (l != q && c.factor.position(l) < 0) {
                EXPECT_EQ(d[at(l)], 0.0);
            }
        }
        for (const Values &column : z) {
            EXPECT_NEAR(c.curvature(column, d), 0.0, 1e-9 * (1.0 + largest(d)));
        }

        // The residuals that a given correction makes give it back.
        Values e(total, 0.0);
        Values dy(at(m));
        for (Index l = 0; l < n + m; ++l) {
            if (l < m || c.factor.position(l) >= 0) {
                e[at(l)] = static_cast<double>(draw.below(9) - 4);
            }
        }
        for (double &v : dy) {
            v = static_cast<double>(draw.below(9) - 4);
        }
        Values rho = c.rates(e);
        for (std::size_t i = 0; i < at(m); ++i) {
            rho[i] = e[at(n) + i] - rho[i];
        }
        Values omega(total, 0.0); // a_l'dy - (H e)_l
        for (std::size_t i = 0; i < at(m); ++i) {
            omega[at(n) + i] = -dy[i];
            for (std::size_t l = 0; l < at(n); ++l) {
                omega[l] += rows[i][l] * dy[i];
            }
        }
        for (std::size_t l = 0; l < at(n); ++l) {
            for (std::size_t k = 0; k < at(n); ++k) {
                omega[l] -= h[l][k] * e[k];
            }
        }
        Values found(total);
        Values found_dy(at(m));
        ASSERT_EQ(ray_correction(c.system(), rho, omega, found, found_dy), R::kNone);
        for (std::size_t l = 0; l < total; ++l) {
            EXPECT_NEAR(found[l], e[l], 1e-9) << l;
        }
        for (std::size_t i = 0; i < at(m); ++i) {
            EXPECT_NEAR(found_dy[i], dy[i], 1e-8) << i;
        }

        for (const Index l : {draw.below(m), reduced[at(draw.below(2))]}) {
            const bool is_basic = l < m;
            const Values row = is_basic ? c.row_of(l) : Values{};
            // r is the Newton direction for the rates of l with the other sign.
            Values rate(total, 0.0);
            for (std::size_t k = 0; k < z.size(); ++k) {
                rate[at(reduced[k])] = -z[k][at(l)];
            }
            Values r(total);
            ASSERT_EQ(newton_direction(c.system(), rate, r), R::kNone);
            // The norm over the entries by label, and the one that sums the rows.
            const std::span<const double> x = std::span<const double>(r).first(at(n));
            const double by_label =
                direction_norm(x, std::span<const double>(r).subspan(at(n))).value;
            const double by_sums = direction_norm(x, c.rates(r)).value;
            EXPECT_NEAR(by_label, by_sums, 1e-12 * by_sums);
            const bool counts = rate_beyond_noise(r[at(l)], by_sums);
            EXPECT_EQ(rate_beyond_noise(r[at(l)], by_label), counts);

            Values past = d;
            const R why = direction_past_side(c.system(), q, l, row, past);
            ASSERT_EQ(why, counts ? R::kNone : R::kVanishes) << to_string(why);
            if (!counts) {
                EXPECT_EQ(past, d);
                continue;
            }
            ++(is_basic ? past_basic : past_factored);
            expect_rows(past);
            EXPECT_EQ(past[at(l)], 0.0);
            EXPECT_EQ(past[at(q)], entry);
            // Conjugate to z_i t_j - z_j t_i, which leaves l where it is.
            for (std::size_t i = 0; i < z.size(); ++i) {
                for (std::size_t j = 0; j < i; ++j) {
                    const double found = c.curvature(z[i], past) * z[j][at(l)] -
                                         c.curvature(z[j], past) * z[i][at(l)];
                    EXPECT_NEAR(found, 0.0, 1e-9 * (1.0 + largest(past)));
                }
            }
        }
    }
    EXPECT_GT(past_basic, 100);
    EXPECT_EQ(past_factored, 300);
}

// ---- without a direction -----------------------------------------------------------------------

// Every call that needs the factor, for BasicVariable with x1 in it.
template <typename F> void each_call(Case &c, BasisSolver &solver, F &&f) {
    const Values row = c.row_of(0);
    const DirectionSystem s = c.system(solver);
    f("newton", [&](Values &d) { return newton_direction(s, Values(4, 1.0), d); });
    f("conjugate", [&](Values &d) { return make_conjugate(s, 2, d); });
    f("past", [&](Values &d) { return direction_past_side(s, 2, 0, row, d); });
}
const Values kBefore{2.0, 0.0, -1.0, 0.0};

TEST_F(SearchDirection, WithoutAFactorNothingIsSolved) {
    BasicVariable c({1});
    c.factor.lose();
    int calls = 0;
    Hooked solver(*c.solver, [&](int, std::span<double>) -> std::optional<BasisSolver::Answer> {
        ++calls;
        return std::nullopt;
    });
    each_call(c, solver, [&](const char *name, auto &&call) {
        Values d = kBefore;
        EXPECT_EQ(call(d), R::kNoFactor) << name;
        EXPECT_EQ(d, kBefore) << name;
    });
    EXPECT_EQ(calls, 0);
    Values d(4);
    EXPECT_EQ(released_direction(c.system(solver), 2, -1.0, d), R::kNone); // it needs none
    EXPECT_EQ(d, kBefore);
}

TEST_F(SearchDirection, WithoutALabelInTheFactor) {
    BasicVariable c({});
    int calls = 0;
    Hooked solver(*c.solver, [&](int, std::span<double>) -> std::optional<BasisSolver::Answer> {
        ++calls;
        return std::nullopt;
    });
    Values d = kBefore;
    EXPECT_EQ(make_conjugate(c.system(solver), 2, d), R::kNone);
    EXPECT_EQ(d, kBefore);
    EXPECT_EQ(calls, 0);
}

TEST_F(SearchDirection, AProblemWithoutRows) {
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
    } solver;
    const std::vector<Index> start{0, 0, 0, 0};
    const Hessian h({{2.0, 1.0, 1.0}, {1.0, 2.0, 0.0}, {1.0, 0.0, 5.0}});
    ReducedFactor factor(3);
    ASSERT_TRUE(factor.append(0, Values{2.0}));
    ASSERT_TRUE(factor.append(1, Values{1.0, 2.0}));
    const DirectionSystem s{{0, start, {}, {}}, h.view(), factor, solver};
    Values d(3);
    ASSERT_EQ(newton_direction(s, Values{-3.0, 0.0, 1.0}, d), R::kNone);
    expect_near(d, {2.0, -1.0, 0.0});
    ASSERT_EQ(released_direction(s, 2, 1.0, d), R::kNone);
    EXPECT_EQ(d, (Values{0.0, 0.0, 1.0}));
    ASSERT_EQ(make_conjugate(s, 2, d), R::kNone); // M w = (-1, 0)
    expect_near(d, {-2.0 / 3.0, 1.0 / 3.0, 1.0});
    ASSERT_EQ(direction_past_side(s, 2, 1, {}, d), R::kNone); // r = (-1/3, 2/3, 0)
    expect_near(d, {-0.5, 0.0, 1.0});
}

TEST_F(SearchDirection, ASolveWithoutASolution) {
    using A = BasisSolver::Answer;
    BasicVariable c({1});
    for (const auto &[answer, reason] :
         {std::pair{A::kFailed, R::kSolveFailed}, std::pair{A::kBasisChanged, R::kBasisChanged}}) {
        const A given = answer;
        const R expected = reason;
        for (int when = 0; when < 2; ++when) { // make_conjugate alone has a second one
            Hooked solver(*c.solver, [&](int call, std::span<double>) {
                return call == when ? std::optional(given) : std::nullopt;
            });
            Values d = kBefore;
            EXPECT_EQ(make_conjugate(c.system(solver), 2, d), expected) << when;
            EXPECT_EQ(d, kBefore);
        }
        Hooked solver(*c.solver, [&](int, std::span<double>) { return std::optional(given); });
        each_call(c, solver, [&](const char *name, auto &&call) {
            Values d = kBefore;
            EXPECT_EQ(call(d), expected) << name;
            EXPECT_EQ(d, kBefore) << name;
        });
        Values d = kBefore;
        EXPECT_EQ(released_direction(c.system(solver), 2, 1.0, d), expected);
        EXPECT_EQ(d, kBefore);
    }
}

// The solver says that all is well, and its basic labels are others.
TEST_F(SearchDirection, ABasisThatChangedUnderASolution) {
    class Other final : public BasisSolver {
      public:
        std::vector<Index> basic{0};
        std::span<const Index> labels() const override { return basic; }
        BasisSigma sigma() const override { return {}; }
        Answer solve(std::span<const double> /*rhs*/, std::span<double> /*x*/) override {
            basic = {3};
            return Answer::kSolved;
        }
        Answer solve_transpose(std::span<const double> /*c*/, std::span<double> /*y*/) override {
            basic = {3};
            return Answer::kSolved;
        }
    } solver;
    BasicVariable c({1});
    each_call(c, solver, [&](const char *name, auto &&call) {
        solver.basic = {0};
        Values d = kBefore;
        EXPECT_EQ(call(d), R::kBasisChanged) << name;
        EXPECT_EQ(d, kBefore) << name;
    });
}

TEST_F(SearchDirection, NumbersThatAreNotFinite) {
    BasicVariable c({1});
    for (const double bad : {kNaN, kInf}) {
        SCOPED_TRACE(bad);
        // The last solve of each call.
        const auto spoil = [&](int which) {
            return
                [&bad, which](int call, std::span<double> x) -> std::optional<BasisSolver::Answer> {
                    if (call == which) {
                        x[0] = bad;
                    }
                    return std::nullopt;
                };
        };
        const Values row = c.row_of(0);
        Values d = kBefore;
        Hooked newton(*c.solver, spoil(0));
        EXPECT_EQ(newton_direction(c.system(newton), Values(4, 1.0), d), R::kNotFinite);
        Hooked conjugate(*c.solver, spoil(1));
        EXPECT_EQ(make_conjugate(c.system(conjugate), 2, d), R::kNotFinite);
        Hooked past(*c.solver, spoil(0));
        EXPECT_EQ(direction_past_side(c.system(past), 2, 0, row, d), R::kNotFinite);
        Hooked released(*c.solver, spoil(0));
        EXPECT_EQ(released_direction(c.system(released), 2, 1.0, d), R::kNotFinite);
        EXPECT_EQ(d, kBefore);
    }
    // H p overflows, and then t = d_l / r_l, which is 4 d_l. A compiler that may reorder products
    // can form t r_j without that overflow, as d_l (r_j / r_l): then only a test of t itself sees
    // it, and no test of the entries, however it reads them.
    Case large = three_free(1.0, 2.0);
    const Values huge{0.0, 0.0, 0x1p1023, 0x1p1023};
    Values d = huge;
    EXPECT_EQ(make_conjugate(large.system(), 2, d), R::kNotFinite);
    EXPECT_EQ(d, huge);
    const Values stopped{0.0, 0x1p1023, 1.0, 1.0};
    d = stopped;
    EXPECT_EQ(direction_past_side(large.system(), 2, 1, {}, d), R::kNotFinite);
    EXPECT_EQ(d, stopped);
    for (const bool before : {false, true}) { // without a direction nothing is said of it
        bool cancelled = before;
        EXPECT_EQ(direction_past_side(large.system(), 2, 1, {}, d, &cancelled), R::kNotFinite);
        EXPECT_EQ(cancelled, before);
    }
    // t = 2^1017 is finite. The slack has r = 2^8, and 2^1025 is what it changes by, in whatever
    // order the products are formed: only the test of the entries sees that.
    Case steep({{1.0, 0x1p10, 1.0}}, {{1.0, 0.0, 1.0}, {0.0, 4.0, 2.0}, {1.0, 2.0, 9.0}}, {3},
               {0, 1});
    const Values far{0.0, 0x1p1015, 1.0, 1.0};
    d = far;
    for (const bool before : {false, true}) {
        bool cancelled = before;
        EXPECT_EQ(direction_past_side(steep.system(), 2, 1, {}, d, &cancelled), R::kNotFinite);
        EXPECT_EQ(cancelled, before);
        EXPECT_EQ(d, far);
    }
}

// M = 2^-1020 I and the multipliers -8: u = 2^1023 at each label, and the row sums to no double.
TEST_F(SearchDirection, ARightSideThatIsNotFiniteIsNotSolvedFor) {
    Dense h(4, Values(4, 0.0));
    for (std::size_t j = 0; j < 4; ++j) {
        h[j][j] = 0x1p-1020;
    }
    Case c({{1.0, 1.0, 1.0, 1.0}}, h, {4}, {});
    for (Index l = 0; l < 4; ++l) {
        Values column(at(l) + 1, 0.0);
        column.back() = 0x1p-1020;
        ASSERT_TRUE(c.factor.append(l, column));
    }
    int calls = 0;
    Hooked solver(*c.solver, [&](int, std::span<double>) -> std::optional<BasisSolver::Answer> {
        ++calls;
        return std::nullopt;
    });
    Values d(5, 7.0);
    EXPECT_EQ(newton_direction(c.system(solver), Values(5, -8.0), d), R::kNotFinite);
    EXPECT_EQ(calls, 0);
    EXPECT_EQ(d, Values(5, 7.0));
}

// M = (1, -k; -k, k^2 + 1), so r = (k, 1) for x1, which is taken off once: (0, 0, 1) is left.
TEST_F(SearchDirection, WhatIsLeftPastASideCanBeSmall) {
    for (const double k : {0x1p20, 0x1p21}) {
        Case c({{0.0, 0.0, 1.0}}, Dense(3, Values(3, 1.0)), {3}, {});
        ASSERT_TRUE(c.factor.append(0, Values{1.0}));
        ASSERT_TRUE(c.factor.append(1, Values{-k, k * k + 1.0}));
        Values d{k, 1.0, 1.0, 1.0};
        bool cancelled = k == 0x1p20;
        ASSERT_EQ(direction_past_side(c.system(), 2, 1, {}, d, &cancelled), R::kNone);
        EXPECT_EQ(d, (Values{0.0, 0.0, 1.0, 1.0}));
        EXPECT_EQ(cancelled, k == 0x1p21);
        d = {k, 1.0, 1.0, 1.0};
        EXPECT_EQ(direction_past_side(c.system(), 2, 1, {}, d), R::kNone); // it need not be given
        // The same with what is taken off below 0.
        d = {-k, -1.0, 1.0, 1.0};
        cancelled = k == 0x1p20;
        ASSERT_EQ(direction_past_side(c.system(), 2, 1, {}, d, &cancelled), R::kNone);
        EXPECT_EQ(d, (Values{0.0, 0.0, 1.0, 1.0}));
        EXPECT_EQ(cancelled, k == 0x1p21);
    }
    // The largest entry that is left counts, not the last one: 1 at x2 and 1/2 at the slack.
    Case c({{0.0, 0.0, 0.5}}, Dense(3, Values(3, 1.0)), {3}, {});
    ASSERT_TRUE(c.factor.append(0, Values{1.0}));
    ASSERT_TRUE(c.factor.append(1, Values{-0x1p20, 0x1p40 + 1.0}));
    Values d{0x1p20, 1.0, 1.0, 0.5};
    bool cancelled = true;
    ASSERT_EQ(direction_past_side(c.system(), 2, 1, {}, d, &cancelled), R::kNone);
    EXPECT_EQ(d, (Values{0.0, 0.0, 1.0, 0.5}));
    EXPECT_FALSE(cancelled);
}

TEST_F(SearchDirection, WrongInputIsRefused) {
    BasicVariable c({1});
    const DirectionSystem s = c.system();
    const Values m(4, 0.0);
    const Values row{0.5};
    Values d(4, 0.0);
    Values shorter(3, 0.0);
    const auto refused = [](auto &&call) { EXPECT_THROW((void)call(), std::invalid_argument); };
    refused([&] { return newton_direction(s, m, shorter); });
    refused([&] { return newton_direction(s, shorter, d); });
    refused([&] { return released_direction(s, 2, 1.0, shorter); });
    refused([&] { return released_direction(s, 2, 0.0, d); });
    refused([&] { return released_direction(s, 2, kNaN, d); });
    for (const Index q : {-1, 0, 1, 4}) { // none, basic, in the factor, not there
        SCOPED_TRACE(q);
        refused([&] { return released_direction(s, q, 1.0, d); });
        refused([&] { return make_conjugate(s, q, d); });
        refused([&] { return direction_past_side(s, q, 0, row, d); });
    }
    for (const Index l : {-1, 2, 3, 4}) {
        SCOPED_TRACE(l);
        refused([&] { return direction_past_side(s, 2, l, {}, d); });
        refused([&] { return direction_past_side(s, 2, l, row, d); });
    }
    refused([&] { return direction_past_side(s, 2, 0, {}, d); });  // basic without its row
    refused([&] { return direction_past_side(s, 2, 1, row, d); }); // in the factor with one
    const Hessian small({{1.0}});
    refused(
        [&] { return released_direction({c.a(), small.view(), c.factor, *c.solver}, 2, 1.0, d); });
    for (const Index l : {0, 9}) { // a basic label in the factor, and one that is not there
        SCOPED_TRACE(l);
        ReducedFactor wrong(1);
        (void)wrong.append(l, Values{1.0});
        refused(
            [&] { return released_direction({c.a(), c.h.view(), wrong, *c.solver}, 2, 1.0, d); });
    }
    BasicVariable none({});
    refused([&] { return newton_direction(none.system(), m, d); });
    refused([&] { return direction_past_side(none.system(), 2, 0, row, d); });
}

// ---- a correction ------------------------------------------------------------------------------

// The direction of ABasicVariable is (3/4, 5/2, -1, 0) with the multiplier 3/2.
TEST_F(SearchDirection, OneCorrection) {
    BasicVariable c({1});
    Values e(4, 7.0);
    Values dy(1, 7.0);
    // At (1, 2, -1, 0) with 1: H d = (4, 1, 1), so omega = (2, 0) at x0 and x1.
    ASSERT_EQ(ray_correction(c.system(), Values{0.0}, Values{2.0, 0.0, 9.0, 9.0}, e, dy), R::kNone);
    expect_near(e, {-0.25, 0.5, 0.0, 0.0});
    expect_near(dy, {0.5});
    // At (1, 5/2, -1, 0) with 1: the row is 1/2, omega = (2, 1/2).
    ASSERT_EQ(ray_correction(c.system(), Values{0.5}, Values{2.0, 0.5, 9.0, 9.0}, e, dy), R::kNone);
    expect_near(e, {-0.25, 0.0, 0.0, 0.0});
    expect_near(dy, {0.5});

    BasicVariable none({}); // the row alone
    ASSERT_EQ(ray_correction(none.system(), Values{0.5}, Values{2.0, 0.5, 9.0, 9.0}, e, dy),
              R::kNone);
    EXPECT_EQ(e, (Values{-0.25, 0.0, 0.0, 0.0}));
    EXPECT_EQ(dy, Values{0.0});
}

TEST_F(SearchDirection, ACorrectionThatFails) {
    using A = BasisSolver::Answer;
    BasicVariable c({1});
    const Values rho{0.5};
    const Values omega{2.0, 0.5, 9.0, 9.0};
    Values e(4, 7.0);
    Values dy(1, 7.0);
    const auto expect = [&](BasisSolver &solver, R reason) {
        EXPECT_EQ(ray_correction(c.system(solver), rho, omega, e, dy), reason);
        EXPECT_EQ(e, Values(4, 7.0));
        EXPECT_EQ(dy, Values(1, 7.0));
    };
    for (int when = 0; when < 4; ++when) {
        SCOPED_TRACE(when);
        Hooked failing(*c.solver, [&](int call, std::span<double>) {
            return call == when ? std::optional(A::kFailed) : std::nullopt;
        });
        expect(failing, R::kSolveFailed);
        Hooked changing(*c.solver, [&](int call, std::span<double>) {
            return call == when ? std::optional(A::kBasisChanged) : std::nullopt;
        });
        expect(changing, R::kBasisChanged);
        int calls = 0;
        Hooked spoiling(*c.solver, [&](int call, std::span<double> x) -> std::optional<A> {
            x[0] = call == when ? kInf : x[0];
            calls = call + 1;
            return std::nullopt;
        });
        expect(spoiling, R::kNotFinite);
        EXPECT_EQ(calls, when + 1); // no solver is asked for what comes of it
    }
    Values one(1);
    Values two(2);
    const auto refused = [](auto &&call) { EXPECT_THROW((void)call(), std::invalid_argument); };
    refused([&] { return ray_correction(c.system(), two, omega, e, dy); });
    refused([&] { return ray_correction(c.system(), rho, one, e, dy); });
    refused([&] { return ray_correction(c.system(), rho, omega, one, dy); });
    refused([&] { return ray_correction(c.system(), rho, omega, e, two); });
    refused([&] { return ray_correction(c.system(), two, omega, e, two); });
    c.factor.lose();
    expect(*c.solver, R::kNoFactor);
}

// omega counts at x0 and x1 alone. A sum with H e that overflows at x0 is not given to the solver.
TEST_F(SearchDirection, ACorrectionReadsOmegaAtItsLabels) {
    BasicVariable c({1});
    int calls = 0;
    Hooked solver(*c.solver, [&](int, std::span<double>) -> std::optional<BasisSolver::Answer> {
        ++calls;
        return std::nullopt;
    });
    Values e(4);
    Values dy(1);
    ASSERT_EQ(ray_correction(c.system(solver), Values{0.0}, Values{2.0, 0.0, kNaN, kInf}, e, dy),
              R::kNone);
    expect_near(e, {-0.25, 0.5, 0.0, 0.0});
    EXPECT_EQ(calls, 4);
    calls = 0;
    // e = -2^1020 at x0, H e = -2^1022.
    EXPECT_EQ(ray_correction(c.system(solver), Values{0x1p1021}, Values{-0x1.8p1023, 0.0, 0.0, 0.0},
                             e, dy),
              R::kNotFinite);
    EXPECT_EQ(calls, 1);
}

// H e overflows at x2, which is neither basic nor in the factor: no solve reads that.
TEST_F(SearchDirection, ACorrectionWithAProductThatIsNotFinite) {
    Case c({{1.0, 1.0, 1.0}}, {{1.0, 0.0, 0x1p1000}, {0.0, 1.0, 0.0}, {0x1p1000, 0.0, 1.0}}, {0},
           {1});
    Values e(4, 7.0);
    Values dy(1, 7.0);
    EXPECT_EQ(ray_correction(c.system(), Values{0x1p100}, Values(4, 0.0), e, dy), R::kNotFinite);
    EXPECT_EQ(e, Values(4, 7.0));
    EXPECT_EQ(dy, Values(1, 7.0));
}

// ---- the line ----------------------------------------------------------------------------------

TEST_F(SearchDirection, TheLineIsTurnedDownhill) {
    const Hessian h({{2.0, 1.0}, {1.0, -3.0}});
    const Values none(2, 0.0);
    DirectionLine line;
    Values d{1.0, 2.0, 5.0}; // with the rate of a slack
    read_line(h.view(), Values{3.0, -1.0}, none, d, line);
    EXPECT_TRUE(line.turned);
    EXPECT_EQ(d, (Values{-1.0, -2.0, -5.0}));
    EXPECT_EQ(line.product, (Values{-4.0, 5.0}));
    EXPECT_EQ(line.product_error.size(), 2U);
    EXPECT_TRUE(line.model.valid);
    EXPECT_EQ(line.model.gamma_hat, -1.0);
    EXPECT_EQ(line.model.kappa_hat, -6.0);
    read_line(h.view(), Values{3.0, -1.0}, none, d, line);
    EXPECT_FALSE(line.turned);
    EXPECT_EQ(d, (Values{-1.0, -2.0, -5.0}));
    read_line(h.view(), Values{2.0, -1.0}, none, d, line); // no slope: the way stays
    EXPECT_FALSE(line.turned);
    EXPECT_EQ(line.model.gamma_hat, 0.0);
    EXPECT_EQ(d, (Values{-1.0, -2.0, -5.0}));
}

TEST_F(SearchDirection, ALineThatOverflows) {
    const Hessian h({{0x1p1000}});
    DirectionLine line;
    Values d{1.0};
    read_line(h.view(), Values{1.0}, Values{0.0}, d, line);
    ASSERT_TRUE(line.model.valid); // nothing of an earlier line may stay
    ASSERT_TRUE(line.turned);
    d = {0x1p100};
    read_line(h.view(), Values{1.0}, Values{0.0}, d, line); // H d
    EXPECT_FALSE(line.model.valid);
    EXPECT_FALSE(line.turned);
    d = {0x1p20};
    read_line(h.view(), Values{0x1p1010}, Values{0.0}, d, line); // the slope
    EXPECT_FALSE(line.model.valid);
    EXPECT_FALSE(line.turned);
    EXPECT_EQ(d, Values{0x1p20});
}

TEST_F(SearchDirection, ALineOfWrongSizesIsRefused) {
    const Hessian h({{2.0, 1.0}, {1.0, -3.0}});
    DirectionLine line;
    Values two(2, 0.0);
    Values one(1, 0.0);
    EXPECT_THROW(read_line(h.view(), one, two, two, line), std::invalid_argument);
    EXPECT_THROW(read_line(h.view(), two, one, two, line), std::invalid_argument);
    EXPECT_THROW(read_line(h.view(), two, two, one, line), std::invalid_argument);
    // A product H d that is no double does not hide a wrong size.
    const Hessian large({{0x1p1000, 0.0}, {0.0, 1.0}});
    Values d{0x1p100, 0.0};
    read_line(large.view(), two, two, d, line);
    ASSERT_FALSE(line.model.valid);
    EXPECT_THROW(read_line(large.view(), one, two, d, line), std::invalid_argument);
    EXPECT_THROW(read_line(large.view(), two, one, d, line), std::invalid_argument);
}

// q(x) = x0^2 + x0 x1 - 3/2 x1^2 along (1, 2), where the gradient is (-4, 1): slope -2, and
// d'Hd = 2 + 4 - 12.
TEST_F(SearchDirection, SlopeAndCurvatureOfALine) {
    const Hessian h({{2.0, 1.0}, {1.0, -3.0}});
    LineRates line = line_rates(h.view(), Values{-4.0, 1.0}, Values{1.0, 2.0});
    EXPECT_EQ(line.slope, -2.0);
    EXPECT_EQ(line.curvature, -6.0);
    line = line_rates(h.view(), Values{-4.0, kNaN}, Values{1.0, 0.0}); // x1 does not move
    EXPECT_EQ(line.slope, -4.0);
    EXPECT_EQ(line.curvature, 2.0);
    line = line_rates(h.view(), Values{-0x1p1000, 0.0}, Values{0x1p600, 0.0}); // no doubles
    EXPECT_EQ(line.slope, -kInf);
    EXPECT_EQ(line.curvature, kInf);
    EXPECT_THROW((void)line_rates(h.view(), Values(1), Values(2)), std::invalid_argument);
    EXPECT_THROW((void)line_rates(h.view(), Values(2), Values(1)), std::invalid_argument);
}

// Along (1, -1) the terms of x0^2 / 2 + x0 x1 + (1 + e) x1^2 / 2 cancel but for e. Two rows with
// two entries each: the sum of the sizes, 4 + e, is rounded four times, and e counts if it is not
// below 16 units. A sum without cancellation counts however small it is.
TEST_F(SearchDirection, ACurvatureWithinItsRoundingIsZero) {
    const auto curvature = [](double e) {
        const Hessian h({{1.0, 1.0}, {1.0, 1.0 + e}});
        return line_rates(h.view(), Values{0.0, 0.0}, Values{1.0, -1.0}).curvature;
    };
    EXPECT_EQ(curvature(0x1p-48), 0x1p-48);
    EXPECT_EQ(curvature(-0x1p-48), -0x1p-48);
    EXPECT_EQ(curvature(0x1p-50), 0.0);
    EXPECT_EQ(curvature(-0x1p-50), 0.0);
    const Hessian small({{0x1p-900, 0.0}, {0.0, 0x1p-1000}});
    EXPECT_EQ(line_rates(small.view(), Values{0.0, 0.0}, Values{0.0, 1.0}).curvature, 0x1p-1000);
}

// The objective is x1^2 / 2, and along (1, 0) it is flat. An entry of x1 that the rounding of the
// direction can have left there makes no curvature, whatever the length of the direction; a larger
// one does. An entry that is 0 is exact, and an entry of H beside it does not count, however large
// it is. Beside one that is not 0 a large entry of H hides a real curvature.
TEST_F(SearchDirection, ACurvatureWithinTheRoundingOfTheDirectionIsZero) {
    const Hessian h({{0.0, 0.0}, {0.0, 1.0}});
    for (const double length : {1.0, 1024.0}) {
        const auto curvature = [&](double e) {
            return line_rates(h.view(), Values{0.0, 0.0}, Values{length, length * e}).curvature;
        };
        EXPECT_EQ(curvature(0x1p-52), 0.0);
        EXPECT_EQ(curvature(-0x1p-52), 0.0);
        EXPECT_EQ(curvature(0x1p-50), length * length * 0x1p-100);
    }
    const Hessian apart({{1.0, 0x1p120}, {0x1p120, 0x1p120}});
    EXPECT_EQ(line_rates(apart.view(), Values{0.0, 0.0}, Values{1.0, 0.0}).curvature, 1.0);
    EXPECT_EQ(line_rates(apart.view(), Values{0.0, 0.0}, Values{1.0, 0x1p-200}).curvature, 0.0);
}

TEST_F(SearchDirection, TheWayToTheMinimizer) {
    EXPECT_EQ(way_to_minimizer({-3.0, 2.0}), 1.5);
    EXPECT_EQ(way_to_minimizer({0.0, 2.0}), 0.0);
    EXPECT_EQ(way_to_minimizer({-3.0, 0.0}), kInf);
    EXPECT_EQ(way_to_minimizer({-3.0, -2.0}), kInf);
    EXPECT_EQ(way_to_minimizer({0.0, 0.0}), kInf);
    EXPECT_EQ(way_to_minimizer({-0x1p600, 0x1p-600}), kInf); // the quotient is no double
}

TEST_F(SearchDirection, EveryReasonHasAName) {
    std::vector<std::string> names;
    for (int r = 0; r <= static_cast<int>(R::kVanishes); ++r) {
        names.emplace_back(to_string(static_cast<R>(r)));
        EXPECT_NE(names.back(), "?");
        EXPECT_EQ(std::count(names.begin(), names.end(), names.back()), 1);
    }
}

} // namespace
