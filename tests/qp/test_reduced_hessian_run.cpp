// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// One run over the superbasic labels: its matrix, its error and its bound against the exact reduced
// Hessian, on the real basis layer; and with solvers that fail, change the basis, put it in another
// order or are wrong. A solve that has to factorize again or repairs of its own accord is in
// seam/test_reduced_hessian_run_seams.cpp.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/reduced_factor.h>
#include <hven/detail/qp/kernel/reduced_hessian_run.h>
#include <hven/detail/qp/kernel/terminal_caps.h>

#include "qp/support/reduced_run_test_support.h"

namespace {

using namespace hven::reduced_run_test;
namespace cert = hven::detail::cert;
using hven::basis_test::Draw;
using hven::basis_test::Scene;
using hven::basis_test::sigma_min_at_least;
using hven::detail::basis::BasisLayer;
using hven::detail::basis::LabelState;
using hven::detail::basis::LayerEvent;
using hven::detail::cert::EvidenceClass;
using S = LabelState;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr EvidenceClass kProven = EvidenceClass::kCertified;
constexpr EvidenceClass kEstimate = EvidenceClass::kIndicated;

class ReducedHessianRun : public ::testing::Test {
  protected:
    void SetUp() override {
        if (!hven::detail::cert::FpEnvGuard::supported()) {
            GTEST_SKIP() << "no guard for this environment";
        }
    }
};

// Answers from a list, in the order of the calls: x and y for each label.
class Scripted final : public BasisSolver {
  public:
    std::vector<Index> basic;
    BasisSigma given{kProven, 1.0};
    std::vector<Values> x; // by basic label
    std::vector<Values> y;
    int calls = 0;
    mutable int asked = 0; // for sigma or labels

    std::span<const Index> labels() const override {
        ++asked;
        return basic;
    }
    BasisSigma sigma() const override {
        ++asked;
        return given;
    }
    Answer solve(std::span<const double> /*rhs*/, std::span<double> out) override {
        const Values &from = x.at(static_cast<std::size_t>(calls++ / 2));
        for (std::size_t k = 0; k < basic.size(); ++k) {
            out[at(basic[k])] = from.at(k);
        }
        return Answer::kSolved;
    }
    Answer solve_transpose(std::span<const double> /*c*/, std::span<double> out) override {
        const Values &from = y.at(static_cast<std::size_t>(calls++ / 2));
        std::copy(from.begin(), from.end(), out.begin());
        return Answer::kSolved;
    }
};

// Three rows and five columns, the first three basic; then x1 leaves for the slack of row 1, so the
// slack stands between structurals until the basis is factorized again. Superbasic: x1, x3, and the
// slack of row 0.
struct Fixture {
    Scene t{Problem::from_rows(
        {{2.0, 1.0, 0.0, 1.0, 0.0}, {1.0, 0.0, 3.0, 0.0, 1.0}, {0.0, 1.0, 1.0, 2.0, 1.0}})};
    BasisLayer layer;
    std::vector<Index> reduced{1, 3, 5};
    Dense h = Dense(5, Values(5, 0.0));

