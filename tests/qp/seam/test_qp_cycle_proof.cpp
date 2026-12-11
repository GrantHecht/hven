// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_qp_cycle_proof.cpp -- THE CYCLE-PROOF MEMORY (walk_engine.h, section 4;
// docs/notes/2026-12-qp-phase2-degeneracy.md, D1): the progress-keyed point memory, the
// working-set history with its budgeted stop, and the trace seam's dependency-removal record.
// Fixtures (tests/qp/fixtures/qp-degen/README.md: corpus id and oracle truth for each):
//   Ad_ACOPP118_m9_main   local 0.28945 (IPOPT)   m8: a period-46 cycle to the 4710-minor cap
//   Ad_ACOPP118_m10_main  local 0.47537 (IPOPT)   m8: a period-9 cycle to the 4710-minor cap
//   Ad_NET3_d1_m0_main    optimal -302.56103364   m8: a period-4 loop at the optimum to 13325
//   Ad_STEENBRB_m5_main   optimal -6048233777.8   m8: a monotone tie march, no cycle
//   Ad_ACOPR118_m1_main   optimal -2399.0337851   m8: optimal in 3008 minors (a slow feasibility
//   phase) Ad_NET3_m11_main      local 0.10989 (IPOPT)   a cycle stop after QPD-P activations (exit
//   re-price) Ad_SPANHYD_m43_main   local -29618597 (IPOPT) exact steps: the fallback's verdict
//   adopted Ad_CRESC50_m207_soc   local -15.0953 (IPOPT)  exact steps: the fallback runs, the
//   primary kept
// The contract, asserted on every build: a cycling walk ends far inside its cap with an honest
// status (kIterationLimit at a cycle stop, or an exit the changed trajectory reaches -- never a
// verdict the oracle contradicts), and a walk that does not cycle records no cycle event.
// ACOPP118's trajectory is decided below the regularized algebra's resolution (the note,
// section 2.6), so which honest exit it takes is pinned on the reference build only
// (support/route_reference.h) and recorded elsewhere.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/walk/walk_engine.h>

#include "qp/support/qp_dump.h"
#include "qp/support/qp_engine_test_access.h"
#include "support/route_reference.h"

using namespace hven;
using namespace hven::detail;
using hven::test_support::QpDump;
using Obs = hven::detail::testing::QpWalkObserver;
using Action = hven::detail::testing::QpWalkAction;
using Record = hven::detail::testing::QpWalkMinorRecord;

