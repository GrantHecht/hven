// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The documented limitation of the second-order report (S0 spec r6, section 10.2): fixtures L1
// and L2, two first-order points that are NOT local minimizers.
//
// Both are Lean fixtures (proofs/lean (QpKernelProofs), merged separately:
// `one_at_a_time_release_insufficient`, `single_release_positive_but_not_min`). Lean proves
// (statement reviewed) that at these two points the KKT conditions hold with both multipliers zero,
// that releasing either bound alone exposes no negative curvature (in the second example each
// single release shows strictly positive curvature), and that neither point is a local minimizer.
// The two Lean fixtures show that testing weak constraints one at a time -- even with zero or
// strictly positive curvature on every single-release face -- cannot certify the
// simultaneous-release face or local minimality. They are cited here as the mathematical limitation
// of the shipped one-at-a-time probe; what the engine returns is what this file OBSERVED, pinned
// per configuration.
//
//   L1: min -x0 x1 on [0, 1]^2 (H's single stored upper entry (0,1) = -1); q(t,t) = -t^2.
//   L2: H = [[1,-2],[-2,1]] on [0, 1]^2;                                 q(t,t) = -t^2.
// (Lean's fixtures have x >= 0 only; x <= 1 keeps the QP bounded. The upper bounds are inactive
// at the origin, so the local statement is unchanged.)
//
// OBSERVED (Linux x86-64, MKL, clang, both working-set algebras, seeded at the origin with both
// lower bounds in the working set): Release on the reference route, Debug on the reference
// route, and Release off the reference route (-DHVEN_TEST_ROUTE_REFERENCE_DISPATCH=OFF) all read
// OUTCOME A -- kOptimal at the origin, z = (0, 0), both bounds kAtLower, two weak working
// members, label kIndicated on the working face's KKT matrix at the default shifts. The pins are
// asserted on the reference route; off it the same invariants hold and the observation is
// recorded as a test property. macOS/Accelerate and Windows are not pinned here.

#include <cmath>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include <Eigen/Sparse>
#include <gtest/gtest.h>

#include <hven/core/qp_second_order.h>
#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/qp/second_order_report.h>
#include <hven/detail/qp/walk/walk_engine.h>
#include <hven/qp/qp_options.h>
#include <hven/qp/qp_types.h>

#include "support/route_reference.h"

