// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The QP kernel behind the QpProblem interface (detail/sqp/kernel_qp_adapter.h). The answers of the
// small problems are worked out by hand, in the signs of QpProblem:
//   g + H x + Ae'lambda_e + Ai'lambda_i = z,  lambda_i >= 0,  z >= 0 at a lower bound.

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <numeric>
#include <optional>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <Eigen/Dense>
#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/walk/walk_engine.h>
#include <hven/detail/sqp/globalization/elastic.h>
#include <hven/detail/sqp/kernel_qp_adapter.h>

#include "qp/support/fp_mode.h"
#include "qp/support/unstable_chain.h"
#include "sqp/support/ends_above_zero.h"
#include "support/sqp_driver_sources.h"

namespace {

using namespace hven;
using namespace hven::detail;
using hven::Index;
using hven::Vec;
using B = BoundState;
using Bools = std::vector<bool>;
using Doubles = std::vector<double>;
using Rows = std::vector<Doubles>;
using Refusal = KernelQpRefusal;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kEps = std::numeric_limits<double>::epsilon();

Vec vec(const Doubles &v) { return Eigen::Map<const Vec>(v.data(), static_cast<Index>(v.size())); }
Doubles list(const Vec &v) { return {v.data(), v.data() + v.size()}; }

SpMatRM sparse(const Rows &rows, Index cols) {
    std::vector<Eigen::Triplet<double>> t;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        for (std::size_t j = 0; j < rows[i].size(); ++j) {
            if (rows[i][j] != 0.0) {
                t.emplace_back(static_cast<int>(i), static_cast<int>(j), rows[i][j]);
            }
        }
    }
    SpMatRM m(static_cast<Index>(rows.size()), cols);
    m.setFromTriplets(t.begin(), t.end());
    return m;
}

// No rows and H = 0; the rest is filled in by the test.
struct Problem {
    Problem(const Doubles &g, const Doubles &lower, const Doubles &upper) {
        qp.g = vec(g);
        qp.lower = vec(lower);
        qp.upper = vec(upper);
        hessian({});
        equalities({}, {});
        inequalities({}, {});
    }
    Problem &hessian(const Rows &upper) { // the upper triangle; missing rows are 0
        Rows all = upper;
        all.resize(static_cast<std::size_t>(qp.n()));
        qp.H = sparse(all, qp.n());
        return *this;
    }
    Problem &equalities(const Rows &a, const Doubles &b) {
        qp.Ae = sparse(a, qp.n());
        qp.be = vec(b);
        return *this;
    }
    Problem &inequalities(const Rows &a, const Doubles &b) {
        qp.Ai = sparse(a, qp.n());
        qp.bi = vec(b);
        return *this;
    }
    QpProblem qp;
};

Index refusals(const KernelQpCounters &c) {
    return std::accumulate(c.refused.begin(), c.refused.end(), Index{0});
}
Index refused(const KernelQpAdapter &a, Refusal r) {
    return a.counters().refused[static_cast<std::size_t>(r)];
}
void expect_sums(const KernelQpCounters &c) {
    EXPECT_EQ(c.asked, c.taken() + refusals(c));
    EXPECT_EQ(c.zero_failed, c.zero_repaired + c.zero_given_unproved + c.zero_failed_again +
                                 c.zero_repeat_no_point + c.zero_repeat_infeasible +
                                 c.zero_repeat_refused);
    EXPECT_LE(c.zero_failed, c.zero_read);
}

KernelQpAnswer solve(const QpProblem &qp, double radius = kInf) {
    KernelQpAdapter adapter{QpOptions{}};
    KernelQpAnswer a = adapter.solve({.qp = qp, .radius = radius});
    expect_sums(adapter.counters());
    return a;
}

// The answer as given, against the problem as given: every first-order condition, without a
// function of the library. A variable at the window has no multiplier in z.
void expect_first_order(const QpProblem &qp, const QpSolution &s, double radius, double tol) {
    const Eigen::MatrixXd upper(qp.H);
    const Eigen::MatrixXd h =
        upper + upper.transpose() - Eigen::MatrixXd(upper.diagonal().asDiagonal());
    const Eigen::MatrixXd ae(qp.Ae);
    const Eigen::MatrixXd ai(qp.Ai);
    const Vec rest = qp.g + h * s.x + ae.transpose() * s.lambda_e + ai.transpose() * s.lambda_i;
    const Vec gap = ai * s.x - qp.bi;
    if (qp.me() > 0) {
        EXPECT_LE((ae * s.x - qp.be).cwiseAbs().maxCoeff(), tol);
    }
    for (Index i = 0; i < qp.mi(); ++i) {
        EXPECT_LE(gap(i), tol);
        EXPECT_GE(s.lambda_i(i), 0.0);
        EXPECT_LE(std::abs(s.lambda_i(i) * gap(i)), tol);
        if (s.ineq_active[static_cast<std::size_t>(i)]) {
            EXPECT_NEAR(gap(i), 0.0, tol);
        } else {
            EXPECT_EQ(s.lambda_i(i), 0.0);
        }
    }
    for (Index j = 0; j < qp.n(); ++j) {
        const auto k = static_cast<std::size_t>(j);
        EXPECT_GE(s.x(j), std::max(qp.lower(j), -radius));
        EXPECT_LE(s.x(j), std::min(qp.upper(j), radius));
        if (s.tr_active[k]) {
            EXPECT_EQ(std::abs(s.x(j)), radius);
            EXPECT_LE(rest(j) * s.x(j), tol); // the window holds it against the descent
            EXPECT_EQ(s.z(j), 0.0);
            EXPECT_EQ(s.bound_state[k], B::kFree);
            continue;
        }
        EXPECT_NEAR(rest(j), s.z(j), tol);
        switch (s.bound_state[k]) {
        case B::kFree:
            EXPECT_EQ(s.z(j), 0.0);
            break;
        case B::kAtLower:
            EXPECT_EQ(s.x(j), qp.lower(j));
            EXPECT_GE(s.z(j), -tol);
            break;
        case B::kAtUpper:
            EXPECT_EQ(s.x(j), qp.upper(j));
            EXPECT_LE(s.z(j), tol);
            break;
        case B::kFixed:
            EXPECT_EQ(qp.lower(j), qp.upper(j));
            break;
        }
    }
}

void expect_answer(const QpProblem &qp, const KernelQpAnswer &a, const Doubles &x,
                   const Doubles &lambda_e, const Doubles &lambda_i, const Doubles &z,
                   double radius = kInf) {
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.solution.status, QpStatus::kOptimal);
    EXPECT_TRUE(a.solution.certificate.holds);
    EXPECT_EQ(list(a.solution.x), x);
    EXPECT_EQ(list(a.solution.lambda_e), lambda_e);
    EXPECT_EQ(list(a.solution.lambda_i), lambda_i);
    EXPECT_EQ(list(a.solution.z), z);
    expect_first_order(qp, a.solution, radius, 1e-12);
}

// ---- signs and mapping -----------------------------------------------------------------------

// x0 + x1 = 2 on [0, 10]^2. The cheaper variable takes all.
TEST(KernelQpAdapter, AnEqualityRowHasAMultiplierOfEitherSign) {
    Problem p({1.0, 3.0}, {0.0, 0.0}, {10.0, 10.0});
    p.equalities({{1.0, 1.0}}, {2.0});
    KernelQpAnswer a = solve(p.qp);
    expect_answer(p.qp, a, {2.0, 0.0}, {-1.0}, {}, {0.0, 2.0});
    EXPECT_EQ(a.solution.bound_state, (std::vector<B>{B::kFree, B::kAtLower}));

    p.qp.g = vec({-1.0, -3.0});
    a = solve(p.qp);
    expect_answer(p.qp, a, {0.0, 2.0}, {3.0}, {}, {2.0, 0.0});
    EXPECT_EQ(a.solution.bound_state, (std::vector<B>{B::kAtLower, B::kFree}));
}

TEST(KernelQpAdapter, AnInequalityRowHasAMultiplierThatIsNotNegative) {
    Problem p({-2.0, -1.0}, {-10.0, -10.0}, {10.0, 10.0});
    p.inequalities({{1.0, 1.0}}, {4.0});
    KernelQpAnswer a = solve(p.qp);
    expect_answer(p.qp, a, {10.0, -6.0}, {}, {1.0}, {-1.0, 0.0});
    EXPECT_EQ(a.solution.ineq_active, Bools{true});
    EXPECT_EQ(a.solution.bound_state, (std::vector<B>{B::kAtUpper, B::kFree}));

    p.qp.bi(0) = 100.0;
    a = solve(p.qp);
    expect_answer(p.qp, a, {10.0, 10.0}, {}, {0.0}, {-2.0, -1.0});
    EXPECT_EQ(a.solution.ineq_active, Bools{false});
}

// 1 <= x0 + x1 <= 4 as two rows. Each cost makes the other one work.
TEST(KernelQpAdapter, ARangeIsTwoRowsOfWhichOneWorks) {
    Problem p({1.0, 2.0}, {-10.0, -10.0}, {10.0, 10.0});
    p.inequalities({{1.0, 1.0}, {-1.0, -1.0}}, {4.0, -1.0});
    KernelQpAnswer a = solve(p.qp);
    expect_answer(p.qp, a, {10.0, -9.0}, {}, {0.0, 2.0}, {-1.0, 0.0});
    EXPECT_EQ(a.solution.ineq_active, (Bools{false, true}));

    p.qp.g = vec({-2.0, -1.0});
    a = solve(p.qp);
    expect_answer(p.qp, a, {10.0, -6.0}, {}, {1.0, 0.0}, {-1.0, 0.0});
    EXPECT_EQ(a.solution.ineq_active, (Bools{true, false}));
}

TEST(KernelQpAdapter, AFixedVariableHasAMultiplierOfEitherSign) {
    for (const double cost : {5.0, -5.0}) {
        const Problem p({cost, 1.0}, {3.0, 0.0}, {3.0, 1.0});
        const KernelQpAnswer a = solve(p.qp);
        expect_answer(p.qp, a, {3.0, 0.0}, {}, {}, {cost, 1.0});
        EXPECT_EQ(a.solution.bound_state, (std::vector<B>{B::kFixed, B::kAtLower}));
    }
}

// Rows and columns of both blocks with entries that all differ, and an H whose entries do.
TEST(KernelQpAdapter, EveryEntryStandsWhereItBelongs) {
    Problem p({-20.0, -20.0, -20.0}, {0.0, 0.0, 0.0}, {1.0, 1.0, 1.0});
    p.hessian({{2.0, 1.0, 3.0}, {0.0, 4.0, 5.0}, {0.0, 0.0, 6.0}});
    expect_answer(p.qp, solve(p.qp), {1.0, 1.0, 1.0}, {}, {}, {-14.0, -10.0, -6.0});

    // Both rows hold at (1, 2, 3) with x0 at its bound: 2 l0 + 5 l1 = -c1, 3 l0 + 7 l1 = -c2.
    Problem q({0.0, -7.0, -10.0}, {1.0, -50.0, -50.0}, {50.0, 50.0, 50.0});
    q.equalities({{11.0, 2.0, 3.0}}, {24.0});
    q.inequalities({{13.0, 5.0, 7.0}}, {44.0});
    const KernelQpAnswer a = solve(q.qp);
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_LE((a.solution.x - vec({1.0, 2.0, 3.0})).cwiseAbs().maxCoeff(), 1e-12);
    EXPECT_NEAR(a.solution.lambda_e(0), 1.0, 1e-12);
    EXPECT_NEAR(a.solution.lambda_i(0), 1.0, 1e-12);
    EXPECT_NEAR(a.solution.z(0), 24.0, 1e-12);
    expect_first_order(q.qp, a.solution, kInf, 1e-12);
}

TEST(KernelQpAdapter, AMatrixThatIsNotCompressedIsRead) {
    Problem p({-20.0, -20.0}, {0.0, 0.0}, {1.0, 1.0});
    p.hessian({{2.0, 1.0}, {0.0, 4.0}});
    p.inequalities({{1.0, 0.0}, {1.0, 2.0}}, {5.0, 5.0});
    p.qp.H.uncompress();
    p.qp.Ai.uncompress();
    p.qp.H.reserve(Eigen::VectorXi::Constant(2, 7));
    p.qp.Ai.reserve(Eigen::VectorXi::Constant(2, 7));
    expect_answer(p.qp, solve(p.qp), {1.0, 1.0}, {}, {0.0, 0.0}, {-17.0, -15.0});
}

// ---- the window ------------------------------------------------------------------------------

TEST(KernelQpAdapter, ASideOfTheWindowIsNotReportedAsABound) {
    const Problem p({1.0, -1.0, 1.0}, {-5.0, -5.0, -2.0}, {5.0, 5.0, 5.0});
    const KernelQpAnswer a = solve(p.qp, 2.0);
    // The third bound coincides with the window: it is the bound.
    expect_answer(p.qp, a, {-2.0, 2.0, -2.0}, {}, {}, {0.0, 0.0, 1.0}, 2.0);
    EXPECT_EQ(a.solution.tr_active, (Bools{true, true, false}));
    EXPECT_EQ(a.solution.bound_state, (std::vector<B>{B::kFree, B::kFree, B::kAtLower}));
}

TEST(KernelQpAdapter, ARadiusOfZeroHoldsEverything) {
    const Problem p({1.0, 1.0}, {-1.0, 0.0}, {1.0, 0.0});
    const KernelQpAnswer a = solve(p.qp, 0.0);
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(list(a.solution.x), (Doubles{0.0, 0.0}));
    EXPECT_EQ(a.solution.tr_active, (Bools{true, false}));
    EXPECT_EQ(a.solution.bound_state, (std::vector<B>{B::kFree, B::kFixed}));
    EXPECT_EQ(list(a.solution.z), (Doubles{0.0, 1.0}));

    // Cut on one side only, x is at its own bound too; as in the walk the window has it.
    const Problem q({1.0, 1.0}, {0.0, -1.0}, {1.0, 0.0});
    const KernelQpAnswer one = solve(q.qp, 0.0);
    ASSERT_TRUE(one.usable()) << to_string(one.refusal);
    EXPECT_EQ(one.solution.tr_active, (Bools{true, true}));
    EXPECT_EQ(list(one.solution.z), (Doubles{0.0, 0.0}));
}

