// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_qp_walk_rows.cpp -- walk-rows: THE ROW-SCALED DUAL REGULARIZATION, ON DEMAND, and THE
// MANDATORY-ROW INVARIANT (walk_engine.h section 5; kkt_assembly.h; docs/notes/
// 2026-12-walk-row-feasibility.md).
//
// Seven walk solves the SQP driver dumped (the library's D4QP writer, docs/qp-dump-format.md; the
// walk-diag scratch round of 2026-12-04 at m8 1e8034590) on which the m8 walk ended kNumericalError
// or kIterationLimit on a QP an external oracle (IPOPT, run outside the repository on the
// effective QP, the trust region folded into the box) solved. On each, the walk's EQP answer
// landed OFF its own working rows: the uniform dual regularization does not resolve a constraint
// direction whose own scale s_i sits below dual_mu, and the one mu-free refinement step contracts
// that error by mu / (mu + s_i) ~ 1, so the step left the rows by the full motion along the
// unresolved direction:
//   ALLINITC sqp-qn m22  n = 4: the row -5.7e-6 x0 + 2 x1 = 0 with x1 pinned holds x0 at 1.4e-6;
//                        the answer walked x0 to the trust-region bound -0.5, 2.9e-6 off the row,
//                        and the dependent-blocker dead end ended the solve (oracle 4.0113e-5).
//   SPANHYD sqp-qn m0    H = 8.6e7 I, lambda ~ 2e7: 0.28 off (oracle -4.8350767e7).
//   STEENBRB sqp-qn m60  6e-7 off and 8e-8 outside the box; the certificate bound refusal
//                        (oracle -8.4548394e5).
//   MSS2 sqp-qn m5       n = 759, 704 equality rows, sigma_min 8e-5, ||H|| 3e5: 2.4e-5 off the
//                        rows after the first step; the row-half refusal (oracle 868.25336).
//   SPANHYD default m2 rung 6   4.5e-3 off; the dead end (oracle -3.7040427e8).
//   YORKNET default m7 / m8     numerically rank-deficient faces (20 and 26 dependent members).
//
// A row the iterate MEETS that the answer LEAVES joins the solve's row-scaled set and the pass is
// solved again (walk_engine.h section 5). On the first three that is the whole story: each ends
// kOptimal at the oracle's objective on its rows, and the rescale having fired is the evidence
// that the uniform answer left a row the iterate held (the leak these dumps recorded) -- no seam
// is needed to reproduce it. The other four start OFF the rows they leak (MSS2: x0 = 0 against
// Ae x = be) or sit on rank-deficient faces; rows being REACHED never join the set (rescaling them
// cost ACOPR118's homotopy, the note's section 6), so those stay unsolved, and what is asserted
// there is the portable contract: never kInfeasible, never kOptimal off the rows or away from the
// oracle's objective.
// MINORS AND FACTORIZATIONS ARE PRINTED, NEVER ASSERTED. A status, a rescale count and a leak
// count are routes (route_reference.h): pinned on the reference build, recorded elsewhere, where
// the portable contract is asserted.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include <gtest/gtest.h>

#include <hven/detail/qp/walk/walk_engine.h>

#include "qp/support/qp_dump.h"
#include "support/route_reference.h"

using namespace hven;
using namespace hven::detail;
using hven::Index;
using hven::test_support::QpDump;

