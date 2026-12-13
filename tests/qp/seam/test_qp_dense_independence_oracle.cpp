// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// THE METRIC-FREE INDEPENDENCE TEST AGAINST A DENSE-SVD ORACLE (qp-indep S1; docs/notes/
// 2026-12-qp-independence-test-design.md, section 6 S1 criteria 1-2). Through the
// dense_independence_seam.h hooks every reading of the walk (QpOptions::metric_free_independence
// on) is checked against the oracle computed here from the same explicit rows:
//   - no INDEPENDENT verdict with oracle sigma_min(N) < T (design rev 2 R2: the sharp bound; T the
//   reading's target: tau,
//     or tau_floor while the factor is DEGRADED), nor below the reading's certified sig_lo (the
//     minimum of oracle / sig_lo over the admissions is printed, and for every reading the count
//     of sig_lo above the oracle);
//   - no DEPENDENT verdict with oracle sigma_min(N) >= tau_floor (design rev 3.4), and no
//     WITNESSED one whose distance d from the set's span is not CERTIFIED <= 10 tau_D: d is
//     bounded above by a rigorous double-double bound on ||a - A'c|| (judge_dependent), c the
//     reading's own coefficients (any c bounds d; the bound, not the code judged, carries the
//     rounding) or, failing that, the oracle's own c from a double-double least-squares solve;
//   - no NEAR-DEPENDENT verdict with oracle sigma_min(N) >= tau;
// and every pass the dense path holds after its reading is full rank (rank at 1e-9 relative, and
// sigma_min >= T / 2, T = tau, or tau_floor on a DEGRADED pass). N is the grown set in the rule's
// own matrix (a pin joins as a row e_j'). The QPs: the in-repo degeneracy fixtures; and, when
// HVEN_QPINDEP_SET names a list file
// ("<id> <dump path>" lines, relative paths resolved against HVEN_QPINDEP_CORPUS), the S1 21-QP
// set (a measurement run, skipped otherwise). Statuses are printed, never pinned: they depend on
// backend floating point (the invariants above hold on every backend).

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#ifndef HVEN_TEST_DEGEN_DEBUG_STRIDE
#define HVEN_TEST_DEGEN_DEBUG_STRIDE 3
#endif

#include <hven/detail/linear/dense_spectral.h>
#include <hven/detail/qp/walk/dense_independence_seam.h>
#include <hven/detail/qp/walk/walk_engine.h>

#include "qp/support/double_double.h"
#include "qp/support/qp_dump.h"
#include "support/route_reference.h"

using namespace hven;
using namespace hven::detail;
using hven::test_support::QpDump;
using Seam = hven::detail::testing::QpIndepSeam;
using hven::test_support::DD;

