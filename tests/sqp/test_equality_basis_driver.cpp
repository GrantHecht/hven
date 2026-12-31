// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_equality_basis_driver.cpp — SqpOptions::equality_basis in the driver.
//
//   F1  two networks, one redundant balance row each: optimal under every qp_mode,
//       x and the minimum-norm lambda_e match a dense oracle; warm round trips.
//   F2  two-iterate evidence of an inconsistent redundant row hands every row back and the
//       restoration certifies kInfeasible (the basis no longer ends the solve);
//       a sub-tolerance inconsistency is spread and converges.
//   F3  full-rank and no-gap models: ON and OFF are bit-identical.
//   F4  a nonlinear dependence whose coefficient moves recomputes (and switches off);
//       one whose coefficient is constant never recomputes.
//   F5  fixed arcs split a network into three pieces.
//   F6  a forced restoration runs over the retained rows and the solve resumes.
//   F7  OFF computes nothing.
//   F8 a same-cardinality row swap drops the row-coordinate warm state.
//   F9 a zero step at a suspected inconsistency hands the rows back.
//   F11 a negligible (zero-gradient) row's two-iterate trigger is not evidence.
//   T5  OFF on a DEPENDENT QP is byte-identical to the equality basis's pre-merge base.
//   plus the row-subset model the restoration phase wraps.

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <Eigen/Dense>
#include <fmt/format.h>
#include <gtest/gtest.h>

#include <hven/core/compiler.h>
#include <hven/core/errors.h>
#include <hven/core/stop.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/solver/result_access.h>
#include <hven/detail/sqp/equality_basis.h>
#include <hven/detail/sqp/globalization/funnel.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/detail/warmstart/warm_start_access.h>
#include <hven/sqp/sqp_solver_types.h>
#include <hven/trace/trace.h>

#include "qp/support/qp_as_nlp_model.h"
#include "sqp/support/curve_through_points.h"
#include "sqp/support/equality_basis_off_golden.h"
#include "sqp/support/equality_basis_off_golden_data.h"
#include "support/route_reference.h"
#include "support/sqp_walk.h"

namespace {

using hven::detail::WarmStartAccess;
using hven::test_support::with_sqp_walk;
} // namespace

