// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// A run over the superbasic labels in which a solve of the basis layer itself factorizes again or
// repairs the basis: reachable at a chosen solve only through the seam on the LU library's answers
// (hven/detail/qp/kernel/basis_factor_seam.h).

#include <cstddef>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/basis_factor_seam.h>
#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/reduced_hessian_run.h>

#include "qp/support/reduced_run_test_support.h"

namespace {

using namespace hven::reduced_run_test;
using hven::basis_test::Scene;
using hven::basis_test::sigma_min_at_least;
using hven::detail::basis::BasisLayer;
using hven::detail::basis::LabelState;
using hven::detail::basis::LayerEvent;
using hven::detail::cert::EvidenceClass;
using S = LabelState;
using Seam = hven::detail::testing::BasisFactorSeam;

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
        EXPECT_TRUE(exact.at_least(run.in_units.lambda.value));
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

} // namespace
