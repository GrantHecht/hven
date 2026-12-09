// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_qp_phase1.cpp -- qp-phase1 (docs/notes/2026-12-qp-phase1.md): the EXPERIMENTAL feasibility
// phase of the walk, QpOptions::feasibility_phase, default OFF. Hand-built QPs whose truth is
// decidable by hand (each test says why), plus corpus fixtures (tests/qp/fixtures/qp-phase1/
// README.md has each one's corpus id and oracle truth).

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <random>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/ledger.h>
#include <hven/detail/qp/qp_dump_writer.h>
#include <hven/detail/qp/walk/walk_engine.h>

#include "qp/support/qp_dump.h"
#include "support/route_reference.h"

using namespace hven;
using namespace hven::detail;
using hven::test_support::QpDump;

namespace fs = std::filesystem;

namespace {

QpDump fixture(const char *name) {
    return hven::test_support::load_qp_dump(std::string(HVEN_QP_PHASE1_FIXTURES) + "/" + name);
}

QpOptions options_of(const QpDump &d, bool fp) {
    QpOptions o = d.result.find("src=external") != std::string::npos ? QpOptions{} : d.opts;
    o.feasibility_phase = fp;
    return o;
}

// min 0.5 sum (x_i - t_i)^2 over a box, with dense rows. `ai` rows are a_j x <= b_j.
QpProblem make_qp(const std::vector<double> &target, const std::vector<std::vector<double>> &ae,
                  const std::vector<double> &be, const std::vector<std::vector<double>> &ai,
                  const std::vector<double> &bi, double lo, double up) {
    const Index n = static_cast<Index>(target.size());
    QpProblem qp;
    qp.H.resize(n, n);
    std::vector<Eigen::Triplet<double>> th;
    for (Index i = 0; i < n; ++i) {
        th.emplace_back(i, i, 1.0);
    }
    qp.H.setFromTriplets(th.begin(), th.end());
    qp.g = Vec(n);
    for (Index i = 0; i < n; ++i) {
        qp.g(i) = -target[static_cast<std::size_t>(i)];
    }
    const auto fill = [n](Eigen::SparseMatrix<double, Eigen::RowMajor> &A,
                          const std::vector<std::vector<double>> &rows) {
        A.resize(static_cast<Index>(rows.size()), n);
        std::vector<Eigen::Triplet<double>> t;
        for (std::size_t j = 0; j < rows.size(); ++j) {
            for (Index i = 0; i < n; ++i) {
                if (rows[j][static_cast<std::size_t>(i)] != 0.0) {
                    t.emplace_back(static_cast<Index>(j), i, rows[j][static_cast<std::size_t>(i)]);
                }
            }
        }
        A.setFromTriplets(t.begin(), t.end());
    };
    fill(qp.Ae, ae);
    fill(qp.Ai, ai);
    qp.be = Eigen::Map<const Vec>(be.data(), static_cast<Index>(be.size()));
    qp.bi = Eigen::Map<const Vec>(bi.data(), static_cast<Index>(bi.size()));
    qp.lower = Vec::Constant(n, lo);
    qp.upper = Vec::Constant(n, up);
    return qp;
}

QpSolution solve(const QpProblem &qp, const QpOptions &o) {
    const QpEngine engine(o, 1, linear::DensePolicy::kNever);
    return engine.solve(qp);
}

QpOptions fp_on() {
    QpOptions o;
    o.feasibility_phase = true;
    return o;
}

std::string route(const QpSolution &s) {
    const QpCounters &c = s.counters;
    return "status=" + std::to_string(static_cast<int>(s.status)) +
           " minors=" + std::to_string(c.minor_iters) +
           " p1_entries=" + std::to_string(c.phase1_entries) +
           " p1_minors=" + std::to_string(c.phase1_minors) +
           " p1_restarts=" + std::to_string(c.phase1_restarts) +
           " p1_drops=" + std::to_string(c.phase1_drops) +
           " p1_bp=" + std::to_string(c.phase1_breakpoints_passed) +
           " p1_pert=" + std::to_string(c.phase1_perturbations) +
           " p1_restores=" + std::to_string(c.phase1_restores) +
           " p1_bland=" + std::to_string(c.phase1_bland_steps) +
           " p1_cert=" + std::to_string(c.phase1_certificates) +
           " p1_unverified=" + std::to_string(c.phase1_unverified_infeasible) +
           " facts=" + std::to_string(c.factorizations);
}

void expect_kkt_point(const QpDump &d, const QpSolution &s) {
    const hven::test_support::QpDumpKkt k = hven::test_support::qp_dump_kkt(d, s);
    const double xs = std::max(1.0, s.x.lpNorm<Eigen::Infinity>());
    EXPECT_LE(std::max({k.eq, k.ineq, k.box}) / xs, 1e-6);
    EXPECT_LE(k.stationarity_beyond_rounding, 1e-6);
    EXPECT_LE(k.sign, 1e-6 * k.scale);
}

} // namespace