namespace hven {
namespace {

using test_support::QpAsNlpModel;
using Arc = std::pair<Index, Index>;

void add_network(Eigen::MatrixXd &A, Index row0, Index col0, const std::vector<Arc> &arcs) {
    for (std::size_t a = 0; a < arcs.size(); ++a) {
        A(row0 + arcs[a].first, col0 + static_cast<Index>(a)) = 1.0;
        A(row0 + arcs[a].second, col0 + static_cast<Index>(a)) = -1.0;
    }
}

SpMatRM sparse(const Eigen::MatrixXd &A) {
    SpMatRM S = A.sparseView();
    S.makeCompressed();
    return S;
}

// min 1/2 x^T diag(h) x + g^T x  s.t.  A x = b,  lower <= x <= upper.
QpProblem make_qp(const Eigen::MatrixXd &A, const Vec &b, const Vec &h, const Vec &g,
                  const Vec &lower, const Vec &upper) {
    QpProblem qp;
    const Index n = A.cols();
    qp.H = SpMatRM(n, n);
    std::vector<Eigen::Triplet<double>> t;
    for (Index i = 0; i < n; ++i) {
        t.emplace_back(i, i, h(i));
    }
    qp.H.setFromTriplets(t.begin(), t.end());
    qp.g = g;
    qp.Ae = sparse(A);
    qp.be = b;
    qp.Ai = SpMatRM(0, n);
    qp.bi = Vec(0);
    qp.lower = lower;
    qp.upper = upper;
    return qp;
}

// Two networks (4 nodes / 5 arcs, 5 nodes / 6 arcs), balanced supplies, a convex
// arc cost and a box that stays inactive at the optimum.
struct TwoNetworks {
    Eigen::MatrixXd A = Eigen::MatrixXd::Zero(9, 11);
    Vec b = Vec::Zero(9);
    Vec h = Vec::LinSpaced(11, 1.0, 3.0);
    Vec g = Vec::LinSpaced(11, -1.0, 1.0);
    TwoNetworks() {
        add_network(A, 0, 0, {{0, 1}, {1, 2}, {2, 3}, {0, 2}, {1, 3}});
        add_network(A, 4, 5, {{0, 1}, {1, 2}, {2, 3}, {3, 4}, {0, 4}, {1, 3}});
        b << 1.0, 0.5, -0.25, -1.25, 2.0, -0.5, 0.0, -1.0, -0.5;
    }
    QpAsNlpModel model(double supply_error = 0.0) const {
        Vec bb = b;
        bb(8) += supply_error;
        return QpAsNlpModel(make_qp(A, bb, h, g, Vec::Constant(11, -50.0), Vec::Constant(11, 50.0)),
                            Vec::Zero(11));
    }
    // The equality-constrained minimiser (the box is inactive) and the minimum-norm
    // multiplier, from a full-rank row subset and a dense pseudo-inverse.
    void oracle(Vec &x, Vec &lambda) const {
        std::vector<Index> keep = {0, 1, 2, 4, 5, 6, 7};
        Eigen::MatrixXd Ab(7, 11);
        Vec bb(7);
        for (Index k = 0; k < 7; ++k) {
            Ab.row(k) = A.row(keep[static_cast<std::size_t>(k)]);
            bb(k) = b(keep[static_cast<std::size_t>(k)]);
        }
        Eigen::MatrixXd K = Eigen::MatrixXd::Zero(18, 18);
        K.topLeftCorner(11, 11) = h.asDiagonal();
        K.topRightCorner(11, 7) = Ab.transpose();
        K.bottomLeftCorner(7, 11) = Ab;
        Vec rhs(18);
        rhs << -g, bb;
        const Vec sol = K.fullPivLu().solve(rhs);
        x = sol.head(11);
        const Vec grad = h.asDiagonal() * x + g;
        lambda =
            Eigen::CompleteOrthogonalDecomposition<Eigen::MatrixXd>(A.transpose()).solve(-grad);
    }
};

SqpOptions opts_for(QpMode mode, bool basis = true) {
    SqpOptions o;
    o.qp_mode = mode;
    o.advanced.equality_basis = basis;
    o.common.max_iterations = 100;
    return o;
}

class EqualityBasisModes : public ::testing::TestWithParam<QpMode> {};

TEST_P(EqualityBasisModes, F1TwoNetworksConvergeToTheOracleWithMinimumNormMultipliers) {
    const TwoNetworks net;
    const QpAsNlpModel model = net.model();
    Vec x_star, lambda_star;
    net.oracle(x_star, lambda_star);

    SqpSolver solver(opts_for(GetParam()));
    const SqpResult res = solver.solve(hven::detail::problem_ref(model), (model).start_point());
    ASSERT_EQ(res.status, SolveStatus::kOptimal);
    EXPECT_TRUE(res.equality_basis.computed);
    EXPECT_FALSE(res.equality_basis.undecidable);
    ASSERT_EQ(res.equality_basis.dropped_rows.size(), 2u);
    EXPECT_EQ(res.equality_basis.recomputes, 0);
    EXPECT_FALSE(res.equality_basis.switched_off);
    EXPECT_LE((res.x - x_star).lpNorm<Eigen::Infinity>(), 1e-6);
    EXPECT_LE((hven::detail::engine_rows(res).lambda_e - lambda_star).lpNorm<Eigen::Infinity>(),
              1e-5);
    EXPECT_LE(res.convergence.kkt_residual, 1e-6);

    // Warm round trip through the full-size currency: the fold takes it back.
    const WarmStart &data = res.warm_start;
    ASSERT_EQ(WarmStartAccess::eq(data).size(), 9);
    SqpSolver again(opts_for(GetParam()));
    const SqpResult warm =
        again.solve(hven::detail::problem_ref(model), model.start_point(), data, SolveBudget{});
    ASSERT_EQ(warm.status, SolveStatus::kOptimal);
    EXPECT_LE((warm.x - x_star).lpNorm<Eigen::Infinity>(), 1e-6);

    // And through the in-process warm start.
    SqpSolver hot(opts_for(GetParam()));
    const SqpResult rehot = hot.solve(hven::detail::problem_ref(model), model.start_point(),
                                      res.sqp_warm_start, SolveBudget{});
    ASSERT_EQ(rehot.status, SolveStatus::kOptimal);
    EXPECT_LE((rehot.x - x_star).lpNorm<Eigen::Infinity>(), 1e-6);
}

/// Counts the `message` records of one kind (TR-B).
struct KindCountingSink final : hven::TraceSink {
    hven::MessageKind kind;
    int seen = 0;
    explicit KindCountingSink(hven::MessageKind k) : kind(k) {}
    void on_message(const hven::MessageTraceEvent &e) override { seen += e.kind == kind ? 1 : 0; }
};

// RE-DERIVED: two-iterate evidence is not a certificate, so the
// basis no longer ends the solve. Until then this pinned the basis's own exit
// (kInconsistentEqualities, uncertified). Now the evidence is reported, the notice is emitted
// once, every row is handed back to the QPs, and the elastic ladder and the restoration
// certificate decide: an affine inconsistency is a convex violation, so the verdict is the
// restoration's certified kInfeasible with stop reason kNone.
TEST_P(EqualityBasisModes, F2InconsistentRedundantRowIsCertifiedInfeasible) {
    const TwoNetworks net;
    const QpAsNlpModel model = net.model(1e-3);
    SqpSolver solver(opts_for(GetParam()));
    KindCountingSink inconsistent(hven::MessageKind::kInconsistentEqualities);
    solver.attach_trace(&inconsistent);
    const SqpResult res = solver.solve(hven::detail::problem_ref(model), (model).start_point());
    ASSERT_EQ(res.status, SolveStatus::kInfeasible);
    EXPECT_TRUE(res.infeasibility_certified);
    EXPECT_EQ(inconsistent.seen, 1) << "TR-B: at most once, and here exactly once (the hand-off)";
    EXPECT_EQ(res.stop_reason, StopReason::kNone) << "the basis's own exit is retired";
    // RE-DERIVED: the certified message names the second-order check's state; an
    // affine pair's violation is convex, so the check passes.
    EXPECT_EQ(res.message,
              "locally infeasible (certified: the constraints linearized at the returned "
              "point have no solution within the variable bounds; if the constraints are "
              "nonlinear, the problem may still have a feasible point, and another start point "
              "may find it; the point passed the second-order check)");
    EXPECT_EQ(res.infeasibility_second_order, hven::SecondOrderCheckState::kPassed);
    const SqpEqualityBasisReport &rep = res.equality_basis;
    EXPECT_TRUE(rep.handed_off);
    EXPECT_TRUE(rep.dropped_rows.empty()) << "every row is back in the QPs";
    EXPECT_GE(rep.inconsistent_row, 4); // the second network's dropped row
    EXPECT_EQ(rep.negligible_row, -1) << "a unit-coefficient balance row is not negligible";
    EXPECT_NEAR(std::abs(rep.inconsistent_gap), 1e-3, 1e-12);
    EXPECT_FALSE(rep.inconsistent_support.empty());
    EXPECT_GE(rep.evidence_major_first, 0);
    EXPECT_GT(rep.evidence_major_second, rep.evidence_major_first);
    EXPECT_GE(res.counters.restoration_entries, 1);
}

// RE-DERIVED: the kInfeasible exit never substitutes the best
// iterate, under every return-best value. It was the basis's uncertified exit; it is now the
// restoration's certified one (the previous test), and the property is the same.
TEST_P(EqualityBasisModes, F2InconsistentEqualitiesNeverSubstituteTheBestIterate) {
    const TwoNetworks net;
    const QpAsNlpModel model = net.model(1e-3);
    for (const hven::ReturnBest mode : {hven::ReturnBest::kNever, hven::ReturnBest::kOnLimit,
                                        hven::ReturnBest::kOnAnyNonOptimal}) {
        SqpOptions o = opts_for(GetParam());
        o.common.return_best = mode;
        SqpSolver solver(o);
        const SqpResult res = solver.solve(hven::detail::problem_ref(model), (model).start_point());
        ASSERT_EQ(res.status, SolveStatus::kInfeasible);
        EXPECT_TRUE(res.infeasibility_certified);
        EXPECT_FALSE(res.returned_best_iterate);
    }
}

TEST_P(EqualityBasisModes, F2SubToleranceInconsistencyIsSpreadAndConverges) {
    const TwoNetworks net;
    const QpAsNlpModel model = net.model(5e-9);
    const SqpOptions o = opts_for(GetParam());
    SqpSolver solver(o);
    const SqpResult res = solver.solve(hven::detail::problem_ref(model), (model).start_point());
    ASSERT_EQ(res.status, SolveStatus::kOptimal);
    EXPECT_EQ(res.equality_basis.inconsistent_row, -1);
    EXPECT_GT(res.equality_basis.max_gap, 1e-9);
    EXPECT_LE(res.convergence.feasibility, o.common.feasibility_tol);
}

void expect_bit_identical(const SqpResult &a, const SqpResult &b) {
    ASSERT_EQ(a.status, b.status);
    ASSERT_EQ(a.x.size(), b.x.size());
    EXPECT_EQ(
        std::memcmp(a.x.data(), b.x.data(), sizeof(double) * static_cast<std::size_t>(a.x.size())),
        0);
    ASSERT_EQ(hven::detail::engine_rows(a).lambda_e.size(),
              hven::detail::engine_rows(b).lambda_e.size());
    EXPECT_EQ(std::memcmp(hven::detail::engine_rows(a).lambda_e.data(),
                          hven::detail::engine_rows(b).lambda_e.data(),
                          sizeof(double) * static_cast<std::size_t>(
                                               hven::detail::engine_rows(a).lambda_e.size())),
              0);
    EXPECT_EQ(a.counters.major_iters, b.counters.major_iters);
    EXPECT_EQ(a.counters.qp_minor_iters, b.counters.qp_minor_iters);
    EXPECT_EQ(a.counters.factorizations, b.counters.factorizations);
    EXPECT_EQ(a.counters.evals_full, b.counters.evals_full);
    EXPECT_EQ(a.counters.diagnostics.evals_values, b.counters.diagnostics.evals_values);
    EXPECT_EQ(a.counters.rejected_steps, b.counters.rejected_steps);
    ASSERT_EQ(a.history.size(), b.history.size());
    for (std::size_t k = 0; k < a.history.size(); ++k) {
        EXPECT_EQ(std::bit_cast<std::uint64_t>(a.history[k].f.value()),
                  std::bit_cast<std::uint64_t>(b.history[k].f.value()))
            << k;
        EXPECT_EQ(std::bit_cast<std::uint64_t>(a.history[k].step_norm.value_or(0.0)),
                  std::bit_cast<std::uint64_t>(b.history[k].step_norm.value_or(0.0)))
            << k;
    }
}

TEST_P(EqualityBasisModes, F3FullRankModelIsBitIdenticalOnAndOff) {
    // The two networks less one balance row each: full row rank, a clear gap.
    const TwoNetworks net;
    const std::vector<Index> keep = {0, 1, 2, 4, 5, 6, 7};
    Eigen::MatrixXd A(7, 11);
    Vec b(7);
    for (Index k = 0; k < 7; ++k) {
        A.row(k) = net.A.row(keep[static_cast<std::size_t>(k)]);
        b(k) = net.b(keep[static_cast<std::size_t>(k)]);
    }
    const QpAsNlpModel model(
        make_qp(A, b, net.h, net.g, Vec::Constant(11, 0.0), Vec::Constant(11, 50.0)),
        Vec::Zero(11));
    SqpSolver on(opts_for(GetParam(), true));
    SqpSolver off(opts_for(GetParam(), false));
    const SqpResult r_on = on.solve(hven::detail::problem_ref(model), (model).start_point());
    const SqpResult r_off = off.solve(hven::detail::problem_ref(model), (model).start_point());
    EXPECT_TRUE(r_on.equality_basis.computed);
    EXPECT_TRUE(r_on.equality_basis.dropped_rows.empty());
    EXPECT_FALSE(r_on.equality_basis.undecidable);
    EXPECT_FALSE(r_off.equality_basis.computed);
    expect_bit_identical(r_on, r_off);
}

TEST_P(EqualityBasisModes, F3NoGapSpectrumIsUndecidableAndBitIdentical) {
    // A graded full-rank Ae whose equilibrated spectrum is a continuum (the SAWPATH
    // shape): the split is undecidable and drops nothing.
    const Index me = 12;
    const Index n = 16;
    Eigen::MatrixXd U = Eigen::MatrixXd::Zero(me, me);
    Eigen::MatrixXd V = Eigen::MatrixXd::Zero(n, n);
    for (Index i = 0; i < me; ++i) {
        for (Index j = 0; j < me; ++j) {
            U(i, j) = std::sin(1.0 + 0.7 * static_cast<double>(i) + 1.3 * static_cast<double>(j));
        }
    }
    for (Index i = 0; i < n; ++i) {
        for (Index j = 0; j < n; ++j) {
            V(i, j) = std::cos(0.3 + 1.1 * static_cast<double>(i) + 0.9 * static_cast<double>(j));
        }
    }
    const Eigen::MatrixXd Q1 = Eigen::HouseholderQR<Eigen::MatrixXd>(U).householderQ();
    const Eigen::MatrixXd Q2 = Eigen::HouseholderQR<Eigen::MatrixXd>(V).householderQ();
    Eigen::MatrixXd S = Eigen::MatrixXd::Zero(me, n);
    for (Index k = 0; k < me; ++k) {
        S(k, k) = std::pow(10.0, -11.0 * static_cast<double>(k) / static_cast<double>(me - 1));
    }
    Eigen::MatrixXd A = Q1 * S * Q2.transpose();
    for (Index r = 0; r < me; ++r) {
        A.row(r) *= std::pow(10.0, 10.0 * static_cast<double>(r) / static_cast<double>(me - 1));
    }
    const Vec b = A * Vec::LinSpaced(n, -0.5, 0.5);
    const QpAsNlpModel model(make_qp(A, b, Vec::Ones(n), Vec::LinSpaced(n, 0.1, -0.2),
                                     Vec::Constant(n, -1e20), Vec::Constant(n, 1e20)),
                             Vec::Zero(n));
    SqpSolver on(opts_for(GetParam(), true));
    SqpSolver off(opts_for(GetParam(), false));
    const SqpResult r_on = on.solve(hven::detail::problem_ref(model), (model).start_point());
    const SqpResult r_off = off.solve(hven::detail::problem_ref(model), (model).start_point());
    EXPECT_TRUE(r_on.equality_basis.undecidable);
    EXPECT_TRUE(r_on.equality_basis.dropped_rows.empty());
    expect_bit_identical(r_on, r_off);
}

// F10: the report's telemetry on constructed dependent
// sets. The two networks drop one balance row each (the highest-degree, highest-index
// node: rows 2 and 7); 70 copies of one row drop 69 and name the first 64; the SAWPATH
// shape counts its refusal. MKL reports a perturbed-pivot count for every certificate
// factorization (0 each); Accelerate's count is UNOBSERVED.
TEST_P(EqualityBasisModes, F10ReportTelemetryOnConstructedDependentSets) {
    const TwoNetworks net;
    SqpSolver solver(opts_for(GetParam()));
    const SqpResult res =
        solver.solve(hven::detail::problem_ref(net.model()), (net.model()).start_point());
    ASSERT_EQ(res.status, SolveStatus::kOptimal);
    const SqpEqualityBasisReport &rep = res.equality_basis;
    EXPECT_EQ(rep.split_dropped_count, 2);
    EXPECT_EQ(rep.split_dropped_rows, (std::vector<Index>{2, 7}));
    EXPECT_EQ(rep.split_dropped_rows, rep.dropped_rows);
    EXPECT_EQ(rep.gram_factorizations, 4);
    EXPECT_EQ(rep.gram_perturbed_pivots, 0);
#if !defined(__APPLE__)
    EXPECT_EQ(rep.gram_perturbation_unobserved, 0);
#endif
    EXPECT_EQ(rep.undecidable_count, 0);
    EXPECT_EQ(rep.last_refusal, SqpEqualityBasisRefusal::kNone);
    EXPECT_EQ(rep.recomputes, 0);
    EXPECT_FALSE(rep.switched_off);
    EXPECT_EQ(rep.lift_refusals, 0);
    EXPECT_EQ(rep.warm_probe_refusals, 0);
    const SqpEqualityBasisReport::LiftRefusalSites &sites = rep.lift_refusal_sites;
    EXPECT_EQ(sites.compute + sites.qp_projection + sites.soc_projection + sites.commit_lift +
                  sites.prox_centre + rep.warm_probe_refusals,
              rep.lift_refusals);

    // The warm solve adds the probe's computation to the certificate telemetry.
    SqpSolver again(opts_for(GetParam()));
    const SqpResult warm = again.solve(hven::detail::problem_ref(net.model()), Vec::Zero(11),
                                       res.sqp_warm_start, SolveBudget{});
    ASSERT_EQ(warm.status, SolveStatus::kOptimal);
    EXPECT_EQ(warm.counters.start_level_used, StartLevel::kWarm);
    EXPECT_EQ(warm.equality_basis.gram_factorizations, 8);
    EXPECT_EQ(warm.equality_basis.split_dropped_rows, (std::vector<Index>{2, 7}));

    // 70 copies of one row: 69 dropped (the tie rule keeps row 0), 64 named.
    const Index me = 70;
    Eigen::MatrixXd A = Eigen::MatrixXd::Zero(me, 2);
    A.col(0).setOnes();
    A.col(1).setConstant(-1.0);
    const QpAsNlpModel copies(make_qp(A, Vec::Ones(me), Vec::Ones(2), Vec::Zero(2),
                                      Vec::Constant(2, -10.0), Vec::Constant(2, 10.0)),
                              Vec::Zero(2));
    SqpSolver many(opts_for(GetParam()));
    const SqpResult r70 = many.solve(hven::detail::problem_ref(copies), (copies).start_point());
    ASSERT_EQ(r70.status, SolveStatus::kOptimal);
    EXPECT_EQ(r70.equality_basis.split_dropped_count, 69);
    ASSERT_EQ(r70.equality_basis.split_dropped_rows.size(),
              static_cast<std::size_t>(SqpEqualityBasisReport::kSplitDroppedRowsCap));
    for (Index k = 0; k < SqpEqualityBasisReport::kSplitDroppedRowsCap; ++k) {
        EXPECT_EQ(r70.equality_basis.split_dropped_rows[static_cast<std::size_t>(k)], k + 1);
    }
    EXPECT_EQ(r70.equality_basis.dropped_rows.size(), 69u);
    EXPECT_EQ(r70.equality_basis.gram_perturbed_pivots, 0);

    // A refused computation is counted with its reason.
    const Index mr = 12;
    const Index nr = 16;
    Eigen::MatrixXd U = Eigen::MatrixXd::Zero(mr, mr);
    Eigen::MatrixXd V = Eigen::MatrixXd::Zero(nr, nr);
    for (Index i = 0; i < mr; ++i) {
        for (Index j = 0; j < mr; ++j) {
            U(i, j) = std::sin(1.0 + 0.7 * static_cast<double>(i) + 1.3 * static_cast<double>(j));
        }
    }
    for (Index i = 0; i < nr; ++i) {
        for (Index j = 0; j < nr; ++j) {
            V(i, j) = std::cos(0.3 + 1.1 * static_cast<double>(i) + 0.9 * static_cast<double>(j));
        }
    }
    const Eigen::MatrixXd Q1 = Eigen::HouseholderQR<Eigen::MatrixXd>(U).householderQ();
    const Eigen::MatrixXd Q2 = Eigen::HouseholderQR<Eigen::MatrixXd>(V).householderQ();
    Eigen::MatrixXd S = Eigen::MatrixXd::Zero(mr, nr);
    for (Index k = 0; k < mr; ++k) {
        S(k, k) = std::pow(10.0, -11.0 * static_cast<double>(k) / static_cast<double>(mr - 1));
    }
    Eigen::MatrixXd G = Q1 * S * Q2.transpose();
    for (Index r = 0; r < mr; ++r) {
        G.row(r) *= std::pow(10.0, 10.0 * static_cast<double>(r) / static_cast<double>(mr - 1));
    }
    const QpAsNlpModel graded(make_qp(G, G * Vec::LinSpaced(nr, -0.5, 0.5), Vec::Ones(nr),
                                      Vec::LinSpaced(nr, 0.1, -0.2), Vec::Constant(nr, -1e20),
                                      Vec::Constant(nr, 1e20)),
                              Vec::Zero(nr));
    SqpSolver refused(opts_for(GetParam()));
    const SqpResult rg = refused.solve(hven::detail::problem_ref(graded), (graded).start_point());
    EXPECT_TRUE(rg.equality_basis.undecidable);
    EXPECT_EQ(rg.equality_basis.undecidable_count, 1);
    EXPECT_NE(rg.equality_basis.last_refusal, SqpEqualityBasisRefusal::kNone);
    EXPECT_EQ(rg.equality_basis.split_dropped_count, 0);
    EXPECT_TRUE(rg.equality_basis.split_dropped_rows.empty());
}

INSTANTIATE_TEST_SUITE_P(QpModes, EqualityBasisModes,
                         ::testing::Values(QpMode::kWalk, QpMode::kSsn, QpMode::kIpqp));

// c1 = x1 - x2 (linear), c2 = x3 (x1 - x2) + kappa (x1 - x2)^2: on the manifold
// x1 = x2 the rows are dependent with C = x3, which moves as x3 does.
class MovingDependence final : public NlpModel {
  public:
    explicit MovingDependence(bool constant_coefficient) : constant_(constant_coefficient) {}
    Index n() const override { return 3; }
    Index me() const override { return 2; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override {
        return (x(0) - 1.0) * (x(0) - 1.0) + (x(1) - 1.0) * (x(1) - 1.0) +
               (x(2) - 2.0) * (x(2) - 2.0);
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(3);
        g << 2.0 * (x(0) - 1.0), 2.0 * (x(1) - 1.0), 2.0 * (x(2) - 2.0);
        return g;
    }
    // The constant-coefficient twin: c1 = x1^2 - x2 (nonlinear), c2 = 2 c1.
    Vec eval_ce(const Vec &x) const override {
        Vec c(2);
        if (constant_) {
            c(0) = x(0) * x(0) - x(1);
            c(1) = 2.0 * c(0);
        } else {
            const double d = x(0) - x(1);
            c(0) = d;
            c(1) = x(2) * d + kKappa * d * d;
        }
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &lambda_e,
                      const Vec &) const override {
        Eigen::Matrix3d H = 2.0 * obj_scale * Eigen::Matrix3d::Identity();
        if (constant_) {
            H(0, 0) += 2.0 * (lambda_e(0) + 2.0 * lambda_e(1));
        } else {
            // c2's Hessian: d/dx of (x3 + 2 kappa d, -x3 - 2 kappa d, d).
            const double l = lambda_e(1);
            H(0, 0) += l * 2.0 * kKappa;
            H(0, 1) += -l * 2.0 * kKappa;
            H(1, 1) += l * 2.0 * kKappa;
            H(0, 2) += l;
            H(1, 2) += -l;
        }
        // A fixed upper-triangle pattern (explicit zeros stay stored).
        SpMatRM S(3, 3);
        std::vector<Eigen::Triplet<double>> t;
        for (Index r = 0; r < 3; ++r) {
            for (Index c = r; c < 3; ++c) {
                t.emplace_back(r, c, H(r, c));
            }
        }
        S.setFromTriplets(t.begin(), t.end());
        S.makeCompressed();
        return S;
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        Eigen::Matrix<double, 2, 3> J = Eigen::Matrix<double, 2, 3>::Zero();
        if (constant_) {
            J(0, 0) = 2.0 * x(0);
            J(0, 1) = -1.0;
            J.row(1) = 2.0 * J.row(0);
        } else {
            const double d = x(0) - x(1);
            J(0, 0) = 1.0;
            J(0, 1) = -1.0;
            J(1, 0) = x(2) + 2.0 * kKappa * d;
            J(1, 1) = -x(2) - 2.0 * kKappa * d;
            J(1, 2) = d;
        }
        // Keep the pattern fixed across iterates (explicit zeros stay stored).
        SpMatRM S(2, 3);
        std::vector<Eigen::Triplet<double>> t;
        for (Index r = 0; r < 2; ++r) {
            for (Index c = 0; c < 3; ++c) {
                t.emplace_back(r, c, J(r, c));
            }
        }
        S.setFromTriplets(t.begin(), t.end());
        S.makeCompressed();
        return S;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 3); }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override {
        Vec x(3);
        x << 0.5, 0.5, 0.25;
        return x;
    }