namespace {

constexpr double kOracleCostCap = 4e9; // n_F * m * min(n_F, m) flops per oracle SVD
// The oracle's own double-double least-squares solve, order (n_F + m): (n_F + m)^3 dd flops.
constexpr double kOracleDdCostCap = 2e8;

struct Tally {
    long tests = 0;
    long skipped = 0;
    long false_independent = 0;
    long false_dependent = 0;
    long false_near = 0;
    // UNDECIDED with the oracle's grown-set sigma_min >= 1.01 x the reading's target: a candidate
    // the bracket refused that the set admits with margin (design rev 2's dead zone).
    // The 1% is the certified bracket's own slack, not a tolerance hiding cases: on BRITGAS m39
    // at N1 (ffe358c38) 3 of 91 UNDECIDED verdicts have oracle sigma in [1.00, 1.01) x target
    // (1.0000, 1.0000, 1.0050), none at or above 1.01; a lower bound cannot certify a sigma that
    // sits on its target.
    long undecided_admissible = 0;
    // Witnessed DEPENDENT verdicts below the floor that the reading's own c did not certify and
    // the oracle's own dd least-squares c did (printed: dep_own_c), and those over its cost cap.
    long dep_own_c = 0;
    long dep_skipped = 0;
    long bound_above_oracle = 0; // any verdict: the certified sig_lo above the oracle
    double min_admit_ratio = std::numeric_limits<double>::infinity(); // oracle / sig_lo, INDEP.
    long passes = 0;
    long passes_skipped = 0;
    long deficient_passes = 0;
    long degraded_passes = 0;
    double worst_pass_sigma = std::numeric_limits<double>::infinity();
};

bool svd(const Mat &a, Vec &s, Mat &v) {
    return hven::linear::dense_svd_right(a, s, v, 1) == 0 && s.allFinite();
}

double cost(const Mat &a) {
    const auto r = static_cast<double>(a.rows());
    const auto c = static_cast<double>(a.cols());
    return r * c * std::min(r, c);
}

// The oracle's verdict on a WITNESSED DEPENDENT reading whose grown set sits below the floor:
// false unless a coefficient vector c certifies, by the rigorous dd bound, a distance of a from
// span(A') at most 10 tau_D. The reading's c is tried first -- it is only a candidate certificate,
// evaluated here from the explicit rows, so the judged code cannot make it pass by rounding (a
// cancelling c is caught by the bound's |A'||c| term, test RoundingCannotHideAResidual) -- then
// the oracle's own c, the least-squares solution of [I A'; A 0][r; c] = [a; 0] in dd.
enum class DepJudge : std::uint8_t { kCertifiedByReading, kCertifiedByOracle, kFalse, kSkipped };

DepJudge judge_witnessed_dependent(const Mat &at, const Vec &a, const Vec &c_reading,
                                   double *dist_ub = nullptr) {
    const Index nf = at.rows();
    const Index m = at.cols();
    const double cap = 10.0 * kDenseWitnessTol;
    double ub = std::numeric_limits<double>::infinity();
    if (c_reading.size() == m) {
        std::vector<DD> c(static_cast<std::size_t>(m));
        for (Index j = 0; j < m; ++j) {
            c[static_cast<std::size_t>(j)] = DD(c_reading(j));
        }
        ub = hven::test_support::dd_residual_upper_bound(at, a, c);
    }
    if (dist_ub != nullptr) {
        *dist_ub = ub;
    }
    if (ub <= cap) {
        return DepJudge::kCertifiedByReading;
    }
    const auto dim = static_cast<double>(nf + m);
    if (dim * dim * dim > kOracleDdCostCap) {
        return DepJudge::kSkipped;
    }
    const Index k = nf + m;
    const auto uk = static_cast<std::size_t>(k);
    std::vector<DD> K(uk * uk);
    std::vector<DD> rhs(uk);
    for (Index i = 0; i < nf; ++i) {
        K[static_cast<std::size_t>(i) * uk + static_cast<std::size_t>(i)] = DD(1.0);
        rhs[static_cast<std::size_t>(i)] = DD(a(i));
        for (Index j = 0; j < m; ++j) {
            K[static_cast<std::size_t>(i) * uk + static_cast<std::size_t>(nf + j)] = DD(at(i, j));
            K[static_cast<std::size_t>(nf + j) * uk + static_cast<std::size_t>(i)] = DD(at(i, j));
        }
    }
    std::vector<DD> y;
    if (!hven::test_support::dd_solve(K, k, rhs, y)) {
        return DepJudge::kFalse; // no own certificate (fail closed)
    }
    const std::vector<DD> c(y.begin() + nf, y.end());
    const double own = hven::test_support::dd_residual_upper_bound(at, a, c);
    if (dist_ub != nullptr) {
        *dist_ub = std::min(ub, own);
    }
    return own <= cap ? DepJudge::kCertifiedByOracle : DepJudge::kFalse;
}

Tally run_checked(const QpDump &d, QpOptions opts, QpSolution &out) {
    Tally t;
    const double tau = opts.independence_sigma_tol;
    Seam::on_test = [&](const Mat &at, const Vec &a, const IndepReading &r) {
        ++t.tests;
        const Index nf = at.rows();
        const Index m = at.cols();
        Mat nt(nf, m + 1);
        if (m > 0) {
            nt.leftCols(m) = at;
        }
        nt.col(m) = a;
        if (cost(nt) > kOracleCostCap) {
            ++t.skipped;
            return;
        }
        double sn = 0.0;
        Vec s;
        Mat v;
        if (nf > 0 && m + 1 <= nf) {
            if (!svd(nt, s, v)) {
                ++t.skipped;
                return;
            }
            sn = s.minCoeff();
        }
        // The distance of a from the span of the rows (pseudo-inverse, cut 1e-14 sigma_max).
        double dist = a.norm();
        if (m > 0 && nf > 0) {
            if (!svd(at, s, v)) {
                ++t.skipped;
                return;
            }
            const double cut = 1e-14 * s.maxCoeff();
            const Vec va = v.transpose() * (at.transpose() * a);
            Vec c = Vec::Zero(m);
            for (Index k = 0; k < s.size(); ++k) {
                if (s(k) > cut) {
                    c += v.col(k) * (va(k) / (s(k) * s(k)));
                }
            }
            dist = (a - at * c).norm();
        }
        if (std::getenv("HVEN_QPINDEP_VERBOSE") != nullptr) { // a measurement aid, test-side
            std::printf("T %ld v=%d rho=%.3e phi=%.1e c=%.3e s_hi=%.3e s_lo=%.3e sig=[%.3e,%.3e] "
                        "re=%d nf=%ld m=%ld oracle_sn=%.3e d=%.3e wit=%d target=%.3e\n",
                        t.tests, static_cast<int>(r.verdict), r.rho, r.phi, r.c_norm, r.s_hi,
                        r.s_lo, r.sig_lo, r.sig_hi, r.remeasured ? 1 : 0, static_cast<long>(nf),
                        static_cast<long>(m), sn, dist, r.witnessed ? 1 : 0, r.target);
        }
        const bool above = sn < r.sig_lo * (1 - 1e-9) - 1e-14;
        t.bound_above_oracle += above ? 1 : 0;
        if (r.verdict == IndepVerdict::kIndependent) {
            if (sn < r.target * (1 - 1e-9) || above) { // design rev 2 R2: no sqrt(2) slack
                ++t.false_independent;
            }
            if (r.sig_lo > 0.0) {
                t.min_admit_ratio = std::min(t.min_admit_ratio, sn / r.sig_lo);
            }
        }
        // The pseudo-inverse distance above is a double estimate (printed only): a witnessed
        // verdict is judged by the rigorous bound (judge_witnessed_dependent; S1k step 2a read
        // min(dist, ||a - A'c||) in double, the latter with no rounding term).
        if (r.verdict == IndepVerdict::kDependent) {
            if (sn >= kDenseFloorTol) {
                ++t.false_dependent;
            } else if (r.witnessed) {
                switch (judge_witnessed_dependent(at, a, r.c)) {
                case DepJudge::kCertifiedByReading:
                    break;
                case DepJudge::kCertifiedByOracle:
                    ++t.dep_own_c;
                    break;
                case DepJudge::kSkipped:
                    ++t.dep_skipped;
                    break;
                case DepJudge::kFalse:
                    ++t.false_dependent;
                    break;
                }
            }
        }
        if (r.verdict == IndepVerdict::kNearDependent && sn >= tau) {
            ++t.false_near;
        }
        if (r.verdict == IndepVerdict::kUndecided && sn >= 1.01 * r.target) {
            ++t.undecided_admissible;
        }
    };
    Seam::on_pass = [&](const Mat &at, Index, bool degraded) {
        ++t.passes;
        t.degraded_passes += degraded ? 1 : 0;
        if (at.cols() == 0) {
            return;
        }
        if (at.cols() > at.rows()) {
            ++t.deficient_passes;
            t.worst_pass_sigma = 0.0;
            return;
        }
        if (cost(at) > kOracleCostCap) {
            ++t.passes_skipped;
            return;
        }
        Vec s;
        Mat v;
        if (!svd(at, s, v)) {
            ++t.passes_skipped;
            return;
        }
        const double smin = s.minCoeff();
        t.worst_pass_sigma = std::min(t.worst_pass_sigma, smin);
        Index rank = 0;
        for (Index k = 0; k < s.size(); ++k) {
            rank += s(k) > 1e-9 * s.maxCoeff() ? 1 : 0;
        }
        if (rank < at.cols() || smin < (degraded ? kDenseFloorTol : tau) / 2.0) {
            ++t.deficient_passes;
        }
    };
    opts.metric_free_independence = true;
    try {
        out = hven::test_support::solve_qp_dump(d, opts);
    } catch (...) {
        Seam::reset();
        throw;
    }
    Seam::reset();
    return t;
}

const char *status_name(QpStatus s) {
    switch (s) {
    case QpStatus::kOptimal:
        return "optimal";
    case QpStatus::kInfeasible:
        return "infeasible";
    case QpStatus::kIterationLimit:
        return "iteration_limit";
    case QpStatus::kNumericalError:
        return "numerical_error";
    default:
        return "other";
    }
}

// The last check()'s Tally::undecided_admissible (read by Rev2Fixtures).
long g_last_undecided_admissible = 0;

QpSolution check(const std::string &id, const QpDump &d, bool on_arm, double tau) {
    QpOptions o = d.opts;
    if (on_arm) {
        o.converged_refinement = true;
        o.strict_row_certificate = true;
    }
    o.independence_sigma_tol = tau;
    QpSolution s;
    const Tally t = run_checked(d, o, s);
    const QpCounters &c = s.counters;
    std::printf(
        "INDEP %s %s tau=%.0e status=%s minors=%ld facts=%ld tests=%ld skipped=%ld "
        "falseI=%ld falseD=%ld falseN=%ld passes=%ld pass_skipped=%ld deficient=%ld "
        "worst_sigma=%.3e I=%ld D=%ld N=%ld U=%ld remeasure=%ld qr_upd=%ld refresh=%ld "
        "ungated=%ld readings=%ld releases=%ld stuck=%ld fixed=%ld fallbacks=%ld cap=%ld "
        "x_impl=%ld x_exch=%ld x_pass=%ld x_end=%ld retest_ref=%ld retries=%ld jump_ref=%ld "
        "mand=%ld fcert=%ld fref=%ld cache=%ld bound_above=%ld min_admit_ratio=%.3e wit=%ld "
        "deg_read=%ld deg_pass=%ld seam_deg_pass=%ld normal_ret=%ld lemma=%ld x_deg_exch=%ld "
        "x_deg_admit=%ld lockouts=%ld marginal_drops=%ld r1_reads=%ld r1_holds=%ld undec_adm=%ld "
        "dep_own_c=%ld dep_skipped=%ld\n",
        id.c_str(), on_arm ? "on" : "base", tau, status_name(s.status),
        static_cast<long>(c.minor_iters), static_cast<long>(c.factorizations), t.tests, t.skipped,
        t.false_independent, t.false_dependent, t.false_near, t.passes, t.passes_skipped,
        t.deficient_passes, t.worst_pass_sigma, static_cast<long>(c.indep_independent),
        static_cast<long>(c.indep_dependent), static_cast<long>(c.indep_near_dependent),
        static_cast<long>(c.indep_undecided), static_cast<long>(c.indep_remeasures),
        static_cast<long>(c.indep_qr_updates), static_cast<long>(c.indep_qr_refreshes),
        static_cast<long>(c.indep_ungated_growth), static_cast<long>(c.indep_readings),
        static_cast<long>(c.indep_reading_releases), static_cast<long>(c.indep_reading_stuck),
        static_cast<long>(c.indep_fixed_part_readings),
        static_cast<long>(c.indep_reading_fallbacks), static_cast<long>(c.indep_cap_passes),
        static_cast<long>(c.indep_exit_implied), static_cast<long>(c.indep_exit_exchange),
        static_cast<long>(c.indep_exit_passover), static_cast<long>(c.indep_exit_end),
        static_cast<long>(c.indep_exchange_retest_refusals),
        static_cast<long>(c.indep_exchange_retries), static_cast<long>(c.indep_dual_jump_refusals),
        static_cast<long>(c.indep_exchange_no_leaver),
        static_cast<long>(c.indep_farkas_certificates), static_cast<long>(c.indep_farkas_refusals),
        static_cast<long>(c.indep_remeasure_cache_hits), t.bound_above_oracle, t.min_admit_ratio,
        static_cast<long>(c.indep_witnessed), static_cast<long>(c.indep_degraded_readings),
        static_cast<long>(c.indep_degraded_passes), t.degraded_passes,
        static_cast<long>(c.indep_normal_returns), static_cast<long>(c.indep_exchange_lemma_passes),
        static_cast<long>(c.indep_exit_degraded_exchange),
        static_cast<long>(c.indep_exit_degraded_admission),
        static_cast<long>(c.indep_exchange_lockouts), static_cast<long>(c.indep_marginal_drops),
        static_cast<long>(c.indep_marginal_cert_reads),
        static_cast<long>(c.indep_marginal_cert_holds), t.undecided_admissible, t.dep_own_c,
        t.dep_skipped);
    std::fflush(stdout);
    g_last_undecided_admissible = t.undecided_admissible;
    // Ruling R2: a verified near-dependency certificate ends the solve kInfeasible, unless the
    // rounding re-check refused it (then kNumericalError, counted farkas_rounding_refusals).
    if (c.indep_farkas_certificates > 0 && c.farkas_rounding_refusals == 0) {
        EXPECT_EQ(s.status, QpStatus::kInfeasible) << id;
    }
    EXPECT_EQ(t.false_independent, 0) << id;
    EXPECT_EQ(t.false_dependent, 0) << id;
    EXPECT_EQ(t.dep_skipped, 0) << id; // every witnessed verdict below the floor is judged
    EXPECT_EQ(t.false_near, 0) << id;
    EXPECT_EQ(t.deficient_passes, 0) << id;
    // Over-cap passes are legitimate (the default test decides there): the dense rule must have
    // read the set or been capped out, and a solve it never read made no dense decision.
    EXPECT_GT(c.indep_readings + c.indep_cap_passes, 0) << id;
    if (c.indep_readings == 0) {
        EXPECT_GT(c.indep_cap_passes, 0) << id;
        EXPECT_EQ(c.indep_tests, 0) << id;
    }
    return s;
}

} // namespace