namespace {

QpDump fixture(const char *name) {
    return hven::test_support::load_qp_dump(std::string(HVEN_QP_DEGEN_FIXTURES) + "/" + name);
}

struct Traced {
    QpSolution s;
    std::vector<Record> records;
};

Traced solve_traced(const QpDump &d) {
    Obs::reset();
    Obs::active = true;
    Traced t{hven::test_support::solve_qp_dump(d, d.opts), {}};
    t.records = Obs::records;
    Obs::active = false;
    Obs::reset();
    return t;
}

std::string route(const QpDump &d, const QpSolution &s) {
    const QpCounters &c = s.counters;
    char buf[512];
    std::snprintf(
        buf, sizeof(buf),
        "status=%d minors=%ld facts=%ld cycle_events=%ld cycle_stops=%ld holds=%ld "
        "perturb_activations=%ld zm_exhausted=%ld zm_cap=%ld stagnation_stops=%ld f=%.13g",
        static_cast<int>(s.status), static_cast<long>(c.minor_iters),
        static_cast<long>(c.factorizations), static_cast<long>(c.cycle_events),
        static_cast<long>(c.cycle_stops), static_cast<long>(c.point_memory_holds),
        static_cast<long>(c.perturb_activations), static_cast<long>(c.zero_motion_exhausted),
        static_cast<long>(c.zero_motion_cap_hits), static_cast<long>(c.stagnation_stops),
        hven::test_support::qp_dump_objective(d, s.x));
    return buf;
}

// Every pass names the branch that ended it (walk_trace.h: a kUnset record is an instrumentation
// bug). The dependency re-check's removal pass used to record none (NET3: 2958 such records).
void expect_every_pass_labelled(const std::vector<Record> &records) {
    long unset = 0;
    for (const Record &r : records) {
        unset += r.action == Action::kUnset ? 1 : 0;
    }
    EXPECT_EQ(unset, 0) << "passes with no action";
}

// The answer contradicts no oracle: an optimum is a KKT point at the harness's 1e-6 and, on a
// convex QP with an established optimum, has its objective; anything else is not a verdict.
void expect_no_false_verdict(const QpDump &d, const QpSolution &s, bool convex, double f_star) {
    ASSERT_NE(s.status, QpStatus::kInfeasible) << "the oracle: feasible";
    if (s.status != QpStatus::kOptimal) {
        return;
    }
    const hven::test_support::QpDumpKkt k = hven::test_support::qp_dump_kkt(d, s);
    const double xs = std::max(1.0, s.x.lpNorm<Eigen::Infinity>());
    EXPECT_LE(std::max({k.eq, k.ineq, k.box}) / xs, 1e-6);
    EXPECT_LE(k.stationarity_beyond_rounding, 1e-6);
    EXPECT_LE(k.sign, 1e-6 * k.scale);
    if (convex) {
        const double f = hven::test_support::qp_dump_objective(d, s.x);
        EXPECT_LE(std::abs(f - f_star), 1e-6 * std::max(1.0, std::abs(f_star)));
    }
}

// A cycling walk is ended: far inside its cap, an honest status; a cycle stop (kCycleEventBudget
// events with no progress of the best level between them) is the last pass and leaves the point no
// further off its rows than the walk's own crawl stands (m8's capped points sit 4e-6..1.2e-5
// relative off ACOPP118's rows: the regularization footprint; 1e-4 is the harness's coarsest
// tolerance).
void expect_cycle_ended(const QpDump &d, const Traced &t, Index m8_minors, Index minor_bound) {
    const QpSolution &s = t.s;
    const QpCounters &c = s.counters;
    std::printf("[ qp-degen ] %s\n", route(d, s).c_str());
    // An honest status: the cycle ended (kIterationLimit at a cycle stop, or an exit the changed
    // trajectory reaches), or -- off the reference build, where the trajectory is decided below
    // the regularized algebra's resolution -- a certified answer with no cycle at all (macOS CI:
    // optimal in 2 minors; the Linux runner: ACOPP118 m10 optimal in 56). The caller checks no
    // verdict contradicts the oracle.
    EXPECT_NE(s.status, QpStatus::kInfeasible) << route(d, s);
#if HVEN_TEST_ROUTE_REFERENCE && HVEN_TEST_RELEASE_BUILD
    EXPECT_TRUE(s.status == QpStatus::kIterationLimit || s.status == QpStatus::kNumericalError)
        << route(d, s);
#endif
    EXPECT_LE(c.minor_iters, minor_bound) << "m8 cycled to " << m8_minors << "; " << route(d, s);
    EXPECT_LE(c.cycle_stops, 1) << route(d, s);
    ASSERT_FALSE(t.records.empty());
    if (c.cycle_stops == 1) {
        EXPECT_GE(c.cycle_events, detail::kCycleEventBudget) << route(d, s);
        EXPECT_EQ(s.status, QpStatus::kIterationLimit) << route(d, s);
        EXPECT_EQ(t.records.back().action, Action::kCycleStop) << route(d, s);
        const hven::test_support::QpDumpKkt k = hven::test_support::qp_dump_kkt(d, s);
        const double xs = std::max(1.0, s.x.lpNorm<Eigen::Infinity>());
        EXPECT_LE(std::max({k.eq, k.ineq, k.box}) / xs, 1e-4) << route(d, s);
        // THE EXACT DATA (qp-degen D2): the point a cycle stop returns sits on its pins' exact
        // bounds and inside the exact box, whatever QPD-P shifts were in force when its best
        // iterate was recorded.
        Index off_pin = 0;
        Index off_box = 0;
        for (Index i = 0; i < d.qp.n(); ++i) {
            const BoundState b = s.bound_state[static_cast<std::size_t>(i)];
            if ((b == BoundState::kAtLower || b == BoundState::kFixed) && s.x(i) != d.qp.lower(i)) {
                ++off_pin;
            }
            if (b == BoundState::kAtUpper && s.x(i) != d.qp.upper(i)) {
                ++off_pin;
            }
            if (s.x(i) < d.qp.lower(i) || s.x(i) > d.qp.upper(i)) {
                ++off_box;
            }
        }
        EXPECT_EQ(off_pin, 0) << route(d, s);
        EXPECT_EQ(off_box, 0) << route(d, s);
    }
}

} // namespace