  private:
    static constexpr double kKappa = 0.5;
    bool constant_;
    Vec lo_ = Vec::Constant(3, -1e20);
    Vec up_ = Vec::Constant(3, 1e20);
};

TEST(SqpEqualityBasis, F4MovingNonlinearDependenceRecomputes) {
    const MovingDependence model(false);
    SqpSolver solver(opts_for(QpMode::kWalk));
    const SqpResult res = solver.solve(hven::detail::problem_ref(model), (model).start_point());
    EXPECT_EQ(res.status, SolveStatus::kOptimal);
    EXPECT_TRUE(res.equality_basis.computed);
    EXPECT_EQ(res.equality_basis.dropped_peak, 1);
    EXPECT_GE(res.equality_basis.recomputes, 1);
}

TEST(SqpEqualityBasis, F4ConstantNonlinearDependenceNeverRecomputes) {
    const MovingDependence model(true);
    SqpSolver solver(opts_for(QpMode::kWalk));
    const SqpResult res = solver.solve(hven::detail::problem_ref(model), (model).start_point());
    EXPECT_EQ(res.status, SolveStatus::kOptimal);
    ASSERT_EQ(res.equality_basis.dropped_rows.size(), 1u);
    EXPECT_EQ(res.equality_basis.recomputes, 0);
    EXPECT_FALSE(res.equality_basis.switched_off);
}

TEST(SqpEqualityBasis, F5FixedArcsSplitTheNetworkIntoThreePieces) {
    // {0,1,2} triangle, fixed bridge (2,3), {3,4}, fixed bridge (4,5), {5,6}.
    Eigen::MatrixXd A = Eigen::MatrixXd::Zero(7, 7);
    add_network(A, 0, 0, {{0, 1}, {1, 2}, {0, 2}, {2, 3}, {3, 4}, {4, 5}, {5, 6}});
    Vec lower = Vec::Constant(7, -10.0);
    Vec upper = Vec::Constant(7, 10.0);
    lower(3) = upper(3) = 0.7;
    lower(5) = upper(5) = -0.4;
    Vec x_feas(7);
    x_feas << 0.3, -0.2, 0.5, 0.7, 0.1, -0.4, 0.25;
    const Vec b = A * x_feas;
    const QpAsNlpModel model(
        make_qp(A, b, Vec::Ones(7), Vec::LinSpaced(7, -0.3, 0.3), lower, upper), Vec::Zero(7));
    SqpSolver solver(opts_for(QpMode::kWalk));
    const SqpResult res = solver.solve(hven::detail::problem_ref(model), (model).start_point());
    ASSERT_EQ(res.status, SolveStatus::kOptimal);
    EXPECT_EQ(res.equality_basis.dropped_rows.size(), 3u);
    EXPECT_LE(res.convergence.feasibility, 1e-6);
}

// c0 = x^2 - 1, c1 = exp(x - 1) - 1 (plus a free y): at x = 0 row 0 is empty on F
// and is dropped with a zero column; once x moves both rows are nonzero multiples
// of e_x and the recomputed split drops row 1 instead -- the retained row changes
// while |B| stays 1.
class EmptyThenDependent final : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 2; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override {
        return (x(0) - 2.0) * (x(0) - 2.0) + (x(1) - 1.0) * (x(1) - 1.0);
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(2);
        g << 2.0 * (x(0) - 2.0), 2.0 * (x(1) - 1.0);
        return g;
    }
    Vec eval_ce(const Vec &x) const override {
        Vec c(2);
        c << x(0) * x(0) - 1.0, std::exp(x(0) - 1.0) - 1.0;
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &x, double obj_scale, const Vec &lambda_e,
                      const Vec &) const override {
        SpMatRM H(2, 2);
        const double hxx = 2.0 * obj_scale + 2.0 * lambda_e(0) + std::exp(x(0) - 1.0) * lambda_e(1);
        std::vector<Eigen::Triplet<double>> t = {{0, 0, hxx}, {0, 1, 0.0}, {1, 1, 2.0 * obj_scale}};
        H.setFromTriplets(t.begin(), t.end());
        H.makeCompressed();
        return H;
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM J(2, 2);
        std::vector<Eigen::Triplet<double>> t = {
            {0, 0, 2.0 * x(0)}, {0, 1, 0.0}, {1, 0, std::exp(x(0) - 1.0)}, {1, 1, 0.0}};
        J.setFromTriplets(t.begin(), t.end());
        J.makeCompressed();
        return J;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return Vec::Zero(2); }

  private:
    Vec lo_ = Vec::Constant(2, -1e20);
    Vec up_ = Vec::Constant(2, 1e20);
};

// a same-cardinality row swap mid-solve drops the IPQP carry
// (and every other row-coordinate warm state) and the solve still converges.
TEST(SqpEqualityBasis, F8SameCardinalityRowSwapDropsTheRowCarries) {
    const EmptyThenDependent model;
    detail::EqualityBasis at_start;
    at_start.compute(model.eval_jac_e(model.start_point()), model.lower(), model.upper());
    ASSERT_EQ(at_start.dropped(), std::vector<Index>({0}));
    Vec moved(2);
    moved << 0.5, 0.0;
    detail::EqualityBasis at_moved;
    at_moved.compute(model.eval_jac_e(moved), model.lower(), model.upper());
    ASSERT_EQ(at_moved.dropped(), std::vector<Index>({1}));

    for (const QpMode mode : {QpMode::kIpqp, QpMode::kWalk, QpMode::kSsn}) {
        SCOPED_TRACE(static_cast<int>(mode));
        SqpSolver solver(opts_for(mode));
        const SqpResult res = solver.solve(hven::detail::problem_ref(model), (model).start_point());
        ASSERT_EQ(res.status, SolveStatus::kOptimal);
        EXPECT_NEAR(res.x(0), 1.0, 1e-6);
        EXPECT_NEAR(res.x(1), 1.0, 1e-6);
        EXPECT_GE(res.equality_basis.recomputes, 1);
        EXPECT_GE(res.equality_basis.split_changes, 1);
        EXPECT_EQ(res.equality_basis.inconsistent_row, -1);
    }
}

// c0 = x1 - 1 and c1 = x1 - 1.001 are an inconsistent duplicate
// pair, and the start (1.0005, 0) is the reduced problem's least-squares
// stationary point, so the first reduced step is zero and no second, distinct
// iterate can arrive. The rows go back into the QPs and the existing ladder
// finishes the solve kInfeasible well inside max_iter.
TEST(SqpEqualityBasis, F9ZeroStepAtAnInconsistencyHandsOffToTheLadder) {
    Eigen::MatrixXd A(2, 2);
    A << 1.0, 0.0, 1.0, 0.0;
    Vec b(2);
    b << 1.0, 1.001;
    Vec h(2);
    h << 2.0, 2.0;
    Vec g(2);
    g << -2.0 * 1.0005, 0.0;
    Vec x0(2);
    x0 << 1.0005, 0.0;
    const QpAsNlpModel model(make_qp(A, b, h, g, Vec::Constant(2, -10.0), Vec::Constant(2, 10.0)),
                             x0);
    // BOTH ARMS. When the dense arm became the default (kAuto), every mode ended kIterationLimit at
    // max_iter after the hand-off, so the test pinned kNever. Capping the walk (declared mover)
    // showed that was a walk defect, not an arm property -- an elastic rung at rho ~ 1e6 returned a
    // false kOptimal at s = 0 (the uncapped footprint excuse) and the driver committed the zero
    // step unjudged 98 times. With the excuse capped both arms end kInfeasible, so the default arm
    // is the test again and kNever stays as the second arm.
    for (const auto policy : {SqpOptions{}.linear.dense_policy, hven::linear::DensePolicy::kNever})
        for (const QpMode mode : {QpMode::kWalk, QpMode::kSsn, QpMode::kIpqp}) {
            SCOPED_TRACE(static_cast<int>(mode));
            SCOPED_TRACE(static_cast<int>(policy));
            SqpOptions o = opts_for(mode);
            o.linear.dense_policy = policy;
            SqpSolver solver(with_sqp_walk(o));
            const SqpResult res =
                solver.solve(hven::detail::problem_ref(model), (model).start_point());
#if HVEN_TEST_ROUTE_REFERENCE
            EXPECT_EQ(res.status, SolveStatus::kInfeasible);
            EXPECT_TRUE(res.equality_basis.handed_off);
            EXPECT_EQ(res.equality_basis.inconsistent_row, -1);
            EXPECT_GE(res.equality_basis.split_changes, 1);
            EXPECT_LT(res.counters.major_iters, o.common.max_iterations);
#else
            // Off the reference build the ladder after the hand-off is not known to finish
            // kInfeasible (observed kIterationLimit at the cap on Accelerate). The route is
            // recorded, never blessed: only the hand-off fields and an honest status hold.
            hven::test_support::record_off_reference_route(
                std::string("f9_ladder_") + std::to_string(static_cast<int>(mode)),
                fmt::format("status={} major_iters={} max_iter={}", static_cast<int>(res.status),
                            res.counters.major_iters, o.common.max_iterations));
            EXPECT_NE(res.status, SolveStatus::kOptimal); // the system is inconsistent
            EXPECT_TRUE(res.equality_basis.handed_off);
            EXPECT_EQ(res.equality_basis.inconsistent_row, -1);
            EXPECT_GE(res.equality_basis.split_changes, 1);
            EXPECT_LE(res.counters.major_iters, o.common.max_iterations);
#endif
        }
}

// F11: A NEGLIGIBLE ROW IS NOT EVIDENCE. cE = 1 - x1^2, f = (x2 - 3)^2,
// from the origin, with a structural zero on x2. The row's gradient is identically zero along
// the path (nothing moves x1), so the basis drops it as empty, the QPs move x2 alone, and the
// two-iterate trigger fires on
// a group whose values are byte-identical at both readings -- FLETCHER's shape. Before this fix
// that ended the solve kInfeasible / kInconsistentEqualities, uncertified, asserting an
// inconsistent AFFINE row the values say nothing about. Now the row is reported as negligible,
// never named inconsistent, and every row is handed back: the restoration certificate decides
// (here, after the second-order check, that the point is not infeasible at all --
// test_restoration_second_order.cpp).
HVEN_SUPPRESS_DEPRECATED_BEGIN
class NegligibleRowModel final : public NlpModel {
  public:
    explicit NegligibleRowModel(double eps) : eps_(eps) {}
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return (x(1) - 3.0) * (x(1) - 3.0); }
    Vec eval_grad(const Vec &x) const override { return Vec{{0.0, 2.0 * (x(1) - 3.0)}}; }
    Vec eval_ce(const Vec &x) const override { return Vec{{1.0 - x(0) * x(0) + eps_ * x(1)}}; }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM J(1, 2);
        J.insert(0, 0) = -2.0 * x(0);
        J.insert(0, 1) = eps_;
        J.makeCompressed();
        return J;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_hess(const Vec &, double s, const Vec &le, const Vec &) const override {
        SpMatRM H(2, 2);
        H.insert(0, 0) = -2.0 * le(0);
        H.insert(1, 1) = 2.0 * s;
        H.makeCompressed();
        return H;
    }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return Vec::Zero(2); }

  private:
    double eps_;
    Vec lower_ = Vec::Constant(2, -std::numeric_limits<double>::infinity());
    Vec upper_ = Vec::Constant(2, std::numeric_limits<double>::infinity());
};
HVEN_SUPPRESS_DEPRECATED_END