TEST(QpDenseIndependenceOracle, DegeneracyFixtures) {
    std::vector<std::string> names = {"Ad_NET3_m42_main.txt", "Ad_NET3_m11_main.txt",
                                      "Ad_NET3_d1_m0_main.txt", "Ad_ACOPP118_m9_main.txt",
                                      "Ad_ACOPP118_m10_main.txt"};
    const std::size_t total = names.size();
#if !HVEN_TEST_RELEASE_BUILD
    // Release runs ALL fixtures (598 s there). A non-Release build is 6-15x slower on the dense
    // oracle (the full set exceeded the 6000 s ctest budget in Debug), so it runs a deterministic
    // subset: the fixtures in sorted order, every kDebugStride-th one, plus always the first and
    // the last (stride 3 of 5 drops Ad_NET3_d1_m0, which alone is 575 of the 599 Release seconds).
    // Every assertion is unchanged; only the set of fixtures differs.
    constexpr std::size_t kDebugStride = HVEN_TEST_DEGEN_DEBUG_STRIDE;
    std::sort(names.begin(), names.end());
    std::vector<std::string> subset;
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (i % kDebugStride == 0 || i + 1 == names.size()) {
            subset.push_back(names[i]);
        }
    }
    names = subset;
#endif
    std::printf("DEGEN_FIXTURES ran=%zu of total=%zu (%s build)\n", names.size(), total,
                HVEN_TEST_RELEASE_BUILD ? "Release: all" : "non-Release: deterministic subset");
    for (const std::string &nm : names) {
        const auto t0 = std::chrono::steady_clock::now();
        const QpDump d =
            hven::test_support::load_qp_dump(std::string(HVEN_QP_DEGEN_FIXTURES) + "/" + nm);
        for (const bool on_arm : {false, true}) {
            check(nm.c_str(), d, on_arm, 1e-6);
        }
        std::printf("DEGEN_FIXTURE %s %.1f s\n", nm.c_str(),
                    std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
        std::fflush(stdout);
    }
}