// ACOPP118 default major 9: m8's walk admits pins dependent on the working set within its first
// minors and cycles with period 46 through 23 working sets to the 4710-minor cap (the note,
// sections 2.1-2.2). On the reference build the history sees a working set re-entered at a level
// that does not progress, arms the perturbation and the least-index drop, and the armed walk's own
// cycle ends it kIterationLimit (measured: 274 minors, the m8 walk 4710).
TEST(QpCycleProof, Acopp118Major9sCycleIsDetectedAndEnded) {
    const QpDump d = fixture("Ad_ACOPP118_m9_main.txt");
    ASSERT_NE(d.result.find("minors=4710"), std::string::npos) << "the premise: m8 capped";
    const Traced t = solve_traced(d);
    expect_cycle_ended(d, t, 4710, 1500);
    expect_no_false_verdict(d, t.s, false, 0.0);
    expect_every_pass_labelled(t.records);
#if HVEN_TEST_ROUTE_REFERENCE && HVEN_TEST_RELEASE_BUILD
    EXPECT_EQ(t.s.counters.cycle_stops, 1) << route(d, t.s);
#else
    test_support::record_off_reference_route("QpCycleProof.ACOPP118m9", route(d, t.s));
#endif
}

// ACOPP118 default major 10: m8's period-9 cycle over 7 working sets, ended the same way
// (measured on the reference build: two cycle events, kIterationLimit after 160 minors; m8 4710).
TEST(QpCycleProof, Acopp118Major10sCycleIsEndedEarly) {
    const QpDump d = fixture("Ad_ACOPP118_m10_main.txt");
    ASSERT_NE(d.result.find("minors=4710"), std::string::npos) << "the premise: m8 capped";
    const Traced t = solve_traced(d);
    expect_cycle_ended(d, t, 4710, 1500);
    expect_no_false_verdict(d, t.s, false, 0.0);
    expect_every_pass_labelled(t.records);
#if !(HVEN_TEST_ROUTE_REFERENCE && HVEN_TEST_RELEASE_BUILD)
    test_support::record_off_reference_route("QpCycleProof.ACOPP118m10", route(d, t.s));
#endif
}

// NET3's restoration QP (default, major 0): m8's walk reaches the optimal objective by minor
// ~2000 and then repeats a 4-pass loop -- an undecidable pin admitted as a deferred add, removed
// by the re-check (a pass that recorded no action), an ascending flat-face step that cleared the
// point memory, a drop -- to the 13325-minor cap. The working-set history sees the loop's working
// sets re-entered at a level that does not progress and ends it far inside the cap, claiming
// nothing the oracle contradicts (measured on the reference build: two events, kIterationLimit
// after 1506 minors, f within 1e-7 relative of the optimum).
TEST(QpCycleProof, Net3RestorationLoopIsEndedWithoutAFalseVerdict) {
    const QpDump d = fixture("Ad_NET3_d1_m0_main.txt");
    ASSERT_NE(d.result.find("minors=13325"), std::string::npos) << "the premise: m8 capped";
    const Traced t = solve_traced(d);
    const QpSolution &s = t.s;
    std::printf("[ qp-degen ] NET3 %s\n", route(d, s).c_str());
    expect_no_false_verdict(d, s, true, -302.56103363535465);
    EXPECT_LE(s.counters.minor_iters, 6000) << route(d, s);
    EXPECT_LE(s.counters.cycle_stops, 1) << route(d, s);
    expect_every_pass_labelled(t.records);
}