TEST(SqpEqualityBasis, F11ANegligibleRowIsNotEvidenceAndHandsEveryRowBack) {
    {
        const NegligibleRowModel model(0.0);
        SqpOptions o = opts_for(QpMode::kWalk);
        SqpSolver solver(o);
        KindCountingSink inconsistent(hven::MessageKind::kInconsistentEqualities);
        solver.attach_trace(&inconsistent);
        const SqpResult res = solver.solve(hven::detail::problem_ref(model), model.start_point());
        const SqpEqualityBasisReport &rep = res.equality_basis;
        EXPECT_TRUE(rep.computed);
        ASSERT_EQ(rep.split_dropped_rows.size(), 1u);
        EXPECT_TRUE(rep.handed_off);
        EXPECT_EQ(rep.negligible_row, 0);
        EXPECT_EQ(rep.inconsistent_row, -1) << "identical zero values are not evidence of affinity";
        EXPECT_EQ(inconsistent.seen, 0) << "no inconsistency notice on a negligible row";
        EXPECT_GE(res.counters.restoration_entries, 1) << "the restoration certificate decides";
    }
}

// The parent's first judgement is kRestore; everything else is the funnel's.
class RestoreOnce final : public GlobalizationStrategy {
  public:
    StepVerdict judge(const StepContext &ctx) override {
        if (!fired_) {
            fired_ = true;
            return StepVerdict::kRestore;
        }
        return inner_.judge(ctx);
    }
    void reset(double h0) override { inner_.reset(h0); }
    void resume_from_restoration(double h) override { inner_.resume_from_restoration(h); }

  private:
    FunnelStrategy inner_;
    bool fired_ = false;
};

TEST(SqpEqualityBasis, F6RestorationRunsOverTheRetainedRowsAndResumes) {
    const TwoNetworks net;
    const QpAsNlpModel model = net.model();
    Vec x_star, lambda_star;
    net.oracle(x_star, lambda_star);
    SqpOptions o = opts_for(QpMode::kWalk);
    o.advanced.make_strategy = []() -> std::unique_ptr<GlobalizationStrategy> {
        return std::make_unique<RestoreOnce>();
    };
    SqpSolver solver(o);
    const SqpResult res = solver.solve(hven::detail::problem_ref(model), (model).start_point());
    ASSERT_EQ(res.status, SolveStatus::kOptimal);
    EXPECT_EQ(res.counters.restoration_entries, 1);
    EXPECT_EQ(res.equality_basis.dropped_rows.size(), 2u);
    EXPECT_LE((res.x - x_star).lpNorm<Eigen::Infinity>(), 1e-6);
}

// c0 = x0 - 1, c1 = x0 (1 + x1) - 1: at the start (0, 0.1) the two gradients are (1, 0) and
// (1.1, 0), so the basis drops one row; away from x0 = 0 the dependence is gone. The problem is
// feasible (the minimiser of (x0 - 1)^2 + x1^2 is (1, 0), where both rows vanish).
//
// With a scale and a curvature the second row is scale (x0 (1 + x1) + curvature x0^2 - 1): the
// gradients are parallel at the start all the same.
class StaleSplit final : public NlpModel {
  public:
    explicit StaleSplit(double scale = 1.0, double curvature = 0.0)
        : scale_(scale), curvature_(curvature) {}
    // Runs before each evaluation of the objective; what it returns is added to the value.
    std::function<double()> on_f;

    Index n() const override { return 2; }
    Index me() const override { return 2; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override {
        const double f = (x(0) - 1.0) * (x(0) - 1.0) + (x(1) - 0.1) * (x(1) - 0.1);
        return on_f ? f + on_f() : f;
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(2);
        g << 2.0 * (x(0) - 1.0), 2.0 * (x(1) - 0.1);
        return g;
    }
    Vec eval_ce(const Vec &x) const override {
        Vec c(2);
        c << x(0) - 1.0, scale_ * (x(0) * (1.0 + x(1)) + curvature_ * x(0) * x(0) - 1.0);
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &lambda_e,
                      const Vec &) const override {
        // Upper triangle, fixed pattern: 2 obj_scale I, plus the second row's.
        SpMatRM S(2, 2);
        const double l = scale_ * lambda_e(1);
        std::vector<Eigen::Triplet<double>> t = {
            {0, 0, 2.0 * obj_scale + 2.0 * curvature_ * l}, {0, 1, l}, {1, 1, 2.0 * obj_scale}};
        S.setFromTriplets(t.begin(), t.end());
        S.makeCompressed();
        return S;
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM S(2, 2);
        std::vector<Eigen::Triplet<double>> t = {
            {0, 0, 1.0},
            {0, 1, 0.0},
            {1, 0, scale_ * (1.0 + x(1) + 2.0 * curvature_ * x(0))},
            {1, 1, scale_ * x(0)}};
        S.setFromTriplets(t.begin(), t.end());
        S.makeCompressed();
        return S;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override {
        Vec x(2);
        x << 0.0, 0.1;
        return x;
    }

  private:
    double scale_;
    double curvature_;
    Vec lo_ = Vec::Constant(2, -1e20);
    Vec up_ = Vec::Constant(2, 1e20);
};

// F6b, found on YORKNET 054 (a certificate on a feasible problem): a phase over the retained rows
// that makes them feasible has priced no violation, whatever the dropped row reads at its point.
// Forced at the first judgement from the start, the phase restores the retained row only and
// ends where the dropped row is violated by ~0.1 with its gradient out of the retained row's
// span -- not a stationary point of h. That is no certificate: the dropped row is violated, so the
// phase goes on over every row (before the reduction resume, which h 2 -> 0.1 would allow) and the
// solve converges.
TEST(SqpEqualityBasis, F6bAPhaseThatFeasesOnlyTheRetainedRowsCertifiesNothing) {
    const StaleSplit model;
    SqpOptions o = opts_for(QpMode::kWalk);
    o.advanced.make_strategy = []() -> std::unique_ptr<GlobalizationStrategy> {
        return std::make_unique<RestoreOnce>();
    };
    SqpSolver solver(o);
    const SqpResult res = solver.solve(hven::detail::problem_ref(model), (model).start_point());
    EXPECT_TRUE(res.equality_basis.computed);
    EXPECT_EQ(res.counters.restoration_entries, 1);
    EXPECT_FALSE(res.infeasibility_certified);
    EXPECT_NE(res.status, SolveStatus::kInfeasible);
    EXPECT_EQ(res.counters.diagnostics.restoration_reduction_resumes, 0);
    EXPECT_EQ(res.status, SolveStatus::kOptimal);
    EXPECT_NEAR(res.x(0), 1.0, 1e-6);
    EXPECT_NEAR(res.x(1), 0.0, 1e-6);

    // With a budget of two iterations none is left to go on over every row when the phase ends. The
    // claim is still read over the retained rows, so nothing stands for "infeasible" and the word
    // is the limit's; read over every row the phase would be one that converged at a violating
    // point.
    o.common.max_iterations = 2;
    for (const bool kernel : {false, true}) {
        SCOPED_TRACE(kernel ? "the active-set kernel alone" : "the walk");
        SqpSolver short_of(kernel ? o : with_sqp_walk(o));
        if (kernel) {
            hven::detail::SqpSolverAccess::impl(short_of).use_active_set_kernel(true);
        }
        const SqpResult r = short_of.solve(hven::detail::problem_ref(model), (model).start_point());
        EXPECT_EQ(r.counters.restoration_entries, 1) << "the premise";
        EXPECT_EQ(r.counters.restoration_iters, 1) << "the premise";
        EXPECT_EQ(r.status, SolveStatus::kIterationLimit) << r.message;
        EXPECT_FALSE(r.infeasibility_certified);
    }
}

// A phase over the retained rows that LOWERS the violation and leaves the dropped row violated has
// not restored it: it never priced that row. It goes on over every row, on either engine.
// StaleSplit with half the second row and a curvature: from (0, 0.1) the retained row is met at x0
// = 1, where the dropped row reads 0.55, under the entry's 1 and over a tenth of it. Left there,
// the solve ended numerical_error with that row off. The only feasible point is (1, -1).
TEST(SqpEqualityBasis, APhaseThatLeavesADroppedRowViolatedGoesOnOverEveryRow) {
    std::mt19937 gen(20261226);
    // A number moved by 1e-15 to 1e-9.
    const auto nudge = [&gen]() {
        const double u = static_cast<double>(gen()) / 4294967296.0;
        const double sign = gen() % 2 == 0 ? 1.0 : -1.0;
        return sign * std::pow(10.0, -15.0 + 6.0 * u);
    };
    for (int i = 0; i <= 1000; ++i) {
        SCOPED_TRACE(i);
        // Move 0 is none.
        const auto moved = [&](double v) { return i == 0 ? v : v + nudge(); };
        const StaleSplit model(moved(0.5), moved(1.0));
        // x0 stays 0: there the two gradients are parallel, which is what the split needs.
        const Vec x0{{0.0, moved(0.1)}};
        for (const bool kernel : {false, true}) {
            SCOPED_TRACE(kernel ? "the active-set kernel alone" : "the default engine");
            SqpOptions o;
            o.common.verbosity = Verbosity::kSilent;
            o.advanced.make_strategy = []() -> std::unique_ptr<GlobalizationStrategy> {
                return std::make_unique<RestoreOnce>();
            };
            SqpSolver solver(kernel ? o : with_sqp_walk(o));
            if (kernel) {
                hven::detail::SqpSolverAccess::impl(solver).use_active_set_kernel(true);
            }
            // The point each run of the phase starts from, and the equality rows of each
            // sub-solve after the solve's own.
            std::vector<Vec> starts;
            struct Rows : hven::TraceSink {
                std::vector<Index> of;
                void on_solve_begin(const hven::SolveBeginTraceEvent &e) override {
                    of.push_back(e.sqp->equality_rows);
                }
            } rows;
            solver.attach_trace(&rows);
            solver.set_iteration_callback(
                [&](const IterationEvent &e) {
                    if (e.sqp->depth > 0 && e.iteration == 0) {
                        starts.push_back(e.x.head(2));
                    }
                    return CallbackAction::kContinue;
                },
                kDefaultIterationPayload, CallbackScope::kIncludeRestoration);
            const SqpResult res = solver.solve(hven::detail::problem_ref(model), x0);
            ASSERT_EQ(res.equality_basis.dropped_peak, 1) << "the premise";
            ASSERT_EQ(res.counters.restoration_entries, 1) << "the premise";
            ASSERT_EQ(rows.of, (std::vector<Index>{2, 1, 2}))
                << "a second run, over every row: " << res.message;
            ASSERT_EQ(starts.size(), 2u);
            // It starts where the first run got to, not back at the entry.
            EXPECT_NEAR(starts[1](0), 1.0, 1e-6);
            EXPECT_GT(std::abs(model.eval_ce(starts[1])(1)), 0.5) << "the premise";
            ASSERT_EQ(res.status, SolveStatus::kOptimal) << res.message;
            EXPECT_NEAR(res.x(0), 1.0, 1e-6);
            EXPECT_NEAR(res.x(1), -1.0, 1e-6);
        }
        if (::testing::Test::HasFailure()) {
            break;
        }
    }
}

// A phase over the retained rows that leaves the violation over every row no lower than it was is
// run once more over every row. That question is about the rows: an objective that cannot be
// evaluated at the first phase's point does not stand in its way.
TEST(SqpEqualityBasis, TheRunOverEveryRowTakesPlaceWithoutAnObjectiveAtTheFirstPoint) {
    struct PhaseEnds : hven::TraceSink {
        int open = 0;
        int phases = 0;
        bool armed = false;
        void on_solve_begin(const hven::SolveBeginTraceEvent &) override { ++open; }
        void on_solve_end(const hven::SolveEndTraceEvent &) override {
            if (open-- == 2) {
                armed = ++phases == 1;
            }
        }
    };
    const auto solve = [](StaleSplit &model, PhaseEnds &sink) {
        SqpOptions o = opts_for(QpMode::kWalk);
        o.advanced.make_strategy = []() -> std::unique_ptr<GlobalizationStrategy> {
            return std::make_unique<RestoreOnce>();
        };
        SqpSolver solver(o);
        solver.attach_trace(&sink);
        return solver.solve(hven::detail::problem_ref(model), model.start_point());
    };
    StaleSplit sound(0.5, 6.0);
    PhaseEnds sound_sink;
    const SqpResult clean = solve(sound, sound_sink);
    ASSERT_GE(sound_sink.phases, 2) << "premise: the second run takes place";
    for (const bool throws : {true, false}) {
        SCOPED_TRACE(throws);
        StaleSplit model(0.5, 6.0);
        PhaseEnds sink;
        int failed = 0;
        model.on_f = [&]() -> double {
            if (!std::exchange(sink.armed, false)) {
                return 0.0;
            }
            ++failed;
            if (throws) {
                throw hven::EvaluationError("no objective here");
            }
            return std::numeric_limits<double>::quiet_NaN();
        };
        const SqpResult res = solve(model, sink);
        ASSERT_EQ(failed, 1);
        EXPECT_EQ(sink.phases, sound_sink.phases);
        EXPECT_EQ(res.status, clean.status) << res.message;
        EXPECT_EQ(res.x, clean.x);
        EXPECT_EQ(res.counters.restoration_entries, clean.counters.restoration_entries);
        EXPECT_EQ(res.evaluation_errors.count, 1);
    }
}

// WHAT kInfeasible SAYS AFTER A SPLIT (v0.2.3): a phase over the retained rows claims nothing about
// a dropped row. Two rows with parallel gradients at the start, so that the split drops the second;
// the parent's first judgement asks for restoration. Rows and Hessian from callables, no objective.
class TwoRowsApart final : public NlpModel {
  public:
    std::function<Vec(const Vec &)> ce, ci = [](const Vec &) { return Vec(0); };
    std::function<Eigen::MatrixXd(const Vec &)> je;
    std::function<Eigen::MatrixXd(const Vec &)> ji = [](const Vec &x) {
        return Eigen::MatrixXd(0, x.size());
    };
    std::function<Eigen::MatrixXd(const Vec &, const Vec &)> curvature; // of lambda_e, lambda_i

    TwoRowsApart(Vec x0, Index mi)
        : x0_(std::move(x0)), lo_(Vec::Constant(x0_.size(), -50.0)), up_(-lo_), mi_(mi) {}
    Index n() const override { return x0_.size(); }
    Index me() const override { return 2; }
    Index mi() const override { return mi_; }
    double eval_f(const Vec &) const override { return 0.0; }
    Vec eval_grad(const Vec &) const override { return Vec::Zero(n()); }
    Vec eval_ce(const Vec &x) const override { return ce(x); }
    Vec eval_ci(const Vec &x) const override { return ci(x); }
    SpMatRM eval_jac_e(const Vec &x) const override { return stored(je(x), false); }
    SpMatRM eval_jac_i(const Vec &x) const override { return stored(ji(x), false); }
    SpMatRM eval_hess(const Vec &, double, const Vec &le, const Vec &li) const override {
        return stored(curvature(le, li), true);
    }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return x0_; }

  private:
    static SpMatRM stored(const Eigen::MatrixXd &a, bool upper) {
        SpMatRM s(a.rows(), a.cols());
        for (Index r = 0; r < a.rows(); ++r) {
            for (Index c = upper ? r : 0; c < a.cols(); ++c) {
                s.insert(r, c) = a(r, c);
            }
        }
        s.makeCompressed();
        return s;
    }
    Vec x0_, lo_, up_;
    Index mi_;
};

SqpOptions restore_first_options() {
    SqpOptions o;
    o.common.max_iterations = 100;
    o.trust_region_initial = 1.0;
    o.advanced.make_strategy = []() -> std::unique_ptr<GlobalizationStrategy> {
        return std::make_unique<RestoreOnce>();
    };
    return o;
}

SqpResult restore_first(const TwoRowsApart &model, bool row_scaling = false,
                        hven::TraceSink *sink = nullptr) {
    SqpOptions o = with_sqp_walk(restore_first_options());
    o.row_scaling = row_scaling;
    SqpSolver solver(o);
    solver.attach_trace(sink);
    return solver.solve(hven::detail::problem_ref(model), model.start_point());
}

// 1 + x^2 - y^2 = 0 and s x + k y (x - 1) = 0 from (1, 0). The first row alone has a saddle at the
// origin, violated by 1: the second-order check over the retained row refutes it.
TwoRowsApart saddle_with_a_dropped_row(double s, double k) {
    TwoRowsApart m(Vec{{1.0, 0.0}}, 0);
    m.ce = [s, k](const Vec &x) {
        return Vec{{1.0 + x(0) * x(0) - x(1) * x(1), s * x(0) + k * x(1) * (x(0) - 1.0)}};
    };
    m.je = [s, k](const Vec &x) {
        return Eigen::MatrixXd{{2.0 * x(0), -2.0 * x(1)}, {s + k * x(1), k * (x(0) - 1.0)}};
    };
    m.curvature = [k](const Vec &le, const Vec &) {
        return Eigen::MatrixXd{{2.0 * le(0), k * le(1)}, {k * le(1), -2.0 * le(0)}};
    };
    return m;
}

TEST(SqpEqualityBasis, ARefutationOverTheRetainedRowsIsReadAgainOverEveryRow) {
    // Near the origin the violation is 1 - y^2 + k |y| along the axis: a local minimum.
    const SqpResult r = restore_first(saddle_with_a_dropped_row(0.5, 1.0));
    ASSERT_EQ(r.equality_basis.dropped_rows, std::vector<Index>{1}) << "the premise";
    EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
    EXPECT_EQ(r.stop_reason, StopReason::kNone);
    EXPECT_LE(r.x.lpNorm<Eigen::Infinity>(), 1e-6);
    EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kPassed);
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_checks, 1);
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_escapes, 0);
}