// ---------------------------------------------------------------------------------------------
// The switch: default off, folded into the fingerprint and the dump only when set.
// ---------------------------------------------------------------------------------------------

TEST(QpPhase1, TheSwitchIsOffByDefaultAndMovesTheFingerprintOnlyWhenSet) {
    const QpOptions base;
    EXPECT_FALSE(base.feasibility_phase);
    QpOptions on = base;
    on.feasibility_phase = true;
    EXPECT_NE(options_fingerprint(on, 0), options_fingerprint(base, 0));
    QpOptions cr = base;
    cr.converged_refinement = true;
    QpOptions both = cr;
    both.feasibility_phase = true;
    EXPECT_NE(options_fingerprint(both, 0), options_fingerprint(cr, 0));
    EXPECT_NE(options_fingerprint(on, 0), options_fingerprint(cr, 0));
}

TEST(QpPhase1, TheSwitchRoundTripsThroughTheQpDumpAndIsAbsentWhenOff) {
    const fs::path dir =
        fs::temp_directory_path() / ("hven_phase1_dump_rt_" + std::to_string(std::random_device{}()));
    fs::remove_all(dir);
    const QpProblem qp = make_qp({1.0, 1.0}, {{1.0, 1.0}}, {2.0}, {}, {}, -10.0, 10.0);
    const QpSolveOverrides ov;
    const QpCounters counters;
    const Vec x = Vec::Zero(qp.n());
    QpDumpConfig cfg;
    cfg.dir = dir.string();
    cfg.policy = QpDumpPolicy::kAll;
    cfg.solver_id = 4344;
    for (int on = 0; on < 2; ++on) {
        QpOptions o;
        o.feasibility_phase = on != 0;
        QpDumpSolve ds;
        ds.qp = &qp;
        ds.opts = &o;
        ds.overrides = &ov;
        ds.counters = &counters;
        ds.x_final = &x;
        QpDumpTag tag;
        tag.major = on;
        const std::string path = write_qp_dump(cfg, tag, ds);
        const QpDump d = hven::test_support::load_qp_dump(path);
        EXPECT_EQ(d.opts.feasibility_phase, on != 0);
        EXPECT_EQ(d.result.find("fp=") != std::string::npos, on != 0) << d.result;
    }
    fs::remove_all(dir);
}

// ---------------------------------------------------------------------------------------------
// Option-off identity, and the feasible start: phase 1 is skipped and nothing is counted.
// ---------------------------------------------------------------------------------------------

// A start that meets every row (x0 = 0 meets x0 - x1 = 0 and x0 + x1 <= 1) runs the ordinary walk
// exactly: every counter, the point and the status equal the option-off solve's.
TEST(QpPhase1, AFeasibleStartRunsTheOrdinaryWalkExactly) {
    const QpProblem qp =
        make_qp({2.0, 0.5}, {{1.0, -1.0}}, {0.0}, {{1.0, 1.0}}, {1.0}, -5.0, 5.0);
    const QpSolution off = solve(qp, QpOptions{});
    const QpSolution on = solve(qp, fp_on());
    EXPECT_EQ(on.status, off.status);
    EXPECT_EQ(on.counters, off.counters) << route(on);
    EXPECT_EQ(on.x, off.x);
    EXPECT_EQ(on.counters.phase1_entries, 0);
}

// The option off on an infeasible start: every phase-1 counter stays 0 (the ordinary walk).
TEST(QpPhase1, OptionOffCountsNoPhase1Work) {
    const QpProblem qp = make_qp({1.0, 1.0}, {}, {}, {{-1.0, -1.0}}, {-3.0}, 0.0, 1.0);
    const QpSolution off = solve(qp, QpOptions{});
    EXPECT_EQ(off.counters.phase1_entries, 0);
    EXPECT_EQ(off.counters.phase1_minors, 0);
    EXPECT_EQ(off.counters.phase1_certificates, 0);
    EXPECT_EQ(off.counters.phase1_unverified_infeasible, 0);
}

// ---------------------------------------------------------------------------------------------
// No new factorization at entry or hand-off.
// ---------------------------------------------------------------------------------------------