// STEENBRB default major 5: a monotone march through new vertices with real ties (the note,
// section 2.3). Nothing recurs, so the history records no cycle event, and the walk claims nothing
// the oracle contradicts.
TEST(QpCycleProof, SteenbrbsTieMarchIsNotACycle) {
    const QpDump d = fixture("Ad_STEENBRB_m5_main.txt");
    const Traced t = solve_traced(d);
    const QpSolution &s = t.s;
    std::printf("[ qp-degen ] STEENBRB %s\n", route(d, s).c_str());
    EXPECT_EQ(s.counters.cycle_events, 0) << route(d, s);
    EXPECT_EQ(s.counters.cycle_stops, 0) << route(d, s);
    expect_no_false_verdict(d, s, true, -6048233777.819245);
    expect_every_pass_labelled(t.records);
}

// A small strictly convex QP with a degenerate vertex: the optimum is certified, the history
// records no event, and every moving step clears the point memory (every step descends).
//   min 1/2 ||x - c||^2,  x0 + x1 <= 1,  x0 - x1 <= 1,  x0 <= 1,  0 <= x <= 2;  c = (3, 0).
// The three rows meet at (1, 0); the optimum is that vertex.
TEST(QpCycleProof, ADegenerateVertexIsCertifiedWithNoCycleEvent) {
    QpProblem qp;
    const Index n = 2;
    qp.H.resize(n, n);
    qp.H.insert(0, 0) = 1.0;
    qp.H.insert(1, 1) = 1.0;
    qp.H.makeCompressed();
    qp.g = Vec(n);
    qp.g << -3.0, 0.0;
    qp.Ae.resize(0, n);
    qp.be = Vec(0);
    qp.Ai.resize(3, n);
    qp.Ai.insert(0, 0) = 1.0;
    qp.Ai.insert(0, 1) = 1.0;
    qp.Ai.insert(1, 0) = 1.0;
    qp.Ai.insert(1, 1) = -1.0;
    qp.Ai.insert(2, 0) = 1.0;
    qp.Ai.makeCompressed();
    qp.bi = Vec::Ones(3);
    qp.lower = Vec::Zero(n);
    qp.upper = Vec::Constant(n, 2.0);
    const QpOptions o;
    ASSERT_TRUE(o.independent_working_set);
    const QpEngine engine(o, 1, hven::linear::DensePolicy::kNever);
    const QpSolution s = engine.solve(qp);
    EXPECT_EQ(s.status, QpStatus::kOptimal);
    EXPECT_NEAR(s.x(0), 1.0, 1e-9);
    EXPECT_NEAR(s.x(1), 0.0, 1e-9);
    EXPECT_EQ(s.counters.cycle_events, 0);
    EXPECT_EQ(s.counters.cycle_stops, 0);
    EXPECT_EQ(s.counters.point_memory_holds, 0);
}

// ---------------------------------------------------------------------------------------------
// THE HISTORY'S TWO INVARIANTS (qp-degen review, finding 1): a working set's leave level and its
// re-entry level are one function L(x, S) of the point and THAT working set, and levels recorded
// on different data (a QPD-P activation) are never compared.
// ---------------------------------------------------------------------------------------------
namespace {

// min 1/2 ||x||^2 with one row x0 <= 1 inside the box [-10, 10]^2.
QpProblem one_row_qp() {
    QpProblem qp;
    const Index n = 2;
    qp.H.resize(n, n);
    qp.H.insert(0, 0) = 1.0;
    qp.H.insert(1, 1) = 1.0;
    qp.H.makeCompressed();
    qp.g = Vec::Zero(n);
    qp.Ae.resize(0, n);
    qp.be = Vec(0);
    qp.Ai.resize(1, n);
    qp.Ai.insert(0, 0) = 1.0;
    qp.Ai.makeCompressed();
    qp.bi = Vec::Ones(1);
    qp.lower = Vec::Constant(n, -10.0);
    qp.upper = Vec::Constant(n, 10.0);
    return qp;
}

Vec row_norms(const QpProblem &qp, bool eq) {
    const auto &A = eq ? qp.Ae : qp.Ai;
    Vec r = Vec::Zero(A.rows());
    for (Index j = 0; j < A.rows(); ++j) {
        r(j) = A.row(j).cwiseAbs().sum();
    }
    return r;
}

Vec point(double a, double b) {
    Vec x(2);
    x << a, b;
    return x;
}

constexpr double kPhi = 1e-12;
const std::vector<Index> kWithRow{0};
const std::vector<Index> kNoRow{};

} // namespace