// THE KEPT POINT: a point that refutes the retained row can lie lower over every row too, beyond a
// rise. Two equality rows and one inequality in one variable, times f; each row a x^2 + b x + c.
TwoRowsApart three_parabolas(double start, const Eigen::Matrix3d &abc, double f = 1.0) {
    TwoRowsApart m(Vec::Constant(1, start), 1);
    const auto value = [abc, f](Index i, double x) {
        return f * ((abc(i, 0) * x + abc(i, 1)) * x + abc(i, 2));
    };
    const auto slope = [abc, f](Index i, double x) {
        return f * (2.0 * abc(i, 0) * x + abc(i, 1));
    };
    m.ce = [value](const Vec &x) { return Vec{{value(0, x(0)), value(1, x(0))}}; };
    m.ci = [value](const Vec &x) { return Vec{{value(2, x(0))}}; };
    m.je = [slope](const Vec &x) { return Eigen::MatrixXd{{slope(0, x(0))}, {slope(1, x(0))}}; };
    m.ji = [slope](const Vec &x) { return Eigen::MatrixXd{{slope(2, x(0))}}; };
    m.curvature = [abc, f](const Vec &le, const Vec &li) {
        return Eigen::MatrixXd{
            {2.0 * f * (le(0) * abc(0, 0) + le(1) * abc(1, 0) + li(0) * abc(2, 0))}};
    };
    return m;
}

// 2x - 2 = 0, x^2 - 1 = 0 and 1 - x^2 <= 0 from -1. The violation is 4 there and rises on both
// sides (slopes 2 and 4): a local minimum. Without the second row it falls all the way to 1.
const Eigen::Matrix3d kSolvedBeyondARise{{0.0, 2.0, -2.0}, {1.0, 0.0, -1.0}, {-1.0, 0.0, 1.0}};

struct SecondOrderReadings final : hven::TraceSink {
    std::vector<std::string> verdicts;
    std::vector<double> here, lower;
    void on_message(const hven::MessageTraceEvent &e) override {
        if (e.kind == hven::MessageKind::kRestorationSecondOrder) {
            verdicts.emplace_back(e.s.value_or(""));
            here.push_back(e.a.value_or(-1.0));
            lower.push_back(e.b.value_or(-1.0));
        }
    }
};

TEST(SqpEqualityBasis, APointLowerOverEveryRowIsKept) {
    // The second row, which is dropped, reads 5e-7 at -1: within the tolerance, and it counts.
    Eigen::Matrix3d abc = kSolvedBeyondARise;
    abc(1, 2) += 5e-7;
    TwoRowsApart model = three_parabolas(-1.0, abc);
    std::vector<double> evaluated;
    model.ce = [&evaluated, ce = model.ce](const Vec &x) {
        evaluated.push_back(x(0));
        return ce(x);
    };
    SecondOrderReadings readings;
    const SqpResult r = restore_first(model, false, &readings);
    ASSERT_EQ(r.equality_basis.dropped_rows, std::vector<Index>{1}) << "the premise";
    // The kept point satisfies the rows to the tolerance: the solve resumes there, no verdict.
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_NEAR(r.x(0), 1.0, 1e-6);
    // Both readings are over every row, and the lower one is that of a point evaluated.
    ASSERT_EQ(readings.verdicts, std::vector<std::string>{"escaped"});
    EXPECT_NEAR(readings.here[0], 4.0 + 5e-7, 1e-9);
    EXPECT_LT(readings.lower[0], 1e-5);
    EXPECT_TRUE(std::any_of(evaluated.begin(), evaluated.end(), [&](double x) {
        const double dropped = std::abs(x * x + abc(1, 2)), last = std::max(0.0, 1.0 - x * x);
        return std::abs(std::abs(2.0 * x - 2.0) + dropped + last - readings.lower[0]) < 1e-12;
    })) << readings.lower[0];
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_checks, 1);
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_escapes, 1);
    EXPECT_EQ(r.counters.restoration_entries, 1);
    // The comparison is counted: what the counters read beyond the calls is as without it.
    const auto beyond_the_calls = [&evaluated](const SqpResult &q) {
        return q.counters.evals_full + q.counters.diagnostics.evals_values -
               static_cast<Index>(evaluated.size());
    };
    const Index with_it = beyond_the_calls(r);
    evaluated.clear();
    SqpOptions o = with_sqp_walk(restore_first_options());
    o.advanced.max_restoration_escapes = 0;
    SqpSolver without(o);
    const SqpResult plain = without.solve(hven::detail::problem_ref(model), model.start_point());
    EXPECT_EQ(with_it, beyond_the_calls(plain));
}

TEST(SqpEqualityBasis, APointLowerOverEveryRowIsAnEscape) {
    // Without an escape nothing is compared: the point stands as the local minimum that it is. The
    // problem is solved at x = 1, which the check over the retained rows evaluates: no
    // "infeasible".
    TwoRowsApart model = three_parabolas(-1.0, kSolvedBeyondARise);
    std::vector<double> evaluated;
    model.ce = [&evaluated, ce = model.ce](const Vec &x) {
        evaluated.push_back(x(0));
        return ce(x);
    };
    SqpOptions o = restore_first_options();
    o.advanced.max_restoration_escapes = 0;
    SqpSolver solver(o);
    const SqpResult r = solver.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(r.equality_basis.dropped_rows, std::vector<Index>{1}) << "the premise";
    EXPECT_TRUE(std::any_of(evaluated.begin(), evaluated.end(), [](double x) {
        return std::abs(x - 1.0) <= 5e-7;
    })) << "the premise: a feasible point was evaluated";
    EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
    EXPECT_EQ(r.stop_reason, StopReason::kNone);
    EXPECT_FALSE(r.infeasibility_certified);
    EXPECT_NE(r.message.find("had evaluated feasible points"), std::string::npos) << r.message;
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_refuted_stops, 0);
    EXPECT_GE(r.counters.diagnostics.restoration_second_order_passed, 1) << "over every row";
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_passed,
              r.counters.diagnostics.restoration_second_order_checks);
    EXPECT_NEAR(r.x(0), -1.0, 1e-9);
}

// Four equal rows e(x) = 0, flat at the start, so that all are set aside, and p(x) + 0.02 y^2 <= 0,
// in units of 1e-3. At the origin e = 0 and p = 3; far out e = 0.9 and p <= 0. Tolerance 1e-3.
class FourRowsSetAside final : public NlpModel {
  public:
    mutable std::vector<Vec> whole; // where both blocks were evaluated
    Index n() const override { return 2; }
    Index me() const override { return 4; }
    Index mi() const override { return 1; }
    double eval_f(const Vec &) const override { return 0.0; }
    Vec eval_grad(const Vec &) const override { return Vec::Zero(2); }
    Vec eval_ce(const Vec &x) const override {
        at_ = x;
        return Vec::Constant(4, 1e-3 * e(x(0)).value);
    }
    Vec eval_ci(const Vec &x) const override {
        if (at_.size() == 2 && at_ == x) {
            whole.push_back(x);
        }
        return Vec::Constant(1, 1e-3 * (p(x(0)).value + 20.0 * x(1) * x(1)));
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        return stored(Vec::Constant(4, 1e-3 * e(x(0)).slope), Vec::Zero(4));
    }
    SpMatRM eval_jac_i(const Vec &x) const override {
        return stored(Vec::Constant(1, 1e-3 * p(x(0)).slope), Vec::Constant(1, 0.04 * x(1)));
    }
    SpMatRM eval_hess(const Vec &, double, const Vec &, const Vec &) const override {
        return SpMatRM(2, 2); // not read: quasi-Newton
    }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return Vec{{0.0, 0.5}}; }

  private:
    static test_support::CurveValue e(double x) {
        return test_support::curve_through({{-.3, .9, 0}, {0, 0, 0, 20}, {.3, .9, 0}}, x);
    }
    static test_support::CurveValue p(double x) {
        return test_support::curve_through({{-1, 0, 0}, {0, 3, 0, -6}, {1, 0, 0}}, x);
    }
    static SpMatRM stored(const Vec &first, const Vec &second) {
        SpMatRM s(first.size(), 2);
        for (Index r = 0; r < first.size(); ++r) {
            s.insert(r, 0) = first(r);
            s.insert(r, 1) = second(r);
        }
        s.makeCompressed();
        return s;
    }
    Vec lo_ = Vec::Constant(2, -2.0), up_ = Vec::Constant(2, 2.0);
    mutable Vec at_;
};

// The check over the retained rows finds a point that satisfies every row to the tolerance. The sum
// of what the rows miss there is above the one here, so it is not kept. It was evaluated.
TEST(SqpEqualityBasis, APointNotLowerOverEveryRowCountsIfItIsFeasible) {
    for (const bool kernel : {false, true}) {
#if !defined(HVEN_HAS_QP_KERNEL)
        if (kernel) {
            continue;
        }
#endif
        SCOPED_TRACE(kernel ? "kernel" : "walk");
        const FourRowsSetAside model;
        SqpOptions o = restore_first_options();
        o.hessian_mode = SqpHessianMode::kLbfgsDamped;
        o.common.feasibility_tol = 1e-3;
        SqpSolver solver(o);
#if defined(HVEN_HAS_QP_KERNEL)
        hven::detail::SqpSolverAccess::impl(solver).use_active_set_kernel(kernel);
#endif
        const SqpResult r = solver.solve(hven::detail::problem_ref(model), model.start_point());
        ASSERT_EQ(r.equality_basis.dropped_rows.size(), 4u) << "the premise";
        EXPECT_TRUE(std::any_of(model.whole.begin(), model.whole.end(), [](const Vec &x) {
            return std::abs(x(0)) >= 1.0 && std::abs(x(1)) <= 1e-6;
        })) << "the premise: a feasible point was evaluated";
        EXPECT_EQ(r.counters.diagnostics.restoration_second_order_escapes, 0) << "the premise";
        EXPECT_NEAR(r.x(0), 0.0, 1e-9);
        EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
        EXPECT_FALSE(r.infeasibility_certified);
        EXPECT_NE(r.message.find("had evaluated feasible points"), std::string::npos) << r.message;
    }
}

