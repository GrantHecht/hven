// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// A run over the superbasic labels in which a solve of the basis layer itself factorizes again or
// repairs the basis: reachable at a chosen solve only through the seam on the LU library's answers
// (hven/detail/qp/kernel/basis_factor_seam.h).

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/basis_factor_seam.h>
#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/reduced_factor.h>
#include <hven/detail/qp/kernel/reduced_hessian_run.h>
#include <hven/detail/qp/kernel/reduced_unit_seam.h>

#include "qp/support/reduced_run_test_support.h"

namespace {

using namespace hven::reduced_run_test;
namespace cert = hven::detail::cert;
using hven::basis_test::Scene;
using hven::basis_test::sigma_min_at_least;
using hven::detail::basis::BasisLayer;
using hven::detail::basis::LabelState;
using hven::detail::basis::LayerEvent;
using hven::detail::cert::EvidenceClass;
using S = LabelState;
using Seam = hven::detail::testing::BasisFactorSeam;
using Unit = hven::detail::testing::ReducedUnitSeam;

// Three rows, five columns. x1 has left the basis for the slack of row 1, which stands between x0
// and x2 until the basis is factorized again. Superbasic: x1, x3 and the slack of row 0.
class ReducedHessianRunSeams : public ::testing::Test {
  protected:
    void SetUp() override {
        if (!hven::detail::cert::FpEnvGuard::supported()) {
            GTEST_SKIP() << "no guard for this environment";
        }
        Seam::reset();
        std::vector<S> seed(8, S::kNonbasic);
        seed[0] = seed[1] = seed[2] = S::kBasic;
        ASSERT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
        ASSERT_EQ(layer.exchange({1, 6}, t.point()).event, LayerEvent::kDone);
        for (const Index l : reduced) {
            ASSERT_TRUE(layer.to_superbasic(l));
        }
        ASSERT_EQ(layer.certify(t.point()).event, LayerEvent::kDone);
        before.assign(layer.labels().begin(), layer.labels().end());
        ASSERT_TRUE(layer.factor().certified_bound().defined());
        ASSERT_EQ(layer.factor().updates(), 1);
    }
    void TearDown() override { Seam::reset(); }

    // The solve numbered `when` from here on has no finite result. In a run without a surprise
    // each call makes one.
    static void spoil(int when) {
        Seam::on_solve = [when, k = 0](Seam::Solve, std::span<double> out) mutable {
            if (k++ == when) {
                out[0] = std::numeric_limits<double>::quiet_NaN();
            }
        };
    }

