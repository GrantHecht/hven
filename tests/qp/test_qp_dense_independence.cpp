// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The metric-free working-set independence test, dense path (detail/qp/walk/dense_independence.h;
// docs/notes/2026-12-qp-independence-test-design.md, stage S1). The oracle here is a dense SVD of
// the normalized working rows on the free columns, computed in the test.

#include <algorithm>
#include <cmath>
#include <limits>
#include <random>
#include <stdexcept>
#include <vector>

#include <Eigen/SVD>
#include <gtest/gtest.h>

#include <hven/detail/qp/walk/dense_independence.h>
#include <hven/detail/qp/walk/walk_engine.h>

using namespace hven;
using namespace hven::detail;

namespace {

QpProblem make_qp(Index n, const Eigen::MatrixXd &Ae, const Eigen::MatrixXd &Ai) {
    QpProblem qp;
    qp.H = SpMatRM(Eigen::MatrixXd::Identity(n, n).sparseView());
    qp.g = Vec::Zero(n);
    qp.Ae = SpMatRM(Ae.sparseView());
    qp.be = Vec::Zero(Ae.rows());
    qp.Ai = SpMatRM(Ai.sparseView());
    qp.bi = Vec::Zero(Ai.rows());
    qp.lower = Vec::Constant(n, -10.0);
    qp.upper = Vec::Constant(n, 10.0);
    return qp;
}

// The oracle: the working rows (each over its full 2-norm) restricted to the free columns.
Eigen::MatrixXd oracle_rows(const QpProblem &qp, const WorkingSet &ws) {
    std::vector<Index> fc;
    for (Index j = 0; j < qp.n(); ++j) {
        if (ws.bound_state()[static_cast<std::size_t>(j)] == BoundState::kFree) {
            fc.push_back(j);
        }
    }
    const Eigen::MatrixXd Ae = Eigen::MatrixXd(qp.Ae);
    const Eigen::MatrixXd Ai = Eigen::MatrixXd(qp.Ai);
    std::vector<Eigen::VectorXd> rows;
    for (Index r = 0; r < qp.me(); ++r) {
        rows.push_back(Ae.row(r).transpose() / Ae.row(r).norm());
    }
    for (const Index r : ws.active_ineq()) {
        rows.push_back(Ai.row(r).transpose() / Ai.row(r).norm());
    }
    Eigen::MatrixXd M(static_cast<Index>(rows.size()), static_cast<Index>(fc.size()));
    for (std::size_t k = 0; k < rows.size(); ++k) {
        for (std::size_t j = 0; j < fc.size(); ++j) {
            M(static_cast<Index>(k), static_cast<Index>(j)) = rows[k](fc[j]);
        }
    }
    return M;
}

double sigma_min_rows(const Eigen::MatrixXd &M) {
    if (M.rows() == 0) {
        return std::numeric_limits<double>::infinity();
    }
    if (M.rows() > M.cols()) {
        return 0.0;
    }
    const Eigen::JacobiSVD<Eigen::MatrixXd> svd(M);
    return svd.singularValues()(svd.singularValues().size() - 1);
}

// The grown set's oracle sigma_min: ws plus the candidate, in the rule's own matrix. A row joins
// as a row; a pin joins AS A ROW e_j' on F (design 4.1, pins as rows), whose sigma_min is a lower
// bound on that of the column-deleted A_{F \ j} the set then holds.
double oracle_grown(const QpProblem &qp, const WorkingSet &ws, bool is_ineq, Index idx) {
    if (is_ineq) {
        WorkingSet g = ws;
        g.add_ineq(idx);
        return sigma_min_rows(oracle_rows(qp, g));
    }
    const Eigen::MatrixXd M = oracle_rows(qp, ws);
    Eigen::MatrixXd N(M.rows() + 1, M.cols());
    N.topRows(M.rows()) = M;
    N.row(M.rows()).setZero();
    Index p = 0;
    for (Index j = 0; j < idx; ++j) {
        p += ws.bound_state()[static_cast<std::size_t>(j)] == BoundState::kFree ? 1 : 0;
    }
    N(M.rows(), p) = 1.0;
    return sigma_min_rows(N);
}

// The factor's invariants: Q orthogonal, A' = Q T, T upper trapezoidal, A' equal (as a set of
// columns over the free columns) to the oracle's rows.
void expect_factor_consistent(const DenseIndependence &d, const QpProblem &qp,
                              const WorkingSet &ws) {
    const Mat &at = d.explicit_rows();
    const Eigen::MatrixXd M = oracle_rows(qp, ws);
    ASSERT_EQ(at.cols(), M.rows());
    ASSERT_EQ(at.rows(), M.cols());
    // Same singular values (the row/column orders differ).
    if (M.rows() > 0 && M.cols() > 0) {
        const Eigen::VectorXd s1 = Eigen::JacobiSVD<Eigen::MatrixXd>(at).singularValues();
        const Eigen::VectorXd s2 = Eigen::JacobiSVD<Eigen::MatrixXd>(M).singularValues();
        EXPECT_LE((s1 - s2).norm(), 1e-12);
    }
}

} // namespace