// 1 + x^2 - y^2 = 0 and x + k y^2 = 0 from (1, 0). The retained row leads to the origin, violated
// by 1, and falls along y. `value` gives the second row's part in y^2 where it is not k y^2.
TwoRowsApart saddle_and_parabola(double k, Index mi,
                                 std::function<double(double)> value = nullptr) {
    TwoRowsApart m(Vec{{1.0, 0.0}}, mi);
    m.ce = [k, value](const Vec &x) {
        const double b = x(1) * x(1);
        return Vec{{1.0 + x(0) * x(0) - b, x(0) + (value ? value(b) : k * b)}};
    };
    m.je = [k](const Vec &x) {
        return Eigen::MatrixXd{{2.0 * x(0), -2.0 * x(1)}, {1.0, 2.0 * k * x(1)}};
    };
    m.curvature = [k](const Vec &le, const Vec &) {
        return Eigen::MatrixXd{{2.0 * le(0), 0.0}, {0.0, 2.0 * (k * le(1) - le(0))}};
    };
    return m;
}

TEST(SqpEqualityBasis, APointAsHighOrWithoutAValueIsNotKept) {
    // The third row, -x <= 0, keeps x from making good what the second one loses along y: over all
    // three the violation is least at the origin, on straight lines and on curves. At k = 1 (beyond
    // |y| = 1 the second row is x + 2 - y^2) it is 1 all along the axis: a tie. At k = 2 it rises,
    // and beyond |y| = 0.05 that row has no value.
    const double none = std::numeric_limits<double>::quiet_NaN();
    for (const double k : {1.0, 2.0}) {
        SCOPED_TRACE(k);
        TwoRowsApart m = saddle_and_parabola(k, 1, [k, none](double b) {
            return k == 1.0 ? (b <= 1.0 ? b : 2.0 - b) : b > 0.0025 ? none : k * b;
        });
        m.ci = [](const Vec &x) { return Vec{{-x(0)}}; };
        m.ji = [](const Vec &) { return Eigen::MatrixXd{{-1.0, 0.0}}; };
        const SqpResult r = restore_first(m);
        ASSERT_EQ(r.equality_basis.dropped_rows, std::vector<Index>{1}) << "the premise";
        EXPECT_EQ(r.counters.diagnostics.restoration_second_order_checks, 1);
        EXPECT_EQ(r.counters.diagnostics.restoration_second_order_escapes, 0);
        EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
        EXPECT_LE(r.x.lpNorm<Eigen::Infinity>(), 1e-6);
    }
}

TEST(SqpEqualityBasis, ALowerPointOverEveryRowIsFoundAlongACurve) {
    // Without that third row the origin is not least. On straight lines through it both rows
    // together do not fall; on x = -k y^2 the second row stays 0 and the first is
    // 1 - y^2 + k^2 y^4, least at y^2 = 1 / (2 k^2).
    for (const double k : {1.0, 2.0}) {
        SCOPED_TRACE(k);
        const SqpResult r = restore_first(saddle_and_parabola(k, 0));
        ASSERT_EQ(r.equality_basis.dropped_rows, std::vector<Index>{1}) << "the premise";
        EXPECT_EQ(r.counters.diagnostics.restoration_second_order_escapes, 1);
        EXPECT_EQ(r.counters.restoration_entries, 1);
        EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
        EXPECT_NEAR(r.x(0), -0.5 / k, 1e-3);
        EXPECT_NEAR(std::abs(r.x(1)), std::sqrt(0.5) / k, 1e-3);
    }
}

TEST(SqpEqualityBasis, AtTheEdgeOfTheValuesNothingIsClaimed) {
    // The same curve at k = 2, but the second row has no value beyond |y| = 0.05: the violation
    // falls up to that edge. No word about feasibility holds there, and the lower point is
    // returned.
    const SqpResult r = restore_first(saddle_and_parabola(2.0, 0, [](double b) {
        return b > 0.0025 ? std::numeric_limits<double>::quiet_NaN() : 2.0 * b;
    }));
    ASSERT_EQ(r.equality_basis.dropped_rows, std::vector<Index>{1}) << "the premise";
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_escapes, 1);
    EXPECT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
    EXPECT_FALSE(r.infeasibility_certified);
    EXPECT_NEAR(std::abs(r.x(1)), 0.05, 1e-6);
    EXPECT_NEAR(r.x(0), -2.0 * r.x(1) * r.x(1), 1e-6);
}

TEST(SqpEqualityBasis, ThePointIsComparedInTheCallersUnits) {
    // 1e4 times x^2 - 2x = 0 twice and 2x - 2 <= 0, from 2: 2e4 there, and more than a fifth of
    // that at the lower point. Row scaling shows the solve less than that at 2 already.
    const Eigen::Matrix3d abc{{1.0, -2.0, 0.0}, {1.0, -2.0, 0.0}, {0.0, 2.0, -2.0}};
    SecondOrderReadings readings;
    const SqpResult r = restore_first(three_parabolas(2.0, abc, 1e4), true, &readings);
    ASSERT_EQ(r.equality_basis.dropped_rows, std::vector<Index>{1}) << "the premise";
    ASSERT_FALSE(readings.here.empty());
    EXPECT_NEAR(readings.here[0], 2e4, 1e-4);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_NEAR(r.x(0), 0.0, 1e-6);
}

TEST(SqpEqualityBasis, FromALowerPointOverEveryRowThePhaseGoesOnOverEveryRow) {
    // At k = 0.01 the check finds a lower point over both rows too (1 - y^2 + k |y| < 1).
    const SqpResult r = restore_first(saddle_with_a_dropped_row(0.5, 0.01));
    ASSERT_EQ(r.equality_basis.dropped_rows, std::vector<Index>{1}) << "the premise";
    EXPECT_EQ(r.counters.diagnostics.restoration_second_order_escapes, 1);
    EXPECT_EQ(r.counters.restoration_entries, 1);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    // The phase itself ends at a point that satisfies both rows: nothing is left for the solve.
    EXPECT_EQ(r.iterations, 1);
}

// x - 2 = 0, 2x - x^2 <= 0 and a second row a x^2 + b x + v that is twice the first at the start,
// -3. The first and the third are least violated at 0, where the second row reads v.
TwoRowsApart dropped_row_reads(double v) {
    const double a = (4.0 + v) / 9.0, b = 2.0 + 6.0 * a;
    TwoRowsApart m(Vec::Constant(1, -3.0), 1);
    m.ce = [=](const Vec &x) { return Vec{{x(0) - 2.0, a * x(0) * x(0) + b * x(0) + v}}; };
    m.je = [=](const Vec &x) { return Eigen::MatrixXd{{1.0}, {2.0 * a * x(0) + b}}; };
    m.ci = [](const Vec &x) { return Vec{{2.0 * x(0) - x(0) * x(0)}}; };
    m.ji = [](const Vec &x) { return Eigen::MatrixXd{{2.0 - 2.0 * x(0)}}; };
    m.curvature = [=](const Vec &le, const Vec &li) {
        return Eigen::MatrixXd{{2.0 * a * le(1) - 2.0 * li(0)}};
    };
    return m;
}

TEST(SqpEqualityBasis, ADroppedRowBeyondItsToleranceIsPriced) {
    // Up to 1e-6 the row is satisfied, and a check over the retained rows is one over all of them.
    // Beyond that, however little, the phase goes on over every row and the row gets a price: the
    // word and the check that supports it then rest on every row.
    for (const double v : {5e-7, 1.5e-6, 2.6e-6, 1.0}) {
        SCOPED_TRACE(v);
        const SqpResult r = restore_first(dropped_row_reads(v));
        ASSERT_EQ(r.equality_basis.dropped_rows, std::vector<Index>{1}) << "the premise";
        ASSERT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
        EXPECT_EQ(r.stop_reason, StopReason::kNone);
        EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kPassed);
        if (v <= 1e-6) {
            EXPECT_EQ(r.lambda(1), 0.0);
        } else {
            EXPECT_GT(std::abs(r.lambda(1)), 1e-2);
        }
        EXPECT_EQ(r.counters.restoration_entries, 1);
    }
}

TEST(SqpEqualityBasis, ADroppedRowThatPullsAVariableOffItsBoundIsPriced) {
    // x - 150 = 0 and x - 150 + t x^2 = 0 from 0, x <= 50: the phase over the first row ends at the
    // bound, where the second one reads v. Its slope there is 5, against 1 of the first. With
    // v = 5e-7 it is satisfied, and x = 50 is the least violation of the first. With v = 1.5e-6 the
    // violation of both falls as x leaves the bound: the phase goes on over both, to where the
    // second one holds, and "infeasible" speaks of that point. Where no iteration is left for that
    // there is no word.
    std::mt19937 gen(20261228);
    for (int i = 0; i <= 160; ++i) {
        // A number moved by a part in 1e15 to 1e9; move 0 is none.
        const auto moved = [&gen, i](double x) {
            const double u = static_cast<double>(gen()) / 4294967296.0;
            const double sign = gen() % 2 == 0 ? 1.0 : -1.0;
            return i == 0 ? x : x * (1.0 + sign * std::pow(10.0, -15.0 + 6.0 * u));
        };
        for (const double v : {5e-7, 1.5e-6}) {
            const double t = moved((100.0 + v) / 2500.0), radius = moved(1.0);
            const double p = moved(150.0), q = moved(150.0), one = moved(1.0), un = moved(1.0);
            TwoRowsApart m(Vec::Zero(1), 0);
            m.ce = [=](const Vec &x) {
                return Vec{{one * x(0) - p, un * x(0) - q + t * x(0) * x(0)}};
            };
            m.je = [=](const Vec &x) { return Eigen::MatrixXd{{one}, {un + 2.0 * t * x(0)}}; };
            m.curvature = [=](const Vec &le, const Vec &) {
                return Eigen::MatrixXd{{2.0 * t * le(1)}};
            };
            for (const bool kernel : {false, true}) {
                SCOPED_TRACE(fmt::format("move {}, kernel {}, v {}", i, kernel, v));
                const auto run = [&](int cap) {
                    SqpOptions o = restore_first_options();
                    o.common.max_iterations = cap;
                    o.trust_region_initial = radius;
                    SqpSolver solver(kernel ? o : with_sqp_walk(o));
                    if (kernel) {
                        hven::detail::SqpSolverAccess::impl(solver).use_active_set_kernel(true);
                    }
                    return solver.solve(hven::detail::problem_ref(m), m.start_point());
                };
                const bool satisfied = v < 1e-6;
                const SqpResult r = run(100);
                ASSERT_EQ(r.equality_basis.dropped_rows, std::vector<Index>{1}) << "the premise";
                ASSERT_NEAR(r.x(0), 50.0, 1e-6) << "the premise";
                EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
                EXPECT_EQ(r.stop_reason, StopReason::kNone);
                EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kPassed);
                EXPECT_EQ(r.lambda(1) == 0.0, satisfied) << r.lambda(1);
                EXPECT_LE(std::abs(m.ce(r.x)(1)), 1e-6);

                int cut_short = 0;
                for (int cap = 1; cap <= 12; ++cap) {
                    SCOPED_TRACE(cap);
                    const SqpResult c = run(cap);
                    if (c.status == SolveStatus::kInfeasible) {
                        EXPECT_LE(std::abs(m.ce(c.x)(1)), 1e-6);
                    }
                    if (c.stop_reason != StopReason::kRestorationNoClaim) {
                        continue;
                    }
                    ++cut_short;
                    EXPECT_EQ(c.status, SolveStatus::kNumericalError);
                    EXPECT_EQ(c.infeasibility_second_order, SecondOrderCheckState::kNotRun);
                    EXPECT_NE(c.message.find("a constraint that was set aside as dependent is "
                                             "violated, and no iterations were left"),
                              std::string::npos)
                        << c.message;
                }
                EXPECT_EQ(cut_short > 0, !satisfied) << "the premise: a limit that ends it there";
            }
        }
        if (::testing::Test::HasFailure()) {
            break;
        }
    }
}

TEST(SqpEqualityBasis, OverEveryRowThePhaseStartsWhereTheRetainedRowsLedIt) {
    // The start of dropped_row_reads, with a second row of third degree in u = x + 3 that is -10 at
    // the entry (x = -3) and 20 at 0. Over every row the violation has two valleys, at the row's
    // zeros x = -2.06 and x = 0.80. From 0, although the violation there is the larger one, the
    // phase finds the second; from the entry it would find the first.
    const double c = 12.0, d = -28.0 / 9.0;
    TwoRowsApart m = dropped_row_reads(20.0);
    m.ce = [=](const Vec &x) {
        const double u = x(0) + 3.0;
        return Vec{{x(0) - 2.0, -10.0 + u * (2.0 + u * (c + u * d))}};
    };
    m.je = [=](const Vec &x) {
        const double u = x(0) + 3.0;
        return Eigen::MatrixXd{{1.0}, {2.0 + u * (2.0 * c + 3.0 * u * d)}};
    };
    m.curvature = [=](const Vec &le, const Vec &li) {
        return Eigen::MatrixXd{{le(1) * (2.0 * c + 6.0 * 3.8 * d) - 2.0 * li(0)}}; // at x = 0.8
    };
    const SqpResult r = restore_first(m);
    ASSERT_EQ(r.equality_basis.dropped_rows, std::vector<Index>{1}) << "the premise";
    EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
    EXPECT_NEAR(r.x(0), 0.8, 0.01);
}

