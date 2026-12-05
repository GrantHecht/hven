// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_qp_row_guard.cpp -- walk-rows: THE ROW GUARD and THE MANDATORY-ROW INVARIANT
// (walk_engine.h section 5; docs/notes/2026-12-walk-row-feasibility.md).
//
// Seven walk solves the SQP driver dumped (the library's D4QP writer, docs/qp-dump-format.md; the
// walk-diag scratch round of 2026-12-04 at m8 1e8034590) on which the walk ended kNumericalError
// or kIterationLimit on a QP an external oracle (IPOPT, run outside the repository on the
// effective QP, the trust region folded into the box) solved. On each, the walk's EQP answer
// landed OFF its own working rows: the dual regularization does not resolve a constraint
// direction whose s_i = sigma_i^2 / ||H + delta|| sits below dual_mu, and the one mu-free
// refinement step contracts that error by mu / (mu + s_i) ~ 1. The step then left the equality
// rows by the full motion along the unresolved direction, and the walk's later verdicts were read
// at a point off its own face:
//   ALLINITC sqp-qn m22  n = 4: the row -5.7e-6 x0 + 2 x1 = 0 with x1 pinned holds x0 at 1.4e-6;
//                        the answer walked x0 to the trust-region bound -0.5, 2.9e-6 off the row,
//                        and the dependent-blocker dead end ended the solve (oracle 4.0113e-5).
//   MSS2 sqp-qn m5       n = 759, 704 equality rows, sigma_min 8e-5, ||H|| 3e5: 2.4e-5 off the
//                        rows after the first step; the row-half refusal (oracle 868.25336).
//   SPANHYD sqp-qn m0    H = 8.6e7 I, lambda ~ 2e7: 0.28 off (oracle -4.8350767e7).
//   STEENBRB sqp-qn m60  6e-7 off and 8e-8 outside the box; the certificate bound refusal
//                        (oracle -8.4548394e5).
//   SPANHYD default m2 rung 6   4.5e-3 off; the dead end (oracle -3.7040427e8).
// THE ROW GUARD re-solves such a face with a Krylov refinement on the pass's own factor family
// and takes the answer when it lands on the rows. Each fixture is solved twice: with the guard
// (production) -- kOptimal at the oracle's objective, on its rows, the guard having adopted at
// least one re-solve, no pass having left a row -- and with it disarmed through QpRowGuardSeam
// (docs/testing.md), which must reproduce the leak the dump recorded: that arm is what proves
// each fixture still reaches the path the guard exists for.
// The two YORKNET default fixtures (m7, m8) are NOT solved, and are characterized here: their
// faces are numerically rank-deficient (the final working sets carry 20 and 26 dependent members,
// smallest singular value ~1e-18), so many re-solves miss their rows and the guard declines them.
// m8's box leak of 0.1 came from implied pass-overs and is closed by the structural-band cap on
// their allowance: m8 now ends ON its rows and box (still kNumericalError, at the dead end). m7
// still ends 2.3e-4 off its equality rows. The rank-deficient working set is a different defect
// (docs/notes/2026-12-walk-row-feasibility.md, "what remains").
// MINORS AND FACTORIZATIONS ARE PRINTED, NEVER ASSERTED. A status, a guard adoption and a leak
// count are routes (route_reference.h): pinned on the reference build, recorded elsewhere, where
// the portable contract is asserted -- never kInfeasible, and a kOptimal answer on its rows at the
// oracle's objective.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include <gtest/gtest.h>

#include <hven/detail/qp/walk/certificate_seam.h>
#include <hven/detail/qp/walk/walk_engine.h>

#include "qp/support/qp_dump.h"
#include "support/route_reference.h"

using namespace hven;
using namespace hven::detail;
using hven::Index;
using hven::test_support::QpDump;