namespace {

struct Solved {
    QpDump d;
    QpSolution s;
    double f = 0.0;
    hven::test_support::QpDumpKkt kkt;
};

Solved solve_fixture(const char *file, QpWorkingSetAlgebra alg, bool independent = true) {
    Solved r;
    r.d = hven::test_support::load_qp_dump(std::string(HVEN_QP_E2D4_FIXTURES) + "/" + file);
    QpOptions o = r.d.opts;
    o.working_set_algebra = alg;
    EXPECT_TRUE(o.independent_working_set) << file;
    o.independent_working_set = independent;
    r.s = hven::test_support::solve_qp_dump(r.d, o);
    r.f = hven::test_support::qp_dump_objective(r.d, r.s.x);
    r.kkt = hven::test_support::qp_dump_kkt(r.d, r.s);
    std::printf("[ walkrows ] %s %s independent=%d status=%d minors=%ld facts=%ld f=%.12g eq=%.2e "
                "box=%.2e scaled_rows=%ld rescale_solves=%ld row_leaks=%ld row_leaks_abs=%ld\n",
                file, alg == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize",
                independent ? 1 : 0, static_cast<int>(r.s.status),
                static_cast<long>(r.s.counters.minor_iters),
                static_cast<long>(r.s.counters.factorizations), r.f, r.kkt.eq, r.kkt.box,
                static_cast<long>(r.s.counters.dual_mu_scaled_rows),
                static_cast<long>(r.s.counters.dual_mu_rescale_solves),
                static_cast<long>(r.s.counters.row_leaks),
                static_cast<long>(r.s.counters.row_leaks_abs));
    return r;
}

// The rows' contract at the answer: every equality row within row_tolerance's footprint cap,
// kInfeasibilityAbsorbTol * max(1, |b|, ||a||_1 ||x||_inf), and the box within feas_tol * the
// same scale -- what the walk's own classification reads as met.
void expect_on_rows(const Solved &r) {
    const QpProblem &qp = r.d.qp;
    const double xmag = r.s.x.lpNorm<Eigen::Infinity>();
    for (Index j = 0; j < qp.me(); ++j) {
        const double scale =
            std::max({1.0, std::abs(qp.be(j)), qp.Ae.row(j).cwiseAbs().sum() * xmag});
        EXPECT_LE(std::abs(qp.Ae.row(j).dot(r.s.x) - qp.be(j)), kInfeasibilityAbsorbTol * scale)
            << "equality row " << j;
    }
    EXPECT_LE(r.kkt.box, r.d.opts.feasibility_tol * std::max(1.0, xmag));
}

struct Fixture {
    const char *file;
    double f_oracle; // IPOPT on the effective QP (walk-diag replays/*/oracle.txt)
    double f_tol;    // |f - f_oracle| allowed
};

// THE PORTABLE CONTRACT on a QP the oracle solved: never kInfeasible, and a kOptimal answer is on
// its rows at the oracle's objective (no false optimum).
void expect_contract(const Fixture &fx, const Solved &r) {
    EXPECT_NE(r.s.status, QpStatus::kInfeasible) << "a QP the oracle solved is never infeasible";
    if (r.s.status == QpStatus::kOptimal) {
        expect_on_rows(r);
        EXPECT_NEAR(r.f, fx.f_oracle, fx.f_tol) << "a kOptimal answer is the oracle's";
    }
}

// The rescale fires (the uniform answer left a row the iterate met: the dump's leak) and the walk
// ends kOptimal at the oracle's objective, on its rows.
void expect_rescaled_optimum(const Fixture &fx, QpWorkingSetAlgebra alg) {
    const Solved r = solve_fixture(fx.file, alg);
    expect_contract(fx, r);
#if HVEN_TEST_ROUTE_REFERENCE
    ASSERT_EQ(r.s.status, QpStatus::kOptimal);
    EXPECT_GE(r.s.counters.dual_mu_scaled_rows, 1) << "the uniform answer left a row it held";
    EXPECT_GE(r.s.counters.dual_mu_rescale_solves, 1);
    EXPECT_LE(r.s.counters.dual_mu_rescale_solves, r.s.counters.dual_mu_scaled_rows)
        << "a re-solve only when the set grows";
#else
    hven::test_support::record_off_reference_route(
        std::string("walkrows_") + fx.file,
        "status=" + std::to_string(static_cast<int>(r.s.status)) +
            " scaled_rows=" + std::to_string(r.s.counters.dual_mu_scaled_rows) +
            " row_leaks=" + std::to_string(r.s.counters.row_leaks));
#endif
    if (r.s.status == QpStatus::kOptimal) {
        EXPECT_LE(r.kkt.stationarity_beyond_rounding, 1e-6);
    }
}

constexpr Fixture kAllinitc{"WR_ALLINITC_qn_m22.txt", 4.011308340641e-05, 1e-7};
constexpr Fixture kMss2{"WR_MSS2_qn_m5.txt", 8.682533555335e+02, 1e-5 * 8.682533555335e+02};
constexpr Fixture kSpanhydQn{"WR_SPANHYD_qn_m0.txt", -4.835076701659e+07,
                             1e-8 * 4.835076701659e+07};
constexpr Fixture kSteenbrbQn{"WR_STEENBRB_qn_m60.txt", -8.454839372509e+05,
                              1e-8 * 8.454839372509e+05};
constexpr Fixture kSpanhydRung{"WR_SPANHYD_def_m2_rung6.txt", -3.704042658571e+08,
                               1e-8 * 3.704042658571e+08};
constexpr Fixture kYorknetM7{"WR_YORKNET_def_m7.txt", -8.723625e+01, 1e-5 * 8.723625e+01};
constexpr Fixture kYorknetM8{"WR_YORKNET_def_m8.txt", -2.727129e+02, 1e-5 * 2.727129e+02};

constexpr auto kBorder = QpWorkingSetAlgebra::kSchurBorder;

} // namespace