namespace {

// THE PORTABLE STATUS CONTRACT (every route): the status is optimal, infeasible or an honest
// failure (iteration_limit, numerical_error), and an optimal point is primal feasible at the
// corpus judge's tolerance 1e-6 (tests/qp/oracle_harness/judge.py), relative to
// max(1, |b|, |a_j x_j|). Stationarity is NOT re-checked here: the solution's multipliers are not
// in the QpProblem-header convention on these dumps (a probe read 0.74 relative on SPANHYD m12,
// a point the judge's x-only stationarity classes correct), and the judge itself recomputes
// multipliers from x; the optimality of these points off the reference route rests on the corpus
// judge (Mac lane, 943627403: every off-route point correct_optimal at 1e-6 and 1e-8).
// An infeasible verdict is checked by check() itself (ruling R2). The path -- which status,
// minors, R1 counters -- is pinned on the reference route only (support/route_reference.h; on m8
// tests/qp/support/portable_status.h is the helper for this, to adopt when qp-indep is rebased).
void expect_portable_status(const std::string &id, const QpDump &d, const QpSolution &s) {
    const QpStatus st = s.status;
    EXPECT_TRUE(st == QpStatus::kOptimal || st == QpStatus::kInfeasible ||
                st == QpStatus::kIterationLimit || st == QpStatus::kNumericalError)
        << id << " " << status_name(st);
    if (st != QpStatus::kOptimal) {
        return;
    }
    constexpr double kTol = 1e-6;
    const QpProblem &qp = d.qp;
    const Vec &x = s.x;
    ASSERT_EQ(x.size(), qp.n()) << id;
    double primal = 0.0;
    const auto row_miss = [&](const SpMatRM &A, const Vec &b, Index r, bool eq) {
        double ax = 0.0;
        double sc = std::max(1.0, std::abs(b(r)));
        for (SpMatRM::InnerIterator it(A, r); it; ++it) {
            ax += it.value() * x(it.col());
            sc = std::max(sc, std::abs(it.value() * x(it.col())));
        }
        const double miss = eq ? std::abs(ax - b(r)) : std::max(0.0, ax - b(r));
        primal = std::max(primal, miss / sc);
    };
    for (Index r = 0; r < qp.me(); ++r) {
        row_miss(qp.Ae, qp.be, r, true);
    }
    for (Index r = 0; r < qp.mi(); ++r) {
        row_miss(qp.Ai, qp.bi, r, false);
    }
    for (Index j = 0; j < qp.n(); ++j) {
        const double sc = std::max(1.0, std::abs(x(j)));
        primal = std::max(primal, std::max(0.0, qp.lower(j) - x(j)) / sc);
        primal = std::max(primal, std::max(0.0, x(j) - qp.upper(j)) / sc);
    }
    EXPECT_LE(primal, kTol) << id << " primal";
}

// The route of a Rev2 cell, recorded off the reference build.
void record_route(const std::string &key, const QpSolution &s) {
    hven::test_support::record_off_reference_route(
        key, std::string("status=") + status_name(s.status) +
                 " minors=" + std::to_string(s.counters.minor_iters) +
                 " lockouts=" + std::to_string(s.counters.indep_exchange_lockouts) +
                 " r1_reads=" + std::to_string(s.counters.indep_marginal_cert_reads) +
                 " r1_holds=" + std::to_string(s.counters.indep_marginal_cert_holds));
}

} // namespace