namespace {

// Disarms THE ROW GUARD for its lifetime (QpRowGuardSeam, certificate_seam.h).
struct GuardOff {
    GuardOff() { hven::detail::testing::QpRowGuardSeam::disarmed = true; }
    ~GuardOff() { hven::detail::testing::QpRowGuardSeam::disarmed = false; }
    GuardOff(const GuardOff &) = delete;
    GuardOff &operator=(const GuardOff &) = delete;
};

struct Solved {
    QpDump d;
    QpSolution s;
    double f = 0.0;
    hven::test_support::QpDumpKkt kkt;
};

Solved solve_fixture(const char *file, QpWorkingSetAlgebra alg, bool guard) {
    Solved r;
    r.d = hven::test_support::load_qp_dump(std::string(HVEN_QP_E2D4_FIXTURES) + "/" + file);
    QpOptions o = r.d.opts;
    o.working_set_algebra = alg;
    EXPECT_TRUE(o.independent_working_set) << file;
    if (guard) {
        r.s = hven::test_support::solve_qp_dump(r.d, o);
    } else {
        const GuardOff off;
        r.s = hven::test_support::solve_qp_dump(r.d, o);
    }
    r.f = hven::test_support::qp_dump_objective(r.d, r.s.x);
    r.kkt = hven::test_support::qp_dump_kkt(r.d, r.s);
    std::printf("[ rowguard ] %s %s guard=%d status=%d minors=%ld facts=%ld f=%.12g eq=%.2e box=%.2e "
                "guard_solves=%ld adoptions=%ld krylov=%ld row_leaks=%ld row_leaks_abs=%ld\n",
                file, alg == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize",
                guard ? 1 : 0, static_cast<int>(r.s.status),
                static_cast<long>(r.s.counters.minor_iters),
                static_cast<long>(r.s.counters.factorizations), r.f, r.kkt.eq, r.kkt.box,
                static_cast<long>(r.s.counters.row_guard_solves),
                static_cast<long>(r.s.counters.row_guard_adoptions),
                static_cast<long>(r.s.counters.row_guard_krylov_iters),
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
        const double scale = std::max({1.0, std::abs(qp.be(j)), qp.Ae.row(j).cwiseAbs().sum() * xmag});
        EXPECT_LE(std::abs(qp.Ae.row(j).dot(r.s.x) - qp.be(j)), kInfeasibilityAbsorbTol * scale)
            << "equality row " << j;
    }
    EXPECT_LE(r.kkt.box, r.d.opts.feasibility_tol * std::max(1.0, xmag));
}

struct Fixture {
    const char *file;
    double f_oracle; // IPOPT on the effective QP (walk-diag replays/*/oracle.txt)
    double f_tol;    // |f - f_oracle| allowed
    // No pass of the guarded walk leaves a row. False where the walk's degenerate vertex is
    // crossed by implied pass-overs (STEENBRB): those may leave a bound by up to the structural
    // band (walk_engine.h, THE LEAK BUDGET) and row_leaks counts them.
    bool no_leak;
    // The walk starts OFF its rows (x0 = 0 against Ae x = be), so the unguarded leak is a failure
    // to REACH them, which the invariant (a row LEFT) does not count; the final point shows it.
    bool starts_off_rows;
};

void expect_guarded_optimum(const Fixture &fx, QpWorkingSetAlgebra alg) {
    const Solved on = solve_fixture(fx.file, alg, /*guard=*/true);
    EXPECT_NE(on.s.status, QpStatus::kInfeasible) << "a QP the oracle solved is never infeasible";
#if HVEN_TEST_ROUTE_REFERENCE
    ASSERT_EQ(on.s.status, QpStatus::kOptimal);
    EXPECT_GE(on.s.counters.row_guard_adoptions, 1);
    if (fx.no_leak) {
        EXPECT_EQ(on.s.counters.row_leaks, 0) << "no pass left a mandatory row";
    }
#else
    hven::test_support::record_off_reference_route(
        std::string("rowguard_") + fx.file,
        "status=" + std::to_string(static_cast<int>(on.s.status)) +
            " adoptions=" + std::to_string(on.s.counters.row_guard_adoptions) +
            " row_leaks=" + std::to_string(on.s.counters.row_leaks));
    if (on.s.status != QpStatus::kOptimal) {
        return;
    }
#endif
    expect_on_rows(on);
    EXPECT_NEAR(on.f, fx.f_oracle, fx.f_tol);
    EXPECT_LE(on.kkt.stationarity_beyond_rounding, 1e-6);
}

// The disarmed arm reproduces the dump's own failure: the answer it ends on is off its rows or
// box, and the solve is not kOptimal. A route by nature (it is the defect's path).
void expect_leak_without_guard(const Fixture &fx, QpWorkingSetAlgebra alg) {
    const Solved off = solve_fixture(fx.file, alg, /*guard=*/false);
    EXPECT_EQ(off.s.counters.row_guard_solves, 0) << "the seam disarms the guard";
#if HVEN_TEST_ROUTE_REFERENCE
    EXPECT_NE(off.s.status, QpStatus::kOptimal);
    if (!fx.starts_off_rows) {
        EXPECT_GE(off.s.counters.row_leaks, 1) << "the invariant counter sees the leak";
        EXPECT_GE(off.s.counters.row_leaks_abs, 1);
    }
    EXPECT_GT(std::max(off.kkt.eq, off.kkt.box), 1e-7) << "the dump's failure: off its rows";
#else
    hven::test_support::record_off_reference_route(
        std::string("rowguard_off_") + fx.file,
        "status=" + std::to_string(static_cast<int>(off.s.status)) +
            " row_leaks=" + std::to_string(off.s.counters.row_leaks));
#endif
}

constexpr Fixture kAllinitc{"WR_ALLINITC_qn_m22.txt", 4.011308340641e-05, 1e-7, true, false};
constexpr Fixture kMss2{"WR_MSS2_qn_m5.txt", 8.682533555335e+02, 1e-5 * 8.682533555335e+02, true,
                        true};
constexpr Fixture kSpanhydQn{"WR_SPANHYD_qn_m0.txt", -4.835076701659e+07, 1e-8 * 4.835076701659e+07,
                             true, false};
constexpr Fixture kSteenbrbQn{"WR_STEENBRB_qn_m60.txt", -8.454839372509e+05,
                              1e-8 * 8.454839372509e+05, false, false};
constexpr Fixture kSpanhydRung{"WR_SPANHYD_def_m2_rung6.txt", -3.704042658571e+08,
                               1e-8 * 3.704042658571e+08, true, false};

constexpr auto kBorder = QpWorkingSetAlgebra::kSchurBorder;

} // namespace