    Scene t{Problem::from_rows(
        {{2.0, 1.0, 0.0, 1.0, 0.0}, {1.0, 0.0, 3.0, 0.0, 1.0}, {0.0, 1.0, 1.0, 2.0, 1.0}})};
    BasisLayer layer;
    std::vector<Index> reduced{1, 3, 5};
    std::vector<Index> before;
    Dense h{{2.0, 0.3, 0.0, 0.0, 0.0},
            {0.3, 2.0, 0.0, 0.0, 0.0},
            {0.0, 0.0, 2.0, -0.7, 0.0},
            {0.0, 0.0, -0.7, 2.0, 0.0},
            {0.0, 0.0, 0.0, 0.0, 2.0}};
};

// The larger of the estimate and the reading, and no number where one of them is none. A basis of
// slacks has no reading, and a factorization that was never made has no estimate.
TEST_F(ReducedHessianRunSeams, TheConditionOfTheBasis) {
    const double estimate = layer.factor().condition_estimate();
    ASSERT_GT(estimate, 1.0);
    ASSERT_LT(estimate, 1e3);
    const double inf = std::numeric_limits<double>::infinity();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    for (const auto &[reading, expected] :
         {std::pair{0.5, estimate}, {1e6, 1e6}, {inf, inf}, {nan, inf}}) {
        Seam::on_condition = [value = reading](double &kappa) { kappa = value; };
        EXPECT_EQ(estimated_condition(layer.factor()), expected) << reading;
    }
    Seam::on_condition = [](double &) { ADD_FAILURE() << "a reading of slacks"; };
    std::vector<S> slacks(8, S::kNonbasic);
    slacks[5] = slacks[6] = slacks[7] = S::kBasic;
    ASSERT_EQ(layer.start(t.p.view(), t.box(), slacks, t.point()).event, LayerEvent::kDone);
    EXPECT_EQ(estimated_condition(layer.factor()), 1.0);
    EXPECT_EQ(estimated_condition(hven::detail::basis::BasisFactor{}), inf);
}

// The factors carry an update, so the layer makes new ones and solves again. The basis is the same
// in another order: the bound of sigma read before holds, and so does the result.
TEST_F(ReducedHessianRunSeams, ASolveThatFactorizesAgain) {
    for (int when = 0; when < 6; ++when) {
        SCOPED_TRACE(when);
        Seam::reset();
        SetUp();
        ASSERT_FALSE(HasFatalFailure());
        const double sigma = layer.factor().certified_bound().sigma_lo;
        const Index made = layer.factor().counters().working_factorizations;
        LayerSolver solver(layer, t.point());
        spoil(when);
        const ReducedRun run = run_on(t.p, h, reduced, solver);
        Seam::reset();
        EXPECT_EQ(layer.factor().counters().working_factorizations, made + 1);
        EXPECT_TRUE(solver.refactorized());
        EXPECT_EQ(solver.outcome().event, LayerEvent::kDone);
        const std::vector<Index> after(layer.labels().begin(), layer.labels().end());
        EXPECT_NE(before, after); // the order
        expect_consistent(run, 3);
        ASSERT_TRUE(run.positive_definite) << to_string(run.reason);
        EXPECT_EQ(run.columns, 3);
        EXPECT_EQ(run.sigma.evidence, EvidenceClass::kCertified);
        EXPECT_EQ(run.sigma.value, sigma);
        EXPECT_TRUE(sigma_min_at_least(t.p.basis(after), 3, run.sigma.value));
        const ExactReduced exact(t.p, h, after, reduced);
        EXPECT_TRUE(exact.within(run));
        EXPECT_TRUE(exact.at_least(run.in_units));
        EXPECT_LT(run.in_units.error, 1e-12);
    }
}

// The factors are fresh, and a rank reading calls x0 dependent: the layer repairs the basis.
TEST_F(ReducedHessianRunSeams, ASolveThatRepairsTheBasis) {
    for (int when = 0; when < 6; ++when) {
        SCOPED_TRACE(when);
        Seam::reset();
        SetUp();
        ASSERT_FALSE(HasFatalFailure());
        ASSERT_EQ(layer.refactorize(t.point()).event, LayerEvent::kDone);
        LayerSolver solver(layer, t.point());
        EXPECT_EQ(solver.sigma().evidence, EvidenceClass::kCertified);
        spoil(when);
        Seam::on_factorize =
            [done = false](const Seam::Request &q) mutable -> std::optional<Seam::FactorAnswer> {
            if (q.object != Seam::Object::kRank || done) {
                return std::nullopt;
            }
            done = true;
            return Seam::FactorAnswer{Seam::Status::kSingular, {{0, 0}}};
        };
        const ReducedRun run = run_on(t.p, h, reduced, solver);
        Seam::reset();
        expect_consistent(run, 3);
        EXPECT_FALSE(run.positive_definite);
        EXPECT_EQ(run.reason, ReducedReason::kBasisChanged);
        EXPECT_EQ(run.label, reduced[at(when / 2)]);
        EXPECT_EQ(run.columns, when / 2);
        ASSERT_EQ(solver.outcome().event, LayerEvent::kRepaired);
        EXPECT_EQ(solver.outcome().repaired.size(), 1U);
        EXPECT_TRUE(solver.refactorized());
        EXPECT_NE(layer.state(0), S::kBasic);
        EXPECT_EQ(layer.violation(), "");
    }
}

// What the solver itself says of such a solve, for a caller that has no other look at the basis.
TEST_F(ReducedHessianRunSeams, TheAnswerOfASolveThatRepairs) {
    for (const bool transposed : {false, true}) {
        SCOPED_TRACE(transposed);
        Seam::reset();
        SetUp();
        ASSERT_FALSE(HasFatalFailure());
        ASSERT_EQ(layer.refactorize(t.point()).event, LayerEvent::kDone);
        LayerSolver solver(layer, t.point());
        spoil(0);
        Seam::on_factorize =
            [done = false](const Seam::Request &q) mutable -> std::optional<Seam::FactorAnswer> {
            if (q.object != Seam::Object::kRank || done) {
                return std::nullopt;
            }
            done = true;
            return Seam::FactorAnswer{Seam::Status::kSingular, {{0, 0}}};
        };
        const Values by_row(3, 1.0);
        const Values by_label(8, 1.0);
        Values x(8, -7.0);
        Values y(3);
        EXPECT_EQ(transposed ? solver.solve_transpose(by_label, y) : solver.solve(by_row, x),
                  BasisSolver::Answer::kBasisChanged);
        Seam::reset();
        EXPECT_EQ(x, Values(8, -7.0));
        EXPECT_NE(layer.state(0), S::kBasic);
    }
}

// ---- units --------------------------------------------------------------------------------------

// The basis is one column of 1, or there is no row. The answers are given, for each label.
struct Answers {
    std::vector<Index> basic;
    double sigma_lo = 1.0;
    std::vector<Values> x; // by basic label
    std::vector<Values> y;
};
class Given final : public BasisSolver {
  public:
    explicit Given(const Answers &from) : from_(from) {}
    std::span<const Index> labels() const override { return from_.basic; }
    BasisSigma sigma() const override { return {EvidenceClass::kCertified, from_.sigma_lo}; }
    Answer solve(std::span<const double> /*rhs*/, std::span<double> out) override {
        const Values &x = from_.x.at(calls_++ / 2);
        for (std::size_t k = 0; k < from_.basic.size(); ++k) {
            out[at(from_.basic[k])] = x.at(k);
        }
        return Answer::kSolved;
    }
    Answer solve_transpose(std::span<const double> /*c*/, std::span<double> out) override {
        const Values &y = from_.y.at(calls_++ / 2);
        std::copy(y.begin(), y.end(), out.begin());
        return Answer::kSolved;
    }