// INVARIANT (i): S = {row 0} is left by a DROP at x = (1, 0), f = 5; the step then runs on the
// empty set to (0.5, 0), where row 0 is slack by 0.5. Read under the empty set (the reviewed
// code's reading: the CURRENT working set) that point carries no violation, so S was recorded as
// left at (0, f = 4); read under S its working row is 0.5 off, so S's lowest level is where it was
// left, (0, 5). The walk re-enters S at f = 4.5 after motion: below where S was left, not a cycle
// (the reviewed reading called it one). A re-entry at f = 5, no lower, is one.
TEST(QpCycleProof, AWorkingSetLeftWithASlackRowIsComparedUnderItself) {
    const QpProblem qp = one_row_qp();
    const Vec ae = row_norms(qp, true);
    const Vec ai = row_norms(qp, false);
    const QpOptions o;
    for (const double reentry_f : {4.5, 5.0}) {
        SCOPED_TRACE(reentry_f);
        CycleHistory h(qp, ae, ai, o);
        EXPECT_GT(h.row_level(point(0.5, 0.0), kWithRow), detail::kInfeasibilityMarginFactor)
            << "the dropped row read as working is off its row";
        EXPECT_EQ(h.row_level(point(0.5, 0.0), kNoRow), 0.0) << "and slack read as not working";
        EXPECT_FALSE(h.on_pass(1, 11, kWithRow, point(1.0, 0.0), 5.0, kPhi, 0));
        EXPECT_FALSE(h.on_pass(2, 22, kNoRow, point(0.5, 0.0), 4.0, kPhi, 1));
        EXPECT_EQ(h.on_pass(1, 11, kWithRow, point(1.0, 0.0), reentry_f, kPhi, 2), reentry_f >= 5.0)
            << "a re-entry is an event iff it does not progress over (0, 5)";
    }
}

// INVARIANT (ii): S is left and, before it is re-entered at the level it was left at, a QPD-P
// activation moves row 0's bound (a new data epoch). The two levels were read on different QPs:
// no event (the reviewed code compared them, and counted one). Within the new epoch the history
// works as before: S, left again and re-entered at no lower level after motion, is an event.
TEST(QpCycleProof, ARevisitAcrossAPerturbationEpochIsNotACycleEvent) {
    QpProblem qp = one_row_qp();
    const Vec ae = row_norms(qp, true);
    const Vec ai = row_norms(qp, false);
    const QpOptions o;
    CycleHistory h(qp, ae, ai, o);
    EXPECT_FALSE(h.on_pass(1, 11, kWithRow, point(1.0, 0.0), 5.0, kPhi, 0));
    EXPECT_FALSE(h.on_pass(2, 22, kNoRow, point(0.9, 0.0), 4.9, kPhi, 1));
    ASSERT_EQ(h.size(), 1U);
    // The activation: row 0 relaxed by its eps, in place, as perturb_activate does.
    qp.bi(0) = 1.0 + 1e-7;
    h.new_epoch();
    EXPECT_EQ(h.size(), 0U);
    EXPECT_FALSE(h.on_pass(1, 11, kWithRow, point(1.0 + 1e-7, 0.0), 5.0, kPhi, 2))
        << "a level recorded on the previous data is not comparable";
    EXPECT_FALSE(h.on_pass(2, 22, kNoRow, point(0.9, 0.0), 4.9, kPhi, 3));
    EXPECT_TRUE(h.on_pass(1, 11, kWithRow, point(1.0 + 1e-7, 0.0), 5.0, kPhi, 4))
        << "a recurrence within one epoch is still a cycle event";
}