TEST(QpRowGuard, AllinitcQnLandsOnItsRowAndIsOptimal) { expect_guarded_optimum(kAllinitc, kBorder); }
TEST(QpRowGuard, AllinitcQnLeaksWithoutTheGuard) { expect_leak_without_guard(kAllinitc, kBorder); }
TEST(QpRowGuard, AllinitcQnRefactorizeAlgebra) {
    expect_guarded_optimum(kAllinitc, QpWorkingSetAlgebra::kRefactorize);
}

TEST(QpRowGuard, Mss2QnLandsOnItsRowsAndIsOptimal) { expect_guarded_optimum(kMss2, kBorder); }
TEST(QpRowGuard, Mss2QnLeaksWithoutTheGuard) { expect_leak_without_guard(kMss2, kBorder); }

TEST(QpRowGuard, SpanhydQnLandsOnItsRowsAndIsOptimal) {
    expect_guarded_optimum(kSpanhydQn, kBorder);
}
TEST(QpRowGuard, SpanhydQnLeaksWithoutTheGuard) { expect_leak_without_guard(kSpanhydQn, kBorder); }

TEST(QpRowGuard, SteenbrbQnLandsOnItsRowsAndIsOptimal) {
    expect_guarded_optimum(kSteenbrbQn, kBorder);
}
TEST(QpRowGuard, SteenbrbQnLeaksWithoutTheGuard) {
    expect_leak_without_guard(kSteenbrbQn, kBorder);
}

TEST(QpRowGuard, SpanhydDefaultRungLandsOnItsRowsAndIsOptimal) {
    expect_guarded_optimum(kSpanhydRung, kBorder);
}
TEST(QpRowGuard, SpanhydDefaultRungLeaksWithoutTheGuard) {
    expect_leak_without_guard(kSpanhydRung, kBorder);
}

// YORKNET default m7 / m8: a numerically rank-deficient face no re-solve meets. The guard tries
// and declines (its re-solves are not taken), and the walk is never wrong about it: not
// kInfeasible, not kOptimal off its rows.
TEST(QpRowGuard, YorknetRankDeficientFacesAreDeclinedNotCertified) {
    for (const char *file : {"WR_YORKNET_def_m7.txt", "WR_YORKNET_def_m8.txt"}) {
        const Solved r = solve_fixture(file, kBorder, /*guard=*/true);
        EXPECT_NE(r.s.status, QpStatus::kInfeasible) << file;
        if (r.s.status == QpStatus::kOptimal) {
            expect_on_rows(r);
        }
#if HVEN_TEST_ROUTE_REFERENCE
        EXPECT_GT(r.s.counters.row_guard_solves, r.s.counters.row_guard_adoptions) << file;
        if (std::string(file) == "WR_YORKNET_def_m8.txt") {
            // m8's box leak (0.1, implied pass-overs on allowances of 0.76 / 0.84) is closed by the
            // structural-band cap: the walk still ends at the dead end, but ON its rows and box.
            expect_on_rows(r);
        }
#endif
    }
}

// The invariant counter on a QP the walk solves on its rows from a point on them: nothing leaks.
TEST(QpRowGuard, TheInvariantCountsNothingOnAWellPosedFace) {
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
    EXPECT_EQ(s.counters.row_guard_solves, 0) << "a resolved face is never re-solved";
    EXPECT_NEAR(s.x(0) + s.x(1), 1.0, 1e-12);
}