TEST(DenseIndependence, RejectsBadTau) {
    const double inf = std::numeric_limits<double>::infinity();
    EXPECT_THROW(DenseIndependence{0.0}, std::invalid_argument);
    EXPECT_THROW(DenseIndependence{-1.0}, std::invalid_argument);
    EXPECT_THROW(DenseIndependence{inf}, std::invalid_argument);
}

// The two-sided bound of design 4.2, min(sigma_W, s)/sqrt2 <= sigma_min(N) <= min(sigma_W, s),
// and the verdicts' agreement with the oracle, over random sets and candidates.
TEST(DenseIndependence, BracketHoldsAndVerdictsAgreeWithOracle) {
    std::mt19937 rng(12345);
    std::normal_distribution<double> nd(0.0, 1.0);
    for (int trial = 0; trial < 40; ++trial) {
        const Index n = 12;
        const Index me = 2;
        const Index mi = 10;
        Eigen::MatrixXd Ae(me, n);
        Eigen::MatrixXd Ai(mi, n);
        for (Index i = 0; i < me; ++i) {
            for (Index j = 0; j < n; ++j) {
                Ae(i, j) = nd(rng);
            }
        }
        for (Index i = 0; i < mi; ++i) {
            for (Index j = 0; j < n; ++j) {
                Ai(i, j) = nd(rng);
            }
        }
        // Near-dependent rows: row 8 = row 0 + eps * noise, row 9 = combination of Ae rows.
        const double eps = std::pow(10.0, -(trial % 12));
        for (Index j = 0; j < n; ++j) {
            Ai(8, j) = Ai(0, j) + eps * nd(rng);
            Ai(9, j) = Ae(0, j) - 2.0 * Ae(1, j) + (trial % 3 == 0 ? 0.0 : eps * nd(rng));
        }
        const QpProblem qp = make_qp(n, Ae, Ai);
        WorkingSet ws(n, mi);
        ws.add_ineq(0);
        ws.add_ineq(1);
        ws.bound_state()[3] = BoundState::kAtLower;
        DenseIndependence d(1e-6);
        QpCounters c;
        const IndepSetReading rd = d.read_set(qp, ws, Vec::Zero(mi), QpOptions{}, c);
        ASSERT_EQ(rd.outcome, IndepSetReading::Outcome::kFullRank);
        const double sw = sigma_min_rows(oracle_rows(qp, ws));
        EXPECT_LE(d.sigma_lo(), sw * (1 + 1e-12) + 1e-15);
        EXPECT_GE(d.sigma_hi(), sw * (1 - 1e-12) - 1e-15);
        for (Index r = 2; r < mi; ++r) {
            const IndepReading x = d.test(qp, true, r, c);
            const double sn = oracle_grown(qp, ws, true, r);
            const double s = x.rho / std::sqrt(1.0 + x.c_norm * x.c_norm);
            // The bound itself, on the exact sigma_W and this reading's s.
            EXPECT_LE(sn, std::min(sw, x.s_hi) * (1 + 1e-9) + 1e-14) << trial << " row " << r;
            EXPECT_GE(sn, std::min(sw, s) / std::sqrt(2.0) * (1 - 1e-9) - 1e-14)
                << trial << " row " << r;
            // The certified bracket contains the oracle.
            EXPECT_LE(x.sig_lo, sn * (1 + 1e-9) + 1e-15) << trial << " row " << r;
            EXPECT_GE(x.sig_hi, sn * (1 - 1e-9) - 1e-15) << trial << " row " << r;
            switch (x.verdict) {
            case IndepVerdict::kIndependent:
                EXPECT_GE(sn, 1e-6 / std::sqrt(2.0)) << trial << " row " << r;
                break;
            case IndepVerdict::kNearDependent:
                EXPECT_LT(sn, 1e-6) << trial << " row " << r;
                break;
            case IndepVerdict::kDependent:
                EXPECT_LT(sn, 1e-9) << trial << " row " << r;
                break;
            case IndepVerdict::kUndecided:
                break;
            }
        }
        for (Index j = 0; j < n; ++j) {
            if (ws.bound_state()[static_cast<std::size_t>(j)] != BoundState::kFree) {
                continue;
            }
            const IndepReading x = d.test(qp, false, j, c);
            const double sn = oracle_grown(qp, ws, false, j);
            EXPECT_LE(x.sig_lo, sn * (1 + 1e-9) + 1e-15);
            EXPECT_GE(x.sig_hi, sn * (1 - 1e-9) - 1e-15);
        }
    }
}