// The point that the kernel leaves is x = (-2, 0): x0 is on the window and x1 on its bound with the
// multiplier 0, along which -x1^2/2 falls. The multiplier 1 of the window is no price of a bound.
TEST(KernelQpAdapter, NorIsOneOfThePointThatWasLeft) {
    Problem p({1.0, 0.0}, {-5.0, 0.0}, {5.0, 1.0});
    p.hessian({{0.0, 0.0}, {0.0, -1.0}});
    p.inequalities({{-1.0, 0.0}}, {7.0});
    const KernelQpAnswer a = solve(p.qp, 2.0);
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(list(a.solution.x), (Doubles{-2.0, 1.0}));
    ASSERT_TRUE(a.left_end.has_value());
    EXPECT_EQ(list(a.left_end->x), (Doubles{-2.0, 0.0}));
    EXPECT_EQ(a.left_end->bound_state, (std::vector<B>{B::kFree, B::kAtLower}));
    EXPECT_EQ(a.left_end->tr_active, (Bools{true, false}));
    EXPECT_EQ(list(a.left_end->z), (Doubles{0.0, 0.0}));
    EXPECT_EQ(list(a.left_end->lambda_i), Doubles{0.0});
    EXPECT_EQ(a.left_end->ineq_active, Bools{false});

    // Without a way down there is no such point.
    p.hessian({{0.0, 0.0}, {0.0, 1.0}});
    EXPECT_FALSE(solve(p.qp, 2.0).left_end.has_value());
}

// 1e20 is no bound of this problem; the window is what stops x.
TEST(KernelQpAdapter, AnAbsentBoundIsNone) {
    Problem p({1.0}, {-1e20}, {1e20});
    p.inequalities({{-1.0}}, {1e21}); // a side of a row is always one
    const KernelQpAnswer a = solve(p.qp, 1.0);
    expect_answer(p.qp, a, {-1.0}, {}, {0.0}, {0.0}, 1.0);
    EXPECT_EQ(a.solution.tr_active, Bools{true});
    EXPECT_EQ(solve(p.qp).solution.ineq_active, Bools{true});
}

TEST(KernelQpAdapter, AWindowAroundAnotherPointIsRefused) {
    const Problem p({1.0, 1.0}, {0.0, -5.0}, {5.0, 5.0});
    QpSolution seed;
    seed.x = vec({-1.0, 0.0}); // both engines centre at 0: the bound is there
    KernelQpAdapter adapter{QpOptions{}};
    EXPECT_TRUE(adapter.solve({.qp = p.qp, .seed = &seed, .radius = 2.0}).usable());
    seed.x = vec({0.0, 0.5});
    const KernelQpAnswer a = adapter.solve({.qp = p.qp, .seed = &seed, .radius = 2.0});
    EXPECT_EQ(a.refusal, Refusal::kWindowElsewhere);
    EXPECT_EQ(a.solves, 0);
    EXPECT_TRUE(adapter.solve({.qp = p.qp, .seed = &seed}).usable()); // no window, no centre
    EXPECT_EQ(refused(adapter, Refusal::kWindowElsewhere), 1);
    expect_sums(adapter.counters());
}

// ---- infeasible ------------------------------------------------------------------------------

// min over the box of (Ae'y_e + Ai'y_i)'x - be'y_e - bi'y_i, for small whole numbers.
double proof_gap(const QpProblem &qp, const KernelQpAnswer &a, double radius) {
    const Vec w = qp.Ae.transpose() * a.proof_e + qp.Ai.transpose() * a.proof_i;
    double gap = -qp.be.dot(a.proof_e) - qp.bi.dot(a.proof_i);
    for (Index j = 0; j < qp.n(); ++j) {
        gap += w(j) == 0.0 ? 0.0
                           : w(j) * (w(j) > 0.0 ? std::max(qp.lower(j), -radius)
                                                : std::min(qp.upper(j), radius));
    }
    return gap;
}

TEST(KernelQpAdapter, AProofOfInfeasibilityHasSignsOfItsOwn) {
    struct Case {
        Problem p;
        double radius;
        double sign_e; // of the proof
    };
    Problem above({0.0, 0.0}, {0.0, 0.0}, {1.0, 1.0});
    Problem below = above;
    Problem row = above;
    Problem other_row = above;
    Problem window({0.0}, {-10.0}, {10.0});
    above.equalities({{1.0, 1.0}}, {5.0});
    below.equalities({{1.0, 1.0}}, {-1.0});
    row.inequalities({{1.0, 1.0}}, {-1.0});
    other_row.inequalities({{-1.0, -1.0}}, {-5.0});
    window.equalities({{1.0}}, {5.0});
    for (const Case &c : {Case{above, kInf, -1.0}, Case{below, kInf, 1.0}, Case{row, kInf, 0.0},
                          Case{other_row, kInf, 0.0}, Case{window, 2.0, -1.0}}) {
        const KernelQpAnswer a = solve(c.p.qp, c.radius);
        ASSERT_TRUE(a.usable()) << to_string(a.refusal);
        EXPECT_EQ(a.solution.status, QpStatus::kInfeasible);
        ASSERT_EQ(a.proof_e.size(), c.p.qp.me());
        ASSERT_EQ(a.proof_i.size(), c.p.qp.mi());
        if (c.sign_e != 0.0) {
            EXPECT_GT(c.sign_e * a.proof_e(0), 0.0);
        } else {
            EXPECT_GT(a.proof_i(0), 0.0);
        }
        EXPECT_GT(proof_gap(c.p.qp, a, c.radius), 0.0);
        // As the walk: no multipliers.
        EXPECT_EQ(a.solution.lambda_e, Vec::Zero(c.p.qp.me()));
        EXPECT_EQ(a.solution.lambda_i, Vec::Zero(c.p.qp.mi()));
        EXPECT_EQ(a.solution.z, Vec::Zero(c.p.qp.n()));
        EXPECT_FALSE(a.zero.read);
        EXPECT_EQ(a.against_zero, ZeroComparison::kNotRead);
        EXPECT_EQ(a.window_cuts, c.radius == 2.0);
        EXPECT_EQ(a.without_window, c.radius != 2.0);
    }
    EXPECT_EQ(solve(window.qp).solution.status, QpStatus::kOptimal);
    EXPECT_FALSE(solve(window.qp, 10.0).window_cuts);
    EXPECT_FALSE(solve(above.qp, 1.0).window_cuts);
    above.qp.lower(0) = -3.0; // cut on one side only
    EXPECT_TRUE(solve(above.qp, 1.0).window_cuts);
    above.qp.lower(0) = 0.0;
    above.qp.upper(1) = 3.0;
    EXPECT_TRUE(solve(above.qp, 1.0).window_cuts);
}

// x0 + x1 = b in a window of radius 1. That the window cuts the box does not decide.
TEST(KernelQpAdapter, AProofSaysWhetherItNeedsTheWindow) {
    const auto without = [](double b, const Doubles &lower, const Doubles &upper) {
        Problem p({0.0, 0.0}, lower, upper);
        p.equalities({{1.0, 1.0}}, {b});
        const KernelQpAnswer a = solve(p.qp, 1.0);
        EXPECT_EQ(a.solution.status, QpStatus::kInfeasible);
        EXPECT_TRUE(a.window_cuts);
        EXPECT_GT(proof_gap(p.qp, a, 1.0), 0.0);
        EXPECT_EQ(a.without_window, proof_gap(p.qp, a, kInf) > 0.0);
        return a.without_window;
    };
    EXPECT_TRUE(without(5.0, {0.0, 0.0}, {2.0, 2.0}));
    EXPECT_FALSE(without(5.0, {0.0, 0.0}, {3.0, 2.0})); // the point (3, 2)
    EXPECT_FALSE(without(5.0, {0.0, 0.0}, {2.0, kInf}));
    EXPECT_TRUE(without(5.0, {-kInf, -kInf}, {2.0, 2.0}));
    EXPECT_TRUE(without(-5.0, {-2.0, -2.0}, {0.0, 0.0}));
    EXPECT_FALSE(without(-5.0, {-3.0, -2.0}, {0.0, 0.0}));
    EXPECT_FALSE(solve(Problem({0.0}, {-1.0}, {1.0}).qp, 0.5).without_window); // an answer
}

TEST(KernelQpAdapter, CrossedBoundsAreSettledBeforeTheKernel) {
    Problem p({1.0, 1.0}, {1.0, 0.0}, {0.0, 1.0});
    KernelQpAdapter adapter{QpOptions{}};
    KernelQpAnswer a = adapter.solve({.qp = p.qp});
    ASSERT_TRUE(a.usable());
    EXPECT_EQ(a.solution.status, QpStatus::kInfeasible);
    EXPECT_EQ(a.solves, 0);
    EXPECT_EQ(a.proof_e.size() + a.proof_i.size(), 0);
    EXPECT_TRUE(a.without_window);
    p.qp.upper(0) = 1.0 - 1e-10;
    a = adapter.solve({.qp = p.qp});
    EXPECT_EQ(a.refusal, Refusal::kCrossedBounds);
    EXPECT_EQ(a.solves, 0);
    EXPECT_EQ(adapter.counters().infeasible, 1);
    EXPECT_EQ(refused(adapter, Refusal::kCrossedBounds), 1);
    EXPECT_EQ(adapter.counters().cold, 0);
    expect_sums(adapter.counters());
}

// The exact difference of the bounds decides, not a sum with the tolerance. With the larger of the
// two tolerances the sum rounds up to the lower bound of the last case, which is beyond it.
TEST(KernelQpAdapter, BoundsCrossedByTheToleranceAreNotYetAnEmptyBox) {
    struct Case {
        double lower;
        double tolerance;
        bool empty;
    };
    for (const Case &c :
         {Case{1.0 + 0x1p-30, 0x1p-30, false}, Case{1.0 + 0x1p-30 + 0x1p-52, 0x1p-30, true},
          Case{1.0 + 0x1p-30, 0x1p-30 + 0x1.8p-53, false},
          Case{1.0 + 0x1p-30 + 0x1p-52, 0x1p-30 + 0x1.8p-53, true}}) {
        const Problem p({1.0, 1.0}, {0.0, c.lower}, {1.0, 1.0});
        QpOptions options;
        options.feasibility_tol = c.tolerance;
        KernelQpAdapter adapter{options};
        const KernelQpAnswer a = adapter.solve({.qp = p.qp});
        EXPECT_EQ(a.refusal, c.empty ? Refusal::kNone : Refusal::kCrossedBounds);
        EXPECT_EQ(a.solution.status, c.empty ? QpStatus::kInfeasible : QpStatus::kNumericalError);
        EXPECT_EQ(a.solves, 0);
    }
}

// The row limit of a call is the kernel's tolerance for the rows. The box is read by the option.
TEST(KernelQpAdapter, ARowLimitBelowTheOptionDoesNotEmptyABox) {
    const Problem p({1.0, 1.0}, {0.0, 1.0}, {1.0, 1.0 - 1e-10});
    KernelQpAdapter adapter{QpOptions{}};
    const KernelQpAnswer a = adapter.solve({.qp = p.qp, .row_limit = 1e-14});
    EXPECT_EQ(a.refusal, Refusal::kCrossedBounds);
    EXPECT_EQ(adapter.counters().infeasible, 0);
}

// The limit is the request's alone: a call on an adapter that has answered under another limit
// answers as a new adapter does. The two rows are 1e-11 apart, within the option's tolerance and
// beyond the smaller limit.
TEST(KernelQpAdapter, TheRowLimitOfOneCallDoesNotReachTheNext) {
    Problem p({1.0}, {-2.0}, {2.0});
    p.equalities({{1.0}, {1.0}}, {1.0, 1.0 + 1e-11});
    const auto ask = [&p](KernelQpAdapter &a, double limit) {
        return a.solve({.qp = p.qp, .row_limit = limit});
    };
    KernelQpAdapter fresh_wide{QpOptions{}}, fresh_tight{QpOptions{}};
    const KernelQpAnswer wide = ask(fresh_wide, 0.0);
    const KernelQpAnswer tight = ask(fresh_tight, 1e-14);
    // The premise: the two limits give two answers.
    ASSERT_TRUE(wide.usable() != tight.usable() || wide.solution.status != tight.solution.status);
    KernelQpAdapter one{QpOptions{}};
    for (const double limit : {1e-14, 0.0, 1e-14, 0.0}) {
        SCOPED_TRACE(limit);
        const KernelQpAnswer a = ask(one, limit);
        const KernelQpAnswer &want = limit > 0.0 ? tight : wide;
        EXPECT_EQ(a.refusal, want.refusal);
        EXPECT_EQ(a.solution.status, want.solution.status);
        EXPECT_EQ(list(a.solution.x), list(want.solution.x));
        EXPECT_EQ(list(a.solution.lambda_e), list(want.solution.lambda_e));
        EXPECT_EQ(list(a.proof_e), list(want.proof_e));
    }
}

TEST(KernelQpAdapter, ARowLimitThatIsNoToleranceIsRefused) {
    const Problem p({1.0}, {0.0}, {1.0});
    KernelQpAdapter adapter{QpOptions{}};
    EXPECT_THROW((void)adapter.solve({.qp = p.qp, .row_limit = -1e-12}), std::invalid_argument);
    EXPECT_THROW((void)adapter.solve({.qp = p.qp, .row_limit = kInf}), std::invalid_argument);
}

// ---- the test against x = 0 ------------------------------------------------------------------

QpSolution point(const Doubles &x, const Doubles &lambda_e, const Doubles &lambda_i) {
    QpSolution s;
    s.x = vec(x);
    s.lambda_e = vec(lambda_e);
    s.lambda_i = vec(lambda_i);
    return s;
}