    Fixture() {
        std::vector<S> seed(8, S::kNonbasic);
        seed[0] = seed[1] = seed[2] = S::kBasic;
        EXPECT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
        EXPECT_EQ(layer.exchange({1, 6}, t.point()).event, LayerEvent::kDone);
        for (const Index l : reduced) {
            EXPECT_TRUE(layer.to_superbasic(l));
        }
        for (std::size_t j = 0; j < 5; ++j) {
            h[j][j] = 2.0;
        }
        h[0][1] = h[1][0] = 0.3;
        h[2][3] = h[3][2] = -0.7;
    }
};

// ---- against exact arithmetic ------------------------------------------------------------------

// Small bases with slacks, updated factors among them, H positive definite, singular or indefinite;
// and the same with solutions that are wrong by up to 2^-12 of their size.
TEST_F(ReducedHessianRun, AgainstTheExactReducedHessian) {
    Draw draw(20261222);
    int proved = 0;
    int proved_slack = 0;
    int proved_updated = 0;
    int refused_definite = 0;
    int not_definite = 0;
    int estimates = 0;
    int wrong_solutions = 0;
    for (int c = 0; c < 1500; ++c) {
        SCOPED_TRACE(c);
        const Index m = 1 + draw.below(3);
        const Index n = m + 1 + draw.below(4);
        Problem p = hven::basis_test::random_problem(draw, m, n, 60);
        if (draw.below(2) == 0) {
            for (double &v : p.value) {
                v *= 0.1;
            }
        }
        const Dense h = random_hessian(draw, at(n));
        const Scene t(p);
        std::vector<S> seed(at(n + m), S::kNonbasic);
        for (Index k = 0; k < m; ++k) {
            seed[at(draw.below(n + m))] = S::kBasic; // a short or singular basis is completed
        }
        BasisLayer layer;
        ASSERT_NE(layer.start(p.view(), t.box(), seed, t.point()).event, LayerEvent::kStatus);
        for (Index k = 0; k < 2; ++k) {
            const Index entering = draw.below(n + m);
            const Index leaving = layer.labels()[at(draw.below(m))];
            if (layer.state(entering) != S::kBasic && layer.factor().usable() &&
                std::abs(entry_of(p, layer.labels(), leaving, entering)) > 0.05) {
                ASSERT_NE(layer.exchange({leaving, entering}, t.point()).event,
                          LayerEvent::kStatus);
            }
        }
        if (draw.below(2) == 0) {
            ASSERT_NE(layer.certify(t.point()).event, LayerEvent::kStatus);
        }
        if (!layer.factor().usable()) {
            continue;
        }
        std::vector<Index> reduced;
        for (Index l = n + m - 1; l >= 0; --l) {
            const bool chosen = draw.below(3) != 0;
            if (layer.state(l) == S::kNonbasic && chosen && reduced.size() < 4) {
                ASSERT_TRUE(layer.to_superbasic(l));
                reduced.push_back(l);
            }
        }
        const double off =
            draw.below(3) == 0 ? std::ldexp(1.0, -12 - static_cast<int>(draw.below(30))) : 0.0;
        const Index updates = layer.factor().updates();
        const std::vector<Index> basic(layer.labels().begin(), layer.labels().end());
        LayerSolver inner(layer, t.point());
        Hooked solver(inner, [&](int /*call*/, std::span<double> out) {
            for (double &v : out) {
                v += off * v; // 0 stays 0: x is by label
            }
            return std::nullopt;
        });
        const ReducedRun run = run_on(p, h, reduced, solver);
        ASSERT_EQ(inner.outcome().event, LayerEvent::kDone);
        expect_consistent(run, reduced.size());
        if (reduced.empty()) {
            EXPECT_TRUE(run.positive_definite);
            continue;
        }
        EXPECT_EQ(run.columns, static_cast<Index>(reduced.size()));
        EXPECT_EQ(run.sigma.evidence,
                  layer.factor().certified_bound().defined() ? kProven : kEstimate);
        const bool true_sigma = sigma_min_at_least(p.basis(basic), m, run.sigma.value);
        if (run.sigma.evidence == kProven) {
            ASSERT_TRUE(true_sigma);
        } else {
            ++estimates;
        }
        const ExactReduced exact(p, h, basic, reduced);
        const bool definite = exact.positive_definite();
        not_definite += definite ? 0 : 1;
        if (true_sigma) { // then everything is proven, whatever the solutions are
            EXPECT_TRUE(exact.within(run)) << run.in_units.error;
            EXPECT_TRUE(!run.positive_definite || exact.at_least(run.in_units));
            EXPECT_TRUE(!run.positive_definite || definite);
        }
        if (run.positive_definite) {
            ++proved;
            proved_slack += reduced.front() >= n ? 1 : 0;
            proved_updated += updates > 0 ? 1 : 0;
            wrong_solutions += off != 0.0 ? 1 : 0;
        } else if (definite && off == 0.0) {
            ++refused_definite;
        }
    }
    EXPECT_GT(proved, 400);
    EXPECT_GT(proved_slack, 150);
    EXPECT_GT(proved_updated, 100);
    EXPECT_GT(not_definite, 300);
    EXPECT_GT(estimates, 200);
    EXPECT_GT(wrong_solutions, 60);
    EXPECT_LT(refused_definite, 20);
}

// The columns are wrong by a known amount, so that a bound which is not read shows.
TEST_F(ReducedHessianRun, TheErrorCoversAWrongSolution) {
    // B = 1, a = 1, H_BB = 0, H_BS = 1, H_SS = 4: M = 2. z_B wrong by 2^-10 changes it by as much.
    // The unit is 1/2, so that all of it is a quarter.
    const Problem p = Problem::from_rows({{1.0, 1.0}});
    const Dense h{{0.0, 1.0}, {1.0, 4.0}};
    Scripted solver;
    solver.basic = {0};
    solver.x = {{-1.0 + 0x1p-10}};
    solver.y = {{1.0}};
    const ReducedRun run = run_on(p, h, {1}, solver);
    ASSERT_TRUE(run.positive_definite);
    EXPECT_EQ(run.in_units.unit, (Values{0.5}));
    EXPECT_EQ(run.in_units.matrix, (Values{0.5 + 0x1p-12}));
    EXPECT_EQ(stored_matrix(run.in_units), (Values{2.0 + 0x1p-10}));
    EXPECT_GE(run.in_units.error, 0x1p-12);
    EXPECT_LT(run.in_units.error, 1.5 * 0x1p-12); // sqrt(2)
    EXPECT_GT(run.in_units.lambda.value, 0.24);
    EXPECT_LE(run.in_units.lambda.value, 0.25); // half the estimate, less the error
    EXPECT_GE(run.factorizations, 2);
    EXPECT_EQ(solver.calls, 2);
}

// ---- sigma -------------------------------------------------------------------------------------

// A basic and a superbasic column with the entry 2^-35 in the only row: sigma_min(B) = 2^-35. The
// exact M is -a^2/2, a = 2^-20, and the solution, wrong by a, makes it +a^2/2. An estimate of sigma
// that is 4 times too large calls that positive definite. The result says that it was an estimate,
// and a report from it is no certificate although the basis is certified.
TEST_F(ReducedHessianRun, AnEstimatedSigmaGivesAnIndication) {
    const double b = 0x1p-35;
    const double a = 0x1p-20;
    const Problem p = Problem::from_rows({{b, b}});
    const Dense h{{-1.0, -1.0 + a}, {-1.0 + a, -1.0 + 2.0 * a - 0.5 * a * a}};
    Scripted solver;
    solver.basic = {0};
    solver.x = {{-1.0 + a}};
    solver.y = {{0.0}};
    ASSERT_FALSE(ExactReduced(p, h, {0}, {1}).positive_definite());

    const auto report = [&](const ReducedRun &run) {
        hven::detail::cert::SecondOrderEvidence e;
        e.basis = kProven;
        e.sigma_certified = e.sigma_indicated = b;
        e.reduced_positive_definite = run.positive_definite;
        e.reduced_sigma_class = run.sigma.evidence;
        e.reduced_sigma = run.sigma.value;
        return second_order(e);
    };
    solver.given = {kEstimate, 4.0 * b};
    const ReducedRun fooled = run_on(p, h, {1}, solver);
    expect_consistent(fooled, 1);
    EXPECT_TRUE(fooled.positive_definite);
    EXPECT_EQ(fooled.sigma.evidence, kEstimate);
    EXPECT_EQ(fooled.sigma.value, 4.0 * b);
    EXPECT_EQ(report(fooled), hven::detail::cert::SecondOrder::kIndicated);

    solver.calls = 0;
    solver.given = {kProven, b};
    const ReducedRun right = run_on(p, h, {1}, solver);
    expect_consistent(right, 1);
    EXPECT_FALSE(right.positive_definite);
    EXPECT_EQ(right.reason, ReducedReason::kErrorTooLarge);
    EXPECT_EQ(right.in_units.matrix, fooled.in_units.matrix);
    EXPECT_EQ(report(right), hven::detail::cert::SecondOrder::kUnverified);
}

// Two nearly parallel columns: first the estimate, then the bound of a reading.
TEST_F(ReducedHessianRun, SigmaIsThatOfTheFactorization) {
    const Scene t(Problem::from_rows({{1.0, 1.0, 1.0}, {1.0, 1.0 + 0x1p-20, 0.0}}));
    const Dense h{{4.0, 0.0, 0.0}, {0.0, 4.0, 0.0}, {0.0, 0.0, 4.0}};
    BasisLayer layer;
    ASSERT_EQ(
        layer
            .start(t.p.view(), t.box(),
                   std::vector<S>{S::kBasic, S::kBasic, S::kSuperbasic, S::kNonbasic, S::kNonbasic},
                   t.point())
            .event,
        LayerEvent::kDone);
    const std::vector<double> b = t.p.basis(layer.labels());
    const BasisSigma estimate = basis_sigma(layer.factor());
    EXPECT_EQ(estimate.evidence, kEstimate);
    EXPECT_LE(estimate.value, layer.factor().sigma_ind() / std::sqrt(2.0));
    EXPECT_NEAR(estimate.value / layer.factor().sigma_ind(), 1.0 / std::sqrt(2.0), 1e-15);
    LayerSolver first(layer, t.point());
    const ReducedRun before = run_on(t.p, h, {2}, first);
    EXPECT_EQ(before.sigma.evidence, kEstimate);
    EXPECT_EQ(before.sigma.value, estimate.value);

    ASSERT_EQ(layer.certify(t.point()).event, LayerEvent::kDone);
    LayerSolver second(layer, t.point());
    const ReducedRun after = run_on(t.p, h, {2}, second);
    EXPECT_EQ(after.sigma.evidence, kProven);
    EXPECT_EQ(after.sigma.value, layer.factor().certified_bound().sigma_lo);
    EXPECT_TRUE(sigma_min_at_least(b, 2, after.sigma.value));
    EXPECT_EQ(after.in_units.matrix, before.in_units.matrix);
    ASSERT_TRUE(after.positive_definite);
    const ExactReduced exact(t.p, h, {layer.labels()[0], layer.labels()[1]}, {2});
    EXPECT_TRUE(exact.within(after));
    EXPECT_TRUE(exact.at_least(after.in_units));
}

// The basis is factorized again in the middle of a run, and its order changes. A bound of sigma
// that was read before still holds, and the matrix is still the right one.
TEST_F(ReducedHessianRun, AFactorizationInTheMiddleOfARun) {
    int reordered = 0;
    for (int when = 0; when < 6; ++when) {
        SCOPED_TRACE(when);
        Fixture f;
        ASSERT_EQ(f.layer.certify(f.t.point()).event, LayerEvent::kDone);
        const std::vector<Index> before(f.layer.labels().begin(), f.layer.labels().end());
        ASSERT_EQ(f.layer.factor().updates(), 1);
        LayerSolver inner(f.layer, f.t.point());
        Hooked solver(inner, [&](int call, std::span<double> /*out*/) {
            if (call == when) {
                EXPECT_EQ(f.layer.refactorize(f.t.point(), 2).event, LayerEvent::kDone);
            }
            return std::nullopt;
        });
        const ReducedRun run = run_on(f.t.p, f.h, f.reduced, solver);
        const std::vector<Index> after(f.layer.labels().begin(), f.layer.labels().end());
        reordered += before != after ? 1 : 0;
        expect_consistent(run, 3);
        ASSERT_TRUE(run.positive_definite) << to_string(run.reason);
        EXPECT_EQ(run.sigma.evidence, kProven);
        for (const std::vector<Index> &order : {before, after}) {
            EXPECT_TRUE(sigma_min_at_least(f.t.p.basis(order), 3, run.sigma.value));
        }
        const ExactReduced exact(f.t.p, f.h, after, f.reduced);
        EXPECT_TRUE(exact.within(run));
        EXPECT_TRUE(exact.at_least(run.in_units));
        EXPECT_LT(run.in_units.error, 1e-12);
    }
    EXPECT_EQ(reordered, 6);
}

// A real repair in the middle of a run: the bound of sigma belongs to a basis that is gone. The run
// ends there and says so, whether the solver does, claims a solution, or reports a failure, as the
// layer does if a repair does not succeed.
TEST_F(ReducedHessianRun, ARepairInTheMiddleOfARunLeavesNoBound) {
    using Answer = BasisSolver::Answer;
    for (const Answer answer : {Answer::kBasisChanged, Answer::kSolved, Answer::kFailed}) {
        for (int when = 0; when < 6; ++when) {
            SCOPED_TRACE(when);
            SCOPED_TRACE(static_cast<int>(answer));
            Fixture f;
            ASSERT_EQ(f.layer.certify(f.t.point()).event, LayerEvent::kDone);
            LayerSolver inner(f.layer, f.t.point());
            Hooked solver(
                inner,
                [&](int call, std::span<double> /*out*/) -> std::optional<BasisSolver::Answer> {
                    if (call != when) {
                        return std::nullopt;
                    }
                    EXPECT_EQ(f.layer.repair_refuted(f.t.point()).event, LayerEvent::kRepaired);
                    return answer;
                });
            const ReducedRun run = run_on(f.t.p, f.h, f.reduced, solver);
            expect_consistent(run, 3);
            EXPECT_FALSE(run.positive_definite);
            EXPECT_EQ(run.reason, ReducedReason::kBasisChanged);
            EXPECT_EQ(run.label, f.reduced[at(when / 2)]);
            EXPECT_EQ(run.columns, when / 2);
        }
    }
}

// ---- runs without a solve ----------------------------------------------------------------------

TEST_F(ReducedHessianRun, WithoutASuperbasicLabel) {
    const Problem p = Problem::from_rows({{1.0, 1.0}});
    const Dense h{{-1.0, 0.0}, {0.0, -1.0}}; // no direction is left, so H does not matter
    Scripted solver;
    solver.basic = {0};
    for (const BasisSigma s :
         {BasisSigma{kProven, 0.5}, BasisSigma{kEstimate, 0.5}, BasisSigma{kEstimate, 0.0},
          BasisSigma{kProven, 0.0}, BasisSigma{kProven, -1.0}, BasisSigma{kProven, kNaN},
          BasisSigma{kEstimate, kNaN}, BasisSigma{kProven, kInf}}) {
        SCOPED_TRACE(s.value);
        solver.given = s;
        const ReducedRun run = run_on(p, h, {}, solver);
        expect_consistent(run, 0);
        // Otherwise the basis can be singular, and then a direction is left.
        EXPECT_EQ(run.positive_definite, s.value == 0.5);
        EXPECT_EQ(run.reason, s.value == 0.5 ? ReducedReason::kNone : ReducedReason::kSigma);
        EXPECT_EQ(run.label, -1);
        EXPECT_FALSE(run.in_units.lambda.defined);
        EXPECT_EQ(run.in_units.error, 0.0);
        EXPECT_EQ(run.sigma.evidence, s.evidence);
        EXPECT_TRUE(run.sigma.value == s.value || std::isnan(s.value));
        EXPECT_EQ(run.runs, 0);
        EXPECT_EQ(run.columns, 0);
        EXPECT_EQ(run.factorizations, 0);
    }
    EXPECT_EQ(solver.calls, 0);
}

TEST_F(ReducedHessianRun, WithoutRowsTheSolverIsNotUsed) {
    const Problem p = Problem::from_rows({});
    Problem two = p;
    two.n = 2;
    two.start = {0, 0, 0};
    Scripted solver;
    solver.given = {kEstimate, 0.0};
    const ReducedRun run = run_on(two, {{2.0, 1.0}, {1.0, 2.0}}, {1, 0}, solver);
    expect_consistent(run, 2);
    ASSERT_TRUE(run.positive_definite);
    EXPECT_EQ(run.in_units.unit, (Values{0.5, 0.5}));
    EXPECT_EQ(run.in_units.matrix, (Values{0.5, 0.25, 0.25, 0.5}));
    EXPECT_EQ(stored_matrix(run.in_units), (Values{2.0, 1.0, 1.0, 2.0}));
    EXPECT_EQ(run.sigma.evidence, kProven);
    EXPECT_EQ(run.sigma.value, kInf);
    EXPECT_GT(run.in_units.lambda.value, 0.1);
    EXPECT_LE(run.in_units.lambda.value, 0.25);
    EXPECT_EQ(run.runs, 1);
    EXPECT_EQ(run.columns, 2);
    EXPECT_TRUE(run_on(two, {{-1.0, 0.0}, {0.0, -1.0}}, {}, solver).positive_definite);

    const ReducedRun saddle = run_on(two, {{1.0, 2.0}, {2.0, 1.0}}, {0, 1}, solver);
    expect_consistent(saddle, 2);
    EXPECT_FALSE(saddle.positive_definite);
    EXPECT_EQ(saddle.reason, ReducedReason::kNotFactorized);
    EXPECT_EQ(solver.calls + solver.asked, 0);
}

// ---- the reasons -------------------------------------------------------------------------------

TEST_F(ReducedHessianRun, ASolveWithoutASolutionEndsTheRun) {
    using Answer = BasisSolver::Answer;
    for (const Answer answer : {Answer::kFailed, Answer::kBasisChanged}) {
        for (int when = 0; when < 6; ++when) {
            SCOPED_TRACE(when);
            Fixture f;
            LayerSolver inner(f.layer, f.t.point());
            int calls = 0;
            Hooked solver(inner, [&](int call, std::span<double> /*out*/) -> std::optional<Answer> {
                ++calls;
                return call == when ? std::optional(answer) : std::nullopt;
            });
            const ReducedRun run = run_on(f.t.p, f.h, f.reduced, solver);
            expect_consistent(run, 3);
            EXPECT_FALSE(run.positive_definite);
            EXPECT_EQ(run.reason, answer == Answer::kFailed ? ReducedReason::kSolveFailed
                                                            : ReducedReason::kBasisChanged);
            EXPECT_EQ(run.label, f.reduced[at(when / 2)]);
            EXPECT_EQ(run.runs, 1);
            EXPECT_EQ(run.columns, when / 2);
            EXPECT_EQ(calls, when + 1); // nothing is asked of the basis afterwards
        }
    }
}

// The solution is 1e310, and nothing is wrong with the basis: the layer ends with a status.
TEST_F(ReducedHessianRun, TheLayersStatusIsAReasonAndNoException) {
    const Scene t(Problem::from_rows({{1e-3, 1e307}}));
    const Dense h(2, Values(2, 0.0));
    BasisLayer layer;
    ASSERT_EQ(layer
                  .start(t.p.view(), t.box(),
                         std::vector<S>{S::kBasic, S::kSuperbasic, S::kNonbasic}, t.point())
                  .event,
              LayerEvent::kDone);
    LayerSolver solver(layer, t.point());
    EXPECT_EQ(solver.outcome().event, LayerEvent::kDone);
    const ReducedRun run = run_on(t.p, h, {1}, solver);
    expect_consistent(run, 1);
    EXPECT_EQ(run.reason, ReducedReason::kSolveFailed);
    EXPECT_EQ(run.label, 1);
    EXPECT_EQ(solver.outcome().event, LayerEvent::kStatus);
    EXPECT_EQ(solver.outcome().reason, hven::detail::basis::BasisReason::kNonfiniteSolve);
}

TEST_F(ReducedHessianRun, ASigmaThatIsNotUsableCostsTheBoundAndNotTheMatrix) {
    for (const double value : {0.0, -1.0, kNaN, kInf}) {
        SCOPED_TRACE(value);
        Fixture f;
        LayerSolver inner(f.layer, f.t.point());
        const ReducedRun right = run_on(f.t.p, f.h, f.reduced, inner);
        ASSERT_TRUE(right.positive_definite);
        Hooked solver(inner, [](int, std::span<double>) { return std::nullopt; });
        solver.given = BasisSigma{kProven, value};
        const ReducedRun run = run_on(f.t.p, f.h, f.reduced, solver);
        expect_consistent(run, 3);
        EXPECT_FALSE(run.positive_definite);
        EXPECT_EQ(run.reason, ReducedReason::kSigma);
        EXPECT_EQ(run.in_units.matrix, right.in_units.matrix);
        EXPECT_EQ(run.columns, 3);
        EXPECT_EQ(run.factorizations, 0);
    }
}

TEST_F(ReducedHessianRun, NumbersThatOverflow) {
    const Problem p = Problem::from_rows({{1.0, 1.0, 1.0}});
    Scripted solver;
    solver.basic = {0};
    solver.y = {{0.0}, {0.0}};
    solver.x = {{-1.0}, {-1.0}};
    const double big = 0.9 * std::numeric_limits<double>::max();
    // H z for x2: big + big. The first column is formed.
    ReducedRun run =
        run_on(p, {{-big, 0.0, big}, {0.0, 1.0, 0.0}, {big, 0.0, 1.0}}, {1, 2}, solver);
    expect_consistent(run, 2);
    EXPECT_EQ(run.reason, ReducedReason::kNotFinite);
    EXPECT_EQ(run.label, 2);
    EXPECT_EQ(run.columns, 1);
    // An entry of M that overflows with a finite product: h_z = 0 there, y = big and a = 3.
    solver.calls = 0;
    solver.y = {{big}};
    run = run_on(Problem::from_rows({{1.0, 3.0, 0.0}}), Dense(3, Values(3, 0.0)), {1}, solver);
    expect_consistent(run, 1);
    EXPECT_EQ(run.reason, ReducedReason::kNotFinite);
    EXPECT_EQ(run.label, 1);
    EXPECT_EQ(run.columns, 1);

    // sigma is > 0 and finite, but a residual divided by it is not: x2 has no bound, M is there.
    solver.calls = 0;
    solver.y = {{0.0}, {0.0}};
    solver.x = {{-1.0}, {-1.0 + 0x1p-10}};
    solver.given = {kProven, 1e-320};
    const Dense unit{{0.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}};
    run = run_on(p, unit, {1, 2}, solver);
    expect_consistent(run, 2);
    EXPECT_FALSE(run.positive_definite);
    EXPECT_EQ(run.reason, ReducedReason::kColumnBound);
    EXPECT_EQ(run.label, 2);
    EXPECT_EQ(run.in_units.matrix, (Values{1.0, 0.0, 0.0, 1.0}));
    EXPECT_EQ(run.factorizations, 0);
}

TEST_F(ReducedHessianRun, EveryReasonHasAName) {
    using R = ReducedReason;
    std::vector<std::string> names;
    for (const R r : {R::kNone, R::kUnsupported, R::kSolveFailed, R::kBasisChanged, R::kNotFinite,
                      R::kSigma, R::kColumnBound, R::kNotFactorized, R::kErrorTooLarge}) {
        names.emplace_back(to_string(r));
        EXPECT_NE(names.back(), "?");
        EXPECT_EQ(std::count(names.begin(), names.end(), names.back()), 1);
    }
}

// ---- what a caller relies on -------------------------------------------------------------------

// The second run knows nothing of the first or of one in between.
TEST_F(ReducedHessianRun, NothingIsKeptBetweenTwoRuns) {
    Fixture f;
    LayerSolver solver(f.layer, f.t.point());
    const ReducedRun first = run_on(f.t.p, f.h, f.reduced, solver);
    ASSERT_TRUE(first.positive_definite);
    Dense negative = f.h;
    negative[3][3] = -100.0;
    EXPECT_FALSE(run_on(f.t.p, negative, {3}, solver).positive_definite);
    const ReducedRun second = run_on(f.t.p, f.h, f.reduced, solver);
    EXPECT_EQ(second.in_units.matrix, first.in_units.matrix);
    EXPECT_EQ(second.in_units.error, first.in_units.error);
    EXPECT_EQ(second.in_units.lambda.value, first.in_units.lambda.value);
    EXPECT_EQ(second.columns, 3);
    EXPECT_FALSE(solver.refactorized());
}

// Entry i, j is divided by both units, and nothing else is.
TEST_F(ReducedHessianRun, TheStoredMatrixHasNoUnits) {
    ReducedInUnits m;
    EXPECT_TRUE(stored_matrix(m).empty());
    m.unit = {2.0, 0.25, 1.0};
    m.matrix = {12.0, 1.5, 6.0, 1.5, 0.75, 0.5, 6.0, 0.5, 5.0};
    EXPECT_EQ(stored_matrix(m), (Values{3.0, 3.0, 3.0, 3.0, 12.0, 2.0, 3.0, 2.0, 5.0}));
    m.unit.pop_back();
    EXPECT_THROW((void)stored_matrix(m), std::invalid_argument);
}

TEST_F(ReducedHessianRun, TheMatrixIsThatOfTheReducedFactor) {
    Fixture f;
    LayerSolver solver(f.layer, f.t.point());
    const ReducedRun run = run_on(f.t.p, f.h, f.reduced, solver);
    ASSERT_TRUE(run.positive_definite);
    const Values matrix = stored_matrix(run.in_units);
    hven::detail::cert::ReducedFactor factor(3);
    for (std::size_t j = 0; j < 3; ++j) {
        const std::span<const double> column = std::span(matrix).subspan(3 * j, j + 1);
        ASSERT_TRUE(factor.append(f.reduced[j], column));
    }
    const Values appended{factor.entry(0, 0), factor.entry(0, 1), factor.entry(1, 2),
                          factor.entry(2, 2)};
    ASSERT_TRUE(factor.make(matrix));
    EXPECT_EQ(appended, (Values{factor.entry(0, 0), factor.entry(0, 1), factor.entry(1, 2),
                                factor.entry(2, 2)}));
}

// By the run itself, before anything reads the input: not by what it calls.
template <class Call> testing::AssertionResult refused(const Call &call) {
    try {
        call();
    } catch (const std::invalid_argument &e) {
        const std::string what = e.what();
        return what.starts_with("reduced Hessian run:") ? testing::AssertionSuccess()
                                                        : testing::AssertionFailure() << what;
    }
    return testing::AssertionFailure() << "not refused";
}

// A column that is formed alone has the entries of the run, in whatever order the labels before it
// are asked for; and its first half is enough for the diagonal.
TEST_F(ReducedHessianRun, AColumnAlone) {
    Fixture f;
    const Hessian h(f.h);
    const cert::SparseColumns a{f.t.p.m, f.t.p.start, f.t.p.row, f.t.p.value};
    LayerSolver solver(f.layer, f.t.point());
    const ReducedRun run = run_reduced_hessian(a, h.view(), f.reduced, solver);
    const Values matrix = stored_matrix(run.in_units);
    const BasicLabels began = basic_labels(a, f.reduced, solver);
    const auto basis = [&](const std::vector<Index> &labels) {
        return cert::ReducedBasis{a, began.labels, std::span(began.marks).first(5), labels, {}};
    };
    ReducedColumn column; // its arrays are used again
    const std::vector<std::vector<std::size_t>> orders{{1, 2, 0}, {0, 2, 1}, {1, 0, 2}, {2}};
    for (const std::vector<std::size_t> &order : orders) {
        std::vector<Index> labels;
        for (const std::size_t k : order) {
            labels.push_back(f.reduced[k]);
        }
        const std::vector<Index> alone{labels.back()};
        ASSERT_EQ(start_reduced_column(basis(alone), h.view(), began, solver, column),
                  ReducedReason::kNone);
        double diagonal = 0.0;
        for (std::size_t j = 0; j < column.z.size(); ++j) {
            diagonal += column.z[j] * column.h_z[j];
        }
        ASSERT_EQ(solve_reduced_column(basis(labels), began, solver, column), ReducedReason::kNone);
        ASSERT_EQ(finish_reduced_column(basis(labels), column), ReducedReason::kNone);
        ASSERT_EQ(column.residuals.entry.size(), order.size());
        for (std::size_t i = 0; i < order.size(); ++i) {
            const double expected = matrix[order[i] + 3 * order.back()];
            if (order[i] <= order.back()) {
                EXPECT_EQ(column.residuals.entry[i], expected);
            } else { // the run has it from the column of the other label
                EXPECT_NEAR(column.residuals.entry[i], expected, 1e-14);
            }
        }
        EXPECT_NEAR(diagonal, column.residuals.entry.back(), 1e-14);
    }
    // In another order they are the same basis; with one of them missing they are not.
    std::vector<Index> now(began.labels.rbegin(), began.labels.rend());
    EXPECT_TRUE(began.same(now));
    now.pop_back();
    EXPECT_FALSE(began.same(now));
    const std::vector<double> units{1.0, 1.0, 1.0};
    cert::ReducedBasis wrong = basis(f.reduced);
    wrong.unit = units;
    EXPECT_THROW((void)start_reduced_column(wrong, h.view(), began, solver, column),
                 std::invalid_argument);
    EXPECT_THROW((void)start_reduced_column(basis({}), h.view(), began, solver, column),
                 std::invalid_argument);
}

// ---- the question for the last label -----------------------------------------------------------

inline void expect_same_run(const ReducedRun &r, const ReducedRun &as) {
    EXPECT_EQ(r.reason, as.reason) << to_string(r.reason);
    EXPECT_EQ(r.label, as.label);
    EXPECT_EQ(r.positive_definite, as.positive_definite);
    EXPECT_EQ(r.in_units.matrix, as.in_units.matrix);
    EXPECT_EQ(r.in_units.unit, as.in_units.unit);
    EXPECT_EQ(r.in_units.error, as.in_units.error);
    EXPECT_EQ(r.in_units.lambda.defined, as.in_units.lambda.defined);
    EXPECT_EQ(r.in_units.lambda.value, as.in_units.lambda.value);
    EXPECT_EQ(r.runs, as.runs);
    EXPECT_EQ(r.columns, as.columns);
    EXPECT_EQ(r.factorizations, as.factorizations);
}

const auto kUntouched = [](int, std::span<double>) { return std::nullopt; };

// Its column comes first, and nothing else is different, bit for bit: with a bound, without one
// because of the error of another column or for want of sigma, and without a label.
TEST_F(ReducedHessianRun, TheLastColumnFirstIsTheSameRun) {
    Fixture f;
    LayerSolver inner(f.layer, f.t.point());
    const std::vector<std::vector<Index>> lists{{1, 3, 5}, {5, 3, 1}, {3, 5, 1}, {1, 5}, {3}, {}};
    for (const std::vector<Index> &list : lists) {
        SCOPED_TRACE(testing::PrintToString(list));
        const ReducedRun run = run_on(f.t.p, f.h, list, inner);
        EXPECT_TRUE(run.positive_definite);
        const ReducedRun tried = try_on(f.t.p, f.h, list, inner);
        expect_same_run(tried, run);
        EXPECT_FALSE(tried.own_column);
        for (const double value : {0.0, -1.0, kNaN, kInf}) {
            SCOPED_TRACE(value);
            Hooked without(inner, kUntouched);
            without.given = BasisSigma{kProven, value};
            const ReducedRun no_sigma = try_on(f.t.p, f.h, list, without);
            expect_same_run(no_sigma, run_on(f.t.p, f.h, list, without));
            EXPECT_EQ(no_sigma.reason, ReducedReason::kSigma);
            EXPECT_FALSE(no_sigma.own_column); // it says nothing of this column
        }
    }
    // Wrong is the first solve for x1, which is the third one if the last label comes first.
    const auto wrong_at = [&](int call) {
        return Hooked(inner, [call](int k, std::span<double> out) {
            out[0] += k == call ? 1.0 : 0.0;
            return std::nullopt;
        });
    };
    Hooked in_order = wrong_at(0);
    Hooked last_first = wrong_at(2);
    in_order.given = last_first.given = BasisSigma{kProven, 0x1p-7};
    const ReducedRun run = run_on(f.t.p, f.h, f.reduced, in_order);
    EXPECT_EQ(run.reason, ReducedReason::kErrorTooLarge);
    const ReducedRun tried = try_on(f.t.p, f.h, f.reduced, last_first);
    expect_same_run(tried, run);
    EXPECT_FALSE(tried.own_column);
}

// The column of the last label is off by 1 in a basis whose sigma is given as 2^-7: its error is
// above its diagonal entry. One column, and no other label is asked for.
TEST_F(ReducedHessianRun, AnErrorOfTheOwnColumnEndsTheQuestion) {
    Fixture f;
    LayerSolver inner(f.layer, f.t.point());
    int calls = 0;
    Hooked solver(inner, [&](int k, std::span<double> out) {
        ++calls;
        out[0] += k == 0 ? 1.0 : 0.0;
        return std::nullopt;
    });
    solver.given = BasisSigma{kProven, 0x1p-7};
    const ReducedRun run = try_on(f.t.p, f.h, f.reduced, solver);
    EXPECT_TRUE(run.own_column);
    EXPECT_FALSE(run.positive_definite);
    EXPECT_FALSE(run.in_units.lambda.defined);
    EXPECT_TRUE(run.in_units.matrix.empty());
    EXPECT_EQ(run.reason, ReducedReason::kErrorTooLarge);
    EXPECT_EQ(run.label, 5);
    EXPECT_EQ(run.runs, 1);
    EXPECT_EQ(run.columns, 1);
    EXPECT_EQ(calls, 2);
}

// x0 + x1 = 0 with x0 basic and H = 1 for x1 alone. The second solution is -v where 0 is right: the
// computed entry is 1 + v and its error v. The bound of the matrix has sqrt(2) beside it, so there
// is hope for v = 2, where 2.83 is below 3, and none for v = 3, where 4.25 is above 4.
TEST_F(ReducedHessianRun, WhereTheOwnErrorIsTooLarge) {
    const Problem p = Problem::from_rows({{1.0, 1.0}});
    for (const double v : {2.0, 3.0}) {
        SCOPED_TRACE(v);
        Scripted solver;
        solver.basic = {0};
        solver.x = {{-1.0}, {-1.0}};
        solver.y = {{-v}, {-v}};
        const ReducedRun run = try_on(p, {{0.0, 0.0}, {0.0, 1.0}}, {1}, solver);
        EXPECT_EQ(run.own_column, v == 3.0);
        EXPECT_EQ(run.columns, 1);
        EXPECT_EQ(solver.calls, 2);
    }
}

// ---- the error once more, from exact residuals --------------------------------------------------

// x0 + x1 = 0 with x0 basic. Both solutions are exact, z_B = -1 and y = 0, and so M = 5, or 5/4 in
// units. With a small sigma the rounding of the sums, a few u, is too large divided by it.
struct OneRow {
    Problem p = Problem::from_rows({{1.0, 1.0}});
    Dense h{{-1.0, -1.0}, {-1.0, 4.0}};
    Scripted solver;
    explicit OneRow(double z = -1.0, double y = 0.0, double sigma = 0x1p-52) {
        solver.basic = {0};
        solver.given = {kProven, sigma};
        solver.x = {{z}, {z}};
        solver.y = {{y}, {y}};
    }
};

TEST_F(ReducedHessianRun, AnExactResidualGivesTheBoundBack) {
    OneRow f;
    const ReducedRun run = run_on(f.p, f.h, {1}, f.solver);
    expect_consistent(run, 1);
    EXPECT_TRUE(run.positive_definite);
    EXPECT_EQ(run.in_units.matrix, (Values{1.25}));
    EXPECT_LT(run.in_units.error, 1e-14); // no residual is left
    EXPECT_GT(run.in_units.lambda.value, 0.6);
    EXPECT_LE(run.in_units.lambda.value, 0.625);
    EXPECT_EQ(run.sharper.hopeless, 0);
    EXPECT_EQ(run.sharper.exact, 1);
    EXPECT_EQ(run.sharper.exact_won, 1);
    EXPECT_EQ(f.solver.calls, 2); // no other solve
    // Nothing of it with a larger sigma, and it costs no factorization more.
    OneRow g(-1.0, 0.0, 1.0);
    const ReducedRun plain = run_on(g.p, g.h, {1}, g.solver);
    EXPECT_TRUE(plain.positive_definite);
    EXPECT_EQ(plain.sharper.exact + plain.sharper.hopeless, 0);
    EXPECT_EQ(plain.factorizations, run.factorizations);
}

// The label's own column is asked first: its error is 0 too, and it goes on. Then the matrix.
TEST_F(ReducedHessianRun, AnExactResidualKeepsTheOwnColumn) {
    OneRow f;
    const ReducedRun run = try_on(f.p, f.h, {1}, f.solver);
    EXPECT_FALSE(run.own_column);
    EXPECT_TRUE(run.positive_definite);
    EXPECT_EQ(run.sharper.exact, 2);
    EXPECT_EQ(run.sharper.exact_won, 2);
    EXPECT_EQ(run.columns, 1);
    EXPECT_EQ(f.solver.calls, 2);
}

// z_B wrong by 2^-10 and sigma = 2^-12: whatever is summed, the solution can be wrong by 4.
TEST_F(ReducedHessianRun, AnExactResidualThatIsLargeGivesNothing) {
    for (const bool last_first : {false, true}) {
        SCOPED_TRACE(last_first);
        OneRow f(-1.0 + 0x1p-10, 0.0, 0x1p-12);
        const ReducedRun run =
            last_first ? try_on(f.p, f.h, {1}, f.solver) : run_on(f.p, f.h, {1}, f.solver);
        EXPECT_EQ(run.reason, ReducedReason::kErrorTooLarge);
        EXPECT_EQ(run.own_column, last_first);
        EXPECT_FALSE(run.in_units.lambda.defined);
        EXPECT_EQ(run.sharper.hopeless, 0);
        EXPECT_EQ(run.sharper.exact, 1);
        EXPECT_EQ(run.sharper.exact_won, 0);
    }
}

// The second solution is wrong, and no bound of the first one can help.
TEST_F(ReducedHessianRun, WithoutHopeNothingIsFormedAgain) {
    for (const bool last_first : {false, true}) {
        SCOPED_TRACE(last_first);
        OneRow f(-1.0, -16.0, 1.0);
        const ReducedRun run =
            last_first ? try_on(f.p, f.h, {1}, f.solver) : run_on(f.p, f.h, {1}, f.solver);
        EXPECT_EQ(run.reason, ReducedReason::kErrorTooLarge);
        EXPECT_EQ(run.own_column, last_first);
        EXPECT_EQ(run.sharper.hopeless, 1);
        EXPECT_EQ(run.sharper.exact, 0);
    }
}

// M = (1, 1; 1, 1 + 2^-52) in exact numbers. It has a factor and an estimate, but no shift passes:
// then no error can be small enough, and nothing is tried.
TEST_F(ReducedHessianRun, WithoutAShiftNothingIsFormedAgain) {
    const Problem p = Problem::from_rows({{1.0, 0.0, 0.0}});
    const Dense h{{0.0, 0.0, 0.0}, {0.0, 1.0, 1.0}, {0.0, 1.0, 1.0 + 0x1p-52}};
    Scripted solver;
    solver.basic = {0};
    solver.given = {kProven, 0x1p-60};
    solver.x = {{0x1p-20}, {0x1p-20}};
    solver.y = {{0.0}, {0.0}};
    const ReducedRun run = run_on(p, h, {1, 2}, solver);
    EXPECT_EQ(run.reason, ReducedReason::kErrorTooLarge);
    EXPECT_EQ(run.sharper.hopeless + run.sharper.exact, 0);
}

// The bases and Hessians of random problems, each with sigmas that are smaller than the true one by
// 2^40 to 2^58: somewhere there the bound is lost, first with the rounding of the sums and then
// with the exact residuals too. In some the solutions are wrong by more than their rounding, and
// nothing comes back. What does come back is true.
TEST_F(ReducedHessianRun, ExactResidualsAgainstTheExactReducedHessian) {
    Draw draw(20261223);
    int won = 0;
    int won_slack = 0;
    int not_won = 0;
    for (int c = 0; c < 1000; ++c) {
        SCOPED_TRACE(c);
        const Index m = 1 + draw.below(3);
        const Index n = m + 1 + draw.below(4);
        Problem p = hven::basis_test::random_problem(draw, m, n, 60);
        if (draw.below(2) == 0) {
            for (double &v : p.value) {
                v *= 0.1;
            }
        }
        const Dense h = random_hessian(draw, at(n));
        const Scene t(p);
        std::vector<S> seed(at(n + m), S::kNonbasic);
        for (Index k = 0; k < m; ++k) {
            seed[at(draw.below(n + m))] = S::kBasic;
        }
        BasisLayer layer;
        ASSERT_NE(layer.start(p.view(), t.box(), seed, t.point()).event, LayerEvent::kStatus);
        ASSERT_NE(layer.certify(t.point()).event, LayerEvent::kStatus);
        if (!layer.factor().usable() || !layer.factor().certified_bound().defined()) {
            continue;
        }
        std::vector<Index> reduced;
        for (Index l = n + m - 1; l >= 0; --l) {
            if (layer.state(l) == S::kNonbasic && draw.below(3) != 0 && reduced.size() < 4) {
                ASSERT_TRUE(layer.to_superbasic(l));
                reduced.push_back(l);
            }
        }
        const double off = draw.below(3) == 0 ? std::ldexp(1.0, -40) : 0.0;
        LayerSolver inner(layer, t.point());
        Hooked solver(inner, [&](int /*call*/, std::span<double> out) {
            for (double &v : out) {
                v += off * v;
            }
            return std::nullopt;
        });
        const std::vector<Index> basic(layer.labels().begin(), layer.labels().end());
        if (reduced.empty()) {
            continue;
        }
        const ExactReduced exact(p, h, basic, reduced);
        for (int less = 40; less <= 58; ++less) {
            solver.given =
                BasisSigma{kProven, std::ldexp(layer.factor().certified_bound().sigma_lo, -less)};
            const ReducedRun run =
                less % 2 == 0 ? run_on(p, h, reduced, solver) : try_on(p, h, reduced, solver);
            if (run.own_column) {
                continue;
            }
            expect_consistent(run, reduced.size());
            EXPECT_TRUE(exact.within(run)) << run.in_units.error;
            EXPECT_TRUE(!run.positive_definite || exact.at_least(run.in_units));
            EXPECT_TRUE(!run.positive_definite || exact.positive_definite());
            if (run.sharper.exact_won > 0 && run.positive_definite) {
                ++won;
                won_slack += reduced.front() >= n ? 1 : 0;
            }
            not_won += run.sharper.exact > run.sharper.exact_won ? 1 : 0;
        }
    }
    EXPECT_GT(won, 20);
    EXPECT_GT(won_slack, 10);
    EXPECT_GT(not_won, 10);
}

// Why a refusal outlives a label that joins: with another label before the last one the matrix has
// the old one as a part, bit for bit, and the error is not smaller.
TEST_F(ReducedHessianRun, AnotherLabelTakesNothingAway) {
    Fixture f;
    LayerSolver solver(f.layer, f.t.point());
    const ReducedRun two = try_on(f.t.p, f.h, {1, 5}, solver);
    const ReducedRun three = try_on(f.t.p, f.h, {1, 3, 5}, solver);
    const Values &a = two.in_units.matrix;
    const Values &b = three.in_units.matrix;
    EXPECT_EQ(a, (Values{b.at(0), b.at(2), b.at(6), b.at(8)}));
    EXPECT_LE(two.in_units.error, three.in_units.error);
}

TEST_F(ReducedHessianRun, WrongInputIsRefused) {
    Fixture f;
    LayerSolver solver(f.layer, f.t.point());
    using Limits = std::numeric_limits<Index>;
    for (const std::vector<Index> &reduced : {std::vector<Index>{-1},
                                              {8},
                                              {Limits::min()},
                                              {Limits::max()},
                                              {3, 5, 3},
                                              {3, 0}, // basic
                                              {6}}) { // a basic slack
        EXPECT_TRUE(refused([&] { (void)run_on(f.t.p, f.h, reduced, solver); }));
    }
    // Asked of the check itself: without it a later one can refuse the first label that does not
    // exist, for what happens to lie behind an array.
    const Hessian whole(f.h);
    const hven::detail::cert::SparseColumns stored{f.t.p.m, f.t.p.start, f.t.p.row, f.t.p.value};
    EXPECT_NO_THROW(check_reduced_input(stored, whole.view(), std::vector<Index>{0, 7}));
    for (const std::vector<Index> &reduced :
         {std::vector<Index>{8}, {-1}, {Limits::min()}, {Limits::max()}, {3, 5, 3}}) {
        SCOPED_TRACE(reduced.back());
        EXPECT_TRUE(refused([&] { check_reduced_input(stored, whole.view(), reduced); }));
    }
    EXPECT_TRUE(refused([&] { (void)run_on(f.t.p, Dense(4, Values(4, 0.0)), {3}, solver); }));
    Problem bad = f.t.p;
    bad.row[0] = 3;
    EXPECT_TRUE(refused([&] { (void)run_on(bad, f.h, {3}, solver); }));
    bad = f.t.p;
    bad.start[1] = 9;
    EXPECT_TRUE(refused([&] { (void)run_on(bad, f.h, {3}, solver); }));
    for (const Index off : {-1, 1}) { // increasing, but the last one is not the number of entries
        bad = f.t.p;
        bad.start.back() += off;
        EXPECT_TRUE(refused([&] { (void)run_on(bad, f.h, {3}, solver); }));
    }
    bad = f.t.p;
    bad.value.pop_back();
    EXPECT_TRUE(refused([&] { (void)run_on(bad, f.h, {3}, solver); }));

    // H: missing starts, a wrong first start, starts that decrease (of the first row 1000 entries
    // would be read), columns that do not exist, missing arrays. Refused without a label too.
    const std::array<Index, 6> outer{0, 1, 2, 3, 4, 5};
    const std::array<Index, 6> from_one{1, 1, 2, 3, 4, 5};
    const std::array<Index, 6> decreasing{0, 1000, 2, 3, 4, 5};
    const std::array<Index, 6> last_decreases{0, 1, 2, 3, 4, 3};
    const std::array<Index, 6> empty{};
    const std::array<Index, 5> inner{0, 1, 2, 3, 4};
    const std::array<Index, 5> high{0, 1, 2, 3, 5};
    const std::array<Index, 5> low{0, 1, 2, 3, -1};
    const std::array<double, 5> ones{1.0, 1.0, 1.0, 1.0, 1.0};
    using View = hven::detail::cert::SymCsrView;
    const hven::detail::cert::SparseColumns a{f.t.p.m, f.t.p.start, f.t.p.row, f.t.p.value};
    for (const std::vector<Index> &reduced : {f.reduced, std::vector<Index>{}}) {
        for (const View h : {View{5, nullptr, inner.data(), ones.data()},
                             View{5, from_one.data(), inner.data(), ones.data()},
                             View{5, decreasing.data(), inner.data(), ones.data()},
                             View{5, last_decreases.data(), inner.data(), ones.data()},
                             View{5, outer.data(), high.data(), ones.data()},
                             View{5, outer.data(), low.data(), ones.data()},
                             View{5, outer.data(), nullptr, ones.data()},
                             View{5, outer.data(), inner.data(), nullptr}}) {
            EXPECT_TRUE(refused([&] { (void)run_reduced_hessian(a, h, reduced, solver); }));
        }
        for (const View h : {View{5, outer.data(), inner.data(), ones.data()},
                             View{5, empty.data(), nullptr, nullptr}}) {
            EXPECT_NO_THROW((void)run_reduced_hessian(a, h, reduced, solver));
        }
    }

    Scripted wrong;
    for (const std::vector<Index> &basic :
         {std::vector<Index>{0, 1}, {0, 1, 1}, {0, 1, 8}, {0, 1, -1}}) {
        wrong.basic = basic;
        EXPECT_TRUE(refused([&] { (void)run_on(f.t.p, f.h, {3}, wrong); }));
    }
    EXPECT_EQ(wrong.calls, 0);
}

} // namespace
