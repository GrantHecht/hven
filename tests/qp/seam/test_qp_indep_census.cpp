// THE CERTIFICATION CENSUS (qp-indep design rev 6, step P0 / experiment E0): QpCounters::
// indep_census_*. Counting only -- no decision reads them -- so the tests assert the census's own
// identities on real fixtures (every pass in exactly one class; the certified class equals the
// null-space pass count; the subsets inside their classes), that every class a fixture set can
// reach is reached (each counter nonzero on a named fixture), that the census is all zero with the
// option off, and that turning the census on changes nothing else (the option-on solve with the
// census is compared against the same solve's pre-census counters by the corpus replay, not here).
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/solver_counters.h>
#include <hven/detail/qp/walk/dense_independence.h>
#include <hven/detail/qp/walk/walk_engine.h>

#include "qp/support/qp_dump.h"
#include "support/route_reference.h"

using hven::Index;
using hven::QpCounters;
using hven::QpOptions;
using hven::QpStatus;
using hven::SpMatRM;
using hven::Vec;
using hven::detail::QpProblem;
using hven::detail::QpSolution;
using hven::test_support::QpDump;

namespace {

// The fourteen classes; their sum is indep_census_passes.
Index class_sum(const QpCounters &c) {
    return c.indep_census_certified + c.indep_census_fallback + c.indep_census_above_cap +
           c.indep_census_return_under_cap + c.indep_census_entry + c.indep_census_unread_growth +
           c.indep_census_untested_growth + c.indep_census_below_tau_growth +
           c.indep_census_degraded + c.indep_census_shape_mismatch + c.indep_census_not_current +
           c.indep_census_order_cap + c.indep_census_singular + c.indep_census_nonfinite;
}

// Every census field, for the all-zero check (option off).
std::vector<Index> all_census(const QpCounters &c) {
    return {c.indep_census_passes,
            class_sum(c),
            c.indep_census_entry_seeded,
            c.indep_census_release_discards,
            c.indep_census_refused_rho_at_rank_tol,
            c.indep_census_refused_rho_above_rank_tol,
            c.indep_census_nf_max,
            c.indep_census_nf_max_above_cap,
            c.indep_census_order_max,
            c.indep_census_order_max_above_cap};
}

// The identities every option-on solve satisfies.
void expect_identities(const std::string &id, const QpCounters &c) {
    EXPECT_EQ(class_sum(c), c.indep_census_passes) << id << ": one class per pass";
    EXPECT_GE(c.minor_iters, c.indep_census_passes) << id << ": a census pass is a minor";
    EXPECT_EQ(c.indep_census_certified, c.eqp_nullspace_passes) << id;
    EXPECT_EQ(c.indep_census_refused_rho_at_rank_tol + c.indep_census_refused_rho_above_rank_tol,
              c.indep_dependent + c.indep_near_dependent)
        << id << ": every add-site refusal split once";
    EXPECT_LE(c.indep_census_entry_seeded, c.indep_census_entry) << id;
    EXPECT_LE(c.indep_census_release_discards, c.indep_census_passes) << id;
    EXPECT_LE(c.indep_census_nf_max_above_cap, c.indep_census_nf_max) << id;
    // STRUCTURALLY ZERO in this code: the pass-top reading follows sync in the same pass, so a
    // factor left unread by sync's untested growth is read before any later pass asks; and every
    // factor is built on the solve's own n.
    EXPECT_EQ(c.indep_census_unread_growth, 0) << id;
    EXPECT_EQ(c.indep_census_shape_mismatch, 0) << id;
    if (c.indep_census_above_cap > 0) {
        EXPECT_GT(c.indep_census_nf_max_above_cap, hven::detail::kDenseIndependenceCap) << id;
    } else {
        EXPECT_EQ(c.indep_census_nf_max_above_cap, 0) << id;
    }
}

QpOptions arm_options(const QpDump &d, bool metric_free, bool on_arm) {
    QpOptions o = d.opts;
    if (on_arm) {
        o.converged_refinement = true;
        o.strict_row_certificate = true;
    }
    o.metric_free_independence = metric_free;
    return o;
}

struct Fixture {
    const char *dir;
    const char *name;
};

std::string path_of(const Fixture &f) { return std::string(f.dir) + "/" + f.name; }

// Fast fixtures that between them reach every class a fixture-sized QP reaches (the replay's bmf /
// omf arms with the census). `omf` = the walk-degen pair (converged_refinement,
// strict_row_certificate) on as well.
constexpr const char *kE2d4 = HVEN_QP_E2D4_FIXTURES;
constexpr const char *kDegen = HVEN_QP_DEGEN_FIXTURES;
constexpr const char *kWalkDegen = HVEN_QP_WALK_DEGEN_FIXTURES;
const Fixture kFixtures[] = {
    {kE2d4, "SEQ4_LAKES_qp0.txt"},      {kE2d4, "STEENBRB_def-qp2.txt"},
    {kE2d4, "ACOPP118_f81_qp0.txt"},    {kE2d4, "QC8_DALLASM_entry6.txt"},
    {kE2d4, "BPS_ACOPR118_entry9.txt"}, {kWalkDegen, "Aq_CRESC100_m12_soc.txt"},
    {kE2d4, "Cs_STEENBRB_qp5.txt"},     {kDegen, "Ad_NET3_d1_m16_soc.txt"},
};

QpSolution solve_fixture(const Fixture &f, bool metric_free, bool on_arm) {
    const QpDump d = hven::test_support::load_qp_dump(path_of(f));
    return hven::test_support::solve_qp_dump(d, arm_options(d, metric_free, on_arm));
}

QpCounters census_of(const char *name, bool on_arm) {
    for (const Fixture &f : kFixtures) {
        if (std::string(f.name) == name) {
            return solve_fixture(f, true, on_arm).counters;
        }
    }
    ADD_FAILURE() << name;
    return {};
}

// A box QP with n_F above kDenseIndependenceCap at the start: min 1/2 |x - t|^2 on [0, 1]^n, t_i =
// 2 for the first `pushed` columns (each a blocker at its upper bound, met one per pass in ratio
// order) and 0.5 elsewhere, from x = 0. n = cap + 10 with pushed = 20: the first passes run above
// the cap, the tenth pin brings n_F back to the cap.
QpProblem box_qp(Index n, Index pushed) {
    QpProblem qp;
    qp.H = SpMatRM(n, n);
    qp.H.setIdentity();
    qp.g = Vec::Constant(n, -0.5);
    for (Index i = 0; i < pushed; ++i) {
        qp.g(i) = -2.0 - 0.01 * static_cast<double>(i); // distinct step lengths: one blocker a pass
    }
    qp.Ae = SpMatRM(0, n);
    qp.be = Vec(0);
    qp.Ai = SpMatRM(0, n);
    qp.bi = Vec(0);
    qp.lower = Vec::Zero(n);
    qp.upper = Vec::Ones(n);
    return qp;
}

} // namespace