TEST(KernelQpAdapter, TheValueIsRoundedUpOnce) {
    // (1 + e)^2 = 1 + 2 e + e^2, and the last term is lost in double.
    const double v = 1.0 + kEps;
    Problem p({v}, {-kInf}, {kInf});
    EXPECT_EQ(read_against_zero(p.qp, point({v}, {}, {}), 0.0).value_hi, 1.0 + 3.0 * kEps);
    EXPECT_EQ(read_against_zero(p.qp, point({-v}, {}, {}), 0.0).value_hi, -(1.0 + 2.0 * kEps));
    p.qp.g(0) = 1.0;
    EXPECT_EQ(read_against_zero(p.qp, point({v}, {}, {}), 0.0).value_hi, v); // exact
    EXPECT_EQ(read_against_zero(p.qp, point({kInf}, {}, {}), 0.0).value_hi, kInf);
    EXPECT_EQ(read_against_zero(p.qp, point({std::nan("")}, {}, {}), 0.0).value_hi, kInf);
    // Half of the smallest double is none.
    p.qp.g(0) = 0.0;
    p.hessian({{1.0}});
    const double root = 0x1p-537; // its square is the smallest double
    EXPECT_EQ(read_against_zero(p.qp, point({root}, {}, {}), 0.0).value_hi, 0x1p-1074);

    // Both triangles: 1/2 (2 + 2 * 3 * 2 + 4 * 4) + 1 - 2.
    Problem q({1.0, -1.0}, {-kInf, -kInf}, {kInf, kInf});
    q.hessian({{2.0, 3.0}, {0.0, 4.0}});
    EXPECT_EQ(read_against_zero(q.qp, point({1.0, 2.0}, {}, {}), 0.0).value_hi, 14.0);
}

// What 0 misses, 2^-24 of one row, times the multiplier 4. Only the sign that closing the row
// costs something for gives an allowance.
TEST(KernelQpAdapter, TheAllowanceHasASign) {
    constexpr double b = 0x1p-24;
    const auto equality = [](double side, double lambda) {
        Problem p({0.0}, {-1.0}, {1.0});
        p.equalities({{1.0}}, {side});
        return read_against_zero(p.qp, point({0.0}, {lambda}, {}), 1e-6);
    };
    const auto inequality = [](double side, double lambda) {
        Problem p({0.0}, {-1.0}, {1.0});
        p.inequalities({{1.0}}, {side});
        return read_against_zero(p.qp, point({0.0}, {}, {lambda}), 1e-6);
    };
    for (const double due : {equality(b, -4.0).allowance, equality(-b, 4.0).allowance,
                             inequality(-b, 4.0).allowance}) {
        EXPECT_LE(due, 4.0 * b);
        EXPECT_GE(due, 4.0 * b * (1.0 - 4.0 * kEps));
    }
    EXPECT_EQ(equality(b, 4.0).allowance, 0.0);
    EXPECT_EQ(equality(-b, -4.0).allowance, 0.0);
    // A multiplier of the wrong sign, which an inexact answer can have. With b > 0 the row is met
    // at 0 and -lambda b > 0 is no price of anything.
    EXPECT_EQ(inequality(b, -4.0).allowance, 0.0);
    EXPECT_EQ(inequality(-b, -4.0).allowance, 0.0);
    EXPECT_EQ(inequality(b, 4.0).allowance, 0.0);
    // Rounded down, and not below 0.
    EXPECT_EQ(equality(0x1p-1000, -0x1p-1000).allowance, 0.0);
    const double third = equality(b / 3.0, -1.0 / 3.0).allowance;
    EXPECT_LE(static_cast<long double>(third), static_cast<long double>(b / 3.0) * (1.0 / 3.0));
}

// The promise is false with the allowance of the wrong sign: q = 2^-22 at x, and 0 is feasible.
TEST(KernelQpAdapter, AWrongSignedMultiplierDoesNotExcuseAWorseStep) {
    Problem p({1.0}, {-1.0}, {1.0});
    p.inequalities({{1.0}}, {0x1p-22});
    const ZeroStepReading r = read_against_zero(p.qp, point({0x1p-22}, {}, {-1.0}), 1e-6);
    EXPECT_TRUE(r.read);
    EXPECT_EQ(r.value_hi, 0x1p-22);
    EXPECT_FALSE(r.holds());
    EXPECT_EQ(r.excess(), 0x1p-22);
}

TEST(KernelQpAdapter, TheZeroPointIsReadWithinTheTolerance) {
    Problem p({0.0, 0.0}, {-1.0, 0.0}, {1.0, 1.0});
    p.equalities({{1.0, 0.0}}, {1e-7});
    p.inequalities({{1.0, 0.0}}, {3.0});
    const QpSolution s = point({1e-7, 0.0}, {0.0}, {0.0});
    EXPECT_TRUE(read_against_zero(p.qp, s, 1e-6).read);
    EXPECT_EQ(read_against_zero(p.qp, s, 1e-6).missed, 1e-7);
    EXPECT_TRUE(read_against_zero(p.qp, s, 1e-7).read);
    EXPECT_FALSE(read_against_zero(p.qp, s, 1e-9).read);
    p.qp.be(0) = -1e-7;
    EXPECT_FALSE(read_against_zero(p.qp, s, 1e-9).read);
    p.qp.be(0) = 0.0;
    EXPECT_TRUE(read_against_zero(p.qp, s, 0.0).read); // a row that 0 meets is not missed
    EXPECT_EQ(read_against_zero(p.qp, s, 0.0).missed, 0.0);
    p.qp.bi(0) = -1e-7;
    EXPECT_FALSE(read_against_zero(p.qp, s, 1e-9).read);
    p.qp.bi(0) = 0.0;
    p.qp.lower(1) = 1e-300; // the box has no tolerance
    EXPECT_FALSE(read_against_zero(p.qp, s, 1e-6).read);
    p.qp.lower(1) = -1.0;
    p.qp.upper(1) = -1e-300;
    EXPECT_FALSE(read_against_zero(p.qp, s, 1e-6).read);
    EXPECT_THROW((void)read_against_zero(p.qp, point({0.0}, {0.0}, {0.0}), 0.0),
                 std::invalid_argument);
}

// q = 1/4 x0 + x1 - 1/2 x0^2 on x0 + x1 = 0, -1 <= x0 <= 1: two strict minimizers, (-1, 1) with
// q = 1/4 and (1, -1) with q = -5/4. 0 is feasible, so the first is worse than no step.
Problem two_ends() {
    Problem p({0.25, 1.0}, {-1.0, -kInf}, {1.0, kInf});
    p.hessian({{-1.0}});
    p.equalities({{1.0, 1.0}}, {0.0});
    return p;
}
QpSolution seed_at_lower() {
    QpSolution s;
    s.x = vec({0.0, 0.0});
    s.bound_state = {B::kAtLower, B::kFree};
    s.ineq_active = {};
    return s;
}

TEST(KernelQpAdapter, TheBetterEndNeedsNoSecondSolve) {
    const Problem p = two_ends();
    const KernelQpAnswer a = solve(p.qp, 4.0);
    expect_answer(p.qp, a, {1.0, -1.0}, {-1.0}, {}, {-1.75, 0.0}, 4.0);
    EXPECT_EQ(a.solves, 1);
    EXPECT_TRUE(a.zero.read);
    EXPECT_TRUE(a.zero.holds());
    EXPECT_EQ(a.against_zero, ZeroComparison::kHolds);
    EXPECT_EQ(a.zero.value_hi, -1.25);
}

TEST(KernelQpAdapter, AStepWorseThanNoneIsSolvedAgainFromZero) {
    const Problem p = two_ends();
    const QpSolution seed = seed_at_lower();
    for (const bool warm : {false, true}) {
        KernelQpAdapter adapter{QpOptions{}};
        if (warm) { // an answer with these labels before
            Problem before = p;
            before.qp.g = vec({1.0, 0.0});
            const KernelQpAnswer b = adapter.solve({.qp = before.qp, .radius = 4.0});
            ASSERT_TRUE(b.usable());
            ASSERT_EQ(b.solution.bound_state, seed.bound_state);
        }
        const KernelQpCounters first = adapter.counters();
        KernelQpRequest request{.qp = p.qp, .seed = &seed, .radius = 4.0};
        const KernelQpAnswer a = adapter.solve(request);
        expect_answer(p.qp, a, {1.0, -1.0}, {-1.0}, {}, {-1.75, 0.0}, 4.0);
        EXPECT_EQ(a.start, warm ? kernel::StartKind::kWarm : kernel::StartKind::kSeeded);
        EXPECT_EQ(a.solves, 2);
        EXPECT_EQ(a.zero_first_excess, 0.25);
        EXPECT_EQ(a.solution.counters.minor_iters, a.iterations);
        const KernelQpCounters &c = adapter.counters();
        EXPECT_EQ(c.zero_read - first.zero_read, 1);
        EXPECT_EQ(c.zero_failed, 1);
        EXPECT_EQ(c.zero_repaired, 1);
        expect_sums(c);

        // Without the comparison the first end is an answer: a strict minimizer.
        request.compare_with_zero = false;
        QpSolution again = seed_at_lower();
        request.seed = &again;
        const KernelQpAnswer other = adapter.solve(request);
        expect_answer(p.qp, other, {-1.0, 1.0}, {-1.0}, {}, {0.25, 0.0}, 4.0);
        EXPECT_EQ(other.solves, 1);
        EXPECT_FALSE(other.zero.read);
        EXPECT_EQ(other.against_zero, ZeroComparison::kNotRead);
        EXPECT_EQ(other.zero.value_hi, 0.25);
    }
}

TEST(KernelQpAdapter, ALimitCanEndTheSecondSolve) {
    const Problem p = two_ends();
    const QpSolution seed = seed_at_lower();
    Index ended = 0;
    for (Index limit = 1; limit <= 12; ++limit) {
        QpOptions options;
        options.max_iterations = limit;
        KernelQpAdapter adapter{options};
        const KernelQpAnswer a = adapter.solve({.qp = p.qp, .seed = &seed, .radius = 4.0});
        const KernelQpCounters &c = adapter.counters();
        expect_sums(c);
        if (a.solves == 2 && !a.usable()) {
            ++ended;
            EXPECT_EQ(a.refusal, Refusal::kIterationLimit);
            EXPECT_EQ(c.zero_repeat_no_point, 1);
            EXPECT_FALSE(a.zero.read); // nothing was tested after the second solve
            EXPECT_EQ(a.zero_first_excess, 0.25);
        }
    }
    EXPECT_GT(ended, 0);
}

// The multiplier 2^-34 has the wrong sign at the upper bound, within the tolerance 1e-9. The answer
// is right for a convex problem and costs 2^-34 against 0.
TEST(KernelQpAdapter, AConvexProblemCanFailByTheToleranceOfTheSigns) {
    const Problem p({0x1p-34}, {0.0}, {1.0});
    QpSolution seed;
    seed.bound_state = {B::kAtUpper};
    KernelQpAdapter adapter{QpOptions{}};
    const KernelQpAnswer a = adapter.solve({.qp = p.qp, .seed = &seed});
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.solves, 2);
    EXPECT_EQ(a.solution.x(0), 0.0);
    EXPECT_EQ(adapter.counters().zero_failed, 1);
    EXPECT_EQ(a.zero_first_excess, 0x1p-34);
    expect_sums(adapter.counters());
}

// The kernel ends beside 0 by a rounding, with a value above 0, and would do so again from 0. The
// answer is 0, with the multipliers of that end, and the problem is not solved again.
TEST(KernelQpAdapter, ZeroIsTheAnswerWhereTheEndIsAboveItByRounding) {
    for (const bool convex : {false, true}) {
        SCOPED_TRACE(convex);
        const QpProblem qp = convex ? test_support::convex_solved_at_zero()
                                    : test_support::indefinite_solved_at_zero();
        KernelQpAdapter adapter{QpOptions{}};
        const KernelQpAnswer a = adapter.solve({.qp = qp});
        ASSERT_TRUE(a.usable()) << to_string(a.refusal);
        EXPECT_GT(a.zero_first_excess, 0.0); // else the problem has lost its point
        EXPECT_LT(a.zero_first_excess, 1e-18);
        EXPECT_EQ(a.solves, 1);
        EXPECT_EQ(a.solution.status, QpStatus::kOptimal);
        EXPECT_TRUE(a.solution.certificate.holds);
        EXPECT_EQ(list(a.solution.x), Doubles(static_cast<std::size_t>(qp.n())));
        EXPECT_EQ(a.against_zero, ZeroComparison::kHolds);
        EXPECT_EQ(a.zero.value_hi, 0.0);
        EXPECT_EQ(a.zero.missed, 0.0);
        EXPECT_EQ(a.report, cert::SecondOrder::kIndicated);
        expect_first_order(qp, a.solution, kInf, 1e-8);
        const KernelQpCounters &c = adapter.counters();
        EXPECT_EQ(c.zero_failed, 1);
        EXPECT_EQ(c.zero_repaired, 1);
        expect_sums(c);
    }
}

// A call that starts at a point of its own, beside 0, and ends there: every price is within its
// tolerance. The value is above 0.
struct BesideZero {
    BesideZero(Problem problem, const Doubles &at, std::vector<B> bounds, Bools rows = {})
        : p(std::move(problem)), start(vec(at)) {
        seed.x = start;
        seed.bound_state = std::move(bounds);
        seed.ineq_active = std::move(rows);
    }
    KernelQpAnswer solve() {
        KernelQpAnswer a = adapter.solve({.qp = p.qp, .seed = &seed, .start_x = &start});
        EXPECT_GT(a.zero_first_excess, 0.0); // else the call has ended elsewhere
        EXPECT_EQ(adapter.counters().zero_failed, 1);
        EXPECT_EQ(adapter.counters().zero_repaired, 1);
        expect_sums(adapter.counters());
        return a;
    }
    Problem p;
    Vec start;
    QpSolution seed;
    KernelQpAdapter adapter{QpOptions{}, {.certify = true}};
};