TEST(DenseIndependence, EachVerdict) {
    const Index n = 4;
    Eigen::MatrixXd Ae(1, n);
    Ae << 1, 0, 0, 0;
    Eigen::MatrixXd Ai(4, n);
    Ai << 0, 1, 0, 0,  // independent
        2, 0, 0, 0,    // exactly dependent (a multiple of the equality row)
        1, 1e-8, 0, 0, // near-dependent: s ~ 1e-8 < tau
        1, 3e-6, 0, 0; // s ~ 2.1e-6: its lower bound s/sqrt2 ~ 1.5e-6 clears tau
    const QpProblem qp = make_qp(n, Ae, Ai);
    WorkingSet ws(n, 4);
    DenseIndependence d(1e-6);
    QpCounters c;
    ASSERT_EQ(d.read_set(qp, ws, Vec::Zero(4), QpOptions{}, c).outcome,
              IndepSetReading::Outcome::kFullRank);
    EXPECT_EQ(d.test(qp, true, 0, c).verdict, IndepVerdict::kIndependent);
    const IndepReading dep = d.test(qp, true, 1, c);
    EXPECT_EQ(dep.verdict, IndepVerdict::kDependent);
    ASSERT_EQ(dep.c.size(), 1);
    EXPECT_NEAR(dep.c(0), 1.0, 1e-12); // normalized rows: the same unit row
    EXPECT_EQ(d.test(qp, true, 2, c).verdict, IndepVerdict::kNearDependent);
    const IndepReading u = d.test(qp, true, 3, c);
    EXPECT_EQ(u.verdict, IndepVerdict::kIndependent);
    EXPECT_EQ(c.indep_tests, 4);
    EXPECT_EQ(c.indep_independent, 2);
    EXPECT_EQ(c.indep_dependent, 1);
    EXPECT_EQ(c.indep_near_dependent, 1);
}

TEST(DenseIndependence, UndecidedBandIsNeverIndependent) {
    // s in [tau, sqrt2 tau): neither bound decides.
    const Index n = 3;
    Eigen::MatrixXd Ae(1, n);
    Ae << 1, 0, 0;
    Eigen::MatrixXd Ai(1, n);
    Ai << 1, 1.7e-6, 0; // s = rho / sqrt(1 + c^2) ~ 1.2e-6
    const QpProblem qp = make_qp(n, Ae, Ai);
    WorkingSet ws(n, 1);
    DenseIndependence d(1e-6);
    QpCounters c;
    d.read_set(qp, ws, Vec::Zero(1), QpOptions{}, c);
    const IndepReading r = d.test(qp, true, 0, c);
    EXPECT_EQ(r.verdict, IndepVerdict::kUndecided);
    const DepTest t = d.to_dep_test(qp, ws, r, true, 0);
    EXPECT_EQ(t.verdict, DepVerdict::kDependent);
    EXPECT_TRUE(t.inexact);
}