TEST(QpWalkRows, AllinitcQnLeftRowIsRescaledAndOptimal) {
    expect_rescaled_optimum(kAllinitc, kBorder);
}
TEST(QpWalkRows, AllinitcQnRefactorizeAlgebra) {
    expect_rescaled_optimum(kAllinitc, QpWorkingSetAlgebra::kRefactorize);
}
TEST(QpWalkRows, SpanhydQnLeftRowsAreRescaledAndOptimal) {
    expect_rescaled_optimum(kSpanhydQn, kBorder);
}
TEST(QpWalkRows, SteenbrbQnLeftRowsAreRescaledAndOptimal) {
    expect_rescaled_optimum(kSteenbrbQn, kBorder);
}

// The option-off walk is the declared control arm: it never rescales, on a QP whose independent
// walk does.
TEST(QpWalkRows, TheOptionOffWalkNeverRescales) {
    const Solved r = solve_fixture(kAllinitc.file, kBorder, /*independent=*/false);
    EXPECT_EQ(r.s.counters.dual_mu_scaled_rows, 0);
    EXPECT_EQ(r.s.counters.dual_mu_rescale_solves, 0);
    EXPECT_NE(r.s.status, QpStatus::kInfeasible);
}

// Rows being REACHED (a start off them) or a rank-deficient face: unsolved here, and never wrong
// about it.
TEST(QpWalkRows, ReachedRowsAndRankDeficientFacesKeepTheContract) {
    for (const Fixture &fx : {kMss2, kSpanhydRung, kYorknetM7, kYorknetM8}) {
        expect_contract(fx, solve_fixture(fx.file, kBorder));
    }
}

// The invariant counter on a QP the walk solves on its rows from a point on them: nothing leaks,
// and nothing is rescaled.
TEST(QpWalkRows, TheInvariantCountsNothingOnAWellPosedFace) {
    QpProblem qp;
    qp.H.resize(2, 2);
    qp.H.insert(0, 0) = 2.0;
    qp.H.insert(1, 1) = 2.0;
    qp.g = Vec::Zero(2);
    qp.g << -2.0, -5.0;
    qp.Ae.resize(1, 2);
    qp.Ae.insert(0, 0) = 1.0;
    qp.Ae.insert(0, 1) = 1.0;
    qp.be = Vec::Ones(1);
    qp.Ai.resize(0, 2);
    qp.bi = Vec::Zero(0);
    qp.lower = Vec::Constant(2, 0.0);
    qp.upper = Vec::Constant(2, 10.0);
    const QpEngine engine(QpOptions{}, 1, hven::linear::DensePolicy::kNever);
    const QpSolution s = engine.solve(qp, QpSolveOverrides{});
    ASSERT_EQ(s.status, QpStatus::kOptimal);
    EXPECT_EQ(s.counters.row_leaks, 0);
    EXPECT_EQ(s.counters.row_leaks_abs, 0);
    EXPECT_EQ(s.counters.dual_mu_scaled_rows, 0) << "a resolved face is never rescaled";
    EXPECT_EQ(s.counters.dual_mu_rescale_solves, 0);
    EXPECT_NEAR(s.x(0) + s.x(1), 1.0, 1e-12);
}