// DESIGN REVISION 2 (qp-indep s1i), the representatives of its loss classes, each on the arm it
// was lost in (bmf: the base arm, omf: the on arm; tau_sigma 1e-6): SPANHYD d0_m12 (G1, the
// degenerate-vertex lockout: R3's trigger at the honest end), NET3 d1_m16 (G2, a forced exchange
// refused at the floor through the sqrt(2)), ACOPP118 d0_m7 (the knife edge: a marginal release at
// pass 8, R1's condition), BRITGAS d0_m39 (the dead zone [tau, sqrt(2) tau): UNDECIDED verdicts
// with no re-measure). The oracle's zero-false criterion on every one; the step-0 counters pinned.
TEST(QpDenseIndependenceOracle, Rev2Fixtures) {
    const auto load = [](const char *nm) {
        return hven::test_support::load_qp_dump(std::string(HVEN_QP_DEGEN_FIXTURES) + "/" + nm);
    };
    {
        // N1 (ffe358c38): the null-space EQP on certified passes takes this G1 representative
        // past the degenerate-vertex lockout (through S1n C: numerical_error in 28 minors, one
        // lockout) to kOptimal in 59 minors, no lockout. Judged independently before this pin
        // moved: the corpus oracle (tests/qp/oracle_harness/judge.py, the same dump, arm bmf)
        // classes the point correct_optimal -- primal_rel 3.5e-15, stationarity and
        // complementarity 0 with sign-respecting multipliers, a vertex (no free face: the
        // second-order check is vacuous), objective -286148618.441157 against the IPOPT KKT
        // point's -286148618.440910 (rel. gap -1.1e-12). The lockout count is pinned as what it
        // is now, a regression sentinel for the path.
        const QpDump d = load("Ad_SPANHYD_m12_main.txt");
        const QpSolution s = check("SPANHYD_m12", d, false, 1e-6);
        expect_portable_status("SPANHYD_m12", d, s);
#if HVEN_TEST_ROUTE_REFERENCE
        EXPECT_EQ(s.status, QpStatus::kOptimal);
        EXPECT_EQ(s.counters.indep_exchange_lockouts, 0);
#else
        record_route("SPANHYD_m12", s);
#endif
    }
    const QpDump net3 = load("Ad_NET3_d1_m16_soc.txt");
    for (const bool on_arm : {false, true}) {
        // R2 item 1: the forced exchange at s = 1.38e-8 clears the floor under the sharp bound.
        const QpSolution s = check("NET3_d1m16", net3, on_arm, 1e-6);
        expect_portable_status("NET3_d1m16", net3, s);
#if HVEN_TEST_ROUTE_REFERENCE
        EXPECT_EQ(s.status, QpStatus::kOptimal) << on_arm;
#else
        record_route(on_arm ? "NET3_d1m16_on" : "NET3_d1m16_base", s);
#endif
    }
    const QpDump m7 = load("Ad_ACOPP118_m7_main.txt");
    {
        const QpSolution s = check("ACOPP118_m7", m7, false, 1e-6);
        expect_portable_status("ACOPP118_m7", m7, s);
#if HVEN_TEST_ROUTE_REFERENCE
        EXPECT_EQ(s.status, QpStatus::kOptimal);
#else
        record_route("ACOPP118_m7_base", s);
#endif
    }
    {
        // Through S1n C, at tau 1e-7 the pass-8 marginal release was read by R1 and the
        // certificate held (8 minors). Since N1 the walk takes another path (18 minors): R1 reads
        // 4 marginal releases and none certifies, and the point is still optimal (the corpus
        // oracle classes this dump's bmf point correct_optimal at tau 1e-6). R1 is not needed
        // here any more; its real-fixture hold is pinned on BRITGAS m39 below. The reads stay
        // pinned: R1 is still consulted on this fixture.
        // Off the reference route (macOS / Accelerate, Mac lane at 943627403) m7 solves in 2
        // minors from its warm seed (already the optimal face): no candidate is ever read, so
        // R1 has nothing to read; the point is correct_optimal by the corpus judge.
        const QpSolution s = check("ACOPP118_m7_t7", m7, false, 1e-7);
        expect_portable_status("ACOPP118_m7_t7", m7, s);
#if HVEN_TEST_ROUTE_REFERENCE
        EXPECT_EQ(s.status, QpStatus::kOptimal);
        EXPECT_GT(s.counters.indep_marginal_cert_reads, 0);
#else
        record_route("ACOPP118_m7_t7", s);
#endif
    }
    {
        const QpSolution s = check("ACOPP118_m7", m7, true, 1e-6);
        expect_portable_status("ACOPP118_m7_on", m7, s);
#if HVEN_TEST_ROUTE_REFERENCE
        EXPECT_EQ(s.status, QpStatus::kOptimal);
#else
        record_route("ACOPP118_m7_on", s);
#endif
    }
    {
        const QpDump d = load("Ad_BRITGAS_m39_main.txt");
        const QpSolution s = check("BRITGAS_m39", d, false, 1e-6);
        expect_portable_status("BRITGAS_m39", d, s);
        // R2: the dead zone is closed -- no UNDECIDED verdict on a candidate the oracle admits
        // with 1% margin (338 UNDECIDED, nearly all such, before the sharp bound and the targeted
        // re-measure; the UNDECIDED left sit on a set at sigma ~tau, honestly below it).
        EXPECT_EQ(g_last_undecided_admissible, 0);
        // R1 on a real fixture (moved here from ACOPP118 m7 at tau 1e-7 with N1): one of the
        // marginal releases R1 reads on this walk certifies, the member held. After N1, R1 holds
        // on 120 of 1872 corpus cells (936 QPs x bmf/omf), 63 + 60 holds in 2035 reads.
        // Reference route only: off it (macOS / Accelerate) m39 solves optimal in 2 minors from
        // its warm seed (correct_optimal by the corpus judge) and R1 is never reached.
#if HVEN_TEST_ROUTE_REFERENCE
        EXPECT_EQ(s.status, QpStatus::kNumericalError);
        EXPECT_GT(s.counters.indep_marginal_cert_holds, 0);
#else
        record_route("BRITGAS_m39", s);
#endif
    }
}

