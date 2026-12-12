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

#include "qp/support/qp_engine_ordinary_access.h"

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

// The oracle: the test matrix B of design rev C1a, recomputed here: each working row divided by
// its 2-norm over F0 (the columns with lower != upper; no column scale), restricted to the free
// columns.
Eigen::MatrixXd oracle_rows(const QpProblem &qp, const WorkingSet &ws) {
    std::vector<Index> fc;
    for (Index j = 0; j < qp.n(); ++j) {
        if (ws.bound_state()[static_cast<std::size_t>(j)] == BoundState::kFree) {
            fc.push_back(j);
        }
    }
    const auto f0_norm = [&](const Eigen::RowVectorXd &row) {
        double s = 0.0;
        for (Index j = 0; j < qp.n(); ++j) {
            s += qp.lower(j) != qp.upper(j) ? row(j) * row(j) : 0.0;
        }
        return s > 0.0 ? std::sqrt(s) : 1.0;
    };
    const Eigen::MatrixXd Ae = Eigen::MatrixXd(qp.Ae);
    const Eigen::MatrixXd Ai = Eigen::MatrixXd(qp.Ai);
    std::vector<Eigen::VectorXd> rows;
    for (Index r = 0; r < qp.me(); ++r) {
        rows.push_back(Ae.row(r).transpose() / f0_norm(Ae.row(r)));
    }
    for (const Index r : ws.active_ineq()) {
        rows.push_back(Ai.row(r).transpose() / f0_norm(Ai.row(r)));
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
                EXPECT_LT(sn, kDenseFloorTol) << trial << " row " << r;
                if (x.witnessed) {
                    EXPECT_LT(sn, 1e-9) << trial << " row " << r;
                }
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
        1, 1e-7, 0, 0, // near-dependent: s ~ 1e-7 < tau (above the floor)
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

// DESIGN REV 3.4: DEPENDENT is s_hi below the floor (certified below tau_floor); only a WITNESSED
// reading (rho + phi <= tau_D) hands an exact dependency to the Farkas path (DepTest::inexact
// false). Row 0 = 2 e0 (witnessed); row 1 = e0 + 1e-9 e1 (s ~ 1e-9: DEPENDENT, not witnessed);
// row 2 = e0 + 1e-7 e1 (NEAR-DEPENDENT).
TEST(DenseIndependence, DependentBelowTheFloorIsNotWitnessed) {
    Eigen::MatrixXd Ae(1, 3);
    Ae << 1, 0, 0;
    Eigen::MatrixXd Ai(3, 3);
    Ai << 2, 0, 0, 1, 1e-9, 0, 1, 1e-7, 0;
    const QpProblem qp = make_qp(3, Ae, Ai);
    WorkingSet ws(3, 3);
    DenseIndependence d(1e-6);
    QpCounters c;
    d.read_set(qp, ws, Vec::Zero(3), QpOptions{}, c);
    const IndepReading w = d.test(qp, true, 0, c);
    EXPECT_EQ(w.verdict, IndepVerdict::kDependent);
    EXPECT_TRUE(w.witnessed);
    EXPECT_FALSE(d.to_dep_test(qp, ws, w, true, 0).inexact);
    const IndepReading f = d.test(qp, true, 1, c);
    EXPECT_EQ(f.verdict, IndepVerdict::kDependent);
    EXPECT_FALSE(f.witnessed);
    EXPECT_LT(f.s_hi, kDenseFloorTol);
    const DepTest tf = d.to_dep_test(qp, ws, f, true, 1);
    EXPECT_EQ(tf.verdict, DepVerdict::kDependent);
    EXPECT_TRUE(tf.inexact); // no exact certificate from a dependency it did not witness
    const IndepReading nd = d.test(qp, true, 2, c);
    EXPECT_EQ(nd.verdict, IndepVerdict::kNearDependent);
    EXPECT_TRUE(d.to_dep_test(qp, ws, nd, true, 2).inexact);
    EXPECT_EQ(c.indep_dependent, 2);
    EXPECT_EQ(c.indep_witnessed, 1);
}

// DESIGN REV 3.4 / C3, THE DEGRADED STATE: an entry reading whose deficiency the equality rows
// alone carry (e0 and e0 + 3e-7 e1: sigma_min ~ 2.1e-7, between tau_floor and tau) is held, read
// and DEGRADED instead of handed to the default test; the admission target is then the floor, so
// e2 (s = 1, the set's bound ~1.5e-7) is INDEPENDENT. Below the floor (3e-9) the reading stays
// kFixedPart.
TEST(DenseIndependence, DegradedReadingHoldsTheSet) {
    for (const double eta : {3e-7, 3e-9}) {
        Eigen::MatrixXd Ae(2, 3);
        Ae << 1, 0, 0, 1, eta, 0;
        Eigen::MatrixXd Ai(1, 3);
        Ai << 0, 0, 1;
        const QpProblem qp = make_qp(3, Ae, Ai);
        WorkingSet ws(3, 1);
        DenseIndependence d(1e-6);
        QpCounters c;
        const IndepSetReading rd = d.read_set(qp, ws, Vec::Zero(1), QpOptions{}, c);
        EXPECT_EQ(c.indep_fixed_part_readings, 1);
        if (eta > 1e-8) {
            EXPECT_EQ(rd.outcome, IndepSetReading::Outcome::kDegraded);
            EXPECT_TRUE(d.degraded());
            EXPECT_FALSE(d.unread());
            EXPECT_EQ(d.target(), kDenseFloorTol);
            EXPECT_EQ(c.indep_degraded_readings, 1);
            const IndepReading r = d.test(qp, true, 0, c);
            EXPECT_EQ(r.verdict, IndepVerdict::kIndependent);
            EXPECT_LT(r.sig_lo, 1e-6);
            EXPECT_GE(r.sig_lo, kDenseFloorTol);
        } else {
            EXPECT_EQ(rd.outcome, IndepSetReading::Outcome::kFixedPart);
            EXPECT_FALSE(d.degraded());
            EXPECT_EQ(c.indep_degraded_readings, 0);
        }
    }
}

TEST(DenseIndependence, UndecidedBandIsNeverIndependent) {
    // The set's sigma (~1.30e-6) and the candidate's s (~1.20e-6) both in [tau, sqrt2 tau): the
    // grown set's bound sigma s / hypot(sigma, s) ~0.88e-6 < tau, and the measured bracket leaves
    // nothing to re-measure -- neither bound decides.
    const Index n = 3;
    Eigen::MatrixXd Ae(2, n);
    Ae << 1, 0, 0, 1, 1.84e-6, 0;
    Eigen::MatrixXd Ai(1, n);
    Ai << 1, 0, 1.7e-6; // s = rho / sqrt(1 + c^2) ~ 1.2e-6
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

// DESIGN REV C1a: a fixed column is not a variable -- a row's mass on it enters no norm. Row 0
// and row 1 agree on the free columns; row 0 also carries 1e6 on the fixed column 3. They read
// alike (rho, s, verdict); with full-column norms row 0 would be ~e_3, ~1e-6 on F. The DepTest
// maps back to the unscaled rows and states rho in the candidate's full-column units.
TEST(DenseIndependence, FixedColumnMassDoesNotMoveTheReading) {
    Eigen::MatrixXd Ae(1, 4);
    Ae << 1, 0, 0, 0;
    Eigen::MatrixXd Ai(2, 4);
    Ai << 1, 3e-6, 0, 1e6, 1, 3e-6, 0, 0;
    QpProblem qp = make_qp(4, Ae, Ai);
    qp.lower(3) = 0.0;
    qp.upper(3) = 0.0;
    WorkingSet ws(4, 2);
    ws.bound_state()[3] = BoundState::kFixed;
    DenseIndependence d(1e-6);
    QpCounters c;
    d.read_set(qp, ws, Vec::Zero(2), QpOptions{}, c);
    for (Index j = 0; j < 4; ++j) {
        EXPECT_EQ(d.col_scale(j), 1.0) << j; // D = I
    }
    EXPECT_EQ(d.row_scale(false, 0), d.row_scale(false, 1));
    const IndepReading r0 = d.test(qp, true, 0, c);
    const IndepReading r1 = d.test(qp, true, 1, c);
    EXPECT_EQ(r0.verdict, IndepVerdict::kIndependent);
    EXPECT_EQ(r1.verdict, IndepVerdict::kIndependent);
    EXPECT_NEAR(r0.rho, r1.rho, 1e-15);
    EXPECT_NEAR(r0.s_lo, r1.s_lo, 1e-15);
    EXPECT_NEAR(r0.rho, 3e-6, 1e-9);
    const DepTest t0 = d.to_dep_test(qp, ws, r0, true, 0);
    const DepTest t1 = d.to_dep_test(qp, ws, r1, true, 1);
    EXPECT_NEAR(t0.v_e(0), 1.0, 1e-9);
    EXPECT_NEAR(t0.v_pin(3), 1e6, 1e-3); // the fixed column's mass is the pin's
    EXPECT_NEAR(t1.v_pin(3), 0.0, 1e-15);
    EXPECT_EQ(t1.rho, r1.rho); // no fixed-column mass: the reading's rho as it is
    EXPECT_NEAR(t0.rho, r0.rho * Ai.row(1).norm() / Ai.row(0).norm(), 1e-25);
    expect_factor_consistent(d, qp, ws);
}

// DESIGN REV C1a in the exchange: a kFixed pin is not a variable, so its coefficient stays out of
// the support's maximum. The candidate is row 0 (e0) plus 1e-8 e1 plus 1e6 on the fixed column 2:
// near-dependent on row 0; its coefficients are row 0: 1 and the fixed pin: 1e6. Counting the
// fixed pin, row 0 (1 < kappa * 1e6) would fall outside the support and no leaver would exist;
// left out, row 0 is the support, sign-valid (multiplier 1), and the re-test passes.
TEST(DenseIndependenceExchange, FixedPinIsNotInTheSupportMaximum) {
    Eigen::MatrixXd Ai(2, 3);
    Ai << 1, 0, 0, 1, 1e-8, 1e6;
    QpProblem qp = make_qp(3, Eigen::MatrixXd(0, 3), Ai);
    qp.lower(2) = 0.0;
    qp.upper(2) = 0.0;
    WorkingSet ws(3, 2);
    ws.bound_state()[2] = BoundState::kFixed;
    ws.add_ineq(0);
    DenseIndependence d(1e-6);
    QpCounters c;
    const IndepSetReading rs = d.read_set(qp, ws, Vec::Zero(2), QpOptions{}, c);
    ASSERT_EQ(rs.outcome, IndepSetReading::Outcome::kFullRank);
    const IndepReading r = d.test(qp, true, 1, c);
    ASSERT_EQ(r.verdict, IndepVerdict::kDependent); // s ~ 7e-9: below the floor (rev 3.4)
    ASSERT_FALSE(r.witnessed);
    const DepTest t = d.to_dep_test(qp, ws, r, true, 1);
    EXPECT_NEAR(t.v_w(0), 1.0, 1e-9);
    EXPECT_NEAR(t.v_pin(2), 1e6, 1e-3);
    Vec lambda_i = Vec::Zero(2);
    lambda_i(0) = 1.0;
    const QpEngineTestAccess::Pick pick =
        QpEngineTestAccess::supported_exchange(qp, ws, Vec::Zero(2), t, true, 1, BoundState::kFree,
                                               Vec::Zero(0), lambda_i, Vec::Zero(3), d, c);
    ASSERT_TRUE(pick.found);
    EXPECT_TRUE(pick.j_is_ineq);
    EXPECT_EQ(pick.j, 0);
    EXPECT_EQ(c.indep_exchange_no_leaver, 0);
}

// DESIGN REV C7 (cost mechanics): a measured bracket is cached by working set and served again
// with no SVD. The fixture: the equality e1, row 0 = e1 + 1.7e-6 e2 (sigma of {e1, row 0} ~
// 1.2e-6, in [tau, sqrt2 tau)), row 1 = row 2 = e3. Row 2 is dependent on the set {e1, row 0,
// row 1}; exchanging row 1 out leaves {e1, row 0}, on which row 2 (s = 1) reads
// min(sigma_lo, 1)/sqrt2 < tau with sigma_lo carried: the copy re-measures {e1, row 0} once. The
// same exchange re-tested again meets that set in the cache.
TEST(DenseIndependence, ReMeasuredBracketIsCachedBySet) {
    Eigen::MatrixXd Ae(1, 4);
    Ae << 1, 0, 0, 0;
    Eigen::MatrixXd Ai(3, 4);
    // Row 2 = e2 + e3 lies in the set's span; without row 1 (e3) it reads s ~1.2e-6 against a
    // carried sigma_lo ~1.2e-6 (grown-set bound ~0.85e-6): UNDECIDED, the copy re-measured once.
    Ai << 1, 1.7e-6, 0, 0, 0, 0, 1, 0, 0, 1, 1, 0;
    const QpProblem qp = make_qp(4, Ae, Ai);
    WorkingSet ws(4, 3);
    ws.add_ineq(0);
    ws.add_ineq(1);
    DenseIndependence d(1e-6);
    QpCounters c;
    ASSERT_EQ(d.read_set(qp, ws, Vec::Zero(3), QpOptions{}, c).outcome,
              IndepSetReading::Outcome::kFullRank);
    ASSERT_EQ(d.test(qp, true, 2, c).verdict, IndepVerdict::kDependent);
    EXPECT_EQ(c.indep_remeasures, 0);
    const bool first = d.exchange_retest(qp, true, 1, true, 2, c);
    EXPECT_EQ(c.indep_remeasures, 1);
    EXPECT_EQ(c.indep_remeasure_cache_hits, 0);
    const bool second = d.exchange_retest(qp, true, 1, true, 2, c);
    EXPECT_EQ(second, first); // the same bracket, from the cache
    EXPECT_EQ(c.indep_remeasures, 1);
    EXPECT_EQ(c.indep_remeasure_cache_hits, 1);
}

// A chain of admissions each near tau: the carried bracket's lower bound stays below the truth
// at every step (an admission applies the grown-set bound; carrying sigma_lo through a growth as
// through a drop would not).
TEST(DenseIndependence, AdmissionsCarryACertifiedBracket) {
    std::mt19937 rng(99);
    std::normal_distribution<double> nd(0.0, 1.0);
    const Index n = 10;
    for (int trial = 0; trial < 20; ++trial) {
        Eigen::MatrixXd Ae(0, n);
        Eigen::MatrixXd Ai(8, n);
        for (Index i = 0; i < 8; ++i) {
            for (Index j = 0; j < n; ++j) {
                Ai(i, j) = (i == j ? 1.0 : 0.0);
            }
            // each row tilted toward the previous one: separations near tau
            if (i > 0) {
                Ai.row(i) = Ai.row(i - 1) + (2e-6 + 3e-6 * std::abs(nd(rng))) * Ai.row(i);
            }
        }
        const QpProblem qp = make_qp(n, Ae, Ai);
        WorkingSet ws(n, 8);
        DenseIndependence d(1e-6);
        QpCounters c;
        d.read_set(qp, ws, Vec::Zero(8), QpOptions{}, c);
        for (Index r = 0; r < 8; ++r) {
            d.sync(qp, ws, c);
            const IndepReading x = d.test(qp, true, r, c);
            if (x.verdict != IndepVerdict::kIndependent) {
                continue;
            }
            ws.add_ineq(r);
            d.sync(qp, ws, c);
            const double sw = sigma_min_rows(oracle_rows(qp, ws));
            EXPECT_GE(sw, 1e-6 / std::sqrt(2.0)) << trial << " row " << r;
            EXPECT_LE(d.sigma_lo(), sw * (1 + 1e-9) + 1e-15) << trial << " row " << r;
        }
    }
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

// DESIGN REV C4 E2(i), THE EXCHANGE LEMMA: on W = {e1, e2, e3} (sigma = 1), replacing the working
// row e1 by a = (0.5, 10, 0) / norm (c = (0.05, 0.9988, 0)) passes the re-test with no copy, and
// the bracket it certifies for N' = {a, e2, e3} is a lower bound on the oracle -- nearly tight
// here: sigma_A |c_1| / sqrt(1 + ||c||^2) = 0.05 / sqrt(2) = 0.035355 against the true 0.035366.
// e3's coefficient (0) is not certified nonzero: no lemma, and the copy refuses (a lies in
// span{e1, e2}).
TEST(DenseIndependence, ExchangeLemmaCertifiesTheExchangedSet) {
    Eigen::MatrixXd Ai(4, 3);
    Ai << 1, 0, 0, 0, 1, 0, 0.5, 10, 0, 0, 0, 1;
    const QpProblem qp = make_qp(3, Eigen::MatrixXd(0, 3), Ai);
    WorkingSet ws(3, 4);
    ws.add_ineq(0);
    ws.add_ineq(1);
    ws.add_ineq(3);
    DenseIndependence d(1e-6);
    QpCounters c;
    ASSERT_EQ(d.read_set(qp, ws, Vec::Zero(4), QpOptions{}, c).outcome,
              IndepSetReading::Outcome::kFullRank);
    EXPECT_FALSE(d.exchange_retest(qp, true, 3, true, 2, c));
    EXPECT_EQ(c.indep_exchange_lemma_passes, 0);
    EXPECT_TRUE(d.exchange_retest(qp, true, 0, true, 2, c));
    EXPECT_EQ(c.indep_exchange_lemma_passes, 1);
    const Index remeasures = c.indep_remeasures;
    ws.drop_ineq(0);
    ws.add_ineq(2);
    d.sync(qp, ws, c);
    EXPECT_EQ(c.indep_ungated_growth, 0); // the approval's base is the set after the drop
    EXPECT_FALSE(d.unread());
    EXPECT_EQ(c.indep_remeasures, remeasures); // no SVD spent
    const double oracle = sigma_min_rows(oracle_rows(qp, ws));
    EXPECT_GT(d.sigma_lo(), 0.035);
    EXPECT_LE(d.sigma_lo(), oracle * (1.0 + 1e-12));
    expect_factor_consistent(d, qp, ws);
}

// THE EXCHANGE'S LEAVER (design 4.5, qp-indep S1b ruling): the leaver comes from the SUPPORT of
// the dependency (scaled coefficient >= kDenseLeaverSupportKappa * ||c||_inf), the support's
// admissible members are re-tested in ratio order, at most kDenseExchangeTries re-tests. The
// fixtures: an internal near-dependency of the working set (a row p = e_k and its near-twin
// q = (e_k + eta e_{k+1}) / norm, sigma_min ~ eta / 2 = 1e-5, well above tau = 1e-6) makes p a
// leaver the re-test must refuse whenever its coefficient is small against ||c||: removing p
// leaves the candidate's e_k component to q, at distance ~ eta |c_p|. A row e_big orthogonal to
// everything, coefficient 100, is a leaver the re-test passes.
namespace xfix {
constexpr double kEta = 2e-5;
// The candidate's distance from the span: below the floor (DEPENDENT, not witnessed; rev 3.4).
constexpr double kEps = 1e-8;

Eigen::RowVectorXd unit(Index n, Index j) {
    Eigen::RowVectorXd r = Eigen::RowVectorXd::Zero(n);
    r(j) = 1.0;
    return r;
}

// `pairs` (p, q) pairs on columns (2k, 2k+1), then e_big at column 2 * pairs; the candidate (the
// last Ai row) is 100 e_big + sum_k cp[k] e_{2k} + kEps e_last. Rows 2k = p_k, 2k+1 = q_k,
// 2 pairs = e_big; their multipliers: p_k 0 (ratio 0: tried first, ascending), e_big 1.
struct Fixture {
    QpProblem qp;
    WorkingSet ws;
    Index cand = -1;
    Index big = -1;
    Vec lambda_i;
    Fixture(Index pairs, const std::vector<double> &cp, const Eigen::MatrixXd &Ae)
        : ws(2 * pairs + 2, 2 * pairs + 2) {
        const Index n = 2 * pairs + 2;
        const Index mi = 2 * pairs + 2;
        Eigen::MatrixXd Ai = Eigen::MatrixXd::Zero(mi, n);
        for (Index k = 0; k < pairs; ++k) {
            Ai.row(2 * k) = unit(n, 2 * k);
            Ai.row(2 * k + 1) = unit(n, 2 * k) + kEta * unit(n, 2 * k + 1);
        }
        big = 2 * pairs;
        cand = 2 * pairs + 1;
        Ai.row(big) = unit(n, 2 * pairs);
        Ai.row(cand) = 100.0 * unit(n, 2 * pairs) + kEps * unit(n, n - 1);
        for (Index k = 0; k < pairs; ++k) {
            Ai(cand, 2 * k) = cp[static_cast<std::size_t>(k)];
        }
        qp = make_qp(n, Ae.cols() == n ? Ae : Eigen::MatrixXd(0, n), Ai);
        ws = WorkingSet(n, mi);
        for (Index r = 0; r < cand; ++r) {
            ws.add_ineq(r);
        }
        lambda_i = Vec::Zero(mi);
        lambda_i(big) = 1.0;
    }
};

struct Run {
    QpEngineTestAccess::Pick pick;
    QpCounters c;
};

Run run(Fixture &f) {
    DenseIndependence d(1e-6);
    Run out;
    const IndepSetReading rs = d.read_set(f.qp, f.ws, Vec::Zero(f.qp.mi()), QpOptions{}, out.c);
    EXPECT_EQ(rs.outcome, IndepSetReading::Outcome::kFullRank);
    EXPECT_GE(rs.sigma_min, 5e-6);
    const IndepReading r = d.test(f.qp, true, f.cand, out.c);
    EXPECT_EQ(r.verdict, IndepVerdict::kDependent); // s below the floor, not witnessed (rev 3.4)
    EXPECT_FALSE(r.witnessed);
    const DepTest t = d.to_dep_test(f.qp, f.ws, r, true, f.cand);
    const Index before = out.c.indep_exchange_retest_refusals;
    EXPECT_EQ(before, 0);
    out.pick = QpEngineTestAccess::supported_exchange(
        f.qp, f.ws, Vec::Zero(f.qp.mi()), t, true, f.cand, BoundState::kFree, Vec::Zero(f.qp.me()),
        f.lambda_i, Vec::Zero(f.qp.n()), d, out.c);
    return out;
}
} // namespace xfix

// A member outside the support is never the leaver, even at the minimum ratio: p_0's coefficient
// is 5e-4 ||c||_inf (above the old kDepCoeffTol * max, so select_exchange alone takes it at ratio
// 0, and the re-test refuses it); the support's e_big is chosen and passes, no re-test refused.
TEST(DenseIndependenceExchange, LeaverRestrictedToTheSupport) {
    xfix::Fixture f(1, {0.05}, Eigen::MatrixXd(0, 0));
    const xfix::Run r = xfix::run(f);
    ASSERT_TRUE(r.pick.found);
    EXPECT_TRUE(r.pick.j_is_ineq);
    EXPECT_EQ(r.pick.j, f.big);
    EXPECT_EQ(r.c.indep_exchange_retest_refusals, 0);
    EXPECT_EQ(r.c.indep_exchange_retries, 0);
    EXPECT_EQ(r.c.indep_exchange_no_leaver, 0);
}

// The support's members are re-tested in ratio order: p_0 (coefficient 1e-2 ||c||_inf, in the
// support, ratio 0) is refused by the re-test; the next, e_big, passes.
TEST(DenseIndependenceExchange, OrderedRetries) {
    xfix::Fixture f(1, {1.0}, Eigen::MatrixXd(0, 0));
    const xfix::Run r = xfix::run(f);
    ASSERT_TRUE(r.pick.found);
    EXPECT_EQ(r.pick.j, f.big);
    EXPECT_EQ(r.c.indep_exchange_retest_refusals, 1);
    EXPECT_EQ(r.c.indep_exchange_retries, 1);
    // sigma is the chosen leaver's own ratio (m / v of e_big), not the refused member's 0.
    EXPECT_GT(r.pick.sigma, 0.0);
}

// The bound: five support members the re-test refuses ahead of e_big in ratio order; after
// kDenseExchangeTries re-tests the exit gives up (no leaver), e_big never reached.
TEST(DenseIndependenceExchange, RetriesAreBounded) {
    static_assert(kDenseExchangeTries == 4, "the fixture holds kDenseExchangeTries + 1 refusals");
    xfix::Fixture f(5, {1.0, 1.0, 1.0, 1.0, 1.0}, Eigen::MatrixXd(0, 0));
    const xfix::Run r = xfix::run(f);
    EXPECT_FALSE(r.pick.found);
    EXPECT_EQ(r.c.indep_exchange_retest_refusals, 4);
    EXPECT_EQ(r.c.indep_exchange_retries, 3);
}

// A support with no admissible leaver by construction: no re-test is spent, the exit is counted as
// no-leaver, and the add site's implied test / Farkas path read the candidate. p_0's positive
// coefficient is outside the support (5e-4 ||c||_inf) in both cases.
namespace xfix {
Run run_no_leaver(Fixture &f) {
    DenseIndependence d(1e-6);
    Run out;
    const IndepSetReading rs = d.read_set(f.qp, f.ws, Vec::Zero(f.qp.mi()), QpOptions{}, out.c);
    EXPECT_EQ(rs.outcome, IndepSetReading::Outcome::kFullRank);
    const IndepReading r = d.test(f.qp, true, f.cand, out.c);
    EXPECT_EQ(r.verdict, IndepVerdict::kDependent); // s below the floor, not witnessed (rev 3.4)
    EXPECT_FALSE(r.witnessed);
    const DepTest t = d.to_dep_test(f.qp, f.ws, r, true, f.cand);
    out.pick = QpEngineTestAccess::supported_exchange(
        f.qp, f.ws, Vec::Zero(f.qp.mi()), t, true, f.cand, BoundState::kFree, Vec::Zero(f.qp.me()),
        f.lambda_i, Vec::Zero(f.qp.n()), d, out.c);
    return out;
}
} // namespace xfix

// (a) Mandatory: the candidate's 100 e2 is carried by an equality row (e_big left out of W).
TEST(DenseIndependenceExchange, MandatorySupportNamesNoLeaver) {
    Eigen::MatrixXd Ae(1, 4);
    Ae << 0, 0, 1, 0;
    xfix::Fixture f(1, {0.05}, Ae);
    f.ws.drop_ineq(f.big);
    const xfix::Run r = xfix::run_no_leaver(f);
    EXPECT_FALSE(r.pick.found);
    EXPECT_EQ(r.c.indep_exchange_retest_refusals, 0);
    EXPECT_EQ(r.c.indep_exchange_no_leaver, 1);
}

// (b) Wrong sign: e_big's row is -e2, so the candidate's 100 e2 reads coefficient -100 on it.
TEST(DenseIndependenceExchange, WrongSignSupportNamesNoLeaver) {
    xfix::Fixture f(1, {0.05}, Eigen::MatrixXd(0, 0));
    Eigen::MatrixXd Ai = Eigen::MatrixXd(f.qp.Ai);
    Ai.row(f.big) = -xfix::unit(4, 2);
    f.qp.Ai = SpMatRM(Ai.sparseView());
    const xfix::Run r = xfix::run_no_leaver(f);
    EXPECT_FALSE(r.pick.found);
    EXPECT_EQ(r.c.indep_exchange_retest_refusals, 0);
    EXPECT_EQ(r.c.indep_exchange_no_leaver, 1);
}

// DESIGN REV C4 E4a, THE DEGRADED EXCHANGE. The fixture of WrongSignSupportNamesNoLeaver with
// p_0's coefficient in the support (1e-2 ||c||_inf): the target exchange refuses p_0 (N' = {q_0,
// -e_big, a} sits at ~1.4e-7 < tau) and e_big is wrong-signed, so it finds no leaver. The degraded
// exchange takes p_0 -- certified-positive coefficient, N' certified above kDenseFloorTol -- and
// the factor that admits it is DEGRADED, its bracket a lower bound on the oracle.
TEST(DenseIndependenceExchange, DegradedExchangeAtTheFloor) {
    xfix::Fixture f(1, {1.0}, Eigen::MatrixXd(0, 0));
    Eigen::MatrixXd Ai = Eigen::MatrixXd(f.qp.Ai);
    Ai.row(f.big) = -xfix::unit(4, 2);
    f.qp.Ai = SpMatRM(Ai.sparseView());
    DenseIndependence d(1e-6);
    QpCounters c;
    ASSERT_EQ(d.read_set(f.qp, f.ws, Vec::Zero(f.qp.mi()), QpOptions{}, c).outcome,
              IndepSetReading::Outcome::kFullRank);
    const IndepReading r = d.test(f.qp, true, f.cand, c);
    ASSERT_NE(r.verdict, IndepVerdict::kIndependent);
    const DepTest t = d.to_dep_test(f.qp, f.ws, r, true, f.cand);
    const auto pick = [&](bool degraded) {
        return QpEngineTestAccess::supported_exchange(
            f.qp, f.ws, Vec::Zero(f.qp.mi()), t, true, f.cand, BoundState::kFree,
            Vec::Zero(f.qp.me()), f.lambda_i, Vec::Zero(f.qp.n()), d, c, degraded);
    };
    EXPECT_FALSE(pick(false).found);
    EXPECT_EQ(c.indep_exchange_retest_refusals, 1);
    const QpEngineTestAccess::Pick e4 = pick(true);
    ASSERT_TRUE(e4.found);
    EXPECT_TRUE(e4.j_is_ineq);
    EXPECT_EQ(e4.j, 0);
    f.ws.drop_ineq(0);
    f.ws.add_ineq(f.cand);
    d.sync(f.qp, f.ws, c);
    EXPECT_EQ(c.indep_ungated_growth, 0);
    EXPECT_FALSE(d.unread());
    EXPECT_TRUE(d.degraded());
    EXPECT_GE(d.sigma_lo(), kDenseFloorTol);
    EXPECT_LT(d.sigma_lo(), 1e-6);
    EXPECT_LE(d.sigma_lo(), sigma_min_rows(oracle_rows(f.qp, f.ws)) * (1.0 + 1e-12));
    expect_factor_consistent(d, f.qp, f.ws);
}

// DESIGN REV 2 DEFECT 3: the degraded exchange's coefficient certificate divides by sigma_lo^2. W =
// {e0, e0 + 1e-10 e1, e2} reads sigma_min ~7e-11 (tau_sigma 1e-12: NORMAL); e0 + 1e-10 e1 leaves,
// and the bracket keeps that lower bound (interlacing) although {e0, e2} is orthonormal. The
// candidate e2 + 0.5 e0 + 1e-6 e3 names e2 with a coefficient ~0.9: certified only after the
// re-measure (the decayed err is ~1e2), and the exchanged set {e0, a} clears the floor.
TEST(DenseIndependenceExchange, DegradedExchangeReMeasuresBeforeCertifying) {
    const Index n = 4;
    Eigen::MatrixXd Ai = Eigen::MatrixXd::Zero(4, n);
    Ai.row(0) = xfix::unit(n, 0);
    Ai.row(1) = xfix::unit(n, 0) + 1e-10 * xfix::unit(n, 1);
    Ai.row(2) = xfix::unit(n, 2);
    Ai.row(3) = xfix::unit(n, 2) + 0.5 * xfix::unit(n, 0) + 1e-6 * xfix::unit(n, 3);
    const QpProblem qp = make_qp(n, Eigen::MatrixXd(0, n), Ai);
    WorkingSet ws(n, 4);
    for (Index r = 0; r < 3; ++r) {
        ws.add_ineq(r);
    }
    DenseIndependence d(1e-12);
    QpCounters c;
    ASSERT_EQ(d.read_set(qp, ws, Vec::Zero(4), QpOptions{}, c).outcome,
              IndepSetReading::Outcome::kFullRank);
    ws.drop_ineq(1);
    d.sync(qp, ws, c);
    ASSERT_LT(d.sigma_lo(), 1e-9); // the decayed bracket of {e0, e2}
    EXPECT_TRUE(d.exchange_retest(qp, true, 2, true, 3, c, /*floor=*/true));
    EXPECT_EQ(c.indep_floor_remeasures, 1);
    EXPECT_GT(d.sigma_lo(), 0.5);
}

// DESIGN REV 2 DEFECT 4: five pairs (p_k = e_2k, q_k = e_2k + 1e-6 e_2k+1), e_big, and the
// candidate 100 e_big + 0.5 sum_k e_2k + 1e-8 e_last (tau_sigma 1e-7). Each p_k is in the support
// (5e-3
// ||c||_inf) at ratio 0, and N' = W - p_k + a sits at ~5e-9, below the floor (DEPENDENT on the
// copy). The target exchange spends its four re-tests on p_0..p_3. The degraded exchange skips
// those four (refused at the floor on this set), refuses p_4 itself, and takes e_big; without the
// exclusions it repeated p_0..p_3 and gave up at the same cap.
TEST(DenseIndependenceExchange, DegradedExchangeSkipsFloorRefusals) {
    const Index pairs = 5;
    const Index n = 2 * pairs + 2;
    const Index mi = 2 * pairs + 2;
    Eigen::MatrixXd Ai = Eigen::MatrixXd::Zero(mi, n);
    for (Index k = 0; k < pairs; ++k) {
        Ai.row(2 * k) = xfix::unit(n, 2 * k);
        Ai.row(2 * k + 1) = xfix::unit(n, 2 * k) + 1e-6 * xfix::unit(n, 2 * k + 1);
    }
    const Index big = 2 * pairs;
    const Index cand = 2 * pairs + 1;
    Ai.row(big) = xfix::unit(n, big);
    Ai.row(cand) = 100.0 * xfix::unit(n, big) + 1e-8 * xfix::unit(n, n - 1);
    for (Index k = 0; k < pairs; ++k) {
        Ai(cand, 2 * k) = 0.5;
    }
    const QpProblem qp = make_qp(n, Eigen::MatrixXd(0, n), Ai);
    WorkingSet ws(n, mi);
    for (Index r = 0; r < cand; ++r) {
        ws.add_ineq(r);
    }
    Vec lambda_i = Vec::Zero(mi);
    lambda_i(big) = 1.0;
    DenseIndependence d(1e-7);
    QpCounters c;
    ASSERT_EQ(d.read_set(qp, ws, Vec::Zero(mi), QpOptions{}, c).outcome,
              IndepSetReading::Outcome::kFullRank);
    const IndepReading r = d.test(qp, true, cand, c);
    ASSERT_NE(r.verdict, IndepVerdict::kIndependent);
    const DepTest t = d.to_dep_test(qp, ws, r, true, cand);
    const auto pick = [&](bool degraded) {
        return QpEngineTestAccess::supported_exchange(qp, ws, Vec::Zero(mi), t, true, cand,
                                                      BoundState::kFree, Vec::Zero(0), lambda_i,
                                                      Vec::Zero(n), d, c, degraded);
    };
    EXPECT_FALSE(pick(false).found);
    EXPECT_EQ(c.indep_exchange_retest_refusals, kDenseExchangeTries);
    const QpEngineTestAccess::Pick e4 = pick(true);
    EXPECT_EQ(c.indep_e4a_excluded, 4);
    ASSERT_TRUE(e4.found);
    EXPECT_TRUE(e4.j_is_ineq);
    EXPECT_EQ(e4.j, big);
    EXPECT_EQ(c.indep_exchange_retest_refusals, kDenseExchangeTries + 1); // p_4 alone
}

// DESIGN REV 2 R2 (defect 1): the sharp bound. sigma s / hypot(sigma, s) against min(sigma, s) /
// sqrt(2): a candidate at s = 1.38e-8 on a well-conditioned set clears kDenseFloorTol (the sqrt(2)
// refused it: 0.98e-8), and the bound never exceeds the smaller argument or falls below the old.
TEST(DenseIndependence, SharpGrownSetBound) {
    EXPECT_GE(dense_grow_lo(1.0, 1.38e-8), kDenseFloorTol);
    EXPECT_LT(std::min(1.0, 1.38e-8) / std::sqrt(2.0), kDenseFloorTol);
    for (const double a : {1e-9, 1e-6, 1.0}) {
        for (const double b : {1e-9, 1e-6, 1.0}) {
            EXPECT_LE(dense_grow_lo(a, b), std::min(a, b));
            EXPECT_GE(dense_grow_lo(a, b), std::min(a, b) / std::sqrt(2.0) * (1 - 1e-15));
        }
    }
    EXPECT_EQ(dense_grow_lo(std::numeric_limits<double>::infinity(), 3e-7), 3e-7);
    EXPECT_EQ(dense_grow_lo(0.0, 1.0), 0.0);
}

// DESIGN REV 2 R2 item 2: the targeted re-measure. Rows r0 = e1, r1 = e1 + 1.84e-6 e2 (s ~1.3e-6)
// and r2 = e1 + 1.7e-6 e3 (s ~1.2e-6 against either set). On {r0, r1} the admitted bracket is
// [~1.3e-6, ~1.3e-6] and r2 cannot clear tau even at sigma_hi: UNDECIDED, no re-measure (the
// sqrt(2)-trigger re-measured it). Once r1 leaves, sigma_lo survives and sigma_hi resets to 1: the
// verdict now turns on the bracket, the re-measure is taken, and r2 reads INDEPENDENT.
namespace {
struct TargetedFixture {
    QpProblem qp;
    WorkingSet ws{4, 3};
    DenseIndependence d{1e-6};
    QpCounters c;
    TargetedFixture() : qp(make_qp(4, Eigen::MatrixXd(0, 4), rows())) {
        d.read_set(qp, ws, Vec::Zero(3), QpOptions{}, c);
        for (const Index r : {0, 1}) {
            d.sync(qp, ws, c);
            EXPECT_EQ(d.test(qp, true, r, c).verdict, IndepVerdict::kIndependent) << r;
            ws.add_ineq(r);
        }
        d.sync(qp, ws, c);
    }
    static Eigen::MatrixXd rows() {
        Eigen::MatrixXd Ai(3, 4);
        Ai << 1, 0, 0, 0, 1, 1.84e-6, 0, 0, 1, 0, 1.7e-6, 0;
        return Ai;
    }
};
} // namespace

TEST(DenseIndependence, ReMeasureOnlyWhenTheVerdictWouldChange) {
    TargetedFixture f;
    const Index before = f.c.indep_remeasures;
    const IndepReading u = f.d.test(f.qp, true, 2, f.c);
    EXPECT_EQ(u.verdict, IndepVerdict::kUndecided);
    EXPECT_FALSE(u.remeasured);
    EXPECT_EQ(f.c.indep_remeasures, before);
    f.ws.drop_ineq(1);
    f.d.sync(f.qp, f.ws, f.c);
    const IndepReading v = f.d.test(f.qp, true, 2, f.c);
    EXPECT_EQ(v.verdict, IndepVerdict::kIndependent);
    EXPECT_TRUE(v.remeasured);
    EXPECT_EQ(f.c.indep_remeasures, before + 1);
}

// DESIGN REV 2 R2 item 3: the re-measure budget. The targeted fixture's second reading, with the
// solve's re-measures already at max(16, minors / 4): refused, the verdict stays UNDECIDED; with
// the minors grown so the budget admits one more, the re-measure is taken.
TEST(DenseIndependence, ReMeasureBudget) {
    TargetedFixture f;
    f.ws.drop_ineq(1);
    f.d.sync(f.qp, f.ws, f.c);
    f.c.indep_remeasures = 16;
    f.c.minor_iters = 67; // budget max(16, 16) = 16
    const IndepReading u = f.d.test(f.qp, true, 2, f.c);
    EXPECT_EQ(u.verdict, IndepVerdict::kUndecided);
    EXPECT_EQ(f.c.indep_remeasure_budget_refusals, 1);
    EXPECT_EQ(f.c.indep_remeasures, 16);
    f.c.minor_iters = 68; // budget 17
    const IndepReading v = f.d.test(f.qp, true, 2, f.c);
    EXPECT_EQ(v.verdict, IndepVerdict::kIndependent);
    EXPECT_EQ(f.c.indep_remeasures, 17);
    EXPECT_EQ(f.c.indep_remeasure_budget_refusals, 1);
}

// S1n C: the budget's floor is 16. At minor 35 (minors / 4 = 8) a 16th re-measure is taken (a floor
// of 8 refused it: BRITGAS d0_m41 omf's 9th re-measure at minor 34).
TEST(DenseIndependence, ReMeasureBudgetFloor) {
    TargetedFixture f;
    f.ws.drop_ineq(1);
    f.d.sync(f.qp, f.ws, f.c);
    f.c.indep_remeasures = 15;
    f.c.minor_iters = 35; // budget max(16, 8) = 16
    const IndepReading v = f.d.test(f.qp, true, 2, f.c);
    EXPECT_EQ(v.verdict, IndepVerdict::kIndependent);
    EXPECT_TRUE(v.remeasured);
    EXPECT_EQ(f.c.indep_remeasures, 16);
    EXPECT_EQ(f.c.indep_remeasure_budget_refusals, 0);
}

// E4a with a PIN leaver: x_0 pinned at its lower bound, W = {pin 0, -e_1}, the candidate a =
// (-5e-6, 1, 0): -e_1 carries the wrong sign, and the pin's coefficient (the residual on column 0,
// oriented positive at a lower pin) is 5e-6 ||c||_inf, outside the target exchange's support (no
// leaver there) and above kDepCoeffTol. The degraded exchange certifies the coefficient and, on
// the copy with column 0 freed, N' = {-e_1, a} (~5e-6 >= tau: the factor stays NORMAL).
TEST(DenseIndependenceExchange, DegradedExchangeFreesAPin) {
    Eigen::MatrixXd Ai(2, 3);
    Ai << 0, -1, 0, -5e-6, 1, 0;
    const QpProblem qp = make_qp(3, Eigen::MatrixXd(0, 3), Ai);
    WorkingSet ws(3, 2);
    ws.bound_state()[0] = BoundState::kAtLower;
    ws.add_ineq(0);
    DenseIndependence d(1e-6);
    QpCounters c;
    ASSERT_EQ(d.read_set(qp, ws, Vec::Zero(2), QpOptions{}, c).outcome,
              IndepSetReading::Outcome::kFullRank);
    const IndepReading r = d.test(qp, true, 1, c);
    ASSERT_NE(r.verdict, IndepVerdict::kIndependent);
    const DepTest t = d.to_dep_test(qp, ws, r, true, 1);
    Vec lambda_i = Vec::Zero(2);
    lambda_i(0) = 1.0;
    const auto pick = [&](bool degraded) {
        return QpEngineTestAccess::supported_exchange(qp, ws, Vec::Zero(2), t, true, 1,
                                                      BoundState::kFree, Vec::Zero(0), lambda_i,
                                                      Vec::Zero(3), d, c, degraded);
    };
    EXPECT_FALSE(pick(false).found);
    const QpEngineTestAccess::Pick e4 = pick(true);
    ASSERT_TRUE(e4.found);
    EXPECT_FALSE(e4.j_is_ineq);
    EXPECT_EQ(e4.j, 0);
    ws.bound_state()[0] = BoundState::kFree;
    ws.add_ineq(1);
    d.sync(qp, ws, c);
    EXPECT_EQ(c.indep_ungated_growth, 0);
    EXPECT_FALSE(d.degraded());
    EXPECT_GE(d.sigma_lo(), 1e-6);
    EXPECT_LE(d.sigma_lo(), sigma_min_rows(oracle_rows(qp, ws)) * (1.0 + 1e-12));
}

// E4a's sign certificate: on W = {e_0, q = (e_0 + 3e-8 e_1) / norm, e_2} (sigma_min ~2.1e-8,
// measured), the candidate a = (0, 0, 0.3, 1) / norm has coefficient 0.29 on e_2, but the bound
// on its error, ||A r|| / sigma_lo^2 (the residual's rounding floor over 4.4e-16), is ~33: the
// coefficient is not certified, so e_2 is no degraded leaver -- although the copy alone would
// certify N' = {e_0, q, a} above the floor.
TEST(DenseIndependenceExchange, DegradedExchangeNeedsACertifiedCoefficient) {
    Eigen::MatrixXd Ai(4, 4);
    Ai << 1, 0, 0, 0, 1, 3e-8, 0, 0, 0, 0, 1, 0, 0, 0, 0.3, 1;
    const QpProblem qp = make_qp(4, Eigen::MatrixXd(0, 4), Ai);
    WorkingSet ws(4, 4);
    ws.add_ineq(0);
    ws.add_ineq(1);
    ws.add_ineq(2);
    DenseIndependence d(1e-6);
    QpCounters c;
    d.sync(qp, ws, c);
    (void)d.test(qp, true, 3, c); // re-measures the bracket: sigma_lo ~2.1e-8
    ASSERT_GE(d.sigma_lo(), kDenseFloorTol);
    ASSERT_LT(d.sigma_lo(), 1e-7);
    EXPECT_FALSE(d.exchange_retest(qp, true, 2, true, 3, c, /*floor=*/true));
}

// DESIGN REV C4 E4b, THE DEGRADED ADMISSION. On W = {e_0}, a = (1, 5e-7, 0) / norm reads
// NEAR-DEPENDENT (s ~3.5e-7 < tau): never admitted voluntarily, but its grown-set bound (~2.5e-7)
// clears kDenseFloorTol, so the forced admission approves it; sync certifies it under that bound
// (no ungated growth) and the factor is DEGRADED, the bracket a lower bound on the oracle.
TEST(DenseIndependence, ForcedAdmissionEntersDegraded) {
    Eigen::MatrixXd Ai(2, 3);
    Ai << 1, 0, 0, 1, 5e-7, 0;
    const QpProblem qp = make_qp(3, Eigen::MatrixXd(0, 3), Ai);
    WorkingSet ws(3, 2);
    ws.add_ineq(0);
    DenseIndependence d(1e-6);
    QpCounters c;
    ASSERT_EQ(d.read_set(qp, ws, Vec::Zero(2), QpOptions{}, c).outcome,
              IndepSetReading::Outcome::kFullRank);
    ASSERT_EQ(d.test(qp, true, 1, c).verdict, IndepVerdict::kNearDependent);
    EXPECT_TRUE(d.forced_admission(qp, true, 1, c));
    ws.add_ineq(1);
    d.sync(qp, ws, c);
    EXPECT_EQ(c.indep_ungated_growth, 0);
    EXPECT_FALSE(d.unread());
    EXPECT_TRUE(d.degraded());
    EXPECT_GE(d.sigma_lo(), kDenseFloorTol);
    EXPECT_LE(d.sigma_lo(), sigma_min_rows(oracle_rows(qp, ws)) * (1.0 + 1e-12));
}

// The admission keeps the floor: an exact duplicate (DEPENDENT) is refused, and so is a
// near-dependency whose s_hi (~1.27e-8) clears the floor but whose certified grown-set bound does
// not -- on a DEGRADED set at sigma ~1.27e-8 (sigma s / hypot(sigma, s) ~0.9e-8). On a
// well-conditioned set the same separation is admitted (the sharp bound, design rev 2 R2; the
// sqrt(2) bound refused it at ~0.9e-8: NET3 d1_m16's defect).
TEST(DenseIndependence, ForcedAdmissionKeepsTheFloor) {
    {
        Eigen::MatrixXd Ai(3, 3);
        Ai << 1, 0, 0, 1, 0, 0, 1, 1.8e-8, 0;
        const QpProblem qp = make_qp(3, Eigen::MatrixXd(0, 3), Ai);
        WorkingSet ws(3, 3);
        ws.add_ineq(0);
        DenseIndependence d(1e-6);
        QpCounters c;
        ASSERT_EQ(d.read_set(qp, ws, Vec::Zero(3), QpOptions{}, c).outcome,
                  IndepSetReading::Outcome::kFullRank);
        EXPECT_FALSE(d.forced_admission(qp, true, 1, c));
        const IndepReading r = d.test(qp, true, 2, c);
        ASSERT_EQ(r.verdict, IndepVerdict::kNearDependent);
        EXPECT_GE(r.sig_lo, kDenseFloorTol);
        EXPECT_TRUE(d.forced_admission(qp, true, 2, c));
    }
    {
        Eigen::MatrixXd Ae(2, 3);
        Ae << 1, 0, 0, 1, 1.8e-8, 0;
        Eigen::MatrixXd Ai(1, 3);
        Ai << 1, 0, 1.8e-8;
        const QpProblem qp = make_qp(3, Ae, Ai);
        WorkingSet ws(3, 1);
        DenseIndependence d(1e-6);
        QpCounters c;
        ASSERT_EQ(d.read_set(qp, ws, Vec::Zero(1), QpOptions{}, c).outcome,
                  IndepSetReading::Outcome::kDegraded);
        const IndepReading r = d.test(qp, true, 0, c);
        ASSERT_EQ(r.verdict, IndepVerdict::kNearDependent);
        ASSERT_LT(r.sig_lo, kDenseFloorTol);
        EXPECT_FALSE(d.forced_admission(qp, true, 0, c));
    }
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

// qp-indep ruling R2: THE RESIDUAL-AWARE CERTIFICATE of a near-dependency
// (QpEngine::verify_near_dependency_farkas), read through the dense rule's own chain (reading ->
// to_dep_test -> the supported exchange -> the certificate). The fixture: one equality row
// x0 + kRes x1 = 0, the blocker row -x0 <= -(1 + delta) (x0 >= 1 + delta); the blocker is at
// metric-free distance ~kRes from the equality row (below tau_floor: DEPENDENT, not witnessed),
// its support is the mandatory equality row alone (no leaver). The residual kRes x1 is what the
// near-dependency does not cancel: x0 = -kRes x1 reaches 1 + delta iff |x1| may reach
// (1 + delta) / kRes, so feasibility is decided by x1's bound -- exactly the term a certificate
// that dropped the residual would lose.
namespace r2fix {
constexpr double kRes = 1e-8;

struct Out {
    bool found = true;
    bool certified = false;
    QpCounters c;
    QpFarkasCertificate cert;
};

Out run(double delta, double x1_bound) {
    Eigen::MatrixXd Ae(1, 3);
    Ae << 1, kRes, 0;
    Eigen::MatrixXd Ai(1, 3);
    Ai << -1, 0, 0;
    QpProblem qp = make_qp(3, Ae, Ai);
    qp.bi << -(1.0 + delta);
    qp.lower(1) = -x1_bound;
    qp.upper(1) = x1_bound;
    WorkingSet ws(3, 1);
    Out out;
    DenseIndependence d(1e-6);
    const IndepSetReading rs = d.read_set(qp, ws, Vec::Zero(1), QpOptions{}, out.c);
    EXPECT_EQ(rs.outcome, IndepSetReading::Outcome::kFullRank);
    const IndepReading r = d.test(qp, true, 0, out.c);
    EXPECT_EQ(r.verdict, IndepVerdict::kDependent); // s below the floor, not witnessed (rev 3.4)
    EXPECT_FALSE(r.witnessed);
    const DepTest t = d.to_dep_test(qp, ws, r, true, 0);
    EXPECT_TRUE(t.inexact);
    const QpEngineTestAccess::Pick pick =
        QpEngineTestAccess::supported_exchange(qp, ws, Vec::Zero(1), t, true, 0, BoundState::kFree,
                                               Vec::Zero(1), Vec::Zero(1), Vec::Zero(3), d, out.c);
    out.found = pick.found;
    const QpOptions opts;
    const QpEngine eng(opts, 0, hven::linear::DensePolicy::kNever);
    const double row_scale = std::max(1.0, 1.0 + delta);
    out.certified = QpEngineTestAccess::near_dependency_farkas(eng, qp, ws, Vec::Zero(3), pick,
                                                               true, 0, row_scale, opts, out.cert);
    return out;
}
} // namespace r2fix

// Infeasible: |x1| <= 10, so x0 = -kRes x1 stays within 1e-7 of 0 and never reaches 1. Certified;
// the certificate is blocker-shaped (verify_farkas's convention) and its implied bound clears the
// limit.
TEST(DenseIndependenceNearFarkas, InfeasibleThroughTheResidualIsCertified) {
    const r2fix::Out o = r2fix::run(0.0, 10.0);
    EXPECT_FALSE(o.found);
    EXPECT_EQ(o.c.indep_exchange_no_leaver, 1);
    ASSERT_TRUE(o.certified);
    EXPECT_TRUE(o.cert.present);
    EXPECT_TRUE(o.cert.blocker_is_ineq);
    EXPECT_EQ(o.cert.blocker, 0);
    EXPECT_GT(o.cert.implied - o.cert.limit, o.cert.margin);
    EXPECT_EQ(o.cert.residual, 0.0);
}

// Feasible ONLY through the residual: |x1| <= 1e9 lets x0 = -kRes x1 reach 10 (x1 = -1e9), so
// x0 = 1 is feasible. A certificate that dropped the residual column (it carries kRes, far below
// any dependency tolerance) would call this QP infeasible. MUTATION CHECK: drop the residual term
// and this test fails.
TEST(DenseIndependenceNearFarkas, FeasibleThroughTheResidualIsRefused) {
    const r2fix::Out o = r2fix::run(0.0, 1e9);
    EXPECT_FALSE(o.found);
    EXPECT_FALSE(o.certified);
    EXPECT_FALSE(o.cert.present);
}

// An unbounded residual column: no certificate, whatever the rest reads.
TEST(DenseIndependenceNearFarkas, UnboundedResidualColumnRefuses) {
    const r2fix::Out o = r2fix::run(0.0, std::numeric_limits<double>::infinity());
    EXPECT_FALSE(o.certified);
}

// THE MARGIN. |x1| <= 1e8: x0 reaches exactly 1, and the blocker asks x0 >= 1 + delta.
//   delta = 1e-12: infeasible by 1e-12 only, inside the feasibility tolerance (the point x1 = -1e8
//   violates the blocker by 1e-12): refused. MUTATION CHECK: weaken the margin to 0 and this
//   fails.
//   delta = 1: infeasible by 1 (x0 <= 1 < 2): certified.
TEST(DenseIndependenceNearFarkas, MarginTiedToTheFeasibilityTolerance) {
    EXPECT_FALSE(r2fix::run(1e-12, 1e8).certified);
    EXPECT_TRUE(r2fix::run(1.0, 1e8).certified);
}

// Sign validity: a working inequality row enters the aggregate only at a NEGATIVE oriented
// coefficient (multiplier -v >= 0); a positive one (a would-be leaver) is left in the residual and
// read over the box. Blocker -x0 <= -1 (x0 >= 1) against the member x0 <= 5 (coefficient -1,
// aggregated: 0 <= 4, feasible, no certificate) and against -x0 <= 5 (coefficient +1, left out:
// the residual -x0 over [-10, 10] proves nothing; feasible); then the infeasible orientation,
// member x0 >= 5 against blocker x0 <= 1 (coefficient -1, aggregated: 0 <= -4), certified.
TEST(DenseIndependenceNearFarkas, SignInvalidMembersAreNotAggregated) {
    for (const double s : {1.0, -1.0}) {
        Eigen::MatrixXd Ai(2, 2);
        Ai << s, 0, -1, 0; // row 0 the member (x0 <= 5, or -x0 <= 5), row 1 the blocker
        QpProblem qp = make_qp(2, Eigen::MatrixXd(0, 2), Ai);
        qp.bi << 5.0, -1.0;
        WorkingSet ws(2, 2);
        ws.add_ineq(0);
        QpEngineTestAccess::Pick pick;
        pick.sign = 1.0;
        pick.v_e = Vec::Zero(0);
        pick.v_w = Vec::Constant(1, -s); // blocker = (-s) * member
        const QpOptions opts;
        const QpEngine eng(opts, 0, hven::linear::DensePolicy::kNever);
        QpFarkasCertificate cert;
        EXPECT_FALSE(QpEngineTestAccess::near_dependency_farkas(eng, qp, ws, Vec::Zero(2), pick,
                                                                true, 1, 1.0, opts, cert))
            << s;
    }
    // The infeasible orientation for contrast: member -x0 <= -5 (x0 >= 5), blocker x0 <= 1
    // (written -(-x0) <= 1): coefficient -1, sign-valid, aggregate 0 <= -4: certified.
    Eigen::MatrixXd Ai(2, 2);
    Ai << -1, 0, 1, 0;
    QpProblem qp = make_qp(2, Eigen::MatrixXd(0, 2), Ai);
    qp.bi << -5.0, 1.0;
    WorkingSet ws(2, 2);
    ws.add_ineq(0);
    QpEngineTestAccess::Pick pick;
    pick.sign = 1.0;
    pick.v_e = Vec::Zero(0);
    pick.v_w = Vec::Constant(1, -1.0);
    const QpOptions opts;
    const QpEngine eng(opts, 0, hven::linear::DensePolicy::kNever);
    QpFarkasCertificate cert;
    EXPECT_TRUE(QpEngineTestAccess::near_dependency_farkas(eng, qp, ws, Vec::Zero(2), pick, true, 1,
                                                           1.0, opts, cert));
}