// The Givens updates for every change kind against the oracle: rows in and out, pins in and out
// (a pin entering or leaving changes F), in a random sequence; the factor stays consistent and
// approved growth carries its bracket.
TEST(DenseIndependence, UpdatesTrackTheWorkingSet) {
    std::mt19937 rng(7);
    std::normal_distribution<double> nd(0.0, 1.0);
    const Index n = 15;
    const Index me = 3;
    const Index mi = 12;
    Eigen::MatrixXd Ae(me, n);
    Eigen::MatrixXd Ai(mi, n);
    for (Index i = 0; i < me; ++i) {
        for (Index j = 0; j < n; ++j) {
            Ae(i, j) = nd(rng);
        }
    }
    for (Index i = 0; i < mi; ++i) {
        for (Index j = 0; j < n; ++j) {
            Ai(i, j) = (j % 3 == i % 3) ? nd(rng) : 0.0; // some sparsity
        }
    }
    const QpProblem qp = make_qp(n, Ae, Ai);
    WorkingSet ws(n, mi);
    DenseIndependence d(1e-6);
    QpCounters c;
    d.read_set(qp, ws, Vec::Zero(mi), QpOptions{}, c);
    std::uniform_int_distribution<int> pick(0, 3);
    for (int step = 0; step < 300; ++step) {
        const int kind = pick(rng);
        if (kind == 0 && !ws.active_ineq().empty()) { // a row leaves
            ws.drop_ineq(
                ws.active_ineq()[static_cast<std::size_t>(step) % ws.active_ineq().size()]);
        } else if (kind == 1) { // a pin is freed
            for (Index j = 0; j < n; ++j) {
                if (ws.bound_state()[static_cast<std::size_t>((j + step) % n)] !=
                    BoundState::kFree) {
                    ws.bound_state()[static_cast<std::size_t>((j + step) % n)] = BoundState::kFree;
                    break;
                }
            }
        } else { // a candidate tested and admitted only when independent
            const bool row = kind == 2;
            const Index idx = row ? static_cast<Index>(step % mi) : static_cast<Index>(step % n);
            if (row && std::binary_search(ws.active_ineq().begin(), ws.active_ineq().end(), idx)) {
                continue;
            }
            if (!row && ws.bound_state()[static_cast<std::size_t>(idx)] != BoundState::kFree) {
                continue;
            }
            d.sync(qp, ws, c);
            const IndepReading r = d.test(qp, row, idx, c);
            if (r.verdict != IndepVerdict::kIndependent) {
                continue;
            }
            if (row) {
                ws.add_ineq(idx);
            } else {
                ws.bound_state()[static_cast<std::size_t>(idx)] = BoundState::kAtUpper;
            }
        }
        d.sync(qp, ws, c);
        expect_factor_consistent(d, qp, ws);
        const double sw = sigma_min_rows(oracle_rows(qp, ws));
        // The invariant: every admission certified, so the set is above tau, and the bracket's
        // lower bound is below the truth.
        EXPECT_GE(sw, 1e-6 / std::sqrt(2.0)) << step;
        EXPECT_LE(d.sigma_lo(), sw * (1 + 1e-9) + 1e-15) << step;
        EXPECT_FALSE(d.unread()) << step;
    }
    EXPECT_GT(c.indep_qr_updates, 100);
    EXPECT_EQ(c.indep_ungated_growth, 0);
}