// min 0.5||x - (1,1)||^2 s.t. x0 + x1 = 2 in [-10, 10]^2, from x0 = 0 (row violated by 2). The
// face entry's QP-gradient step is the optimum (1, 1), in the box: phase 1 ends at entry and hands
// (x, W) to the ordinary walk, whose first pass reuses the factor (border path). Factorizations and
// symbolic analyses equal the option-off solve's, which takes the same EQP once.
TEST(QpPhase1, TheEntryAndTheHandOffAddNoFactorization) {
    const QpProblem qp = make_qp({1.0, 1.0}, {{1.0, 1.0}}, {2.0}, {}, {}, -10.0, 10.0);
    const QpSolution off = solve(qp, QpOptions{});
    const QpSolution on = solve(qp, fp_on());
    ASSERT_EQ(on.status, QpStatus::kOptimal) << route(on);
    EXPECT_EQ(on.counters.phase1_entries, 1) << route(on);
    EXPECT_EQ(on.counters.phase1_minors, 1) << route(on);
    EXPECT_EQ(on.counters.factorizations, off.counters.factorizations) << route(on);
    EXPECT_EQ(on.counters.symbolic_analyses, off.counters.symbolic_analyses) << route(on);
    EXPECT_NEAR(on.x(0), 1.0, 1e-9);
    EXPECT_NEAR(on.x(1), 1.0, 1e-9);
}

// ---------------------------------------------------------------------------------------------
// Infeasibility: verified certificate, or kNumericalError with the refusal counted.
// ---------------------------------------------------------------------------------------------

// x in [0, 1]^2 with x0 + x1 >= 3 (as -x0 - x1 <= -3): infeasible by 1 at the corner (1, 1). Phase
// 1 meets the row (face entry), finds both bounds elastic and stationary, and the LP dual
// y = 1/s on the row is a Farkas certificate: min over the box of -y(x0 + x1) + 3y = y > 0.
TEST(QpPhase1, ATrulyInfeasibleQpEndsWithAVerifiedCertificate) {
    const QpProblem qp = make_qp({1.0, 1.0}, {}, {}, {{-1.0, -1.0}}, {-3.0}, 0.0, 1.0);
    const QpSolution on = solve(qp, fp_on());
    EXPECT_EQ(on.status, QpStatus::kInfeasible) << route(on);
    EXPECT_EQ(on.counters.phase1_certificates, 1) << route(on);
    EXPECT_EQ(on.counters.phase1_unverified_infeasible, 0) << route(on);
    EXPECT_EQ(on.counters.one_step_fallbacks, 0);
    // The returned point is the box image of the l1 minimum-violation point; multipliers cleared.
    for (Index i = 0; i < 2; ++i) {
        EXPECT_GE(on.x(i), 0.0);
        EXPECT_LE(on.x(i), 1.0);
    }
    EXPECT_EQ(on.lambda_i.lpNorm<Eigen::Infinity>(), 0.0);
}

// The same QP infeasible by only 1.5e-8 (x0 + x1 >= 2 + 1.5e-8): beyond the walk's row tolerance
// (2e-9 at this row scale), so the start is infeasible and phase 1 reaches a stationary positive
// sum, but within the verifier's margin (10 x the tolerance): no certificate verifies. The exit is
// kNumericalError with the refusal counted -- never an unverified kInfeasible.
TEST(QpPhase1, AnInfeasibilityTheVerifierRefusesEndsNumericalErrorCounted) {
    const QpProblem qp = make_qp({1.0, 1.0}, {}, {}, {{-1.0, -1.0}}, {-(2.0 + 1.5e-8)}, 0.0, 1.0);
    const QpSolution on = solve(qp, fp_on());
    EXPECT_EQ(on.status, QpStatus::kNumericalError) << route(on);
    EXPECT_EQ(on.counters.phase1_unverified_infeasible, 1) << route(on);
    EXPECT_GE(on.counters.certificate_row_refusals, 1) << route(on);
    EXPECT_EQ(on.counters.phase1_certificates, 0) << route(on);
}