// THE OPTION OFF: every census field reads 0 (with and without the walk-degen pair).
TEST(QpIndepCensus, AllZeroWithTheOptionOff) {
    for (const Fixture &f : kFixtures) {
        for (const bool on_arm : {false, true}) {
            const QpSolution s = solve_fixture(f, false, on_arm);
            for (const Index v : all_census(s.counters)) {
                EXPECT_EQ(v, 0) << f.name << (on_arm ? " omf" : " bmf");
            }
        }
    }
}

// THE IDENTITIES on every fixture and both arms, on every route.
TEST(QpIndepCensus, EveryPassIsInExactlyOneClass) {
    for (const Fixture &f : kFixtures) {
        for (const bool on_arm : {false, true}) {
            const QpSolution s = solve_fixture(f, true, on_arm);
            const std::string id = std::string(f.name) + (on_arm ? " omf" : " bmf");
            expect_identities(id, s.counters);
            EXPECT_GT(s.counters.indep_census_passes, 0) << id;
            EXPECT_EQ(s.counters.indep_census_above_cap, 0)
                << id << ": every fixture is under the cap";
            EXPECT_EQ(s.counters.indep_census_return_under_cap, 0) << id;
        }
    }
}

// EACH CLASS REACHED where the probe saw it (the path is pinned on the reference route only).
TEST(QpIndepCensus, EachReachableClassFiresOnItsFixture) {
#if HVEN_TEST_ROUTE_REFERENCE
    const QpCounters lakes = census_of("SEQ4_LAKES_qp0.txt", false);
    EXPECT_GT(lakes.indep_census_certified, 0);
    EXPECT_GT(lakes.indep_census_entry, 0);
    EXPECT_GT(lakes.indep_census_entry_seeded, 0);
    EXPECT_GT(lakes.indep_census_degraded, 0);
    EXPECT_GT(lakes.indep_census_below_tau_growth, 0);
    EXPECT_GT(lakes.indep_census_refused_rho_at_rank_tol, 0);
    EXPECT_GT(lakes.indep_census_refused_rho_above_rank_tol, 0);
    EXPECT_GT(lakes.indep_census_order_max, 0);
    EXPECT_GT(lakes.indep_census_nf_max, lakes.indep_census_order_max);
    const QpCounters steen = census_of("STEENBRB_def-qp2.txt", false);
    EXPECT_GT(steen.indep_census_untested_growth, 0);
    EXPECT_GT(steen.indep_census_release_discards, 0);
    const QpCounters acopr = census_of("BPS_ACOPR118_entry9.txt", false);
    EXPECT_GT(acopr.indep_census_fallback, 0) << "a reading handed the solve to the default test";
#else
    hven::test_support::record_off_reference_route("indep_census_fixture_classes", "not pinned");
#endif
}

// ABOVE THE CAP, AND BACK UNDER IT (a synthetic box QP; no fixture of the set is that large and
// fast).
TEST(QpIndepCensus, AboveTheCapAndTheReturnUnderIt) {
    const Index cap = hven::detail::kDenseIndependenceCap;
    const QpProblem qp = box_qp(cap + 10, 20);
    QpOptions o;
    o.metric_free_independence = true;
    const hven::detail::QpEngine engine(o, 1, hven::linear::DensePolicy::kNever);
    const QpSolution s = engine.solve(qp);
    const QpCounters &c = s.counters;
    expect_identities("box", c);
    EXPECT_EQ(s.status, QpStatus::kOptimal);
    EXPECT_GT(c.indep_census_above_cap, 0);
    EXPECT_EQ(c.indep_census_nf_max_above_cap, cap + 10);
    EXPECT_EQ(c.indep_census_order_max_above_cap, cap + 10) << "no rows: n_F - 0";
    EXPECT_EQ(c.indep_census_nf_max, cap + 10);
    EXPECT_EQ(c.indep_census_return_under_cap, 1) << "the first pass back under the cap";
    EXPECT_EQ(c.indep_census_above_cap, c.indep_cap_passes);
    // Off: all zero on the same QP.
    o.metric_free_independence = false;
    const hven::detail::QpEngine off(o, 1, hven::linear::DensePolicy::kNever);
    for (const Index v : all_census(off.solve(qp).counters)) {
        EXPECT_EQ(v, 0);
    }
}