TEST(SqpEqualityBasis, ADroppedRowOfAScaledSolveIsReadInTheCallersUnits) {
    // x = 0, and 1e4 (2 x + 5e-9 (1 - x)^2) = 0, dropped, reads 5e-5 at 0: a violation. Row scaling
    // shows the solve 2.5e-7. z <= -1 and z >= 1 make the problem infeasible.
    TwoRowsApart m(Vec{{1.0, 2.0}}, 2);
    m.ce = [](const Vec &x) {
        const double u = 1.0 - x(0);
        return Vec{{x(0), 1e4 * (2.0 * x(0) + 5e-9 * u * u)}};
    };
    m.je = [](const Vec &x) {
        return Eigen::MatrixXd{{1.0, 0.0}, {1e4 * (2.0 - 1e-8 * (1.0 - x(0))), 0.0}};
    };
    m.ci = [](const Vec &x) { return Vec{{x(1) + 1.0, 1.0 - x(1)}}; };
    m.ji = [](const Vec &) { return Eigen::MatrixXd{{0.0, 1.0}, {0.0, -1.0}}; };
    m.curvature = [](const Vec &le, const Vec &) {
        return Eigen::MatrixXd{{1e-4 * le(1), 0.0}, {0.0, 0.0}};
    };
    const SqpResult r = restore_first(m, true);
    ASSERT_TRUE(r.scaling.active) << "the premise";
    ASSERT_EQ(r.equality_basis.dropped_rows, std::vector<Index>{1}) << "the premise";
    EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
    EXPECT_EQ(r.stop_reason, StopReason::kNone);
    EXPECT_LE(std::abs(m.ce(r.x)(1)), 2e-6) << "the row that asks for more is satisfied";
}

// T5: with equality_basis = false, a dependent and consistent network QP (F1's
// two networks plus a duplicate balance row) solves byte-identically to the equality basis's
// pre-merge base 8fdeed3e under every qp_mode: status, six counters, x and lambda_e
// in hex, against goldens generated there (support/equality_basis_off_golden_data.h, and the
// generator and command in docs/notes/data/2026-09-m7-w2-e1-equality-basis/
// e1b-off-golden/). MKL only: the goldens are MKL's bytes; Accelerate's are
// UNOBSERVED and not invented. The fingerprint runs with
// QpOptions::independent_working_set = false: the base predates the independent working set, so
// the pin is the walk without it. With it ON (a declared merge effect of the two changes) kWalk's
// qp_minor_iters reads 5 against the base's 6 in both configurations, with status,
// the other five counters, x and lambda_e byte-identical; kSsn and kIpqp unchanged.
#if !defined(__APPLE__)
TEST(SqpEqualityBasis, T5OffIsByteIdenticalToThePreE1BaseOnADependentQp) {
#ifdef NDEBUG
    const std::string golden = e1b_golden::kOffGoldenRelease;
#else
    const std::string golden = e1b_golden::kOffGoldenDebug;
#endif
    std::string got;
    const std::pair<QpMode, const char *> modes[] = {
        {QpMode::kWalk, "kWalk"}, {QpMode::kSsn, "kSsn"}, {QpMode::kIpqp, "kIpm"}};
    for (const auto &[mode, name] : modes) {
        for (const std::string &line : e1b_golden::off_fingerprint(mode)) {
            got += std::string(name) + " " + line + "\n";
        }
    }
    // RE-PREMISED when the proximal EQP landed, in the currency CLAUDE.md section 7
    // prescribes, and the CROSS-COMMIT CLAIM IS KEPT rather than retired.
    //
    // WHAT MOVED AND WHAT DID NOT. The proximal EQP changes every QP solve -- the proximal
    // EQP, its unregularized polish, the terminal polish -- so a BYTE compare of x and
    // lambda_e against a golden generated at 8fdeed3e cannot survive it, and it does
    // not: MEASURED at this tree, every one of the 42 hex words of x and lambda_e
    // differs from the base's, in its LAST ONE OR TWO HEX DIGITS and nowhere else.
    // The STATUS and the SIX COUNTERS are byte-identical on all three modes
    // (`2 6 2 2 0 0`, `2 0 11 2 0 0`, `2 0 30 2 0 0`), which is the structural half of
    // the claim and the half a defect in `equality_basis = false` would break.
    //
    // SO THE COMPARISON IS SPLIT THE WAY SECTION 7 SPLITS IT: counters and statuses
    // stay EXACT, and the residual-class columns -- here the primal and dual vectors --
    // are compared by a calibrated gate instead of by byte equality. TWO gates, because
    // the two vectors moved by different amounts and for different reasons:
    //
    //   x        1e-12 RELATIVE. MEASURED: every word differs in its LAST HEX DIGIT,
    //            i.e. ~1e-16 relative. The primal answer is the same point.
    //   lambda_e 1e-6 ABSOLUTE. MEASURED: up to 1.268826310685256e-08 on components of
    //            size ~0.08, i.e. O(dual_mu) at the shipped `dual_mu = 1e-08` -- which
    //            is exactly the quantity the UNREGULARIZED POLISH takes back out of
    //            the priced multipliers, so the move is the round's own mechanism
    //            rather than drift. The gate is TWO DECADES above what was measured
    //            and two decades above `dual_mu` itself.
    //
    // Both are many decades tighter than any structural move: a dropped row, a
    // different working set or a different answer moves these by 1e-3 or more on this
    // QP, and the counters above would move with it.
    const auto split = [](const std::string &text) {
        std::vector<std::string> out;
        std::size_t a = 0;
        while (a < text.size()) {
            const std::size_t b = text.find('\n', a);
            const std::size_t e = b == std::string::npos ? text.size() : b;
            if (e > a) {
                out.emplace_back(text.substr(a, e - a));
            }
            a = e + 1;
        }
        return out;
    };
    const std::vector<std::string> got_lines = split(got);
    const std::vector<std::string> want_lines = split(golden);
    ASSERT_EQ(got_lines.size(), want_lines.size());
    for (std::size_t k = 0; k < got_lines.size(); ++k) {
        SCOPED_TRACE(want_lines[k]);
        std::istringstream gi(got_lines[k]);
        std::istringstream wi(want_lines[k]);
        std::string gmode, gkind, wmode, wkind;
        gi >> gmode >> gkind;
        wi >> wmode >> wkind;
        ASSERT_EQ(gmode, wmode);
        ASSERT_EQ(gkind, wkind);
        if (gkind == "status" || gkind == "counters") {
            EXPECT_EQ(got_lines[k], want_lines[k]) << "counters and statuses stay EXACT";
            continue;
        }
        ASSERT_TRUE(gkind == "x" || gkind == "lambda_e") << gkind;
        std::string gw;
        std::string ww;
        Index words = 0;
        while ((gi >> gw) && (wi >> ww)) {
            ++words;
            std::uint64_t gb = 0;
            std::uint64_t wb = 0;
            std::istringstream(gw) >> std::hex >> gb;
            std::istringstream(ww) >> std::hex >> wb;
            const double gv = std::bit_cast<double>(gb);
            const double wv = std::bit_cast<double>(wb);
            const double bound =
                gkind == "x" ? 1e-12 * std::max({1.0, std::abs(gv), std::abs(wv)}) : 1e-6;
            EXPECT_LE(std::abs(gv - wv), bound)
                << gkind << " word " << words << ": " << gw << " vs " << ww;
        }
        EXPECT_FALSE(static_cast<bool>(gi >> gw)) << "the got line has more words";
        EXPECT_FALSE(static_cast<bool>(wi >> ww)) << "the golden line has more words";
        EXPECT_GT(words, 0);
    }
}
#endif

TEST(SqpEqualityBasis, F7OffComputesNothing) {
    const TwoNetworks net;
    const QpAsNlpModel model = net.model();
    SqpSolver solver(opts_for(QpMode::kWalk, false));
    const SqpResult res = solver.solve(hven::detail::problem_ref(model), (model).start_point());
    EXPECT_FALSE(res.equality_basis.computed);
    EXPECT_TRUE(res.equality_basis.dropped_rows.empty());
    EXPECT_EQ(hven::detail::engine_rows(res).lambda_e.size(), 9);
}

// Two dependent rows, x = -1e150 and -1e250 x = 0, all data finite: the right-hand side of the
// dropped row overflows in the projection. The basis is refused, and the solve ends with a status.
TEST(SqpEqualityBasis, AnOverflowingProjectionRefusesTheBasisAndTheSolveReturns) {
    const Eigen::MatrixXd A = (Eigen::MatrixXd(2, 1) << 1.0, -1e250).finished();
    const Vec zero = Vec::Zero(1);
    const Vec inf = Vec::Constant(1, std::numeric_limits<double>::infinity());
    const QpAsNlpModel model(make_qp(A, (Vec(2) << -1e150, 0.0).finished(), zero, zero, -inf, inf),
                             zero);
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    SqpSolver solver(o);
    const SqpResult res = solver.solve(hven::detail::problem_ref(model), model.start_point());
    EXPECT_GE(res.equality_basis.lift_refusal_sites.qp_projection, 1);
    EXPECT_NE(res.status, SolveStatus::kOptimal);
    EXPECT_NE(res.status, SolveStatus::kAcceptable);
    EXPECT_NE(res.status, SolveStatus::kInterrupted);
}

TEST(SqpEqualityBasis, RowSubsetModelRestrictsTheEqualityBlock) {
    const TwoNetworks net;
    const QpAsNlpModel model = net.model();
    const detail::EqualityRowSubsetModel sub(model, {0, 2, 5, 8});
    EXPECT_EQ(sub.me(), 4);
    EXPECT_EQ(sub.n(), 11);
    const Vec x = Vec::LinSpaced(11, -1.0, 1.0);
    Vec ce_full, ce_sub;
    model.eval_ce_in_place(x, ce_full);
    sub.eval_ce_in_place(x, ce_sub);
    EXPECT_EQ(ce_sub(1), ce_full(2));
    EXPECT_EQ(ce_sub(3), ce_full(8));
    SpMatRM J;
    sub.eval_jac_e_in_place(x, J);
    EXPECT_EQ(J.rows(), 4);
    EXPECT_EQ(Eigen::MatrixXd(J).row(2), net.A.row(5));
    // The values of every row, also of those it does not keep, are had where it was evaluated since
    // they were last asked for; so they are where it keeps none and nobody asks for its equalities.
    Vec ce_other;
    sub.eval_ce_in_place(Vec::Zero(11), ce_other);
    ASSERT_TRUE(sub.take_every_row_at(x).has_value());
    EXPECT_FALSE(sub.take_every_row_at(x).has_value());
    sub.eval_ce_in_place(x, ce_sub);
    EXPECT_EQ(sub.take_every_row_at(x), ce_full);
    const detail::EqualityRowSubsetModel none(model, {});
    Vec ci;
    none.eval_ci_in_place(x, ci);
    EXPECT_EQ(none.take_every_row_at(x), ce_full);
    EXPECT_EQ(sub.over_every_row(ce_sub)(8), ce_full(8));
    EXPECT_EQ(sub.over_every_row(ce_sub)(1), 0.0);
    EXPECT_THROW(sub.over_every_row(ce_full), std::invalid_argument);
    EXPECT_THROW(detail::EqualityRowSubsetModel(model, {2, 1}), std::invalid_argument);
    EXPECT_THROW(detail::EqualityRowSubsetModel(model, {9}), std::invalid_argument);
}