// x^2 / 2 from 2^-31, where the gradient is within 1e-9.
TEST(KernelQpAdapter, ZeroIsTheAnswerBesideAMinimizer) {
    Problem p({0.0}, {-1.0}, {1.0});
    p.hessian({{1.0}});
    BesideZero call(p, {0x1p-31}, {B::kFree});
    const KernelQpAnswer a = call.solve();
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.zero_first_excess, 0x1p-63);
    EXPECT_EQ(a.solves, 1);
    EXPECT_EQ(a.solution.x(0), 0.0);
    EXPECT_EQ(a.report, cert::SecondOrder::kConvex);
}

// x0^2 / 2 + x0 x1 + x1 with x1 >= 0 from (2^-31, 0). The certificate of that end is for its prices
// and none for 0.
TEST(KernelQpAdapter, ZeroIsNotCertifiedByTheEndBesideIt) {
    Problem p({0.0, 1.0}, {-4.0, 0.0}, {4.0, 1.0});
    p.hessian({{1.0, 1.0}});
    BesideZero call(p, {0x1p-31, 0.0}, {B::kFree, B::kAtLower});
    const KernelQpAnswer a = call.solve();
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.solves, 1);
    EXPECT_EQ(list(a.solution.x), (Doubles{0.0, 0.0}));
    EXPECT_EQ(list(a.solution.z), (Doubles{0.0, 1.0}));
    EXPECT_EQ(a.report, cert::SecondOrder::kIndicated);
}

// x0^2 / 2 + x0 x1 + 9.9e-9 x1 with x1 >= 0. At (2^-31, 0) the price of x1 is above 1e-8, where it
// begins to count, so nobody has asked for the curvature along x1. At 0 it is 9.9e-9 and does not
// count, and (-1, 1) leads down: 0 is not given, and the solve from 0 finds the way.
TEST(KernelQpAdapter, ZeroIsNotGivenWhereASideHasBecomeWeak) {
    Problem p({0.0, 9.9e-9}, {-4.0, 0.0}, {4.0, 1.0});
    p.hessian({{1.0, 1.0}});
    BesideZero call(p, {0x1p-31, 0.0}, {B::kFree, B::kAtLower});
    const KernelQpAnswer a = call.solve();
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.zero_first_excess, 0x1p-63);
    EXPECT_EQ(a.solves, 2);
    EXPECT_NEAR(a.solution.x(0), -1.0, 1e-8);
    EXPECT_EQ(a.solution.x(1), 1.0);
    EXPECT_LT(a.zero.value_hi, -0.4);
}

// 2^-34 x with x <= 2^-40 as a row that is held. 0 meets it, and with the same multiplier every
// test of the first order would pass there, but the row does not hold 0.
TEST(KernelQpAdapter, ZeroIsNotGivenBesideAHeldSide) {
    Problem p({0x1p-34}, {-1.0}, {1.0});
    p.inequalities({{1.0}}, {0x1p-40});
    BesideZero call(p, {0x1p-40}, {B::kFree}, {true});
    const KernelQpAnswer a = call.solve();
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.zero_first_excess, 0x1p-74);
    EXPECT_EQ(a.solves, 2);
    EXPECT_LE(a.solution.x(0), 0.0);
    EXPECT_FALSE(a.solution.ineq_active[0]);
}

// x^2 / 2 with x >= 2^-40 as a row, from 2^-31. 0 misses the row by less than its tolerance and
// would pass every test. But it is no reference and no answer then.
TEST(KernelQpAdapter, ZeroIsNotGivenWhereItMissesARow) {
    Problem p({0.0}, {-1.0}, {1.0});
    p.hessian({{1.0}});
    p.inequalities({{-1.0}}, {-0x1p-40});
    BesideZero call(p, {0x1p-31}, {B::kFree}, {false});
    const KernelQpAnswer a = call.solve();
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.zero_first_excess, 0x1p-63);
    EXPECT_EQ(a.solves, 2);
    EXPECT_EQ(a.zero.missed, 0x1p-40);
}

// 2^-30 x0 + 2^-41 x0^2 - 2^-20 x1 + x1^2 / 2 from (1, 2^-20), its minimizer in x1. At 0 the
// gradient in x1 is 2^-20.
TEST(KernelQpAdapter, ZeroIsNotGivenWhereItIsNotStationary) {
    Problem p({0x1p-30, -0x1p-20}, {-4.0, -4.0}, {4.0, 4.0});
    p.hessian({{0x1p-40, 0.0}, {0.0, 1.0}});
    BesideZero call(p, {1.0, 0x1p-20}, {B::kFree, B::kFree});
    const KernelQpAnswer a = call.solve();
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.solves, 2);
    EXPECT_NEAR(a.solution.x(1), 0x1p-20, 1e-9);
    EXPECT_LT(a.zero.value_hi, 0.0);
}

// min x - 1/2 x^2 on x = 2^-23. The only point that meets the row fails both times: it is above the
// price of the row by half of the curvature, 2^-47. 0 is no feasible point, so the second answer is
// given, and says that nothing is promised.
TEST(KernelQpAdapter, TheOnlyFeasiblePointIsGivenThoughItFails) {
    for (const double side : {0x1p-23, -0x1p-23}) {
        Problem p({side > 0.0 ? 1.0 : -1.0}, {-1.0}, {1.0});
        p.hessian({{-1.0}});
        p.equalities({{1.0}}, {side});
        KernelQpAdapter adapter{QpOptions{}};
        KernelQpRequest request{.qp = p.qp, .nlp_feasibility_tol = 1e-6};
        KernelQpAnswer a = adapter.solve(request);
        ASSERT_TRUE(a.usable()) << to_string(a.refusal);
        EXPECT_EQ(a.solves, 2);
        EXPECT_EQ(a.against_zero, ZeroComparison::kUnproved);
        EXPECT_EQ(a.zero.missed, 0x1p-23);
        EXPECT_NEAR(a.zero.excess(), 0x1p-47, 1e-20);
        EXPECT_NEAR(a.solution.x(0), side, 1e-15);
        EXPECT_EQ(adapter.counters().zero_given_unproved, 1);
        EXPECT_EQ(adapter.counters().zero_repaired, 0);
        expect_sums(adapter.counters());
        request.nlp_feasibility_tol = 0.0; // too much for the smaller tolerance: not read
        a = adapter.solve(request);
        ASSERT_TRUE(a.usable());
        EXPECT_FALSE(a.zero.read);
        EXPECT_EQ(a.solves, 1);
        EXPECT_EQ(a.against_zero, ZeroComparison::kNotRead);
    }
}

// The two ends again, where 0 misses the row by 1e-7, which only the NLP's tolerance allows.
TEST(KernelQpAdapter, TheLargerToleranceDecidesWhetherZeroCounts) {
    Problem p = two_ends();
    p.qp.be(0) = 1e-7;
    const QpSolution seed = seed_at_lower();
    KernelQpAdapter adapter{QpOptions{}};
    KernelQpAnswer a = adapter.solve({.qp = p.qp, .seed = &seed, .radius = 4.0});
    ASSERT_TRUE(a.usable());
    EXPECT_FALSE(a.zero.read);
    EXPECT_EQ(a.solution.x(0), -1.0);
    adapter.forget();
    a = adapter.solve({.qp = p.qp, .seed = &seed, .radius = 4.0, .nlp_feasibility_tol = 1e-6});
    ASSERT_TRUE(a.usable());
    EXPECT_TRUE(a.zero.read);
    EXPECT_EQ(a.solves, 2);
    EXPECT_EQ(a.solution.x(0), 1.0);
    EXPECT_GT(a.zero.allowance, 0.9e-7); // the price of the row is 1
    EXPECT_LE(a.zero.allowance, 1e-7);
    // The other end: q = -5/4 + 1e-7, far below the allowance.
    EXPECT_NEAR(a.solution.x(1), -1.0 + 1e-7, 1e-15);
    EXPECT_NEAR(a.zero.value_hi, -1.25 + 1e-7, 1e-15);
    EXPECT_EQ(a.against_zero, ZeroComparison::kHolds);
    EXPECT_NEAR(a.zero_first_excess, 0.25, 1e-6); // the first end, with the price of the row

    p.qp.be(0) = -1e-7; // and with the row missed on its other side
    adapter.forget();
    a = adapter.solve({.qp = p.qp, .seed = &seed, .radius = 4.0, .nlp_feasibility_tol = 1e-6});
    ASSERT_TRUE(a.usable());
    EXPECT_EQ(a.solves, 2);
    EXPECT_NEAR(a.solution.x(1), -1.0 - 1e-7, 1e-15);
    EXPECT_NEAR(a.zero.value_hi, -1.25 - 1e-7, 1e-15);
    EXPECT_EQ(a.zero.allowance, 0.0); // closing the row costs nothing on this side
    EXPECT_EQ(adapter.counters().zero_repaired, 2);
    expect_sums(adapter.counters());
}

// ---- the status ------------------------------------------------------------------------------

// q = x0 + x1 - x0 x1 on [0, 1]^2, started at (1, 1), where both multipliers are 0: of the second
// order nothing is known. The curvature along (1, 1) is negative, and along each variable it is 0,
// so that no label alone leads away.
TEST(KernelQpAdapter, AnInexactAnswerIsGivenOrRefusedByTheRuleOfTheSolver) {
    Problem p({1.0, 1.0}, {0.0, 0.0}, {1.0, 1.0});
    p.hessian({{0.0, -1.0}, {0.0, 0.0}});
    QpSolution seed;
    seed.bound_state = {B::kAtUpper, B::kAtUpper};
    KernelQpAdapter adapter{QpOptions{}};
    KernelQpRequest request{.qp = p.qp, .seed = &seed, .compare_with_zero = false};
    KernelQpAnswer a = adapter.solve(request);
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.solution.status, QpStatus::kInexact);
    EXPECT_EQ(a.solution.certificate.reason, QpCertificateRefusal::kSecondOrderUnverified);
    EXPECT_EQ(a.solution.inexact_reason,
              public_inexact_reason(QpCertificateRefusal::kSecondOrderUnverified));
    EXPECT_EQ(a.solution.second_order.value, QpSecondOrder::kUnverified);
    EXPECT_EQ(list(a.solution.x), (Doubles{1.0, 1.0}));

    const QpInexactBounds bounds = qp_inexact_bounds(QpOptions{}, 1e-6, 1e-6);
    request.inexact = &bounds;
    adapter.forget();
    a = adapter.solve(request);
    EXPECT_EQ(a.refusal, Refusal::kInexactRefused);
    EXPECT_EQ(a.solution.certificate.reason, QpCertificateRefusal::kSecondOrderUnverified);
    EXPECT_EQ(a.solution.x.size(), 0);
    EXPECT_EQ(adapter.counters().inexact, 1);
    EXPECT_EQ(refused(adapter, Refusal::kInexactRefused), 1);
    expect_sums(adapter.counters());
}

// x in [0, 1], y free, x + y = 0, and costs -1e4 and -1e4 + 5e-6: the price of x at its lower
// bound is -5e-6 while |g_x| = 1e4. The kernel's unit at 1e-9 is 1e-5, so without a cap x stays
// at 0; with cap_prices the SQP's optimality_tol 1e-6 gives a cap of 1e-7 and x moves to 1.
TEST(KernelQpAdapter, CapPricesHoldsTheKernelToTheSqpsTest) {
    Problem p({-1e4, -9999.999995}, {0.0, -kInf}, {1.0, kInf});
    p.equalities({{1.0, 1.0}}, {0.0});
    QpSolution seed;
    seed.x = vec({0.0, 0.0});
    seed.bound_state = {B::kAtLower, B::kFree};
    seed.ineq_active = {};
    QpInexactBounds bounds = qp_inexact_bounds(QpOptions{}, 1e-6, 1e-6);
    KernelQpRequest request{.qp = p.qp, .seed = &seed, .inexact = &bounds};
    KernelQpAdapter adapter{QpOptions{}};
    const KernelQpAnswer plain = adapter.solve(request);
    ASSERT_TRUE(plain.usable()) << to_string(plain.refusal);
    EXPECT_EQ(plain.solution.status, QpStatus::kOptimal);
    EXPECT_EQ(plain.solution.x(0), 0.0);

    request.cap_prices = true;
    adapter.forget();
    const KernelQpAnswer capped = adapter.solve(request);
    ASSERT_TRUE(capped.usable()) << to_string(capped.refusal);
    EXPECT_EQ(capped.solution.status, QpStatus::kOptimal);
    EXPECT_EQ(capped.solution.x(0), 1.0);
    EXPECT_EQ(capped.solution.x(1), -1.0);

    // With obj = 0.01 the cap is a hundred times smaller: at dual_sign 1e-4 it falls from 1e-5,
    // above the price, to 1e-7, below it.
    bounds.caller_units = true;
    bounds.units.obj = 1.0;
    bounds.dual_sign = 1e-4;
    adapter.forget();
    const KernelQpAnswer whole = adapter.solve(request);
    ASSERT_TRUE(whole.usable()) << to_string(whole.refusal);
    EXPECT_EQ(whole.solution.x(0), 0.0);
    bounds.units.obj = 0.01;
    adapter.forget();
    const KernelQpAnswer scaled = adapter.solve(request);
    ASSERT_TRUE(scaled.usable()) << to_string(scaled.refusal);
    EXPECT_EQ(scaled.solution.x(0), 1.0);

    // The column units have to match the problem.
    Vec cols = Vec::Constant(3, 1.0);
    bounds.units.cols = &cols;
    EXPECT_THROW((void)adapter.solve(request), std::invalid_argument);
}