// THE JUDGE JUDGED (reviewer step on S1k step 2a): the witnessed-DEPENDENT check on synthetic
// readings, where the truth is known exactly.
namespace {
double oracle_grown_sigma(const Mat &at, const Vec &a) {
    Mat nt(at.rows(), at.cols() + 1);
    nt << at, a;
    Vec s;
    Mat v;
    EXPECT_TRUE(svd(nt, s, v));
    return s.minCoeff();
}
} // namespace

// A cancelling c: A' = [e1 e1 e1] (2 x 3), c = (2^53, 1, -2^53), a = 0. Exactly A'c = e1, so the
// true residual is 1; summed left to right in double, 2^53 + 1 rounds to 2^53 and the residual
// reads 0. The dd bound must not be fooled (and a plain double ||a - A'c|| -- S1k 2a's check --
// can be, depending on the summation order the compiler picks).
TEST(QpDenseIndependenceOracleJudge, RoundingCannotHideAResidual) {
    Mat at = Mat::Zero(2, 3);
    at.row(0).setOnes();
    const Vec a = Vec::Zero(2);
    Vec c(3);
    c << std::ldexp(1.0, 53), 1.0, -std::ldexp(1.0, 53);
    std::vector<DD> cd = {DD(c(0)), DD(c(1)), DD(c(2))};
    EXPECT_GE(hven::test_support::dd_residual_upper_bound(at, a, cd), 1.0);
    volatile double naive = c(0);
    naive = naive + c(1);
    naive = naive + c(2);
    std::printf("cancelling c: left-to-right double residual %.3e (true 1)\n", std::fabs(naive));
}