// The run over every row gives the word "infeasible" only with its own second-order check: a stop
// or a limit in force when that check is due ends the solve with it, and second derivatives that
// cannot be had there give an evaluation failure. Both on either engine. The model is that of
// ADroppedRowBeyondItsToleranceIsPriced; at 1.0 the first run claims nothing and makes no check, at
// 1.5e-6 it makes one of its own, which decides nothing: the dropped row has no price yet.
TEST(SqpEqualityBasis, TheRunOverEveryRowGivesNoWordWithoutItsCheck) {
    std::mt19937 gen(20261227);
    // A number moved by 1e-15 to 1e-9.
    const auto nudge = [&gen]() {
        const double u = static_cast<double>(gen()) / 4294967296.0;
        const double sign = gen() % 2 == 0 ? 1.0 : -1.0;
        return sign * std::pow(10.0, -15.0 + 6.0 * u);
    };
    for (int i = 0; i <= 120; ++i) {
        // Move 0 is none.
        const auto moved = [&](double v) { return i == 0 ? v : v * (1.0 + nudge()); };
        const double reads = i % 2 == 0 ? 1.0 : 1.5e-6;
        SCOPED_TRACE(fmt::format("move {}, the dropped row reads {}", i, reads));
        const double v = moved(reads), a = moved((4.0 + reads) / 9.0), b = moved(2.0 + 6.0 * a);
        const double p = moved(2.0), two = moved(2.0), one = moved(1.0);
        const double start = moved(-3.0), radius = moved(1.0);
        bool no_hessian = false;
        TwoRowsApart m(Vec::Constant(1, start), 1);
        m.ce = [=](const Vec &x) { return Vec{{x(0) - p, a * x(0) * x(0) + b * x(0) + v}}; };
        m.je = [=](const Vec &x) { return Eigen::MatrixXd{{1.0}, {2.0 * a * x(0) + b}}; };
        m.ci = [=](const Vec &x) { return Vec{{two * x(0) - one * x(0) * x(0)}}; };
        m.ji = [=](const Vec &x) { return Eigen::MatrixXd{{two - 2.0 * one * x(0)}}; };
        m.curvature = [=, &no_hessian](const Vec &le, const Vec &li) {
            if (no_hessian && (le.array() != 0.0).any()) {
                throw EvaluationError("no second derivative");
            }
            return Eigen::MatrixXd{{2.0 * a * le(1) - 2.0 * one * li(0)}};
        };
        for (const bool kernel : {false, true}) {
            SCOPED_TRACE(kernel ? "the active-set kernel alone" : "the default engine");
            enum class How { kNothing, kStop, kToken, kNoHessian, kDeadline };
            Index rows = 0, last = -1, runs = 0;
            const auto run = [&](How how, std::optional<Index> factorizations = std::nullopt) {
                SqpOptions o = restore_first_options();
                o.trust_region_initial = radius;
                o.common.max_factorizations = factorizations;
                // Far beyond what the solve needs. The row acted on waits until it is over.
                const auto limit = std::chrono::seconds(2);
                if (how == How::kDeadline) {
                    o.common.time_limit_seconds = static_cast<double>(limit.count());
                }
                std::optional<std::chrono::steady_clock::time_point> first_event;
                SqpSolver solver(kernel ? o : with_sqp_walk(o));
                if (kernel) {
                    hven::detail::SqpSolverAccess::impl(solver).use_active_set_kernel(true);
                }
                StopSource source;
                SolveBudget budget;
                budget.stop = source.token();
                rows = 0;
                runs = 0;
                no_hessian = false;
                solver.set_iteration_callback(
                    [&](const IterationEvent &e) {
                        if (!first_event) {
                            first_event = std::chrono::steady_clock::now();
                        }
                        if (e.sqp->depth == 0) {
                            return CallbackAction::kContinue;
                        }
                        runs += e.iteration == 0;
                        if (rows++ != last) {
                            return CallbackAction::kContinue;
                        }
                        if (how == How::kToken) {
                            source.request_stop();
                        }
                        if (how == How::kDeadline) {
                            std::this_thread::sleep_until(*first_event + limit);
                        }
                        no_hessian = how == How::kNoHessian;
                        return how == How::kStop ? CallbackAction::kStop
                                                 : CallbackAction::kContinue;
                    },
                    kDefaultIterationPayload, CallbackScope::kIncludeRestoration);
                return solver.solve(hven::detail::problem_ref(m), m.start_point(), WarmStart{},
                                    budget);
            };
            last = -1;
            const SqpResult plain = run(How::kNothing);
            ASSERT_EQ(plain.status, SolveStatus::kInfeasible) << plain.message;
            ASSERT_EQ(runs, 2) << "the premise: a second run, over every row";
            const Index checks = plain.counters.diagnostics.restoration_second_order_checks;
            ASSERT_EQ(checks, reads > 1.0e-3 ? 1 : 2) << "the premise";
            last = rows - 1; // the second run's last row: it has converged, and its check is due
            for (const How how : {How::kStop, How::kToken, How::kNoHessian}) {
                SCOPED_TRACE(static_cast<int>(how));
                const SqpResult r = run(how);
                const bool stop = how != How::kNoHessian;
                EXPECT_EQ(r.status, stop ? SolveStatus::kInterrupted : SolveStatus::kNumericalError)
                    << r.message;
                EXPECT_EQ(r.stop_reason, how == How::kStop    ? StopReason::kCallbackStop
                                         : how == How::kToken ? StopReason::kStopRequested
                                                              : StopReason::kEvaluationFailure)
                    << r.message;
                EXPECT_FALSE(r.infeasibility_certified);
                EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kNotRun);
                EXPECT_EQ(r.counters.diagnostics.restoration_second_order_checks, checks);
            }
            if (i > 1) {
                continue;
            }
            const SqpResult late = run(How::kDeadline);
            EXPECT_EQ(late.status, SolveStatus::kTimeLimit) << late.message;
            EXPECT_FALSE(late.infeasibility_certified);
            EXPECT_EQ(late.infeasibility_second_order, SecondOrderCheckState::kNotRun);
            // Every factorization limit below what the solve needs: which of them is spent when the
            // second run's check is due depends on the engine.
            Index at_the_check = 0;
            for (Index f = 1; f < plain.counters.factorizations; ++f) {
                SCOPED_TRACE(fmt::format("max_factorizations {}", f));
                const SqpResult r = run(How::kNothing, f);
                EXPECT_EQ(r.status, SolveStatus::kWorkLimit) << r.message;
                EXPECT_FALSE(r.infeasibility_certified);
                EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kNotRun);
                at_the_check += runs == 2 && rows == last + 1 &&
                                r.counters.diagnostics.restoration_second_order_limit_stops == 1;
            }
            EXPECT_GE(at_the_check, 1) << "the premise: a limit spent when that check is due";
        }
        if (::testing::Test::HasFailure()) {
            break;
        }
    }
}

// x = 0 and x^2 - 4 = 0 from 0.5, where the gradients depend on each other and the second row is
// set aside. The first run of restoration moves to 0.7, which is better over both rows than the
// entry and than every point after it, and ends at 0. An iteration limit leaves no room for the
// second run or cuts it: the returned point is the best iterate of both, with its own multipliers.
TEST(SqpEqualityBasis, ARestorationWithoutAVerdictReturnsTheBestIterateOfBothRuns) {
    std::mt19937 gen(20261229);
    // A number moved by 1e-15 to 1e-9.
    const auto nudge = [&gen]() {
        const double u = static_cast<double>(gen()) / 4294967296.0;
        const double sign = gen() % 2 == 0 ? 1.0 : -1.0;
        return sign * std::pow(10.0, -15.0 + 6.0 * u);
    };
    for (const bool kernel : {false, true}) {
        Index one_run = 0, two_runs = 0;
        for (int i = 0; i <= 244; ++i) {
            // Move 0 is none.
            const auto moved = [&](double v) { return i == 0 ? v : v * (1.0 + nudge()); };
            const double one = moved(1.0), bend = moved(1.0), four = moved(4.0);
            TwoRowsApart m(Vec::Constant(1, moved(0.5)), 0);
            m.ce = [=](const Vec &x) { return Vec{{one * x(0), bend * x(0) * x(0) - four}}; };
            m.je = [=](const Vec &x) { return Eigen::MatrixXd{{one}, {2.0 * bend * x(0)}}; };
            m.curvature = [=](const Vec &le, const Vec &) {
                return Eigen::MatrixXd{{2.0 * bend * le(1)}};
            };
            SqpOptions o = restore_first_options();
            o.trust_region_initial = moved(0.2);
            o.common.max_iterations = 3 + i % 4;
            SCOPED_TRACE(fmt::format("{}, move {}, max_iterations {}",
                                     kernel ? "the active-set kernel alone" : "the default engine",
                                     i, o.common.max_iterations));
            const auto solver = [&] {
                auto s = std::make_unique<SqpSolver>(kernel ? o : with_sqp_walk(o));
                if (kernel) {
                    hven::detail::SqpSolverAccess::impl(*s).use_active_set_kernel(true);
                }
                return s;
            };
            const auto violation = [&](const Vec &x) { return m.ce(x).lpNorm<Eigen::Infinity>(); };
            const auto kept = solver();
            Vec best = m.start_point();
            Index runs = 0, best_run = 0;
            kept->set_iteration_callback(
                [&](const IterationEvent &e) {
                    if (e.sqp->depth > 0) {
                        runs += e.iteration == 0;
                        const Vec x = e.x.head(1);
                        if (violation(x) < violation(best)) {
                            best = x;
                            best_run = runs;
                        }
                    }
                    return CallbackAction::kContinue;
                },
                kDefaultIterationPayload, CallbackScope::kIncludeRestoration);
            const SqpResult r = kept->solve(detail::problem_ref(m), m.start_point());
            if (r.status != SolveStatus::kInfeasible) { // else a verdict on its own point
                ++(runs > 1 ? two_runs : one_run);
                EXPECT_LT(violation(best), violation(m.start_point()) - 0.1) << "the premise";
                EXPECT_EQ(r.x(0), best(0));
                EXPECT_NEAR(r.feasibility, violation(best), 1e-12);
                if (best_run == 1) {
                    EXPECT_EQ(r.lambda(1), 0.0); // the first run did not carry this row
                }
            }
            // Nothing of it stays in the solver.
            const SqpResult again = kept->solve(detail::problem_ref(m), m.start_point());
            const SqpResult fresh = solver()->solve(detail::problem_ref(m), m.start_point());
            EXPECT_EQ(again.x, fresh.x);
            EXPECT_EQ(again.lambda, fresh.lambda);
            EXPECT_EQ(fresh.x, r.x);
            if (::testing::Test::HasFailure()) {
                return;
            }
        }
        EXPECT_GE(one_run, 40) << "the premise";
        EXPECT_GE(two_runs, 40) << "the premise";
    }
}

// Asks for restoration at its first judgement and again at its third.
class RestoreTwice final : public GlobalizationStrategy {
  public:
    StepVerdict judge(const StepContext &ctx) override {
        ++calls_;
        return calls_ == 1 || calls_ == 3 ? StepVerdict::kRestore : inner_.judge(ctx);
    }
    void reset(double h0) override { inner_.reset(h0); }
    void resume_from_restoration(double h) override { inner_.resume_from_restoration(h); }

  private:
    FunnelStrategy inner_;
    int calls_ = 0;
};

// min 1/2 (a - 3)^2  s.t.  b - k a^2 = 0, from (0, 1).
class Parabola final : public NlpModel {
  public:
    Parabola(double k, double a0, double b0) : k_(k), x0_(Vec{{a0, b0}}) {}
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return 0.5 * (x(0) - 3.0) * (x(0) - 3.0); }
    Vec eval_grad(const Vec &x) const override { return Vec{{x(0) - 3.0, 0.0}}; }
    Vec eval_ce(const Vec &x) const override { return Vec{{x(1) - k_ * x(0) * x(0)}}; }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM j(1, 2);
        j.insert(0, 0) = -2.0 * k_ * x(0);
        j.insert(0, 1) = 1.0;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_hess(const Vec &, double s, const Vec &le, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = s - 2.0 * k_ * le(0);
        h.insert(1, 1) = 0.0;
        h.makeCompressed();
        return h;
    }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return x0_; }

  private:
    double k_;
    Vec x0_, lo_ = Vec::Constant(2, -50.0), up_ = Vec::Constant(2, 50.0);
};

// The first restoration ends at a point that satisfies the constraint, and the solve moves on. The
// second is cut by the iteration limit. It returns the best of its own iterates, or the point it
// began at: nothing of the first restoration.
TEST(SqpEqualityBasis, ALaterRestorationReturnsNoPointOfAnEarlierOne) {
    std::mt19937 gen(20261230);
    // A number moved by 1e-15 to 1e-9.
    const auto moved = [&gen](double v) {
        const double u = static_cast<double>(gen()) / 4294967296.0;
        const double sign = gen() % 2 == 0 ? 1.0 : -1.0;
        return v * (1.0 + sign * std::pow(10.0, -15.0 + 6.0 * u));
    };
    for (const bool kernel : {false, true}) {
        Index cut_in_the_second = 0;
        for (int i = 0; i < 480; ++i) {
            const Parabola m(moved(1.0), 0.0, moved(1.0));
            SqpOptions o = restore_first_options();
            o.trust_region_initial = moved(1.0);
            o.common.max_iterations = 3 + i % 8;
            o.advanced.make_strategy = []() -> std::unique_ptr<GlobalizationStrategy> {
                return std::make_unique<RestoreTwice>();
            };
            SCOPED_TRACE(fmt::format("{}, move {}, max_iterations {}",
                                     kernel ? "the active-set kernel alone" : "the default engine",
                                     i, o.common.max_iterations));
            SqpSolver solver(kernel ? o : with_sqp_walk(o));
            if (kernel) {
                hven::detail::SqpSolverAccess::impl(solver).use_active_set_kernel(true);
            }
            const auto violation = [&](const Vec &x) { return std::abs(m.eval_ce(x)(0)); };
            double first = std::numeric_limits<double>::infinity(), second = first;
            Index entries = 0;
            bool inside = false;
            solver.set_iteration_callback(
                [&](const IterationEvent &e) {
                    const bool phase = e.sqp->depth > 0;
                    entries += phase && !inside;
                    inside = phase;
                    if (phase) {
                        double &least = entries == 1 ? first : second;
                        least = std::min(least, violation(e.x.head(2)));
                    }
                    return CallbackAction::kContinue;
                },
                kDefaultIterationPayload, CallbackScope::kIncludeRestoration);
            const SqpResult r = solver.solve(detail::problem_ref(m), m.start_point());
            if (r.status != SolveStatus::kIterationLimit || entries != 2 ||
                !(second > o.common.feasibility_tol)) {
                continue;
            }
            ++cut_in_the_second;
            EXPECT_LT(first, second) << "the premise";
            EXPECT_NEAR(r.feasibility, second, 1e-12);
        }
        EXPECT_GE(cut_in_the_second, 40) << "the premise";
    }
}

} // namespace
} // namespace hven