// The same with a price of -d. The SQP asks T = 1e-6 min(1, obj col) of it, and the kernel's cap is
// T / 10: x leaves its bound from there on.
TEST(KernelQpAdapter, ThePriceCapIsATenthOfWhatTheSqpAsksByColumn) {
    std::size_t at = 0; // the place of x among the two variables
    const auto leaves = [&at](double d, double obj, double col_x, double col_y) {
        const auto place = [&at](auto x, auto y) {
            return at == 0 ? std::vector{x, y} : std::vector{y, x};
        };
        Problem p(place(-1e4, -1e4 + d), place(0.0, -kInf), place(1.0, kInf));
        p.equalities({{1.0, 1.0}}, {0.0});
        QpSolution seed;
        seed.x = vec({0.0, 0.0});
        seed.bound_state = place(B::kAtLower, B::kFree);
        const Vec cols = vec(place(col_x, col_y));
        QpInexactBounds bounds = qp_inexact_bounds(QpOptions{}, 1e-6, 1e-6);
        bounds.caller_units = true;
        bounds.units.obj = obj;
        bounds.units.cols = &cols;
        KernelQpAdapter adapter{QpOptions{}};
        const KernelQpAnswer a =
            adapter.solve({.qp = p.qp, .seed = &seed, .inexact = &bounds, .cap_prices = true});
        EXPECT_TRUE(a.usable()) << to_string(a.refusal);
        return a.usable() && a.solution.x(static_cast<Index>(at)) == 1.0;
    };
    for (; at < 2; ++at) {
        SCOPED_TRACE(at);
        // Between T / 10 and T.
        EXPECT_TRUE(leaves(5e-7, 1.0, 1.0, 1.0));
        EXPECT_FALSE(leaves(5e-8, 1.0, 1.0, 1.0));
        // The objective's factor, and the column's own one and not the other's.
        EXPECT_TRUE(leaves(5e-8, 0.1, 1.0, 1.0));
        EXPECT_TRUE(leaves(5e-8, 1.0, 0.1, 1.0));
        EXPECT_FALSE(leaves(5e-8, 1.0, 1.0, 0.1));
        EXPECT_FALSE(leaves(5e-8, 0.1, 10.0, 1.0));
        // Units above 1 ask for no more.
        EXPECT_FALSE(leaves(5e-8, 100.0, 100.0, 1.0));
        EXPECT_TRUE(leaves(5e-7, 100.0, 100.0, 1.0));
    }
    at = 0;
    for (const double bad : {0.0, -1.0, kInf, std::numeric_limits<double>::quiet_NaN()}) {
        EXPECT_THROW((void)leaves(5e-8, bad, 1.0, 1.0), std::invalid_argument) << bad;
        EXPECT_THROW((void)leaves(5e-8, 1.0, 1.0, bad), std::invalid_argument) << bad;
    }
}

// x0 - e x2 = 1 and x1 - e x2 = 1 with e = 2^-53 and all costs 1, so both rows have the price 1.
// The multiplier of x2 at its lower bound is 1 + e + e. The kernel adds from the left, and each sum
// is rounded to 1; the reading adds the rows first and has 1 + 2 e. Given is what the kernel
// tested.
TEST(KernelQpAdapter, TheMultipliersAreThoseThatTheKernelTested) {
    Problem p({1.0, 1.0, 1.0}, {0.0, 0.0, 0.0}, {4.0, 4.0, 4.0});
    p.equalities({{1.0, 0.0, -0x1p-53}, {0.0, 1.0, -0x1p-53}}, {1.0, 1.0});
    const KernelQpAnswer a = solve(p.qp);
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.solution.status, QpStatus::kOptimal);
    EXPECT_EQ(list(a.solution.x), (Doubles{1.0, 1.0, 0.0}));
    EXPECT_EQ(list(a.solution.lambda_e), (Doubles{-1.0, -1.0}));
    EXPECT_EQ(list(a.solution.z), (Doubles{0.0, 0.0, 1.0}));
}

TEST(KernelQpAdapter, OnlyTheEntriesOfHMakeTheReportConvex) {
    Problem p({1.0}, {0.0}, {1.0});
    EXPECT_EQ(solve(p.qp).solution.second_order.value, QpSecondOrder::kConvex);
    p.hessian({{-1.0}}); // a strict minimizer at 0, which the kernel can prove if it is asked to
    for (const bool certify : {false, true}) {
        KernelQpAdapter one{QpOptions{}, {.certify = certify}};
        const KernelQpAnswer a = one.solve({.qp = p.qp});
        ASSERT_TRUE(a.usable());
        EXPECT_EQ(a.solution.status, QpStatus::kOptimal);
        EXPECT_EQ(a.report,
                  certify ? cert::SecondOrder::kCertified : cert::SecondOrder::kIndicated);
        EXPECT_EQ(a.solution.second_order.value, QpSecondOrder::kUnverified);
    }

    Problem q({1.0, 1.0}, {0.0, 0.0}, {1.0, 1.0}); // convex, which its entries do not show
    q.hessian({{2.0, 1.0}, {0.0, 2.0}});
    QpOptions options;
    options.hessian_known_convex = true; // the caller's word goes to the kernel
    KernelQpAdapter adapter{options};
    EXPECT_EQ(adapter.solve({.qp = q.qp}).report, cert::SecondOrder::kDeclared);
}

// Convexity is declared by the caller or not at all: without that word no answer rests on it,
// neither one that the kernel can prove nor one whose second order it cannot verify.
TEST(KernelQpAdapter, WithoutTheCallersWordNoReportIsADeclaration) {
    ASSERT_FALSE(QpOptions{}.hessian_known_convex);
    Problem strict({1.0, 1.0}, {0.0, 0.0}, {1.0, 1.0});
    strict.hessian({{2.0, 1.0}, {0.0, 2.0}});
    KernelQpAnswer a = solve(strict.qp);
    ASSERT_TRUE(a.usable());
    EXPECT_EQ(a.solution.status, QpStatus::kOptimal);
    EXPECT_EQ(a.report, cert::SecondOrder::kIndicated);

    Problem flat({0.0, 0.0}, {-1.0, -1.0}, {1.0, 1.0}); // [1 1; 1 1], a line of minimizers
    flat.hessian({{1.0, 1.0}, {0.0, 1.0}});
    a = solve(flat.qp);
    EXPECT_NE(a.report, cert::SecondOrder::kDeclared);
    EXPECT_FALSE(a.usable() && a.solution.status == QpStatus::kOptimal);
    QpOptions options;
    options.hessian_known_convex = true;
    KernelQpAdapter told{options};
    a = told.solve({.qp = flat.qp});
    EXPECT_EQ(a.report, cert::SecondOrder::kDeclared);
    EXPECT_EQ(a.solution.status, QpStatus::kOptimal);
    // A request can leave the word out, for itself alone: the answer is the one without it.
    for (const bool use : {false, true}) {
        a = told.solve({.qp = flat.qp, .use_declaration = use});
        EXPECT_EQ(a.report == cert::SecondOrder::kDeclared, use);
        EXPECT_EQ(a.usable() && a.solution.status == QpStatus::kOptimal, use);
    }
    KernelQpAdapter plain{QpOptions{}};
    const KernelQpAnswer without = plain.solve({.qp = flat.qp});
    KernelQpAdapter fresh{options};
    a = fresh.solve({.qp = flat.qp, .use_declaration = false});
    EXPECT_EQ(a.solution.status, without.solution.status);
    EXPECT_EQ(a.solution.certificate.reason, without.solution.certificate.reason);
    EXPECT_EQ(fresh.counters().inexact_read_optimal, plain.counters().inexact_read_optimal);
    a = told.solve({.qp = strict.qp, .use_declaration = false});
    EXPECT_EQ(a.report, cert::SecondOrder::kIndicated);
    EXPECT_FALSE(a.solution.second_order.diagnostics.hessian_declared_convex);
}

// The matrix of a quasi-Newton Hessian changes from one subproblem to the next, or jumps back to a
// multiple of the identity, while the rows and the held sides stay. A warm start then keeps nothing
// of the matrix before: the answer has no more to do with it than that of a new adapter.
TEST(KernelQpAdapter, AWarmStartKeepsNothingOfTheMatrixBefore) {
    KernelQpAdapter one{QpOptions{}};
    std::optional<QpSolution> seed;
    Problem p({-1.0, -2.0, 0.5}, {-10.0, -10.0, -10.0}, {10.0, 10.0, 10.0});
    for (const auto &h :
         {std::vector<std::vector<double>>{
              {2.0, 1.0, 0.5}, {0.0, 3.0, 0.25}, {0.0, 0.0, 1.0}}, // before an update
          {{8.0, -1.0, 2.0}, {0.0, 5.0, 1.0}, {0.0, 0.0, 4.0}},    // after it
          {{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}},     // reset
          {{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}}}) {  // skipped
        p.hessian(h);
        const KernelQpAnswer a = one.solve({.qp = p.qp, .seed = seed ? &*seed : nullptr});
        ASSERT_TRUE(a.usable());
        EXPECT_EQ(a.start, seed ? kernel::StartKind::kWarm : kernel::StartKind::kCold);
        EXPECT_EQ(a.solution.status, QpStatus::kOptimal);
        const Eigen::MatrixXd upper = p.qp.H;
        const Vec x = upper.selfadjointView<Eigen::Upper>().ldlt().solve(-p.qp.g);
        EXPECT_LE((a.solution.x - x).lpNorm<Eigen::Infinity>(), 1e-12);
        seed = a.solution;
        seed->x.setZero();
    }
}

// A matrix that is not positive definite, handed on without the caller's word: the maximizer at 0
// is not called optimal, although the options declare the problem convex.
TEST(KernelQpAdapter, AnIndefiniteMatrixWithoutTheWordIsNotTakenForConvex) {
    QpOptions options;
    options.hessian_known_convex = true; // as the walk's are with a quasi-Newton Hessian
    Problem p({0.0, 0.0}, {-1.0, -1.0}, {1.0, 1.0});
    p.hessian({{1.0, 2.0}, {0.0, 1.0}}); // eigenvalues 3 and -1
    KernelQpAdapter adapter{options};
    EXPECT_EQ(adapter.solve({.qp = p.qp}).solution.status, QpStatus::kOptimal); // the word's price
    const KernelQpAnswer a = adapter.solve({.qp = p.qp, .use_declaration = false});
    EXPECT_NE(a.report, cert::SecondOrder::kDeclared);
    EXPECT_FALSE(a.usable() && a.solution.status == QpStatus::kOptimal &&
                 a.solution.x.lpNorm<Eigen::Infinity>() < 0.5);
}

// With the caller's word the kernel does not search for a way down from a point whose reduced
// Hessian it has not judged, and the answer is the ordinary optimal one.
TEST(KernelQpAdapter, WithTheDeclarationNoWayDownIsSearchedAndTheAnswerIsOptimal) {
    QpOptions options;
    options.hessian_known_convex = true;
    Problem p({-1.0, -2.0}, {-5.0, -5.0}, {5.0, 5.0});
    p.hessian({{2.0, 1.0}, {0.0, 2.0}});
    KernelQpAdapter adapter{options};
    const KernelQpAnswer a = adapter.solve({.qp = p.qp});
    ASSERT_TRUE(a.usable());
    EXPECT_EQ(a.solution.status, QpStatus::kOptimal);
    EXPECT_EQ(a.report, cert::SecondOrder::kDeclared);
    EXPECT_EQ(a.search, kernel::DescentSearch::kNotAsked);
    EXPECT_TRUE(a.solution.second_order.diagnostics.hessian_declared_convex);
    EXPECT_EQ(a.solution.second_order.value, QpSecondOrder::kUnverified);
    EXPECT_NEAR(a.solution.x(0), 0.0, 1e-12);
    EXPECT_NEAR(a.solution.x(1), 1.0, 1e-12);
}

// The saddle at 0 of an unstable chain (unstable_chain.h) as the subproblem of an SQP step. The
// kernel may leave it; its answer is then a point of lower value.
TEST(KernelQpAdapter, ASaddleOnAnUnstableChainIsNotCalledOptimal) {
    constexpr std::size_t kRows = 34;
    for (unsigned seed = 1; seed <= 12; ++seed) {
        for (const double sign : {1.0, -1.0}) {
            const hven::kernel_test::UnstableChain chain(kRows, seed, sign, 0x1p-6);
            Doubles low(kRows + 1, -10.0);
            Doubles high(kRows + 1, 10.0);
            low.back() = -1.0;
            high.back() = 1.0;
            Problem p(Doubles(kRows + 1), low, high);
            p.equalities(chain.a, Doubles(kRows));
            Rows upper = chain.h;
            for (std::size_t i = 0; i < upper.size(); ++i) {
                std::fill_n(upper[i].begin(), i, 0.0);
            }
            p.hessian(upper);
            for (const bool certify : {false, true}) {
                SCOPED_TRACE(seed);
                SCOPED_TRACE(sign);
                SCOPED_TRACE(certify);
                KernelQpAdapter adapter{QpOptions{}, {.certify = certify}};
                const KernelQpAnswer a = adapter.solve({.qp = p.qp, .radius = 1.0});
                if (a.usable() && a.solution.status == QpStatus::kOptimal) {
                    EXPECT_EQ(std::abs(a.solution.x(kRows)), 1.0); // on a side
                } else {
                    EXPECT_EQ(a.report, cert::SecondOrder::kUnverified);
                }
            }
        }
    }
}

// ---- refusals --------------------------------------------------------------------------------

TEST(KernelQpAdapter, AStopAndALimitGiveNoAnswer) {
    Problem p({-2.0, -1.0}, {-10.0, -10.0}, {10.0, 10.0});
    p.inequalities({{1.0, 1.0}}, {4.0});
    const std::atomic<bool> stop{true};
    KernelQpAdapter adapter{QpOptions{}};
    KernelQpAnswer a = adapter.solve({.qp = p.qp, .stop = &stop});
    EXPECT_EQ(a.refusal, Refusal::kStopped);
    EXPECT_EQ(a.stopped_by, Refusal::kStopped);
    EXPECT_EQ(a.iterations, 0);
    EXPECT_EQ(a.solution.x.size(), 0);
    EXPECT_EQ(a.solution.status, QpStatus::kNumericalError);
    EXPECT_EQ(refused(adapter, Refusal::kStopped), 1);
    EXPECT_TRUE(adapter.solve({.qp = p.qp}).usable());
    expect_sums(adapter.counters());

    QpOptions options;
    options.max_iterations = 2;
    KernelQpAdapter limited{options};
    a = limited.solve({.qp = p.qp});
    EXPECT_EQ(a.refusal, Refusal::kIterationLimit);
    EXPECT_EQ(a.solution.status, QpStatus::kIterationLimit);
    EXPECT_EQ(a.iterations, 2); // the work was done
    EXPECT_GT(a.factorizations, 0);
    EXPECT_EQ(refused(limited, Refusal::kIterationLimit), 1);
}

