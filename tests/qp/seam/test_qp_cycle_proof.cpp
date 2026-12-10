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
// The contract, asserted on every build: a cycling walk ends far inside its cap with an honest
// status (kIterationLimit at a cycle stop, or an exit the changed trajectory reaches -- never a
// verdict the oracle contradicts), and a walk that does not cycle records no cycle event.
// ACOPP118's trajectory is decided below the regularized algebra's resolution (the note,
// section 2.6), so which honest exit it takes is pinned on the reference build only
// (support/route_reference.h) and recorded elsewhere.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/walk/walk_engine.h>

#include "qp/support/qp_dump.h"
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
    EXPECT_TRUE(s.status == QpStatus::kIterationLimit || s.status == QpStatus::kNumericalError)
        << route(d, s);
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