// Growth no site tested (here: a row added behind the factor's back) is read on arrival: an
// independent one keeps the set read; a dependent one marks it unread, and the reading releases
// it (rank_repair's release set, consistent direction).
TEST(DenseIndependence, UngatedGrowthAndTheReading) {
    const Index n = 3;
    Eigen::MatrixXd Ae(0, n);
    Eigen::MatrixXd Ai(3, n);
    Ai << 1, 0, 0, 0, 1, 0, 1, 1, 0;
    const QpProblem qp = make_qp(n, Ae, Ai);
    WorkingSet ws(n, 3);
    ws.add_ineq(0);
    DenseIndependence d(1e-6);
    QpCounters c;
    ASSERT_EQ(d.read_set(qp, ws, Vec::Zero(3), QpOptions{}, c).outcome,
              IndepSetReading::Outcome::kFullRank);
    ws.add_ineq(1);
    d.sync(qp, ws, c);
    EXPECT_EQ(c.indep_ungated_growth, 1);
    EXPECT_FALSE(d.unread());
    ws.add_ineq(2); // row 2 = row 0 + row 1 (and all right-hand sides 0: consistent)
    d.sync(qp, ws, c);
    EXPECT_EQ(c.indep_ungated_growth, 2);
    EXPECT_TRUE(d.unread());
    const IndepSetReading rd = d.read_set(qp, ws, Vec::Zero(3), QpOptions{}, c);
    ASSERT_EQ(rd.outcome, IndepSetReading::Outcome::kRelease);
    ASSERT_EQ(rd.release.release.size(), 1u);
    EXPECT_EQ(rd.release.release_consistent[0], 1);
    EXPECT_EQ(c.indep_reading_releases, 1);
}

// The entry reading on an INCONSISTENT dependency (x0 <= 1 and -x0 <= 0 both active: x0 = 1 and
// x0 = 0): released by orientation, the released row left strictly satisfied on the new face. With
// the right-hand sides swapped (x0 <= 0 and x0 >= 1) no release leaves a face: kStuck.
TEST(DenseIndependence, EntryReadingInconsistentDirection) {
    const Index n = 2;
    Eigen::MatrixXd Ae(0, n);
    Eigen::MatrixXd Ai(2, n);
    Ai << 1, 0, -1, 0;
    QpProblem qp = make_qp(n, Ae, Ai);
    qp.bi << 1.0, 0.0;
    WorkingSet ws(n, 2);
    ws.add_ineq(0);
    ws.add_ineq(1);
    DenseIndependence d(1e-6);
    QpCounters c;
    const IndepSetReading rd = d.read_set(qp, ws, Vec::Zero(2), QpOptions{}, c);
    ASSERT_EQ(rd.outcome, IndepSetReading::Outcome::kRelease);
    ASSERT_EQ(rd.release.release.size(), 1u);
    EXPECT_EQ(rd.release.release_consistent[0], 0);
    qp.bi << 0.0, -1.0;
    EXPECT_EQ(d.read_set(qp, ws, Vec::Zero(2), QpOptions{}, c).outcome,
              IndepSetReading::Outcome::kStuck);
    EXPECT_EQ(c.indep_reading_stuck, 1);
}

// A deficiency carried by the equality rows alone is the fixed part's (stage S2): reported, not
// released.
TEST(DenseIndependence, FixedPartDeficiencyIsReported) {
    const Index n = 3;
    Eigen::MatrixXd Ae(2, n);
    Ae << 1, 1, 0, 2, 2, 0;
    Eigen::MatrixXd Ai(0, n);
    const QpProblem qp = make_qp(n, Ae, Ai);
    WorkingSet ws(n, 0);
    DenseIndependence d(1e-6);
    QpCounters c;
    EXPECT_EQ(d.read_set(qp, ws, Vec::Zero(0), QpOptions{}, c).outcome,
              IndepSetReading::Outcome::kFixedPart);
    EXPECT_EQ(c.indep_fixed_part_readings, 1);
}