TEST(KernelQpAdapter, ADeadlineInThePastGivesNoAnswerAndNoPoint) {
    Problem p({-2.0, -1.0}, {-10.0, -10.0}, {10.0, 10.0});
    p.inequalities({{1.0, 1.0}}, {4.0});
    KernelQpAdapter adapter{QpOptions{}};
    const KernelQpAnswer a =
        adapter.solve({.qp = p.qp,
                       .deadline = std::chrono::steady_clock::now() - std::chrono::seconds(1),
                       .give_last_point = true});
    EXPECT_EQ(a.refusal, Refusal::kTimeLimit);
    EXPECT_FALSE(a.usable());
    EXPECT_EQ(a.iterations, 0);
    EXPECT_EQ(a.solution.x.size(), 0);
    EXPECT_EQ(a.solution.status, QpStatus::kNumericalError);
    ASSERT_TRUE(a.last_point);
    EXPECT_TRUE(a.last_point->x_stands_in);
    EXPECT_EQ(a.last_point->x, Vec::Zero(2));
    EXPECT_EQ(refused(adapter, Refusal::kTimeLimit), 1);
    expect_sums(adapter.counters());
}

TEST(KernelQpAdapter, WhatIsNoProblemThrows) {
    const Problem p({1.0}, {0.0}, {1.0});
    KernelQpAdapter adapter{QpOptions{}};
    const auto solve_with = [&](double radius, double tol) {
        (void)adapter.solve({.qp = p.qp, .radius = radius, .nlp_feasibility_tol = tol});
    };
    EXPECT_THROW(solve_with(-1.0, 0.0), std::invalid_argument);
    EXPECT_THROW(solve_with(std::nan(""), 0.0), std::invalid_argument);
    EXPECT_THROW(solve_with(1.0, -1.0), std::invalid_argument);
    EXPECT_THROW(solve_with(1.0, kInf), std::invalid_argument);
    QpProblem bad = p.qp;
    bad.g(0) = std::nan("");
    EXPECT_THROW((void)adapter.solve({.qp = bad}), std::invalid_argument);
    bad.g.resize(2);
    EXPECT_THROW((void)adapter.solve({.qp = bad}), std::invalid_argument);
    EXPECT_EQ(adapter.counters().asked, 0);
    QpOptions options;
    options.max_iterations = 0;
    EXPECT_THROW(KernelQpAdapter{options}, std::invalid_argument);
    options = {};
    options.feasibility_tol = 0.0;
    EXPECT_THROW(KernelQpAdapter{options}, std::invalid_argument);
}

// ---- the floating-point mode of the caller ---------------------------------------------------

// Every call of holds() and excess() is in a member function of the implementation, and those are
// entered at one place, behind the guard.
TEST(KernelQpAdapterMode, TheReadingAgainstZeroIsAskedUnderTheGuardOnly) {
    std::ifstream in(std::filesystem::path(HVEN_SRC_ROOT) / "sqp/kernel_qp_adapter.cpp");
    ASSERT_TRUE(in.good());
    std::string function; // the line on which the present definition begins
    std::string before;
    int asked = 0;
    int entered = 0;
    for (std::string line; std::getline(in, line);) {
        line = line.substr(0, line.find("//"));
        if (!line.empty() && std::isalpha(static_cast<unsigned char>(line[0])) != 0 &&
            line.find('(') != std::string::npos) {
            function = line;
        }
        if (line.find("holds()") != std::string::npos ||
            line.find("excess()") != std::string::npos) {
            ++asked;
            EXPECT_NE(function.find("KernelQpAdapter::Impl::"), std::string::npos) << line;
        }
        if (line.find("impl_->answer(") != std::string::npos) {
            ++entered;
            EXPECT_EQ(before, "    const cert::SolveFpGuard guard;");
        }
        EXPECT_EQ(line.find("impl_->solve("), std::string::npos);
        before = line;
    }
    EXPECT_EQ(asked, 4);
    EXPECT_EQ(entered, 1);
}

// The solver has no guard of its own around the adapter: it reads the answer's `against_zero`.
TEST(KernelQpAdapterMode, TheSolverDoesNotAskTheReadingAgainstZero) {
    for (const auto &file : hven::test_support::read_sqp_driver_files(HVEN_SRC_ROOT)) {
        std::istringstream in(file.text);
        int lines = 0;
        for (std::string line; std::getline(in, line); ++lines) {
            line = line.substr(0, line.find("//"));
            EXPECT_EQ(line.find("holds()"), std::string::npos) << file.name << ": " << line;
            EXPECT_EQ(line.find("excess()"), std::string::npos) << file.name << ": " << line;
        }
        EXPECT_GT(lines, 0) << file.name;
    }
}

#ifdef HVEN_TEST_HAS_FP_MODE

constexpr double kEta = 0x1p-1074; // the smallest double above 0

// Each test asks twice, in the default mode and by a caller that flushes subnormal numbers to 0,
// and wants the same answer.
class KernelQpAdapterMode : public ::testing::TestWithParam<unsigned> {
  protected:
    void SetUp() override {
        if (!cert::FpEnvGuard::supported()) {
            GTEST_SKIP() << "no guard for this environment";
        }
        ASSERT_EQ(fp_mode::in(GetParam(), fp_mode::flushes), GetParam() == fp_mode::kFlushing);
    }
    static KernelQpAnswer solve(const KernelQpRequest &request) {
        KernelQpAdapter adapter{QpOptions{}};
        return fp_mode::in(GetParam(), [&] { return adapter.solve(request); });
    }
};
INSTANTIATE_TEST_SUITE_P(Caller, KernelQpAdapterMode,
                         ::testing::Values(fp_mode::kPlain, fp_mode::kFlushing),
                         [](const auto &mode) {
                             return mode.param == fp_mode::kPlain ? "Plain" : "Flushing";
                         });

TEST_P(KernelQpAdapterMode, AWindowOffByTheSmallestNumberIsElsewhere) {
    const Problem p({1.0, 1.0}, {-5.0, -5.0}, {5.0, 5.0});
    QpSolution seed;
    seed.x = vec({0.0, kEta});
    const KernelQpAnswer a = solve({.qp = p.qp, .seed = &seed, .radius = 2.0});
    EXPECT_EQ(a.refusal, Refusal::kWindowElsewhere);
    EXPECT_EQ(a.solves, 0);
}

TEST_P(KernelQpAdapterMode, AWindowThatCutsOffTheSmallestNumberCuts) {
    Problem p({1.0}, {-kEta}, {0.0});
    const KernelQpAnswer point = solve({.qp = p.qp, .radius = 0.0});
    ASSERT_TRUE(point.usable()) << to_string(point.refusal);
    EXPECT_TRUE(point.window_cuts);
    EXPECT_EQ(point.solution.tr_active, Bools{true}); // held by the window, not by the bound
    EXPECT_EQ(point.solution.bound_state[0], B::kFree);
    EXPECT_EQ(point.solution.z(0), 0.0);
    p.inequalities({{1.0}}, {-1.0});
    const KernelQpAnswer none = solve({.qp = p.qp, .radius = 0.0});
    ASSERT_EQ(none.solution.status, QpStatus::kInfeasible);
    EXPECT_TRUE(none.window_cuts);
}

TEST_P(KernelQpAdapterMode, TwoBoundsWithTheSmallestDistanceAreTwo) {
    const Problem p({1.0}, {0.0}, {kEta});
    const KernelQpAnswer a = solve({.qp = p.qp});
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.solution.status, QpStatus::kOptimal);
    EXPECT_EQ(a.solution.bound_state[0], B::kAtLower);
}

TEST_P(KernelQpAdapterMode, ANegativeEntryOfHIsNotConvex) {
    Problem p({1.0}, {0.0}, {1.0});
    p.hessian({{-kEta}});
    const KernelQpAnswer a = solve({.qp = p.qp});
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.solution.status, QpStatus::kOptimal); // x = 0, where the slope is 1
    EXPECT_EQ(a.solution.second_order.value, QpSecondOrder::kUnverified);
}

TEST_P(KernelQpAdapterMode, ANegativeRadiusIsRefused) {
    const Problem p({1.0}, {0.0}, {1.0});
    EXPECT_THROW((void)solve({.qp = p.qp, .radius = -kEta}), std::invalid_argument);
}

// The mode is that of the caller again, whatever it was and however the call ends.
TEST_P(KernelQpAdapterMode, TheControlWordComesBack) {
    const Problem p({1.0}, {0.0}, {1.0});
    for (const unsigned rounding : {0U, fp_mode::kUpward}) {
        const std::array<unsigned, 3> words = fp_mode::in(GetParam() | rounding, [&] {
            constexpr unsigned kControl = ~0x3FU; // without the exception flags
            KernelQpAdapter adapter{QpOptions{}};
            std::array<unsigned, 3> w{_mm_getcsr() & kControl};
            (void)adapter.solve({.qp = p.qp});
            w[1] = _mm_getcsr() & kControl;
            try {
                (void)adapter.solve({.qp = p.qp, .radius = -1.0});
            } catch (const std::invalid_argument &) {
                w[2] = _mm_getcsr() & kControl;
            }
            return w;
        });
        for (const unsigned w : words) {
            EXPECT_EQ(w, words[0]);
        }
    }
}

// The kernel's tests are made for rounding to nearest. The adapter does not set that mode for it,
// and so there is no answer, as without a guard here.
TEST_P(KernelQpAdapterMode, ACallerThatRoundsUpwardGetsNoAnswer) {
    const Problem p({1.0}, {0.0}, {1.0});
    KernelQpAdapter adapter{QpOptions{}};
    const KernelQpAnswer a =
        fp_mode::in(GetParam() | fp_mode::kUpward, [&] { return adapter.solve({.qp = p.qp}); });
    EXPECT_EQ(a.refusal, Refusal::kKernelDefect);
    EXPECT_EQ(a.reason, kernel::KernelReason::kFpEnvironmentUnsupported);
    EXPECT_EQ(a.solves, 1);
    EXPECT_TRUE(adapter.solve({.qp = p.qp}).usable());
}

#endif // HVEN_TEST_HAS_FP_MODE

TEST(KernelQpAdapter, EveryRefusalHasAName) {
    std::vector<std::string> names;
    for (std::size_t r = 0; r < static_cast<std::size_t>(Refusal::kCount); ++r) {
        names.emplace_back(to_string(static_cast<Refusal>(r)));
        EXPECT_NE(names.back(), "?") << r;
    }
    std::sort(names.begin(), names.end());
    EXPECT_EQ(std::adjacent_find(names.begin(), names.end()), names.end());
    EXPECT_STREQ(to_string(Refusal::kWorseThanZero), "worse_than_zero");
    EXPECT_STREQ(to_string(Refusal::kTimeLimit), "time_limit");
}

// ---- the start -------------------------------------------------------------------------------

TEST(KernelQpAdapter, TheActivityOfTheLastAnswerIsAWarmStart) {
    Problem p({-2.0, -1.0}, {-10.0, -10.0}, {10.0, 10.0});
    p.inequalities({{1.0, 1.0}}, {4.0});
    KernelQpAdapter adapter{QpOptions{}};
    const KernelQpAnswer cold = adapter.solve({.qp = p.qp});
    ASSERT_TRUE(cold.usable());
    EXPECT_EQ(cold.start, kernel::StartKind::kCold);
    QpSolution seed = cold.solution;
    seed.x.setZero();
    p.qp.bi(0) = 5.0;
    const KernelQpAnswer warm = adapter.solve({.qp = p.qp, .seed = &seed});
    expect_answer(p.qp, warm, {10.0, -5.0}, {}, {1.0}, {-1.0, 0.0});
    EXPECT_EQ(warm.start, kernel::StartKind::kWarm);
    EXPECT_LT(warm.iterations, cold.iterations);

    seed.ineq_active = {false}; // another activity
    EXPECT_EQ(adapter.solve({.qp = p.qp, .seed = &seed}).start, kernel::StartKind::kSeeded);
    adapter.forget();
    seed.ineq_active = {true};
    const KernelQpAnswer seeded = adapter.solve({.qp = p.qp, .seed = &seed});
    expect_answer(p.qp, seeded, {10.0, -5.0}, {}, {1.0}, {-1.0, 0.0});
    EXPECT_EQ(seeded.start, kernel::StartKind::kSeeded);
    EXPECT_LT(seeded.iterations, cold.iterations);

    // The same number of rows, one of them an equality now.
    Problem q({-2.0, -1.0}, {-10.0, -10.0}, {10.0, 10.0});
    q.equalities({{1.0, 1.0}}, {4.0});
    seed.ineq_active = {};
    const KernelQpAnswer split = adapter.solve({.qp = q.qp, .seed = &seed});
    expect_answer(q.qp, split, {10.0, -6.0}, {1.0}, {}, {-1.0, 0.0});
    EXPECT_EQ(split.start, kernel::StartKind::kSeeded);

    const KernelQpCounters &c = adapter.counters();
    EXPECT_EQ(c.cold, 1);
    EXPECT_EQ(c.warm, 1);
    EXPECT_EQ(c.seeded, 3);
    expect_sums(c);
}

// offered_labels speaks of the last call of solve(). One that is refused before anything is solved
// has started from no labels, whatever the call before it has started from.
TEST(KernelQpAdapter, ACallThatThrowsBeforeItsSolveOffersNoLabels) {
    Problem p({-2.0, -1.0}, {-10.0, -10.0}, {10.0, 10.0});
    p.inequalities({{1.0, 1.0}}, {4.0});
    KernelQpAdapter adapter{QpOptions{}};
    const KernelQpAnswer cold = adapter.solve({.qp = p.qp});
    ASSERT_TRUE(cold.usable());
    const QpSolution seed = cold.solution;
    const KernelQpAnswer warm = adapter.solve({.qp = p.qp, .seed = &seed});
    ASSERT_EQ(warm.start, kernel::StartKind::kWarm);
    ASSERT_NE(adapter.offered_labels(seed), nullptr);

    EXPECT_THROW((void)adapter.solve({.qp = p.qp, .seed = &seed, .radius = -1.0}),
                 std::invalid_argument);
    EXPECT_EQ(adapter.offered_labels(seed), nullptr);
    EXPECT_NE(adapter.warm_labels(seed), nullptr); // the kept labels are not touched
}