  private:
    const Answers &from_;
    std::size_t calls_ = 0;
};

class RunInUnits : public ReducedHessianRunSeams {
  protected:
    void TearDown() override {
        Unit::reset();
        ReducedHessianRunSeams::TearDown();
    }
    static Problem without_rows(Index n) {
        Problem p = Problem::from_rows({});
        p.n = n;
        p.start.assign(at(n) + 1, 0);
        return p;
    }
    static ReducedRun run(const Problem &p, const Dense &h, const std::vector<Index> &reduced,
                          const Answers &answers, bool every_unit_is_one = false) {
        Unit::every_unit_is_one = every_unit_is_one;
        Given solver(answers);
        const ReducedRun out = run_on(p, h, reduced, solver);
        Unit::every_unit_is_one = false;
        return out;
    }
    // Without rows, over all labels in their order.
    static ReducedRun of(const Dense &h, bool every_unit_is_one = false) {
        std::vector<Index> all(h.size());
        for (std::size_t k = 0; k < h.size(); ++k) {
            all[k] = static_cast<Index>(k);
        }
        return run(without_rows(static_cast<Index>(h.size())), h, all, {}, every_unit_is_one);
    }
    static cert::ReducedFactor factor_of(const ReducedRun &r, const std::vector<Index> &labels) {
        cert::ReducedFactor f(static_cast<Index>(labels.size()));
        const Values m = stored_matrix(r.in_units);
        const std::size_t n = labels.size();
        for (std::size_t j = 0; j < n; ++j) {
            EXPECT_TRUE(f.append(labels[j], std::span(m).subspan(j * n, j + 1)));
        }
        return f;
    }
    static void expect_same_factor(const cert::ReducedFactor &a, const cert::ReducedFactor &b) {
        ASSERT_EQ(a.size(), b.size());
        for (Index j = 0; j < a.size(); ++j) {
            for (Index i = 0; i <= j; ++i) {
                EXPECT_EQ(a.entry(i, j), b.entry(i, j)) << i << ' ' << j;
            }
        }
    }
};

// The unit in which a variable is stored does not matter. x1 is stored in the unit 2^k: its column
// of A, and its row and column of H, take the factor 2^k. Its unit then has the factor 2^-k, the
// matrix is the same, and error and bound are but for the smallest numbers. The factor is that of a
// run without units.
TEST_F(RunInUnits, TheUnitOfTheVariableDoesNotMatter) {
    const auto scaled = [&](double s) {
        Dense rows{{2.0, 1.0, 0.0, 1.0, 0.0}, {1.0, 0.0, 3.0, 0.0, 1.0}, {0.0, 1.0, 1.0, 2.0, 1.0}};
        for (Values &r : rows) {
            r[1] *= s;
        }
        Dense g = h;
        for (std::size_t k = 0; k < 5; ++k) {
            g[1][k] *= s;
            g[k][1] *= s;
        }
        return std::pair{Problem::from_rows(rows), g};
    };
    const auto solve = [&](double s, bool every_unit_is_one) {
        const auto [p, g] = scaled(s);
        Scene scene{p};
        BasisLayer l;
        std::vector<S> seed(8, S::kNonbasic);
        seed[0] = seed[2] = seed[6] = S::kBasic;
        EXPECT_EQ(l.start(scene.p.view(), scene.box(), seed, scene.point()).event,
                  LayerEvent::kDone);
        for (const Index k : reduced) {
            EXPECT_TRUE(l.to_superbasic(k));
        }
        LayerSolver solver(l, scene.point());
        Unit::every_unit_is_one = every_unit_is_one;
        const ReducedRun r = run_on(scene.p, g, reduced, solver);
        Unit::every_unit_is_one = false;
        return r;
    };
    const ReducedRun plain = solve(1.0, false);
    ASSERT_TRUE(plain.positive_definite);
    for (const int k : {-60, -7, 1, 30}) {
        SCOPED_TRACE(k);
        const double s = std::ldexp(1.0, k);
        const ReducedRun r = solve(s, false);
        ASSERT_TRUE(r.positive_definite);
        EXPECT_EQ(r.in_units.unit[0], plain.in_units.unit[0] / s);
        EXPECT_EQ(r.in_units.unit[1], plain.in_units.unit[1]);
        EXPECT_EQ(r.in_units.unit[2], plain.in_units.unit[2]);
        EXPECT_EQ(r.in_units.matrix, plain.in_units.matrix);
        EXPECT_NEAR(r.in_units.error, plain.in_units.error, 1e-14 * plain.in_units.error);
        EXPECT_NEAR(r.in_units.lambda.value, plain.in_units.lambda.value,
                    1e-14 * plain.in_units.lambda.value);
        const ReducedRun stored = solve(s, true);
        EXPECT_EQ(stored.in_units.unit, (Values{1.0, 1.0, 1.0}));
        EXPECT_EQ(stored.units.columns, 0);
        EXPECT_EQ(stored_matrix(r.in_units), stored.in_units.matrix);
        const cert::ReducedFactor in_units = factor_of(r, reduced);
        const cert::ReducedFactor without = factor_of(stored, reduced);
        expect_same_factor(in_units, without);
        Values a{1.0, -2.0, 0.5};
        Values b = a;
        in_units.solve(a);
        without.solve(b);
        EXPECT_EQ(a, b);
    }
}

// A wrong solution that is small in the numbers of the problem is large in units. With B = 1, S =
// 1, h_BB = 0, h_BS = h and h_SS = 2 h - a h / 2 the entry is -a h / 2, and with z = -1 + a it is
// computed as +a h / 2. In units that is 1/2, with an error of 1. Tiny or huge, there is no bound.
TEST_F(RunInUnits, TheErrorIsReadInTheSameUnits) {
    const Problem p = Problem::from_rows({{1.0, 1.0}});
    const double a = 0x1p-20;
    for (const auto &[size, unit] : {std::pair{0x1p-40, 0x1p30}, std::pair{0x1p80, 0x1p-30}}) {
        SCOPED_TRACE(size);
        Answers given;
        given.basic = {0};
        given.x = {{-1.0 + a}};
        given.y = {{size}};
        const ReducedRun r = run(p, {{0.0, size}, {size, 2.0 * size - 0.5 * a * size}}, {1}, given);
        expect_consistent(r, 1);
        EXPECT_EQ(r.in_units.unit, (Values{unit}));
        EXPECT_EQ(r.in_units.matrix, (Values{0.5}));
        EXPECT_GE(r.in_units.error, 1.0);
        EXPECT_FALSE(r.in_units.lambda.defined);
        EXPECT_EQ(r.units.exponent_max, 30);
    }
}

TEST_F(RunInUnits, ASmallCurvatureBesideAnother) {
    const Dense h2{{1.0, 0.0}, {0.0, 0x1p-60}};
    const ReducedRun r = of(h2);
    expect_consistent(r, 2);
    ASSERT_TRUE(r.positive_definite);
    EXPECT_EQ(r.in_units.unit, (Values{1.0, 0x1p30}));
    EXPECT_EQ(r.in_units.matrix, (Values{1.0, 0.0, 0.0, 1.0}));
    EXPECT_GT(r.in_units.lambda.value, 0.4);
    EXPECT_LE(r.in_units.lambda.value, 1.0);
    EXPECT_EQ(r.units.columns, 1);
    EXPECT_EQ(r.units.slacks, 0);
    EXPECT_EQ(r.units.exponent_max, 30);
    const cert::ReducedFactor f = factor_of(r, {0, 1});
    EXPECT_EQ(f.entry(1, 1), 0x1p-30);
    Values d{1.0, 0x1p-60};
    f.solve(d);
    EXPECT_EQ(d, (Values{1.0, 1.0}));
    EXPECT_FALSE(of(h2, true).positive_definite);
}

// Without a bound the record is in units all the same.
TEST_F(RunInUnits, WithoutABoundTheRecordIsInUnitsToo) {
    const Problem p = Problem::from_rows({{1.0, 1.0}});
    const auto expect_the_same = [](const ReducedRun &r, const ReducedRun &stored,
                                    std::size_t labels) {
        expect_consistent(r, labels);
        EXPECT_FALSE(r.in_units.lambda.defined);
        EXPECT_GE(r.units.columns, 1);
        EXPECT_NE(r.in_units.matrix, stored.in_units.matrix);
        EXPECT_EQ(stored_matrix(r.in_units), stored.in_units.matrix);
    };
    // Nearly singular: every trial fails.
    const Dense near{{1.0, 0x1p-30}, {0x1p-30, 0x1p-60 * (1.0 + 0x1p-52)}};
    expect_the_same(of(near), of(near, true), 2);
    EXPECT_EQ(of(near).reason, ReducedReason::kErrorTooLarge);
    // No sigma; and solutions so far off that the bound of the column overflows.
    const Dense h2{{0.0, 0.0}, {0.0, 0x1p-60}};
    Answers given{{0}, 0.0, {{-1.0}}, {{0.0}}};
    expect_the_same(run(p, h2, {1}, given), run(p, h2, {1}, given, true), 1);
    EXPECT_EQ(run(p, h2, {1}, given).reason, ReducedReason::kSigma);
    const Dense h3{{1.0, 0.0}, {0.0, 0x1p-60}};
    given = {{0}, 0x1p-1000, {{0x1p30}}, {{0.0}}};
    expect_the_same(run(p, h3, {1}, given), run(p, h3, {1}, given, true), 1);
    EXPECT_EQ(run(p, h3, {1}, given).reason, ReducedReason::kColumnBound);
}

// x is basic in the row 2^30 x, and H = 1: the slack has the curvature 2^-60 beside y with 1.
TEST_F(RunInUnits, ASlackHasAUnitToo) {
    const Problem p = Problem::from_rows({{0x1p30, 0.0}});
    Answers given;
    given.basic = {0};
    given.sigma_lo = 0x1p29;
    given.x = {{0.0}, {0x1p-30}};
    given.y = {{0.0}, {0x1p-60}};
    const ReducedRun r = run(p, {{1.0, 0.0}, {0.0, 1.0}}, {1, 2}, given);
    expect_consistent(r, 2);
    ASSERT_TRUE(r.positive_definite) << to_string(r.reason);
    EXPECT_EQ(r.in_units.unit, (Values{1.0, 0x1p30}));
    EXPECT_EQ(r.units.columns, 1);
    EXPECT_EQ(r.units.slacks, 1);
    EXPECT_FALSE(run(p, {{1.0, 0.0}, {0.0, 1.0}}, {1, 2}, given, true).positive_definite);
    // In the row x it has the curvature 1 as well.
    given.x = {{0.0}, {1.0}};
    given.y = {{0.0}, {1.0}};
    given.sigma_lo = 0.5;
    const ReducedRun one =
        run(Problem::from_rows({{1.0, 0.0}}), {{1.0, 0.0}, {0.0, 1.0}}, {1, 2}, given);
    ASSERT_TRUE(one.positive_definite) << to_string(one.reason);
    EXPECT_EQ(one.in_units.unit, (Values{1.0, 1.0}));
    EXPECT_EQ(one.units.slacks, 0);
}

// An entry of the column that would become subnormal keeps the unit at 1.
TEST_F(RunInUnits, AColumnThatCannotBeMultipliedIsCounted) {
    const Problem p = Problem::from_rows({{1.0, 0x1p-1000}});
    Answers given;
    given.basic = {0};
    given.x = {{-0x1p-1000}};
    given.y = {{0.0}};
    const ReducedRun r = run(p, {{0.0, 0.0}, {0.0, 0x1p60}}, {1}, given);
    ASSERT_TRUE(r.positive_definite) << to_string(r.reason);
    EXPECT_EQ(r.in_units.unit, (Values{1.0}));
    EXPECT_EQ(r.in_units.matrix, (Values{0x1p60}));
    EXPECT_EQ(r.units.refused, 1);
    EXPECT_EQ(r.units.columns, 0);
}

// Singular and indefinite matrices have no bound. In the last one the units are 2^30 and 1/2, and
// with one of them left out the entry beside the diagonal would be 7e-10.
TEST_F(RunInUnits, WhatIsNotPositiveDefiniteHasNoBound) {
    for (const Dense &m : {Dense{{1.0, 1.0}, {1.0, 1.0}}, Dense{{1.0, 2.0}, {2.0, 1.0}},
                           Dense{{0x1p-60, 1.5 * 0x1p-30}, {1.5 * 0x1p-30, 2.0}},
                           Dense{{2.0, 1.5 * 0x1p-30}, {1.5 * 0x1p-30, 0x1p-60}}}) {
        const ReducedRun r = of(m);
        expect_consistent(r, 2);
        EXPECT_FALSE(r.in_units.lambda.defined);
        EXPECT_FALSE(r.positive_definite);
    }
    EXPECT_EQ(of({{0x1p-60, 1.5 * 0x1p-30}, {1.5 * 0x1p-30, 2.0}}).in_units.matrix,
              (Values{1.0, 0.75, 0.75, 0.5}));
}

// A bound can be lost by the units: two columns that are nearly equal, 2^-44 apart, and k labels
// with 2^-30. As stored the small ones add nothing to the rounding error of the factorization. In
// units each has size 1, and the error grows with the square of the number of labels.
TEST_F(RunInUnits, ManySmallColumnsBesideTwoEqualOnes) {
    const auto matrix = [](std::size_t k) {
        Dense m(k + 2, Values(k + 2, 0.0));
        for (std::size_t j = 2; j < k + 2; ++j) {
            m[j][j] = 0x1p-30;
        }
        m[0][0] = m[0][1] = m[1][0] = 1.0;
        m[1][1] = 1.0 + 0x1p-44;
        return m;
    };
    Unit::compares = true;
    EXPECT_TRUE(of(matrix(10)).in_units.lambda.defined);
    EXPECT_EQ(Unit::lost, 0);
    EXPECT_EQ(Unit::won, 0);
    EXPECT_FALSE(of(matrix(15)).in_units.lambda.defined);
    EXPECT_EQ(Unit::lost, 1);
    EXPECT_EQ(Unit::won, 0);
    EXPECT_TRUE(of({{1.0, 0.0}, {0.0, 0x1p-60}}).in_units.lambda.defined);
    EXPECT_EQ(Unit::lost, 1);
    EXPECT_EQ(Unit::won, 1);
    Unit::compares = false;
    EXPECT_TRUE(of(matrix(10), true).in_units.lambda.defined);
    EXPECT_FALSE(of(matrix(15)).in_units.lambda.defined);
    EXPECT_TRUE(of(matrix(15), true).in_units.lambda.defined);
}

} // namespace