// A false DEPENDENT verdict on an independent row: A' = [e1 e2], a = e3. The grown set is
// orthonormal (oracle sigma 1 >= the floor) and no c brings a within 10 tau_D of the span.
TEST(QpDenseIndependenceOracleJudge, FalseDependentOnAnIndependentRowIsFlagged) {
    Mat at = Mat::Zero(3, 2);
    at(0, 0) = 1.0;
    at(1, 1) = 1.0;
    Vec a = Vec::Zero(3);
    a(2) = 1.0;
    EXPECT_GE(oracle_grown_sigma(at, a), kDenseFloorTol);
    EXPECT_EQ(judge_witnessed_dependent(at, a, Vec::Zero(2)), DepJudge::kFalse);
    EXPECT_EQ(judge_witnessed_dependent(at, a, Vec::Constant(2, 1e300)), DepJudge::kFalse);
}

// The case the floor test cannot see: an ill-conditioned set (sigma ~2^-31) and a row at true
// distance 1e-6 from its span. The grown set's sigma is far below the floor, so only the distance
// can refute a witnessed DEPENDENT verdict: the reading's least-squares c, a perturbed c and the
// oracle's own c all leave a residual >= 1e-6. Beside it, the same set with a row exactly in the
// span: certified by the reading's c, and by the oracle's own c when the reading's is useless.
TEST(QpDenseIndependenceOracleJudge, IllConditionedSetChecksTheDistance) {
    const double e = std::ldexp(1.0, -30);
    Mat at = Mat::Zero(3, 2);
    at(0, 0) = 1.0;
    at(0, 1) = 1.0;
    at(1, 1) = e;
    Vec far = Vec::Zero(3);
    far(1) = 1.0;
    far(2) = 1e-6;
    EXPECT_LT(oracle_grown_sigma(at, far), kDenseFloorTol);
    Vec c(2);
    c << -1.0 / e, 1.0 / e;
    double ub = 0.0;
    EXPECT_EQ(judge_witnessed_dependent(at, far, c, &ub), DepJudge::kFalse);
    EXPECT_GE(ub, 1e-6 * (1 - 1e-12));
    EXPECT_EQ(judge_witnessed_dependent(at, far, Vec(c * (1 + 1e-15))), DepJudge::kFalse);
    Vec in = Vec::Zero(3);
    in(1) = 1.0;
    EXPECT_LT(oracle_grown_sigma(at, in), kDenseFloorTol);
    EXPECT_EQ(judge_witnessed_dependent(at, in, c), DepJudge::kCertifiedByReading);
    EXPECT_EQ(judge_witnessed_dependent(at, in, Vec::Zero(2)), DepJudge::kCertifiedByOracle);
}