// THE PROGRESS ORDER OFF THE ROWS: any fall of the row level beyond its rounding floor is
// progress there, whatever the objective does (a feasibility phase trades f for rows).
TEST(QpCycleProof, OffTheRowsAnyFallOfTheRowLevelIsProgress) {
    EXPECT_TRUE(detail::cycle_level_progress(636817846.8, 629.10329, kPhi, 636817861.9, 629.10247));
    EXPECT_FALSE(
        detail::cycle_level_progress(636817861.9, 629.10329, kPhi, 636817861.9, 629.10247));
    EXPECT_TRUE(detail::cycle_level_progress(9.0, 1.0, kPhi, 9.5, 2.0)) << "on the rows: f";
    EXPECT_FALSE(detail::cycle_level_progress(5.0, 2.5, kPhi, 9.5, 2.0)) << "on the rows: f";
}

// ACOPR118 default major 1 (convex; optimal -2399.0337850901583, Clarabel + HiGHS + IPOPT): m8's
// walk solves it in 3008 minors. Its first ~1000 minors are a feasibility phase: a violated row
// 6e8 row tolerances off falls by parts in 1e8 per step while the objective rises. Under the
// halving rule that read as no progress, and two re-entries at a lower row level and a higher f
// ended the walk at a cycle stop after 407 minors (the review's finding 1; traced). Capped at 450
// minors the walk now ends at the cap with no cycle event; in Release it solves the QP as m8 does.
TEST(QpCycleProof, Acopr118Major1sFeasibilityPhaseIsNotACycle) {
    const QpDump d = fixture("Ad_ACOPR118_m1_main.txt");
    ASSERT_NE(d.result.find("status=0 minors=3008"), std::string::npos) << "the premise: m8 solved";
    QpDump capped = d;
    capped.opts.max_iterations = 450;
    const QpSolution c = hven::test_support::solve_qp_dump(capped, capped.opts);
    std::printf("[ qp-degen ] ACOPR118 m1 capped %s\n", route(d, c).c_str());
    EXPECT_NE(c.status, QpStatus::kInfeasible);
#if HVEN_TEST_ROUTE_REFERENCE && HVEN_TEST_RELEASE_BUILD
    EXPECT_EQ(c.counters.cycle_events, 0) << route(d, c);
    EXPECT_EQ(c.counters.cycle_stops, 0) << route(d, c);
    EXPECT_EQ(c.status, QpStatus::kIterationLimit) << route(d, c);
    EXPECT_EQ(c.counters.minor_iters, 450) << route(d, c);
#else
    test_support::record_off_reference_route("QpCycleProof.ACOPR118m1capped", route(d, c));
#endif
#if HVEN_TEST_RELEASE_BUILD
    const QpSolution s = hven::test_support::solve_qp_dump(d, d.opts);
    std::printf("[ qp-degen ] ACOPR118 m1 %s\n", route(d, s).c_str());
    expect_no_false_verdict(d, s, true, -2399.0337850901583);
#if HVEN_TEST_ROUTE_REFERENCE
    EXPECT_EQ(s.status, QpStatus::kOptimal) << route(d, s);
    EXPECT_EQ(s.counters.cycle_stops, 0) << route(d, s);
#endif
#endif
}