// The seeds agree with the last answers in every part, only the number of equality rows does not.
TEST(KernelQpAdapter, TheLabelsAreNotKeptForAnotherShape) {
    Problem p({-2.0, -1.0}, {-10.0, -10.0}, {10.0, 10.0});
    KernelQpAdapter adapter{QpOptions{}};
    const KernelQpAnswer a = adapter.solve({.qp = p.qp});
    expect_answer(p.qp, a, {10.0, 10.0}, {}, {}, {-2.0, -1.0});
    p.equalities({{1.0, 1.0}}, {4.0});
    const KernelQpAnswer b = adapter.solve({.qp = p.qp, .seed = &a.solution});
    expect_answer(p.qp, b, {10.0, -6.0}, {1.0}, {}, {-1.0, 0.0});
    EXPECT_EQ(b.start, kernel::StartKind::kSeeded);
}

// The adapter keeps memory between the calls. No cold answer depends on the problems before it: a
// larger one, one without an answer, and one that throws.
TEST(KernelQpAdapter, NoColdAnswerDependsOnTheProblemsBefore) {
    Problem a({-2.0, -1.0}, {-10.0, -10.0}, {10.0, 10.0});
    a.inequalities({{1.0, 3.0}}, {4.0});
    Problem b({-2.0, 1.0, 0.5, -1.0}, {-3.0, -3.0, -3.0, -3.0}, {2.0, 2.0, 2.0, 2.0});
    b.equalities({{1.0, 1.0, 1.0, 3.0}}, {1.0});
    b.inequalities({{1.0, -1.0, 0.0, 2.0}, {0.0, 1.0, 7.0, 1.0}}, {1.0, 2.0});
    KernelQpAdapter one{QpOptions{}};
    const KernelQpAnswer alone = one.solve({.qp = a.qp});
    ASSERT_TRUE(alone.usable());

    KernelQpAdapter adapter{QpOptions{}};
    const auto expect_the_same = [&] {
        const KernelQpAnswer now = adapter.solve({.qp = a.qp});
        ASSERT_TRUE(now.usable());
        EXPECT_EQ(now.solution.status, alone.solution.status);
        EXPECT_EQ(now.iterations, alone.iterations);
        EXPECT_EQ(now.factorizations, alone.factorizations);
        EXPECT_EQ(now.solution.x, alone.solution.x);
        EXPECT_EQ(now.solution.lambda_i, alone.solution.lambda_i);
        EXPECT_EQ(now.solution.z, alone.solution.z);
        EXPECT_EQ(now.solution.bound_state, alone.solution.bound_state);
        EXPECT_EQ(now.solution.ineq_active, alone.solution.ineq_active);
    };
    expect_the_same();
    EXPECT_TRUE(adapter.solve({.qp = b.qp}).usable());
    expect_the_same();
    Problem none({0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}, {1.0, 1.0, 1.0});
    none.inequalities({{1.0, 1.0, 1.0}}, {-1.0});
    EXPECT_EQ(adapter.solve({.qp = none.qp}).solution.status, QpStatus::kInfeasible);
    expect_the_same();
    QpProblem bad = b.qp;
    bad.g(3) = std::nan("");
    EXPECT_THROW((void)adapter.solve({.qp = bad}), std::invalid_argument);
    expect_the_same();
    for (int k = 0; k < 2; ++k) { // as at the start of another SQP solve
        EXPECT_TRUE(adapter.solve({.qp = b.qp}).usable());
        adapter.forget();
        expect_the_same();
        adapter.forget();
    }
}

// The labels do not hold a side of the window; the next call finds it again, with any radius.
TEST(KernelQpAdapter, AWarmStartGoesOnWithAnotherWindow) {
    Problem p({-2.0, -1.0}, {-10.0, -10.0}, {10.0, 10.0});
    p.inequalities({{1.0, 1.0}}, {4.0});
    KernelQpAdapter adapter{QpOptions{}};
    QpSolution seed;
    const auto solve_in = [&](double radius) {
        const KernelQpAnswer a = adapter.solve({.qp = p.qp, .seed = &seed, .radius = radius});
        seed = a.solution;
        seed.x = vec({0.0, 0.0});
        return a;
    };
    expect_answer(p.qp, solve_in(3.0), {3.0, 1.0}, {}, {1.0}, {0.0, 0.0}, 3.0);
    for (const double radius : {5.0, 2.5}) {
        const KernelQpAnswer a = solve_in(radius);
        expect_answer(p.qp, a, {radius, 4.0 - radius}, {}, {1.0}, {0.0, 0.0}, radius);
        EXPECT_EQ(a.start, kernel::StartKind::kWarm);
        EXPECT_EQ(a.solution.tr_active, (Bools{true, false}));
    }
    const KernelQpAnswer a = solve_in(1.0); // both sides of the window now, and the row is loose
    expect_answer(p.qp, a, {1.0, 1.0}, {}, {0.0}, {0.0, 0.0}, 1.0);
    EXPECT_EQ(a.start, kernel::StartKind::kWarm);
}

// x1 is on the window only because its price put it there. Without that price it starts free and
// stays at 0, whatever the new radius is, and also if the seed says nothing of the window. x2 is at
// its own bound and stays there without a price; x3 follows the equality row.
TEST(KernelQpAdapter, ASideOfAnEarlierWindowIsNotHeld) {
    for (const bool told : {true, false}) {
        for (const double radius : {4.0, 1.0, 0.75}) {
            Problem p({-1.0, -1.0, -1.0, 0.0}, {-10.0, -10.0, -10.0, -10.0},
                      {10.0, 10.0, 0.5, 10.0});
            p.equalities({{1.0, 0.0, 0.0, 2.0}}, {0.0});
            KernelQpAdapter adapter{QpOptions{}};
            const KernelQpAnswer first = adapter.solve({.qp = p.qp, .radius = 1.0});
            expect_answer(p.qp, first, {1.0, 1.0, 0.5, -0.5}, {0.0}, {}, {0.0, 0.0, -1.0, 0.0},
                          1.0);
            ASSERT_TRUE(first.solution.tr_active[1]);

            p.qp.g = vec({-1.0, 0.0, 0.0, 0.0});
            QpSolution seed = first.solution;
            seed.x.setZero();
            if (!told) {
                seed.tr_active.assign(4, false);
            }
            const KernelQpAnswer a = adapter.solve({.qp = p.qp, .seed = &seed, .radius = radius});
            expect_answer(p.qp, a, {radius, 0.0, 0.5, -radius / 2.0}, {0.0}, {},
                          {0.0, 0.0, 0.0, 0.0}, radius);
            EXPECT_EQ(a.start, kernel::StartKind::kWarm);
        }
    }
}

// The labels of a start that the caller gives are used as they are, also beside a seed.
TEST(KernelQpAdapter, AStartOfTheCallKeepsItsSides) {
    Problem p({-1.0, -1.0}, {-10.0, -10.0}, {10.0, 10.0});
    KernelQpAdapter adapter{QpOptions{}};
    const KernelQpAnswer first = adapter.solve({.qp = p.qp, .radius = 1.0});
    expect_answer(p.qp, first, {1.0, 1.0}, {}, {}, {0.0, 0.0}, 1.0);

    p.qp.g = vec({-1.0, 0.0});
    QpSolution seed = first.solution;
    seed.x.setZero();
    kernel::KernelStart start;
    start.kind = kernel::StartKind::kWarm;
    start.x = {0.0, 0.0};
    start.labels.state.assign(2, kernel::LabelState::kNonbasic);
    start.labels.side.assign(2, kernel::NonbasicSide::kUpper);
    const KernelQpAnswer a =
        adapter.solve({.qp = p.qp, .seed = &seed, .radius = 1.0, .start = &start});
    expect_answer(p.qp, a, {1.0, 1.0}, {}, {}, {0.0, 0.0}, 1.0);
    EXPECT_EQ(a.solution.tr_active, (Bools{true, true}));
    EXPECT_EQ(a.start, kernel::StartKind::kWarm);
}

// A first rung of an infeasible QP with 22 rows: the chain sum x = 11 and sum x = 12 on [0, 1]^22
// leaves a linear objective to fill the first eleven variables. Without a start the rung must find
// that vertex; from the failed end's point and labels it is already there (or one variable away).
TEST(KernelQpAdapter, AFirstRungStartedFromTheFailedEndTakesFewerIterations) {
    const Index n = 22;
    Doubles g(n, 1.0);
    for (Index j = 0; j < 11; ++j) {
        g[static_cast<std::size_t>(j)] = 0.0;
    }
    Problem p(g, Doubles(n, 0.0), Doubles(n, 1.0));
    const Rows eq(2, Doubles(n, 1.0));
    p.equalities(eq, {11.0, 12.0});
    Rows le(20, Doubles(n, 0.0));
    for (Index j = 0; j < 20; ++j) {
        le[static_cast<std::size_t>(j)][static_cast<std::size_t>(j)] = 1.0;
    }
    p.inequalities(le, Doubles(20, 2.0));
    ASSERT_GE(p.qp.me() + p.qp.mi(), 20);

    KernelQpAdapter main{QpOptions{}};
    const KernelQpAnswer failed = main.solve({.qp = p.qp});
    ASSERT_TRUE(failed.usable()) << to_string(failed.refusal);
    ASSERT_EQ(failed.solution.status, QpStatus::kInfeasible);
    ASSERT_TRUE(failed.infeasible_end.has_value());
    EXPECT_EQ(failed.infeasible_end->kind, kernel::StartKind::kWarm);

    const ElasticQp e = build_elastic_subproblem(p.qp, kInf, kElasticRhoInit, 1e-6);
    ASSERT_EQ(e.ns, 2);
    const kernel::KernelStart start = widen_start(e, p.qp, *failed.infeasible_end, 1e-9);
    ASSERT_EQ(start.x.size(), static_cast<std::size_t>(e.qp.n()));

    const auto solve_rung = [&](const kernel::KernelStart *s) {
        KernelQpAdapter adapter{QpOptions{}};
        return adapter.solve({.qp = e.qp, .start = s});
    };
    const KernelQpAnswer without = solve_rung(nullptr);
    const KernelQpAnswer with = solve_rung(&start);
    ASSERT_TRUE(without.usable()) << to_string(without.refusal);
    ASSERT_TRUE(with.usable()) << to_string(with.refusal);
    EXPECT_FALSE(without.start_refused);
    EXPECT_FALSE(with.start_refused);
    EXPECT_EQ(with.solution.status, without.solution.status);
    EXPECT_EQ(with.solution.status, QpStatus::kOptimal);
    ASSERT_EQ(with.solution.x.size(), without.solution.x.size());
    EXPECT_LE((with.solution.x - without.solution.x).lpNorm<Eigen::Infinity>(), 1e-8);
    const double v_without = e.slack_violations(without.solution.x).lpNorm<1>();
    const double v_with = e.slack_violations(with.solution.x).lpNorm<1>();
    EXPECT_NEAR(v_with, v_without, 1e-8);
    EXPECT_LT(with.iterations, without.iterations);
}

// A start that does not fit is ignored as if it were not there: the answer is the answer without
// one, bit for bit, and start_refused says so.
TEST(KernelQpAdapter, AStartThatDoesNotFitIsRefusedLikeNone) {
    Problem p({-2.0, -1.0}, {-10.0, -10.0}, {10.0, 10.0});
    p.equalities({{1.0, 1.0}}, {4.0});
    p.inequalities({{1.0, 0.0}}, {3.0});
    const auto fresh = [&] {
        KernelQpAdapter adapter{QpOptions{}};
        return adapter.solve({.qp = p.qp});
    };
    const KernelQpAnswer base = fresh();
    ASSERT_TRUE(base.usable()) << to_string(base.refusal);
    EXPECT_FALSE(base.start_refused);

    kernel::KernelStart good;
    good.kind = kernel::StartKind::kWarm;
    good.x.assign(2, 0.0);
    good.labels.state.assign(4, kernel::LabelState::kNonbasic);
    good.labels.side.assign(4, kernel::NonbasicSide::kLower);
    std::vector<kernel::KernelStart> bad;
    kernel::KernelStart wrong_length = good;
    wrong_length.x.push_back(0.0);
    bad.push_back(wrong_length);
    kernel::KernelStart short_labels = good;
    short_labels.labels.state.pop_back();
    bad.push_back(short_labels);
    kernel::KernelStart nan_start = good;
    nan_start.x[0] = std::numeric_limits<double>::quiet_NaN();
    bad.push_back(nan_start);
    kernel::KernelStart too_many_basic = good;
    too_many_basic.labels.state[0] = kernel::LabelState::kBasic;
    too_many_basic.labels.state[1] = kernel::LabelState::kBasic;
    too_many_basic.labels.state[2] = kernel::LabelState::kBasic;
    bad.push_back(too_many_basic);

    for (const kernel::KernelStart &start : bad) {
        KernelQpAdapter adapter{QpOptions{}};
        const KernelQpAnswer a = adapter.solve({.qp = p.qp, .start = &start});
        EXPECT_TRUE(a.start_refused);
        EXPECT_EQ(a.start, base.start);
        EXPECT_EQ(a.status, base.status);
        EXPECT_EQ(a.iterations, base.iterations);
        EXPECT_EQ(a.solution.x, base.solution.x);
        EXPECT_EQ(a.solution.lambda_e, base.solution.lambda_e);
        EXPECT_EQ(a.solution.lambda_i, base.solution.lambda_i);
    }
}