// The exchange re-test: the dependent candidate replaces a member of its dependency only when the
// exchanged set certifies; a leaver outside the dependency leaves it dependent.
TEST(DenseIndependence, ExchangeRetest) {
    const Index n = 3;
    Eigen::MatrixXd Ae(0, n);
    Eigen::MatrixXd Ai(4, n);
    Ai << 1, 0, 0, 0, 1, 0, 0, 0, 1, 1, 1, 0;
    const QpProblem qp = make_qp(n, Ae, Ai);
    WorkingSet ws(n, 4);
    ws.add_ineq(0);
    ws.add_ineq(1);
    ws.add_ineq(2);
    DenseIndependence d(1e-6);
    QpCounters c;
    d.read_set(qp, ws, Vec::Zero(4), QpOptions{}, c);
    EXPECT_EQ(d.test(qp, true, 3, c).verdict, IndepVerdict::kDependent);
    EXPECT_FALSE(d.exchange_retest(qp, true, 2, true, 3, c)); // row 2 is not in the dependency
    EXPECT_TRUE(d.exchange_retest(qp, true, 0, true, 3, c));
    // The approved exchange carries its bracket through sync.
    ws.drop_ineq(0);
    ws.add_ineq(3);
    d.sync(qp, ws, c);
    EXPECT_EQ(c.indep_ungated_growth, 0);
    EXPECT_FALSE(d.unread());
    EXPECT_GE(d.sigma_lo(), 1e-6);
}

// DepTest conversion: coefficients in the original scaling, pins absorbing the pinned columns.
TEST(DenseIndependence, DepTestConvention) {
    const Index n = 3;
    Eigen::MatrixXd Ae(1, n);
    Ae << 2, 0, 0;
    Eigen::MatrixXd Ai(1, n);
    Ai << 4, 0, 3; // = 2 * Ae row + 3 e_2
    const QpProblem qp = make_qp(n, Ae, Ai);
    WorkingSet ws(n, 1);
    ws.bound_state()[2] = BoundState::kAtLower;
    DenseIndependence d(1e-6);
    QpCounters c;
    d.read_set(qp, ws, Vec::Zero(1), QpOptions{}, c);
    const IndepReading r = d.test(qp, true, 0, c);
    ASSERT_EQ(r.verdict, IndepVerdict::kDependent);
    const DepTest t = d.to_dep_test(qp, ws, r, true, 0);
    EXPECT_EQ(t.verdict, DepVerdict::kDependent);
    EXPECT_FALSE(t.inexact);
    EXPECT_NEAR(t.v_e(0), 2.0, 1e-12);
    EXPECT_NEAR(t.v_pin(2), 3.0, 1e-12);
    EXPECT_NEAR(t.v_pin(0), 0.0, 1e-12);
}

// The walk, option on: a QP whose seed working set is dependent (a duplicated row) solves, and
// the reading released the duplicate.
TEST(DenseIndependence, WalkEntryReadingReleasesSeedDuplicate) {
    Eigen::MatrixXd Ai(2, 2);
    Ai << 1, 1, 2, 2;
    QpProblem qp = make_qp(2, Eigen::MatrixXd(0, 2), Ai);
    qp.g << -1, -2;
    qp.bi << 1, 2;
    qp.lower = Vec::Constant(2, 0.0);
    QpSolution seed;
    seed.x = Vec::Zero(2);
    seed.bound_state.assign(2, BoundState::kFree);
    seed.ineq_active = {true, true};
    QpOptions o;
    o.metric_free_independence = true;
    const QpEngine eng(o, 0, hven::linear::DensePolicy::kNever);
    const QpSolution s = eng.solve(qp, seed);
    ASSERT_EQ(s.status, QpStatus::kOptimal);
    EXPECT_NEAR(s.x(0), 0.0, 1e-8);
    EXPECT_NEAR(s.x(1), 1.0, 1e-8);
    EXPECT_GE(s.counters.indep_readings, 1);
    EXPECT_GE(s.counters.indep_reading_releases, 1);
    EXPECT_EQ(s.counters.entry_dependency_removals, 0);
    QpOptions off;
    const QpSolution s0 = QpEngine(off, 0, hven::linear::DensePolicy::kNever).solve(qp, seed);
    EXPECT_EQ(s0.counters.indep_tests, 0);
    EXPECT_EQ(s0.counters.indep_readings, 0);
}