// THE EXIT RE-PRICE (qp-degen review, finding 2). NET3 default major 11 (nonconvex; local
// 0.10989, IPOPT; the main QP of the TRAIN cell's major 11, section 8.4) ends at a cycle stop after
// QPD-P activations: the best iterate's pins are re-seated on their exact bounds, which moves x
// after its pass priced it (before the fix its exported z missed the re-priced value by up to 5e4 x
// the floor below). Every bound multiplier the walk exports on a pinned column is the re-priced one
// at the exported x, z_i = (Hx + g + Ae'lambda_e + Ai'lambda_i)_i, to the column's rounding floor.
TEST(QpCycleProof, ACycleStopsReseatedPointExportsRepricedBoundMultipliers) {
    const QpDump d = fixture("Ad_NET3_m11_main.txt");
    const QpSolution s = hven::test_support::solve_qp_dump(d, d.opts);
    std::printf("[ qp-degen ] NET3 m11 %s resets=%ld\n", route(d, s).c_str(),
                static_cast<long>(s.counters.perturb_resets));
#if HVEN_TEST_ROUTE_REFERENCE && HVEN_TEST_RELEASE_BUILD
    ASSERT_EQ(s.counters.cycle_stops, 1) << "the premise: a cycle stop " << route(d, s);
    ASSERT_GT(s.counters.perturb_activations, 0) << "the premise: QPD-P active " << route(d, s);
    ASSERT_EQ(s.counters.perturb_resets, 1) << route(d, s);
#else
    test_support::record_off_reference_route("QpCycleProof.NET3m11", route(d, s));
#endif
    if (s.status != QpStatus::kIterationLimit || s.counters.perturb_resets == 0) {
        return; // no re-seated exit on this build: nothing to read
    }
    const QpProblem &qp = d.qp;
    Vec r = qp.H.selfadjointView<Eigen::Upper>() * s.x + qp.g;
    const SpMatRM h_abs = qp.H.cwiseAbs();
    Vec m = h_abs.selfadjointView<Eigen::Upper>() * s.x.cwiseAbs() + qp.g.cwiseAbs();
    if (qp.me() > 0) {
        const SpMatRM a_abs = qp.Ae.cwiseAbs();
        r += qp.Ae.transpose() * s.lambda_e;
        m += a_abs.transpose() * s.lambda_e.cwiseAbs();
    }
    if (qp.mi() > 0) {
        const SpMatRM a_abs = qp.Ai.cwiseAbs();
        r += qp.Ai.transpose() * s.lambda_i;
        m += a_abs.transpose() * s.lambda_i.cwiseAbs();
    }
    Index pinned = 0;
    for (Index i = 0; i < qp.n(); ++i) {
        if (s.bound_state[static_cast<std::size_t>(i)] == BoundState::kFree) {
            EXPECT_EQ(s.z(i), 0.0) << i;
            continue;
        }
        ++pinned;
        const double floor_i = 64.0 * std::numeric_limits<double>::epsilon() * (m(i) + 1e-300);
        EXPECT_LE(std::abs(s.z(i) - r(i)), floor_i)
            << "column " << i << " z " << s.z(i) << " re-priced " << r(i);
    }
    EXPECT_GT(pinned, 0);
}