// A start point in place of the seed's x, with the labels and the window around 0 unchanged.
TEST(KernelQpAdapter, ShiftedRowsFromTheEndGiveTheSameAnswerInNoMoreIterations) {
    Problem base({0.0, 0.0}, {-10.0, -10.0}, {10.0, 10.0});
    base.hessian({{2.0, 0.0}, {0.0, 2.0}});
    base.equalities({{1.0, 1.0}}, {4.0});
    base.inequalities({{1.0, 0.0}}, {3.0});
    Problem shifted = base;
    shifted.equalities({{1.0, 1.0}}, {5.0});
    shifted.inequalities({{1.0, 0.0}}, {4.0});
    const auto solve_shifted = [&](bool from_end) {
        KernelQpAdapter adapter{QpOptions{}};
        const KernelQpAnswer end = adapter.solve({.qp = base.qp});
        EXPECT_TRUE(end.usable());
        EXPECT_EQ(end.solution.status, QpStatus::kOptimal);
        QpSolution seed = end.solution;
        seed.x.setZero();
        KernelQpRequest request{.qp = shifted.qp, .seed = &seed, .compare_with_zero = false};
        if (from_end) {
            request.start_x = &end.solution.x;
        }
        return adapter.solve(request);
    };
    const KernelQpAnswer from_zero = solve_shifted(false);
    const KernelQpAnswer from_end = solve_shifted(true);
    ASSERT_TRUE(from_zero.usable()) << to_string(from_zero.refusal);
    ASSERT_TRUE(from_end.usable()) << to_string(from_end.refusal);
    EXPECT_EQ(from_end.solution.status, QpStatus::kOptimal);
    EXPECT_EQ(from_zero.solution.status, QpStatus::kOptimal);
    ASSERT_EQ(from_end.solution.x.size(), from_zero.solution.x.size());
    EXPECT_LE((from_end.solution.x - from_zero.solution.x).lpNorm<Eigen::Infinity>(), 1e-8);
    EXPECT_LE(from_end.iterations, from_zero.iterations);
}

// The radius still bounds x around 0: with start 1 and radius 2 an answer at 3, inside a window
// around 1, is beyond the window around 0 and is not returned.
TEST(KernelQpAdapter, TrustRegionStaysCentredAtZeroWithAStartPoint) {
    Problem p({-3.0}, {-10.0}, {10.0});
    p.hessian({{1.0}});
    QpSolution seed;
    seed.x = vec({0.0});
    seed.bound_state = {B::kFree};
    seed.ineq_active = {};
    const Vec start = vec({1.0});
    KernelQpAdapter adapter{QpOptions{}};
    const KernelQpAnswer a = adapter.solve(
        {.qp = p.qp, .seed = &seed, .start_x = &start, .radius = 2.0, .compare_with_zero = false});
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.solution.status, QpStatus::kOptimal);
    EXPECT_NEAR(a.solution.x(0), 2.0, 1e-12);
    EXPECT_TRUE(a.solution.tr_active[0]);
}

// Without the new field the seed's x is still the start, and the counters are those of the same
// point given through the field.
TEST(KernelQpAdapter, WithoutAStartPointTheSeedPointStartsAsBefore) {
    Problem p({-2.0, -1.0}, {-10.0, -10.0}, {10.0, 10.0});
    p.inequalities({{1.0, 1.0}}, {4.0});
    QpSolution seed;
    seed.x = vec({1.0, 0.5});
    seed.bound_state = {B::kFree, B::kFree};
    seed.ineq_active = {false};
    KernelQpAdapter legacy_adapter{QpOptions{}}, field_adapter{QpOptions{}};
    QpSolution legacy_seed = seed;
    const KernelQpAnswer legacy =
        legacy_adapter.solve({.qp = p.qp, .seed = &legacy_seed, .compare_with_zero = false});
    QpSolution zeroed = seed;
    zeroed.x.setZero();
    const KernelQpAnswer field = field_adapter.solve(
        {.qp = p.qp, .seed = &zeroed, .start_x = &seed.x, .compare_with_zero = false});
    ASSERT_TRUE(legacy.usable()) << to_string(legacy.refusal);
    ASSERT_TRUE(field.usable()) << to_string(field.refusal);
    EXPECT_EQ(legacy.solution.x, field.solution.x);
    EXPECT_EQ(legacy.iterations, field.iterations);
    EXPECT_EQ(legacy.factorizations, field.factorizations);
    const KernelQpCounters &cl = legacy_adapter.counters();
    const KernelQpCounters &cf = field_adapter.counters();
    EXPECT_EQ(cl.asked, cf.asked);
    EXPECT_EQ(cl.taken(), cf.taken());
    EXPECT_EQ(cl.cold, cf.cold);
    EXPECT_EQ(cl.seeded, cf.seeded);
    EXPECT_EQ(cl.warm, cf.warm);
    EXPECT_EQ(cl.zero_read, cf.zero_read);
    EXPECT_EQ(cl.zero_failed, cf.zero_failed);
    EXPECT_EQ(cl.refused, cf.refused);
}

TEST(KernelQpAdapter, AStartPointOfAnotherSizeOrNotFiniteIsRefused) {
    const Problem p({1.0}, {0.0}, {2.0});
    KernelQpAdapter adapter{QpOptions{}};
    QpSolution seed;
    seed.x = Vec::Zero(1);
    seed.bound_state = {B::kFree};
    const Vec valid = Vec::Zero(1);
    const Vec wrong_size = Vec::Zero(2);
    Vec not_finite = Vec::Zero(1);
    not_finite(0) = std::numeric_limits<double>::quiet_NaN();
    EXPECT_THROW((void)adapter.solve({.qp = p.qp, .start_x = &valid}), std::invalid_argument);
    kernel::KernelStart start;
    EXPECT_THROW(
        (void)adapter.solve({.qp = p.qp, .seed = &seed, .start_x = &valid, .start = &start}),
        std::invalid_argument);
    EXPECT_THROW((void)adapter.solve({.qp = p.qp, .seed = &seed, .start_x = &wrong_size}),
                 std::invalid_argument);
    EXPECT_THROW((void)adapter.solve({.qp = p.qp, .seed = &seed, .start_x = &not_finite}),
                 std::invalid_argument);
    EXPECT_EQ(adapter.counters().asked, 0);
}

// On a convex QP, a planted label is a matter of the path only: a wrong side on each variable in
// turn, or every row held, still gives the same optimal point.
TEST(KernelQpAdapter, APlantedWrongLabelOnAConvexQpChangesNoAnswer) {
    Problem p({-2.0, -2.0, -2.0}, {0.0, 0.0, 0.0}, {10.0, 10.0, 10.0});
    p.hessian({{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}});
    p.equalities({{1.0, 1.0, 1.0}}, {3.0});
    p.inequalities({{1.0, 0.0, 0.0}}, {2.0});
    KernelQpAdapter base_adapter{QpOptions{}};
    const KernelQpAnswer base = base_adapter.solve({.qp = p.qp});
    ASSERT_TRUE(base.usable()) << to_string(base.refusal);
    ASSERT_EQ(base.solution.status, QpStatus::kOptimal);
    const Vec target = base.solution.x;
    const kernel::StartingLabels *labels = base_adapter.warm_labels(base.solution);
    ASSERT_NE(labels, nullptr);

    kernel::KernelStart good;
    good.kind = kernel::StartKind::kWarm;
    good.x.assign(target.data(), target.data() + target.size());
    good.labels = *labels;
    const auto expect_optimal = [&](const kernel::KernelStart &start) {
        KernelQpAdapter adapter{QpOptions{}};
        const KernelQpAnswer a = adapter.solve({.qp = p.qp, .start = &start});
        ASSERT_TRUE(a.usable()) << to_string(a.refusal);
        EXPECT_FALSE(a.start_refused);
        EXPECT_EQ(a.solution.status, QpStatus::kOptimal);
        ASSERT_EQ(a.solution.x.size(), target.size());
        EXPECT_LE((a.solution.x - target).lpNorm<Eigen::Infinity>(), 1e-8);
    };
    for (Index j = 0; j < 3; ++j) {
        SCOPED_TRACE(j);
        kernel::KernelStart wrong = good;
        const auto u = static_cast<std::size_t>(j);
        const kernel::NonbasicSide side = target(j) == p.qp.lower(j) ? kernel::NonbasicSide::kUpper
                                                                     : kernel::NonbasicSide::kLower;
        wrong.labels.state[u] = kernel::LabelState::kNonbasic;
        wrong.labels.side[u] = side;
        wrong.x[u] = side == kernel::NonbasicSide::kLower ? p.qp.lower(j) : p.qp.upper(j);
        expect_optimal(wrong);
    }
    kernel::KernelStart all_rows_held = good;
    for (Index i = 0; i < p.qp.me() + p.qp.mi(); ++i) {
        const auto u = static_cast<std::size_t>(3 + i);
        all_rows_held.labels.state[u] = kernel::LabelState::kNonbasic;
        all_rows_held.labels.side[u] =
            i < p.qp.me() ? kernel::NonbasicSide::kLower : kernel::NonbasicSide::kUpper;
    }
    expect_optimal(all_rows_held);
}

// ---- many small problems ---------------------------------------------------------------------

// Small problems with whole numbers, linear, or with H = D + v v' for a diagonal D >= 0, which
// couples the variables. Ten in a row have the same sizes, and two in a row the same matrices. Each
// starts from the last point found with these sizes: warm if the problem before had one, else from
// its activity. The conditions are recomputed; the walk is asked where the kernel says infeasible.
TEST(KernelQpAdapter, SmallConvexProblemsAgainstTheirConditions) {
    std::mt19937 rng(20261222U);
    const auto pick = [&rng](int lo, int hi) {
        return static_cast<double>(lo +
                                   static_cast<int>(rng() % static_cast<unsigned>(hi - lo + 1)));
    };
    const auto some = [&](int m, int lo, int hi) {
        Doubles v(static_cast<std::size_t>(m));
        for (double &e : v) {
            e = pick(lo, hi);
        }
        return v;
    };
    KernelQpAdapter adapter{QpOptions{}};
    Index points = 0;
    Index infeasible = 0;
    Index unproved = 0; // the walk found no point, and no proof either
    Index unknown = 0;  // answers whose second order is not known
    Index moving = 0;   // answers with superbasic labels
    bool curved = false;
    bool warm = false;
    QpSolution last;
    Problem p({0.0}, {0.0}, {0.0});
    for (int k = 0; k < 600; ++k) {
        const int group = k / 10;
        const int n = 2 + group % 4;
        const int me = group % 3 == 0 ? 1 : 0;
        const int mi = 1 + group % 3;
        const auto rows = [&](int m) {
            Rows a(static_cast<std::size_t>(m), Doubles(static_cast<std::size_t>(n), 0.0));
            for (Doubles &r : a) {
                for (double &v : r) {
                    v = rng() % 3U == 0U ? 0.0 : pick(-3, 3);
                }
            }
            return a;
        };
        Problem next(some(n, -5, 5), some(n, -4, 0), some(n, 0, 4));
        if (k % 2 == 0) {
            next.equalities(rows(me), some(me, -4, 4));
            next.inequalities(rows(mi), some(mi, -4, 6));
            curved = rng() % 2U == 0U;
            if (curved) {
                const Doubles v = some(n, -2, 2);
                const Doubles diagonal = some(n, 0, 2);
                Rows h(static_cast<std::size_t>(n), Doubles(static_cast<std::size_t>(n), 0.0));
                for (std::size_t i = 0; i < h.size(); ++i) {
                    h[i][i] = diagonal[i];
                    for (std::size_t j = i; j < h.size(); ++j) {
                        h[i][j] += v[i] * v[j];
                    }
                }
                next.hessian(h);
            }
        } else {
            next.qp.H = p.qp.H;
            next.qp.Ae = p.qp.Ae;
            next.qp.Ai = p.qp.Ai;
            next.qp.be = vec(some(me, -4, 4));
            next.qp.bi = vec(some(mi, -4, 6));
        }
        p = next;
        if (k % 10 == 0) {
            last = {};
            warm = false;
        }
        const double radius = k % 3 == 0 ? kInf : k % 3 == 1 ? 3.0 : 1.0;
        const QpSolution *seed = last.x.size() == n ? &last : nullptr;
        const KernelQpAnswer a = adapter.solve({.qp = p.qp, .seed = seed, .radius = radius});
        SCOPED_TRACE(k);
        ASSERT_TRUE(a.usable()) << to_string(a.refusal);
        EXPECT_EQ(a.start, warm              ? kernel::StartKind::kWarm
                           : seed != nullptr ? kernel::StartKind::kSeeded
                                             : kernel::StartKind::kCold);
        warm = a.solution.status != QpStatus::kInfeasible;
        if (!warm) {
            ++infeasible;
            EXPECT_GT(proof_gap(p.qp, a, radius), 0.0);
            QpSolveOverrides o;
            o.trust_region_radius = radius;
            QpEngine walk(QpOptions{}, 1, hven::linear::DensePolicy{}, QpExperimental{});
            const QpStatus other = walk.solve(p.qp, o).status;
            EXPECT_TRUE(other == QpStatus::kInfeasible || other == QpStatus::kNumericalError);
            unproved += other == QpStatus::kNumericalError ? 1 : 0;
        } else {
            ++points;
            if (a.solution.status == QpStatus::kInexact) { // H can be singular
                ++unknown;
                EXPECT_TRUE(curved);
                EXPECT_EQ(a.solution.certificate.reason,
                          QpCertificateRefusal::kSecondOrderUnverified);
            } else {
                EXPECT_EQ(a.solution.status, QpStatus::kOptimal);
            }
            moving += a.superbasics > 0 ? 1 : 0;
            expect_first_order(p.qp, a.solution, radius, 1e-7);
            last = a.solution;
            last.x.setZero();
        }
    }
    const KernelQpCounters &c = adapter.counters();
    std::printf("points %td (second order unknown %td, with superbasics %td), infeasible %td (the "
                "walk without a proof: %td), solved again %td, warm %td, seeded %td, cold %td\n",
                points, unknown, moving, infeasible, unproved, c.zero_failed, c.warm, c.seeded,
                c.cold);
    EXPECT_GT(points, 100);
    EXPECT_GT(infeasible, 20);
    EXPECT_GT(moving, 50);
    EXPECT_GT(c.warm, 100);
    EXPECT_GT(c.seeded, 20);
    expect_sums(c);
}

} // namespace