namespace {

using hven::BoundState;
using hven::Index;
using hven::QpIndication;
using hven::QpIndicationDiagonal;
using hven::QpIndicationMatrix;
using hven::QpSecondOrder;
using hven::QpStatus;
using hven::QpWorkingSetAlgebra;
using hven::detail::QpProblem;
using hven::detail::QpSolution;

enum class Fixture { kL1, kL2 };

// g = (gv, gv): gv = 0 is the fixture; gv = 1 is the probe-entry control (both multipliers
// strictly positive at the origin, so no zero-multiplier probe candidate exists).
QpProblem fixture(Fixture f, double gv) {
    QpProblem qp;
    std::vector<Eigen::Triplet<double>> t; // upper triangle (qp_problem.h)
    if (f == Fixture::kL2) {
        t.emplace_back(0, 0, 1.0);
        t.emplace_back(0, 1, -2.0);
        t.emplace_back(1, 1, 1.0);
    } else {
        t.emplace_back(0, 1, -1.0);
    }
    qp.H.resize(2, 2);
    qp.H.setFromTriplets(t.begin(), t.end());
    qp.g = Eigen::Vector2d(gv, gv);
    qp.Ae.resize(0, 2);
    qp.Ai.resize(0, 2);
    qp.be.resize(0);
    qp.bi.resize(0);
    qp.lower = Eigen::Vector2d(0.0, 0.0);
    qp.upper = Eigen::Vector2d(1.0, 1.0);
    return qp;
}

// The full symmetric H of a fixture, and q(x) = 0.5 x'Hx + g'x, in exact binary arithmetic for
// the arguments used below (every product is a power of two times a small integer).
Eigen::Matrix2d full_h(Fixture f) {
    Eigen::Matrix2d H;
    if (f == Fixture::kL2) {
        H << 1.0, -2.0, -2.0, 1.0;
    } else {
        H << 0.0, -1.0, -1.0, 0.0;
    }
    return H;
}

double q(Fixture f, const Eigen::Vector2d &x) { return 0.5 * x.dot(full_h(f) * x); }

// Every option the outcome depends on, written out.
hven::QpOptions options(QpWorkingSetAlgebra alg) {
    hven::QpOptions o;
    o.primal_regularization = 1e-8;
    o.dual_regularization = 1e-8;
    o.feasibility_tol = 1e-9;
    o.optimality_tol = 1e-9;
    o.independent_working_set = true;
    o.trust_region_radius = std::numeric_limits<double>::infinity();
    o.working_set_algebra = alg;
    return o; // max_iterations: the default
}

QpSolution solve_seeded(Fixture f, QpWorkingSetAlgebra alg, double gv) {
    hven::detail::QpEngine engine(options(alg), 1, hven::linear::DensePolicy::kNever,
                                  hven::detail::QpExperimental{});
    QpSolution seed;
    seed.x = Eigen::Vector2d(0.0, 0.0);
    seed.z = Eigen::Vector2d(0.0, 0.0);
    seed.lambda_e.resize(0);
    seed.lambda_i.resize(0);
    seed.bound_state = {BoundState::kAtLower, BoundState::kAtLower};
    seed.ineq_active = {};
    seed.tr_active = {false, false};
    return engine.solve(fixture(f, gv), seed);
}

QpIndication expected_indication() {
    QpIndication i;
    i.matrix = QpIndicationMatrix::kWorkingFaceKkt;
    i.diagonal = QpIndicationDiagonal::kScalarShifts;
    i.regularization_primal = 1e-8;
    i.regularization_dual = 1e-8;
    return i; // barrier fields and inertia counts absent: the walk's main exit retains none
}

// The pinned per-configuration work of the seeded fixture solve and of its g = (1, 1) control
// (reference route; Release and Debug observed identical).
struct Work {
    Index factorizations, schur_updates, inertia_wrong_verdicts;
};

struct Case {
    Fixture f;
    QpWorkingSetAlgebra alg;
    Work fixture_work, control_work;
};

const Case kCases[] = {
    {Fixture::kL1, QpWorkingSetAlgebra::kSchurBorder, {4, 4, 0}, {1, 2, 0}},
    {Fixture::kL1, QpWorkingSetAlgebra::kRefactorize, {2, 0, 0}, {0, 0, 0}},
    {Fixture::kL2, QpWorkingSetAlgebra::kSchurBorder, {1, 5, 0}, {1, 2, 0}},
    {Fixture::kL2, QpWorkingSetAlgebra::kRefactorize, {2, 0, 0}, {0, 0, 0}},
};

std::string name_of(const Case &c) {
    return std::string(c.f == Fixture::kL1 ? "L1" : "L2") +
           (c.alg == QpWorkingSetAlgebra::kSchurBorder ? "/schur_border" : "/refactorize");
}

TEST(QpSecondOrderLimits, BothFixturesAreFirstOrderPointsWithADescentDirection) {
    // Exact binary arithmetic: H*0 + g = 0 at the origin (both bound multipliers exactly zero),
    // and q(t, t) = -t^2 < 0 = q(0, 0) at t = 2^-10.
    const double t = std::ldexp(1.0, -10);
    for (const Fixture f : {Fixture::kL1, Fixture::kL2}) {
        const QpProblem qp = fixture(f, 0.0);
        const Eigen::Vector2d grad = full_h(f) * Eigen::Vector2d::Zero() + qp.g;
        EXPECT_EQ(grad(0), 0.0);
        EXPECT_EQ(grad(1), 0.0);
        EXPECT_EQ(q(f, Eigen::Vector2d::Zero()), 0.0);
        EXPECT_EQ(q(f, Eigen::Vector2d(t, t)), -t * t);
        EXPECT_LT(q(f, Eigen::Vector2d(t, t)), q(f, Eigen::Vector2d::Zero()));
        // The stored H is the upper triangle of full_h.
        const Eigen::MatrixXd stored = Eigen::MatrixXd(qp.H);
        EXPECT_EQ(stored(1, 0), 0.0);
        EXPECT_EQ(stored(0, 1), full_h(f)(0, 1));
    }
}

TEST(QpSecondOrderLimits, TheWalkSeededAtTheOriginReturnsTheDocumentedNonMinimizer) {
    for (const Case &c : kCases) {
        SCOPED_TRACE(name_of(c));
        const QpSolution s = solve_seeded(c.f, c.alg, 0.0);
        const QpSolution ctl = solve_seeded(c.f, c.alg, 1.0);
        // Hard requirements whatever is observed: never certified, never convex (H is
        // indefinite: no structural basis), and the report is well formed.
        EXPECT_NE(s.second_order.value, QpSecondOrder::kCertified);
        EXPECT_NE(s.second_order.value, QpSecondOrder::kConvex);
        EXPECT_FALSE(s.second_order.diagnostics.convexity_basis.has_value());
        EXPECT_FALSE(s.second_order.diagnostics.hessian_declared_convex);
        EXPECT_TRUE(hven::detail::second_order_report_well_formed(s.second_order));
        EXPECT_TRUE(hven::detail::second_order_report_well_formed(ctl.second_order));
#if HVEN_TEST_ROUTE_REFERENCE
        // OUTCOME A. kOptimal at a point that is not a local minimizer, label not certified:
        // the documented limitation of the one-at-a-time zero-multiplier probe
        // (docs/qp-subproblems.md, 'What indicated does not mean').
        ASSERT_EQ(s.status, QpStatus::kOptimal);
        EXPECT_EQ(s.x(0), 0.0);
        EXPECT_EQ(s.x(1), 0.0);
        EXPECT_EQ(s.z(0), 0.0);
        EXPECT_EQ(s.z(1), 0.0);
        EXPECT_EQ(s.bound_state,
                  (std::vector<BoundState>{BoundState::kAtLower, BoundState::kAtLower}));
        EXPECT_EQ(s.second_order.value, QpSecondOrder::kIndicated);
        EXPECT_EQ(s.second_order.diagnostics.formulation, hven::QpFormulation::kAsPosed);
        EXPECT_EQ(s.second_order.diagnostics.indication,
                  std::optional<QpIndication>(expected_indication()));
        EXPECT_EQ(s.second_order.diagnostics.weak_working_members, std::optional<Index>(2));
        EXPECT_EQ(s.counters.diagnostics.terminal_certificate.reads, 1);
        EXPECT_EQ(s.counters.diagnostics.terminal_certificate.weakly_active, 1)
            << "the counter counts READINGS with a weak member, not members";
        EXPECT_TRUE(s.certificate.read);
        EXPECT_TRUE(s.certificate.nonconvex);
        EXPECT_EQ(s.counters.diagnostics.inertia_suspect_verdicts, 0);
        EXPECT_EQ(s.counters.diagnostics.inertia_wrong_verdicts,
                  c.fixture_work.inertia_wrong_verdicts);
        EXPECT_EQ(s.counters.factorizations, c.fixture_work.factorizations);
        EXPECT_EQ(s.counters.diagnostics.schur_updates, c.fixture_work.schur_updates);
        // PROBE ENTRY, shown by the control: the same QP at g = (1, 1) has both multipliers
        // strictly positive at the origin (no zero-multiplier candidate) and returns there at
        // strictly less work -- the fixture's extra factorizations (refactorize) or Schur
        // updates (border) are the one-at-a-time release probe's.
        ASSERT_EQ(ctl.status, QpStatus::kOptimal);
        EXPECT_EQ(ctl.x(0), 0.0);
        EXPECT_EQ(ctl.x(1), 0.0);
        EXPECT_EQ(ctl.z(0), 1.0);
        EXPECT_EQ(ctl.z(1), 1.0);
        EXPECT_EQ(ctl.second_order.diagnostics.weak_working_members, std::optional<Index>(0));
        EXPECT_EQ(ctl.counters.factorizations, c.control_work.factorizations);
        EXPECT_EQ(ctl.counters.diagnostics.schur_updates, c.control_work.schur_updates);
        EXPECT_GT(s.counters.factorizations + s.counters.diagnostics.schur_updates,
                  ctl.counters.factorizations + ctl.counters.diagnostics.schur_updates);
#else
        hven::test_support::record_off_reference_route(
            "QpSecondOrderLimits_" + name_of(c),
            "status=" + std::to_string(static_cast<int>(s.status)) + " x=(" +
                std::to_string(s.x(0)) + "," + std::to_string(s.x(1)) +
                ") label=" + hven::to_string(s.second_order.value));
        (void)c.fixture_work;
        (void)c.control_work;
#endif
    }
}

} // namespace