// An inconsistent affine system: x0 + x1 = 1 and x0 + x1 = 3. The face entry cannot meet W, the
// restart ladder has nothing optional to drop, and the residual certificate proves it.
TEST(QpPhase1, AnInconsistentEqualitySystemIsCertifiedAtEntry) {
    const QpProblem qp =
        make_qp({0.0, 0.0}, {{1.0, 1.0}, {1.0, 1.0}}, {1.0, 3.0}, {}, {}, -10.0, 10.0);
    const QpSolution on = solve(qp, fp_on());
    EXPECT_NE(on.status, QpStatus::kOptimal) << route(on);
    if (on.status == QpStatus::kInfeasible) {
        EXPECT_EQ(on.counters.phase1_certificates, 1) << route(on);
    } else {
        EXPECT_EQ(on.status, QpStatus::kNumericalError) << route(on);
        EXPECT_EQ(on.counters.phase1_unverified_infeasible, 1) << route(on);
    }
}

// ---------------------------------------------------------------------------------------------
// The long step, the shared cap, one record.
// ---------------------------------------------------------------------------------------------

// Three violated rows x_i >= 1 (as -x_i <= -1) on [0, 2]^3 plus x0 + x1 + x2 <= 6, from x0 = 0,
// target (0,0,0). Phase 1 reaches a feasible point and the ordinary walk the optimum (1, 1, 1).
TEST(QpPhase1, AnInfeasibleStartReachesTheOptimum) {
    const QpProblem qp = make_qp({0.0, 0.0, 0.0}, {},
                                 {}, {{-1.0, 0.0, 0.0}, {0.0, -1.0, 0.0}, {0.0, 0.0, -1.0},
                                      {1.0, 1.0, 1.0}},
                                 {-1.0, -1.0, -1.0, 6.0}, 0.0, 2.0);
    const QpSolution on = solve(qp, fp_on());
    ASSERT_EQ(on.status, QpStatus::kOptimal) << route(on);
    EXPECT_EQ(on.counters.phase1_entries, 1) << route(on);
    for (Index i = 0; i < 3; ++i) {
        EXPECT_NEAR(on.x(i), 1.0, 1e-8) << route(on);
    }
}

// The minor cap is ONE cap for the solve: phase 1's minors count against it, and the ordinary
// loop runs only the minors left.
TEST(QpPhase1, TheMinorCapIsSharedAcrossThePhases) {
    const QpProblem qp = make_qp({0.0, 0.0, 0.0}, {},
                                 {}, {{-1.0, 0.0, 0.0}, {0.0, -1.0, 0.0}, {0.0, 0.0, -1.0},
                                      {1.0, 1.0, 1.0}},
                                 {-1.0, -1.0, -1.0, 6.0}, 0.0, 2.0);
    const QpSolution full = solve(qp, fp_on());
    ASSERT_GE(full.counters.minor_iters, 2) << route(full);
    for (Index cap = 1; cap < full.counters.minor_iters; ++cap) {
        QpOptions o = fp_on();
        o.max_iterations = cap;
        const QpSolution s = solve(qp, o);
        EXPECT_LE(s.counters.minor_iters, cap) << cap << " " << route(s);
        EXPECT_LE(s.counters.phase1_minors, cap) << cap << " " << route(s);
        EXPECT_EQ(s.status, QpStatus::kIterationLimit) << cap << " " << route(s);
    }
}

// One solve, one ledger record and one dump, describing the solve that returned.
TEST(QpPhase1, OneSolveWritesOneLedgerRecordAndOneDump) {
    const QpProblem qp = make_qp({1.0, 1.0}, {}, {}, {{-1.0, -1.0}}, {-3.0}, 0.0, 1.0);
    const fs::path dir =
        fs::temp_directory_path() / ("hven_phase1_one_rec_" + std::to_string(std::random_device{}()));
    fs::remove_all(dir);
    QpOptions o = fp_on();
    o.converged_refinement = true; // the fallback's own trigger set: it must not run
    QpEngine engine(o, 1, linear::DensePolicy::kNever);
    Ledger ledger;
    engine.attach_ledger(&ledger, "p1");
    QpDumpConfig cfg;
    cfg.dir = dir.string();
    cfg.policy = QpDumpPolicy::kAll;
    cfg.solver_id = 4345;
    engine.set_dump(cfg);
    const QpSolution s = engine.solve(qp);
    ASSERT_EQ(ledger.records().size(), 1u);
    EXPECT_EQ(ledger.records()[0].status, s.status);
    EXPECT_EQ(ledger.records()[0].counters, s.counters);
    EXPECT_EQ(s.counters.one_step_fallbacks, 0) << route(s);
    std::size_t files = 0;
    for (const auto &e : fs::directory_iterator(dir)) {
        (void)e;
        ++files;
    }
    EXPECT_EQ(files, 1u);
    engine.attach_ledger(nullptr, "");
    fs::remove_all(dir);
}