// THE ONE-STEP FALLBACK REPORTS BOTH WALKS' QPD COUNTERS (qp-degen review, finding 3). Two corpus
// QPs whose exact-step walks take the fallback with point-memory holds on BOTH walks: SPANHYD
// major 43 (nonconvex; local -29618597.006, IPOPT), whose fallback verdict is ADOPTED, and CRESC50
// SOC major 207 (nonconvex; local -15.0953, IPOPT), whose primary kInexact answer is KEPT. Before
// the fix the walk not kept lost its counts on both. Whichever answer is
// kept, every QpdCounters field of the public solve is the primary's plus the fallback's, each
// walk run alone through the seam; where the fallback does not trigger (an off-reference backend
// may certify the primary) the public solve equals the primary alone.
TEST(QpCycleProof, TheOneStepFallbackSumsEveryQpdCounter) {
    for (const char *name : {"Ad_SPANHYD_m43_main.txt", "Ad_CRESC50_m207_soc.txt"}) {
        SCOPED_TRACE(name);
        const QpDump d = fixture(name);
        QpOptions opts = d.opts;
        opts.converged_refinement = true;
        opts.strict_row_certificate = true;
        const QpEngine engine(opts, d.threads, hven::linear::DensePolicy::kNever);
        const QpSolution *seed = d.has_seed ? &d.seed : nullptr;
        const QpSolution whole = hven::test_support::solve_qp_dump(d, opts);
        const QpSolution primary =
            QpEngineTestAccess::walk_alone(engine, d.qp, seed, d.has_seed, d.overrides, false);
        const QpSolution fallback =
            QpEngineTestAccess::walk_alone(engine, d.qp, seed, d.has_seed, d.overrides, true);
        std::printf("[ qp-degen ] %s whole %s | primary %s | fallback %s\n", name,
                    route(d, whole).c_str(), route(d, primary).c_str(), route(d, fallback).c_str());
        if (whole.counters.one_step_fallbacks == 0) {
#if HVEN_TEST_ROUTE_REFERENCE && HVEN_TEST_RELEASE_BUILD
            ADD_FAILURE() << "the premise on the reference build: the fallback runs";
#endif
#define HVEN_EXPECT_SAME(f, absent) EXPECT_EQ(whole.counters.f, primary.counters.f) << #f;
            HVEN_QPD_COUNTERS_FIELDS(HVEN_EXPECT_SAME)
#undef HVEN_EXPECT_SAME
            continue;
        }
        ASSERT_EQ(whole.counters.one_step_fallbacks, 1);
#if HVEN_TEST_ROUTE_REFERENCE && HVEN_TEST_RELEASE_BUILD
        const bool adopted = std::string(name) == "Ad_SPANHYD_m43_main.txt";
        EXPECT_EQ(whole.counters.one_step_fallback_verdicts, adopted ? 1 : 0);
        EXPECT_GT(primary.counters.point_memory_holds, 0) << "the premise: QPD work on both";
        EXPECT_GT(fallback.counters.point_memory_holds, 0) << "the premise: QPD work on both";
#endif
#define HVEN_EXPECT_SUM(f, absent)                                                                 \
    EXPECT_EQ(whole.counters.f, primary.counters.f + fallback.counters.f) << #f;
        HVEN_QPD_COUNTERS_FIELDS(HVEN_EXPECT_SUM)
#undef HVEN_EXPECT_SUM
    }
}

// THE HISTORY'S TOLERANCE IS THE FEASIBILITY FLOOR (qp-degen review fix round, ruling on option
// 1). NET3 default major 42's main QP, dumped on the review head: the walk crosses a near-feasible
// stretch (rows ~6e-8 x row scale off) trading objective for rows. With the multiplier-free
// tolerance at the footprint's CAP those points read as ON the rows, where only f is compared: a
// working set re-entered with its rows 8% lower and f 1.2e-2 higher was a cycle event, QPD-P was
// armed, the infeasibility certificate was reached on perturbed data and dropped, and the walk
// ended kNumericalError after 98 minors (the dump's own result line) -- the SQP then took the
// failed subproblem's step instead of the elastic tier, and NET3 was lost on TRAIN. At the floor
// the row fall is progress: no event, and the walk returns the verified kInfeasible, as d3f did.
TEST(QpCycleProof, Net3Major42sNearFeasibleStretchIsNotACycle) {
    const QpDump d = fixture("Ad_NET3_m42_main.txt");
    ASSERT_NE(d.result.find("status=3 minors=98"), std::string::npos)
        << "the premise: the cap-tolerance head ended kNumericalError";
    const QpSolution s = hven::test_support::solve_qp_dump(d, d.opts);
    std::printf("[ qp-degen ] NET3 m42 %s\n", route(d, s).c_str());
    EXPECT_NE(s.status, QpStatus::kOptimal) << "the walk claims no optimum here " << route(d, s);
    EXPECT_EQ(s.counters.cycle_stops, 0) << route(d, s);
    if (s.status == QpStatus::kInfeasible) {
        ASSERT_TRUE(s.farkas.present) << route(d, s);
        EXPECT_LE(s.farkas.residual, s.farkas.exact_tol) << "an exact certificate";
    }
#if HVEN_TEST_ROUTE_REFERENCE
    EXPECT_EQ(s.status, QpStatus::kInfeasible) << route(d, s);
    EXPECT_EQ(s.counters.cycle_events, 0) << route(d, s);
#if HVEN_TEST_RELEASE_BUILD
    EXPECT_EQ(s.counters.minor_iters, 94) << route(d, s);
#endif
#else
    test_support::record_off_reference_route("QpCycleProof.NET3m42", route(d, s));
#endif
}