// The dd arithmetic the judge's bound rests on carries ~2^-104 in this build (fast-math off in
// double_double.h's own region; a reassociated TwoSum would fail this).
TEST(QpDenseIndependenceOracleJudge, DoubleDoubleIsExtendedPrecision) {
    EXPECT_TRUE(hven::test_support::dd_self_check());
}

// DESIGN REV C1a: the test matrix leaves fixed columns out of the row norms. Read on the dumps'
// seed working sets (a fixed column held kFixed).
namespace {
WorkingSet seed_set(const QpDump &d) {
    const Index n = d.qp.n();
    WorkingSet ws(n, d.qp.mi());
    for (Index j = 0; j < n; ++j) {
        const auto sj = static_cast<std::size_t>(j);
        ws.bound_state()[sj] = d.qp.lower(j) == d.qp.upper(j) ? BoundState::kFixed
                               : d.has_seed                   ? d.seed.bound_state[sj]
                                                              : BoundState::kFree;
    }
    for (Index r = 0; d.has_seed && r < d.qp.mi(); ++r) {
        if (d.seed.ineq_active[static_cast<std::size_t>(r)]) {
            ws.add_ineq(r);
        }
    }
    return ws;
}
} // namespace

// NET3 m11: rows 101/108 carry 600/610 on FIXED columns; the seed reads sigma_min 1.6e-8 with
// full-column norms, ~5e-6 once the fixed columns leave the norms.
TEST(QpDenseIndependenceScaling, Net3M11SeedSigmaMin) {
    const QpDump d = hven::test_support::load_qp_dump(std::string(HVEN_QP_DEGEN_FIXTURES) +
                                                      "/Ad_NET3_m11_main.txt");
    ASSERT_TRUE(d.has_seed);
    DenseIndependence di(1e-6);
    QpCounters c;
    const IndepSetReading rd = di.read_set(d.qp, seed_set(d), Vec::Zero(d.qp.mi()), d.opts, c);
    std::printf("NET3 m11 seed sigma_min %.4e\n", rd.sigma_min);
    EXPECT_GE(rd.sigma_min, 4e-6);
    EXPECT_LE(rd.sigma_min, 6e-6);
}

// The S1 21-QP set (a measurement run): HVEN_QPINDEP_SET=<list>, HVEN_QPINDEP_CORPUS=<root>,
// optional HVEN_QPINDEP_TAU (default 1e-6). Skipped when the list is not named.
TEST(QpDenseIndependenceOracle, QpSetFromEnvironment) {
    const char *list = std::getenv("HVEN_QPINDEP_SET");
    if (list == nullptr) {
        GTEST_SKIP() << "HVEN_QPINDEP_SET not set";
    }
    const char *root = std::getenv("HVEN_QPINDEP_CORPUS");
    const char *tau_s = std::getenv("HVEN_QPINDEP_TAU");
    const double tau = tau_s != nullptr ? std::strtod(tau_s, nullptr) : 1e-6;
    std::ifstream in(list);
    ASSERT_TRUE(in.good()) << list;
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream is(line);
        std::string id;
        std::string path;
        if (!(is >> id >> path)) {
            continue;
        }
        if (path[0] != '/' && root != nullptr) {
            path = std::string(root) + "/" + path;
        }
        const QpDump d = hven::test_support::load_qp_dump(path);
        for (const bool on_arm : {false, true}) {
            check(id, d, on_arm, tau);
        }
    }
}
