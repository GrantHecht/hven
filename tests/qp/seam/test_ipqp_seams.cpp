// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// M6 W1 task 5 pins for paths no LEGAL subproblem reaches on
// this backend: section 2.2's evidence-failure policy and the two terminal inertia states the
// item 4 certification read can report. Measurements: `.superpowers/w1-t4-report.md` F8.
//
// RUNS ONLY ON THE `hven_ipqp_seam_tests` TARGET, which recompiles the tier with HVEN_TESTING
// and does NOT link hven::hven; see docs/testing.md for the convention.
//
// EVERY FIXTURE ASSERTS `IpqpInertiaEvidenceInjector::injections`, so an injector that silently
// stopped applying fails its own pin instead of passing as a clean solve.

#include <limits>
#include <optional>
#include <vector>

#include <fmt/format.h>
#include <gtest/gtest.h>

#include <hven/core/ledger.h>
#include <hven/detail/linear/fault_injection.h>
#include <hven/detail/qp/ipqp/ipqp_engine.h>
#include <hven/detail/qp/ipqp/ipqp_fault_injection.h>
#include <hven/trace/trace.h>

#include "qp/support/indefinite_fixtures.h"

using namespace hven::detail;

namespace hven {
namespace {

using hven::linear::InertiaEvidence;
using Injector = detail::testing::IpqpInertiaEvidenceInjector;
using Observer = detail::testing::IpqpInertiaReadObserver;
using FirstIterate = detail::testing::IpqpFirstIterateObserver;
using StepObserver = detail::testing::IpqpStepObserver;

constexpr double kInf = std::numeric_limits<double>::infinity();

SpMatRM dense_upper(const std::vector<std::vector<double>> &a) {
    const Index n = static_cast<Index>(a.size());
    SpMatRM m(n, n);
    std::vector<Eigen::Triplet<double>> t;
    for (Index i = 0; i < n; ++i) {
        for (Index j = i; j < n; ++j) {
            if (a[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] != 0.0) {
                t.emplace_back(static_cast<int>(i), static_cast<int>(j),
                               a[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)]);
            }
        }
    }
    m.setFromTriplets(t.begin(), t.end());
    m.makeCompressed();
    return m;
}

SpMatRM dense_rows(const std::vector<std::vector<double>> &a, Index cols) {
    const Index rows = static_cast<Index>(a.size());
    SpMatRM m(rows, cols);
    std::vector<Eigen::Triplet<double>> t;
    for (Index i = 0; i < rows; ++i) {
        for (Index j = 0; j < cols; ++j) {
            if (a[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] != 0.0) {
                t.emplace_back(static_cast<int>(i), static_cast<int>(j),
                               a[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)]);
            }
        }
    }
    m.setFromTriplets(t.begin(), t.end());
    m.makeCompressed();
    return m;
}

Vec vec(const std::vector<double> &v) {
    Vec out(static_cast<Index>(v.size()));
    for (std::size_t i = 0; i < v.size(); ++i) {
        out(static_cast<Index>(i)) = v[i];
    }
    return out;
}

QpOptions tight_opts() {
    QpOptions o;
    o.trust_region_radius = kInf;
    return o;
}

/// A strictly convex QP with both row blocks -- solved in eleven iterations
/// with a standing certificate when nothing is injected, which is what makes
/// every assertion below a statement about the INJECTION.
QpProblem convex_qp() {
    QpProblem qp;
    qp.H = dense_upper({{2.0, 0.0}, {0.0, 2.0}});
    qp.g = vec({-2.0, -4.0});
    qp.Ae = dense_rows({{1.0, -1.0}}, 2);
    qp.be = vec({0.5});
    qp.Ai = dense_rows({{1.0, 1.0}}, 2);
    qp.bi = vec({1.0});
    qp.lower = vec({-10.0, -10.0});
    qp.upper = vec({10.0, 10.0});
    return qp;
}

/// T4c's gate-8 exposed member, local to this file per `convex_qp()` above: `H = diag(2, h)`,
/// `g = 0`, a symmetric box of half-width `s` on `x1`. Full derivation of the family:
/// `test_ipqp_certification.cpp`'s own copy.
QpProblem weakly_active_indefinite_qp(double s, double h) {
    QpProblem qp;
    qp.H = dense_upper({{2.0, 0.0}, {0.0, h}});
    qp.g = vec({0.0, 0.0});
    qp.Ae = dense_rows({}, 2);
    qp.be = Vec(0);
    qp.Ai = dense_rows({}, 2);
    qp.bi = Vec(0);
    qp.lower = vec({-10.0, -s});
    qp.upper = vec({10.0, s});
    return qp;
}

/// THE SAME FAMILY AT A TARGET `Sigma` (T4b: `Sigma = 2 mu_stop / s^2`), and this family's
/// stopping `mu`, measured -- `x1 = 0` is an exact barrier KKT point at every `mu`, so one
/// probe fixes it. A fixed half-width leaves the regime when the barrier default moves.
QpProblem weakly_active_indefinite_qp_at(double sigma, double h, double mu_stop) {
    return weakly_active_indefinite_qp(std::sqrt(2.0 * mu_stop / sigma), h);
}

double gate8_mu_stop() {
    IpqpEngine probe(tight_opts());
    return probe
        .solve(weakly_active_indefinite_qp(1.0e-4, -1.0), nullptr, IpqpOptions{},
               QpSolveOverrides{})
        .mu;
}

/// Evidence in a state OTHER than kObserved, counts left at the linear layer's invalid sentinel
/// `-1` -- section 2.2's "the counts are never zero-filled or inferred", so the fixture hands
/// the tier exactly what a real failed query hands it and nothing more plausible-looking.
InertiaEvidence unusable(InertiaEvidence::State state) {
    InertiaEvidence e;
    e.state = state;
    e.positive = -1;
    e.negative = -1;
    e.zero = -1;
    e.zero_is_derived = false;
    e.perturbed_pivots = std::nullopt;
    return e;
}

/// A perfectly good reading that ALSO reports perturbed pivots. Section 2.2: the inertia is not
/// evidence about the assembled matrix. The counts are the RIGHT ones on purpose, so the pin
/// cannot pass by the tier rejecting the numbers instead of the perturbation.
InertiaEvidence perturbed(Index n_pos, Index n_neg) {
    InertiaEvidence e;
    e.state = InertiaEvidence::State::kObserved;
    e.positive = n_pos;
    e.negative = n_neg;
    e.zero = 0;
    e.zero_is_derived = true;
    e.perturbed_pivots = 3;
    return e;
}

/// R1 fix round 2: a minimal trace sink, this file's own (not
/// test_ipqp_trace.cpp's), so the seam pin below stays self-contained.
class RecordingIterSink : public TraceSink {
  public:
    std::vector<IpqpIterTraceEvent> iters;
    void on_ipqp_iter(const IpqpIterTraceEvent &e) override { iters.push_back(e); }
    void on_ipqp_reg(const IpqpRegTraceEvent &) override {}
    void on_ipqp_restart(const IpqpRestartTraceEvent &) override {}
    void on_ipqp_route(const IpqpRouteTraceEvent &) override {}
    void on_ipqp_certify(const IpqpCertifyTraceEvent &) override {}
    void on_ipqp_escape(const IpqpEscapeTraceEvent &) override {}
    void on_qp_mode(const QpModeTraceEvent &) override {}
    void on_fallback_verdict(const SqpFallbackVerdictTraceEvent &) override {}
};

class IpqpSeamTest : public ::testing::Test {
  protected:
    void SetUp() override {
        Injector::reset();
        Observer::reset();
        FirstIterate::reset();
        StepObserver::reset();
    }
    void TearDown() override {
        Injector::reset();
        Observer::reset();
        FirstIterate::reset();
        StepObserver::reset();
    }
};

} // namespace

// ---------------------------------------------------------------------------
// The seam itself
// ---------------------------------------------------------------------------

TEST_F(IpqpSeamTest, WithNothingInjectedTheTierSolvesExactlyAsItDoesInProduction) {
    // THE CONTROL. Without this every pin below could be measuring the seam's
    // own presence rather than the injected scenario.
    Observer::active = true;
    IpqpEngine tier(tight_opts());
    const IpqpResult r = tier.solve(convex_qp(), nullptr, IpqpOptions{}, QpSolveOverrides{});

    EXPECT_EQ(r.status, QpStatus::kOptimal);
    EXPECT_EQ(r.escape_reason, IpqpEscape::kNone);
    EXPECT_EQ(r.counters.ipqp_final_inertia_read, 0);
    EXPECT_FALSE(r.certificate_downgraded);
    EXPECT_FALSE(r.inertia_evidence_failed);
    EXPECT_EQ(Injector::injections, 0);

    // The observer saw every reading the tier took -- one per iteration plus
    // the section 2.2 item 4 certification read -- and they were REAL: MKL
    // reports observed inertia with a pivot count present and zero.
    EXPECT_GT(Observer::reads, r.counters.ipqp_iters);
    EXPECT_EQ(Observer::final_reads, 1);
    EXPECT_EQ(Observer::last_final.state, InertiaEvidence::State::kObserved);
#ifdef USE_ACCELERATE_SPARSE
    // M7 WX B1 (design section 2.3, class D): Accelerate's declared state is that it reports NO
    // pivot count (`std::nullopt` by construction, symmetric_factor_accelerate.cpp); asserting
    // that absence is the backend's own contract, not an observed value.
    EXPECT_FALSE(Observer::last_final.perturbed_pivots.has_value());
#else
    ASSERT_TRUE(Observer::last_final.perturbed_pivots.has_value());
    EXPECT_EQ(*Observer::last_final.perturbed_pivots, 0);
#endif
}

// ---------------------------------------------------------------------------
// Section 2.2's evidence-failure policy -- the MID-SOLVE readings
// ---------------------------------------------------------------------------

TEST_F(IpqpSeamTest, AnUnusableEvidenceStateStepsAtAConservativeFloorAndDowngradesTheSolve) {
    // SECTION 2.2, VERBATIM: a non-kObserved InertiaEvidence::State permits a step ONLY at a
    // conservative rho floor AND downgrades the certificate for the whole solve. BOTH states are
    // looped because the tier must not distinguish them -- neither leaves it any evidence.
    for (const InertiaEvidence::State state :
         {InertiaEvidence::State::kQueryFailed, InertiaEvidence::State::kUnavailable}) {
        SCOPED_TRACE(static_cast<int>(state));
        Injector::reset();
        Observer::reset();
        Injector::active = true;
        Injector::on_final_read = false; // the mid-solve policy is what is under test
        Injector::evidence = unusable(state);
        Observer::active = true;

        IpqpEngine tier(tight_opts());
        const IpqpResult r = tier.solve(convex_qp(), nullptr, IpqpOptions{}, QpSolveOverrides{});

        // THE INJECTION HAPPENED.
        ASSERT_GT(Injector::injections, 0);

        // A STEP WAS PERMITTED: the solve did not stop at the first unusable
        // reading. This is the assertion that separates task 5's behaviour
        // from task 4's, which terminated here with kNumerical.
        EXPECT_GT(r.counters.ipqp_iters, 0);
        EXPECT_NE(r.escape_reason, IpqpEscape::kNumerical);

        // AT A CONSERVATIVE FLOOR: armed at the POLICY'S own constant and never climbed. Pinned
        // against `kIpqpEvidenceFailureRhoFloor`, NOT `kIpqpLadderInit` (same value today), so a
        // ladder retune FAILS this pin rather than moving the policy with it (co-review I-3).
        EXPECT_DOUBLE_EQ(r.counters.ipqp_rho_demanded_max, detail::kIpqpEvidenceFailureRhoFloor);
        EXPECT_DOUBLE_EQ(r.counters.ipqp_rho_demanded_last, r.counters.ipqp_rho_demanded_max);

        // AND THE CERTIFICATE IS DOWNGRADED FOR THE WHOLE SOLVE.
        EXPECT_TRUE(r.inertia_evidence_failed);
        EXPECT_TRUE(r.certificate_downgraded);
        EXPECT_NE(r.status, QpStatus::kOptimal);

        // THE COUNTS WERE NEVER ZERO-FILLED. What the tier read is what the
        // backend would have handed it: invalid counts and an ABSENT pivot
        // count, not a plausible-looking zero.
        EXPECT_EQ(Observer::last_injected.state, state);
        EXPECT_EQ(Observer::last_injected.positive, -1);
        EXPECT_EQ(Observer::last_injected.negative, -1);
        EXPECT_EQ(Observer::last_injected.zero, -1);
        EXPECT_FALSE(Observer::last_injected.perturbed_pivots.has_value());
        // The item 4 read was NOT injected on this arm and the observer proves it, which is what
        // makes the outcome above a statement about the MID-SOLVE policy alone.
        EXPECT_EQ(Observer::last_final.state, InertiaEvidence::State::kObserved);
    }
}

TEST_F(IpqpSeamTest, TheConservativeFloorIsPaidOnceAndTheSolveStillFinishes) {
    // THE COST CLAIM, and why the policy is a step at a conservative floor rather than a ladder:
    // a ladder has no stopping criterion when the reading can never come back right. One extra
    // factorization is the price. Derivation: `.superpowers/w1-t5-report.md`.
    Injector::active = true;
    Injector::on_final_read = false;
    Injector::evidence = unusable(InertiaEvidence::State::kQueryFailed);

    IpqpEngine tier(tight_opts());
    const IpqpResult r = tier.solve(convex_qp(), nullptr, IpqpOptions{}, QpSolveOverrides{});
    ASSERT_TRUE(r.inertia_evidence_failed);

    // The clean solve of the same problem, for the comparison.
    Injector::reset();
    IpqpEngine clean(tight_opts());
    const IpqpResult c = clean.solve(convex_qp(), nullptr, IpqpOptions{}, QpSolveOverrides{});
    ASSERT_EQ(c.status, QpStatus::kOptimal);

    // THE FLOOR IS THE LADDER'S ABSOLUTE FIRST RUNG, and the solve still reaches the SAME ANSWER
    // as the clean one rather than the proximally biased point a level-proportional floor gives.
    // Decision 1 and the `rho * 100` measurement behind it: `.superpowers/w1-t5-report.md`.
    EXPECT_DOUBLE_EQ(r.counters.ipqp_rho_demanded_max, detail::kIpqpEvidenceFailureRhoFloor);
    EXPECT_LT(r.counters.ipqp_iters, IpqpOptions{}.hard_max_iterations);
    EXPECT_NEAR(r.x(0), c.x(0), 1e-6);
    EXPECT_NEAR(r.x(1), c.x(1), 1e-6);
    // The extra factorizations the policy bought are BOUNDED and small: the
    // floor is applied once, so the only rungs paid are the ones where the
    // schedule had already decayed below it.
    EXPECT_LE(r.counters.ipqp_inertia_retries, r.counters.ipqp_iters);
    EXPECT_EQ(r.counters.ipqp_inertia_retries, r.counters.ipqp_reg_increases);
}

TEST_F(IpqpSeamTest, AnAbsentPerturbedPivotCountReachesTheTierAsAbsentAndNotAsZero) {
    // SECTION 2.2'S HONESTY RULE: `KktFactorization`'s cached ints collapse an ABSENT pivot count
    // to 0, which reads as "none were perturbed"; the tier reads `inertia_evidence()` instead, so
    // only the observer makes it checkable. Injected here: a GOOD reading with the count absent.
    InertiaEvidence e;
    e.state = InertiaEvidence::State::kObserved;
    e.positive = 3; // n + mi = 2 + 1
    e.negative = 2; // me + mi = 1 + 1
    e.zero = 0;
    e.zero_is_derived = true;
    e.perturbed_pivots = std::nullopt;

    Injector::active = true;
    Injector::evidence = e;
    Observer::active = true;

    IpqpEngine tier(tight_opts());
    const IpqpResult r = tier.solve(convex_qp(), nullptr, IpqpOptions{}, QpSolveOverrides{});

    ASSERT_GT(Injector::injections, 0);
    EXPECT_FALSE(Observer::last.perturbed_pivots.has_value()); // nullopt, NEVER 0
    EXPECT_EQ(Observer::last.positive, 3);
    EXPECT_EQ(Observer::last.negative, 2);
    // The signature agreed and the pivot count was absent rather than
    // nonzero, so nothing here is a reason to withhold a certificate.
    EXPECT_EQ(r.counters.ipqp_final_inertia_read, 0);
    EXPECT_FALSE(r.certificate_downgraded);
    EXPECT_EQ(r.status, QpStatus::kOptimal);

    // MUTATION PARTNER: the SAME reading with the count PRESENT and nonzero is a perturbation
    // report, and the outcome inverts. Absent, zero and nonzero are three states, and this pair
    // proves the tier reads all three apart.
    Injector::reset();
    Observer::reset();
    InertiaEvidence p = e;
    p.perturbed_pivots = 3;
    Injector::active = true;
    Injector::evidence = p;
    IpqpEngine tier2(tight_opts());
    const IpqpResult r2 = tier2.solve(convex_qp(), nullptr, IpqpOptions{}, QpSolveOverrides{});
    EXPECT_NE(r2.status, QpStatus::kOptimal);
    // A perturbed reading on EVERY factorization exhausts the `delta` ladder -- no shift stops a
    // fabricated perturbation report -- so the solve never reaches the item 4 read at all.
    // `certificate_downgraded` is FALSE and correct: no certifying exit existed to downgrade.
    EXPECT_EQ(r2.escape_reason, IpqpEscape::kNumerical);
    EXPECT_FALSE(r2.certificate_downgraded);
    EXPECT_EQ(r2.counters.ipqp_escape_numerical, 1);
}

// ---------------------------------------------------------------------------
// The BOUNDED perturbed-pivot re-route (T4b fix round 1, settler ruling R2)
// ---------------------------------------------------------------------------

/// An indefinite box QP whose ladder arms on the first iteration: `x1 = 0` is an exact KKT point
/// of the barrier problem at every `mu` on a symmetric box, so the tier converges in three
/// iterations and the item 4 read catches the saddle. Used here only for its LADDER.
QpProblem armed_saddle_qp() {
    QpProblem qp;
    qp.H = dense_upper({{2.0, 0.0}, {0.0, -1.0}});
    qp.g = vec({0.0, 0.0});
    qp.Ae = dense_rows({}, 2);
    qp.be = Vec(0);
    qp.Ai = dense_rows({}, 2);
    qp.bi = Vec(0);
    qp.lower = vec({-10.0, -10.0});
    qp.upper = vec({10.0, 10.0});
    return qp;
}

TEST_F(IpqpSeamTest, AnUNCLEARABLEPerturbationFallsBackToTheDualShiftAfterTwoPrimalRungs) {
    // T4b R2 -- THE RE-ROUTE'S BOUND: a perturbed pivot re-routes to the PRIMAL ladder while
    // armed, but a DUAL cause is cleared by no primal rung, so the re-route is bounded. A seam,
    // not a QP: InertiaEvidence carries pivot COUNTS, no locations. w1-t4b-report.md has both.
    Injector::active = true;
    Injector::skip_first = 2; // let the ladder ARM on two real wrong readings
    Injector::evidence = perturbed(/*n_pos=*/2, /*n_neg=*/0);

    IpqpEngine tier(tight_opts());
    const IpqpResult r = tier.solve(armed_saddle_qp(), nullptr, IpqpOptions{}, QpSolveOverrides{});

    ASSERT_GT(Injector::injections, 0) << "the injection must have applied, or nothing is tested";

    // THE BOUND, EXACTLY: two primal escalations, then the fallback. Not one,
    // not the whole ladder.
    EXPECT_EQ(r.counters.ipqp_pivot_reroute_primal, detail::kIpqpPivotReroutePrimalMax);
    EXPECT_EQ(r.counters.ipqp_pivot_reroute_dual_fallback, 1);
    EXPECT_EQ(r.counters.ipqp_pivot_reroute_primal, 2)
        << "the constant is two, and the pin names the number as well as the constant so a "
           "retune is visible here";

    // ... AND THE FALLBACK COSTS EXACTLY TWO EXTRA FACTORIZATIONS over the
    // pre-T4b always-dual rule, which is the price the ruling accepted.
    Injector::reset();
    Observer::reset();
    Injector::active = true;
    Injector::skip_first = 2;
    Injector::evidence = perturbed(/*n_pos=*/2, /*n_neg=*/0);
    Injector::on_iteration_reads = true;
    IpqpOptions capped;
    capped.max_factorizations = 3; // the two real reads plus one
    IpqpEngine tier2(tight_opts());
    const IpqpResult r2 = tier2.solve(armed_saddle_qp(), nullptr, capped, QpSolveOverrides{});
    EXPECT_EQ(r2.counters.ipqp_factorizations, 3);
    EXPECT_LE(r2.counters.ipqp_pivot_reroute_primal, detail::kIpqpPivotReroutePrimalMax);

    // A PERTURBATION AT AN UNARMED LADDER IS NOT RE-ROUTED AT ALL -- the
    // pre-T4b dual rule, unchanged, and the reason the convex corpus is
    // bit-identical across T4b. Neither route counter fires.
    Injector::reset();
    Observer::reset();
    Injector::active = true;
    Injector::evidence = perturbed(/*n_pos=*/3, /*n_neg=*/2);
    IpqpEngine tier3(tight_opts());
    const IpqpResult r3 = tier3.solve(convex_qp(), nullptr, IpqpOptions{}, QpSolveOverrides{});
    EXPECT_EQ(r3.counters.ipqp_pivot_reroute_primal, 0);
    EXPECT_EQ(r3.counters.ipqp_pivot_reroute_dual_fallback, 0);
    EXPECT_EQ(r3.escape_reason, IpqpEscape::kNumerical);
}

TEST_F(IpqpSeamTest, AStepTakenAfterADeltaEscalationIsBuiltFromTheSCHEDULEsDelta) {
    // T4b R3 -- THE DUAL HALF OF THE 2.1 SEPARATION, pinned on a step that gets taken: the
    // escalated `delta` enters the DIAGONAL only, never `build_rhs`. `max_injections = 1` opens a
    // one-read window at the widest placement `skip_first = 4`. See w1-t4b-report.md.
    Injector::active = true;
    Injector::on_final_read = false;
    Injector::skip_first = 4;
    Injector::max_injections = 1;
    Injector::evidence = perturbed(/*n_pos=*/3, /*n_neg=*/2);

    IpqpEngine tier(tight_opts());
    const IpqpResult r = tier.solve(convex_qp(), nullptr, IpqpOptions{}, QpSolveOverrides{});

    EXPECT_EQ(Injector::injections, 1) << "exactly one read was corrupted";
    // The escalation really happened: one extra rejection and one extra
    // factorization over the un-injected solve, and NO primal re-route (the
    // ladder was unarmed, which is the ordinary dual route).
    EXPECT_EQ(r.counters.ipqp_inertia_retries, 1);
    EXPECT_EQ(r.counters.ipqp_pivot_reroute_primal, 0);
    EXPECT_EQ(r.counters.ipqp_pivot_reroute_dual_fallback, 0);
    // The solve then recovers and certifies.
    EXPECT_EQ(r.status, QpStatus::kOptimal);
    EXPECT_EQ(r.counters.ipqp_final_inertia_read, 0);
    // THE SCHEDULE'S OWN DUAL VALUE IS WHAT LEAVES THE SOLVE, never the
    // escalated one.
    EXPECT_LE(r.delta, IpqpOptions{}.dual_regularization_initial);

    // THE PIN IS THE INJECTED SOLVE'S EXACT TRAJECTORY, not the clean solve's -- `delta`
    // legitimately changes the recovering factorization's matrix. The round-1 wiring moves it;
    // that mutation ran out of tree, with its numbers in `.superpowers/w1-t4b-report.md`.
    IpqpEngine clean_tier(tight_opts());
    Injector::reset();
    Observer::reset();
    const IpqpResult clean =
        clean_tier.solve(convex_qp(), nullptr, IpqpOptions{}, QpSolveOverrides{});
    ASSERT_EQ(clean.x.size(), r.x.size());
    EXPECT_EQ(clean.counters.ipqp_inertia_retries, 0)
        << "the clean solve pays no rejection -- the injection is the whole difference";
    EXPECT_LT((r.x - clean.x).lpNorm<Eigen::Infinity>(), 1e-6)
        << "both solves reach the same optimum; only the route differs";
#ifdef USE_ACCELERATE_SPARSE
    RecordProperty("t4b_r3_accelerate", "UNOBSERVED -- the exact injected trajectory is MKL-only");
#else
    // RE-DERIVED at T10b's measured `ipqp_init_mu` (11/13 at the 0.1 placeholder).
    EXPECT_EQ(r.counters.ipqp_iters, 10) << "the round-1 wiring (the ladder-settled delta in "
                                            "build_rhs) reaches a different count here";
    EXPECT_EQ(r.counters.ipqp_factorizations, 12);
#endif
}

// ---------------------------------------------------------------------------
// The section 2.2 item 4 read's two terminal states (task 4's F8 gap)
// ---------------------------------------------------------------------------

TEST_F(IpqpSeamTest, ATerminalUNREADABLEFinalReadIsTwoAndEscapesNumerical) {
    // PLAN SECTION 7 NOTE (h): an unreadable inertia is `ipqp_final_inertia_read == 2` and the
    // NUMERICAL class -- never `1`, which is reserved for a reading that WAS taken and disagreed.
    // The evidence-failure policy permits A STEP, and the item 4 read takes none, so it is unused.
    Injector::active = true;
    Injector::on_iteration_reads = false; // let the solve converge normally
    Injector::evidence = unusable(InertiaEvidence::State::kQueryFailed);

    IpqpEngine tier(tight_opts());
    const IpqpResult r = tier.solve(convex_qp(), nullptr, IpqpOptions{}, QpSolveOverrides{});

    EXPECT_EQ(Injector::injections, 1);      // exactly the one certification read
    EXPECT_FALSE(r.inertia_evidence_failed); // no MID-solve failure happened
    EXPECT_EQ(r.counters.ipqp_final_inertia_read, 2);
    EXPECT_TRUE(r.certificate_downgraded);
    EXPECT_EQ(r.escape_reason, IpqpEscape::kNumerical);
    EXPECT_EQ(r.status, QpStatus::kNumericalError);
    EXPECT_EQ(r.counters.ipqp_escapes, 1);
    EXPECT_EQ(r.counters.ipqp_escape_numerical, 1);
    EXPECT_EQ(r.counters.ipqp_escape_indefinite, 0);
}

TEST_F(IpqpSeamTest, ATerminalPERTURBEDFinalReadIsAlsoTwoAndAlsoEscapesNumerical) {
    // FIX ROUND 1'S C0b, PINNED END TO END. A perturbed factorization is not evidence about the
    // assembled matrix (spec 2.2), so it is NO reading rather than a disagreeing one: note (h)'s
    // `2` plus kNumerical. The counts injected are CORRECT, so this cannot pass by rejecting them.
    Injector::active = true;
    Injector::on_iteration_reads = false;
    Injector::evidence = perturbed(/*n_pos=*/3, /*n_neg=*/2);

    IpqpEngine tier(tight_opts());
    const IpqpResult r = tier.solve(convex_qp(), nullptr, IpqpOptions{}, QpSolveOverrides{});

    EXPECT_EQ(Injector::injections, 1);
    EXPECT_EQ(r.counters.ipqp_final_inertia_read, 2);
    EXPECT_TRUE(r.certificate_downgraded);
    EXPECT_EQ(r.escape_reason, IpqpEscape::kNumerical);
    EXPECT_EQ(r.counters.ipqp_escape_numerical, 1);
    // AND EXACTLY ONE FACTORIZATION was spent on the read -- fix round 1 deleted the perturbed
    // retry. This holds section 2.2 item 4's cost statement (+1 factorization per certified
    // guarded solve) down on the perturbed path too.
    Injector::reset();
    IpqpEngine clean(tight_opts());
    const IpqpResult c = clean.solve(convex_qp(), nullptr, IpqpOptions{}, QpSolveOverrides{});
    EXPECT_EQ(r.counters.ipqp_factorizations, c.counters.ipqp_factorizations);
}

TEST_F(IpqpSeamTest, AWrongTerminalReadStaysIndefiniteAndIsNotFoldedIntoNumerical) {
    // THE PARTITION'S OTHER SIDE, so note (h)'s boundary is exercised from both directions: a
    // reading that WAS observed and DISAGREED is `1` and kIndefinite, and must not drift into
    // the numerical class the two unusable states above land in.
    InertiaEvidence wrong;
    wrong.state = InertiaEvidence::State::kObserved;
    wrong.positive = 2; // one short of n + mi = 3, and n_pos + n_neg still == dim
    wrong.negative = 3;
    wrong.zero = 0;
    wrong.zero_is_derived = true;
    wrong.perturbed_pivots = 0;

    Injector::active = true;
    Injector::on_iteration_reads = false;
    Injector::evidence = wrong;

    IpqpEngine tier(tight_opts());
    const IpqpResult r = tier.solve(convex_qp(), nullptr, IpqpOptions{}, QpSolveOverrides{});

    EXPECT_EQ(Injector::injections, 1);
    EXPECT_EQ(r.counters.ipqp_final_inertia_read, 1);
    EXPECT_EQ(r.escape_reason, IpqpEscape::kIndefinite);
    EXPECT_EQ(r.counters.ipqp_escape_indefinite, 1);
    EXPECT_EQ(r.counters.ipqp_escape_numerical, 0);
}

TEST_F(IpqpSeamTest, TheSkipCountLetsASolveConvergeBeforeItsLastReadingIsCorrupted) {
    // The seam's own contract, exercised: `skip_first` counts ELIGIBLE reads, so a fixture can
    // leave the trajectory untouched and corrupt only what decides the certificate. Also pins
    // that the two flags and the skip counter compose; silent disagreement would hide that.
    Injector::active = true;
    Injector::on_iteration_reads = true;
    Injector::on_final_read = true;
    Injector::skip_first = 1000; // more reads than any solve here takes
    Injector::evidence = unusable(InertiaEvidence::State::kQueryFailed);

    IpqpEngine tier(tight_opts());
    const IpqpResult r = tier.solve(convex_qp(), nullptr, IpqpOptions{}, QpSolveOverrides{});

    EXPECT_EQ(Injector::injections, 0);
    EXPECT_EQ(r.status, QpStatus::kOptimal);
    EXPECT_FALSE(r.certificate_downgraded);
    EXPECT_GT(Injector::skip_first, 0); // and the budget was consumed, not ignored
    EXPECT_LT(Injector::skip_first, 1000);
}

// T4c R2: `read_kept_tight` needs a certificate that STANDS at the end. The mid-solve-only
// injection (on_final_read=false) leaves the final read clean; the whole-solve downgrade must
// still force the flag false with both counters populated. See `.superpowers/w1-t4c-report.md`.
TEST_F(IpqpSeamTest, AMidSolveEvidenceFailureDowngradesReadKeptTightButLeavesTheCountersPopulated) {
    // MEASURED BEFORE THE INJECTOR IS ARMED, so the probe solve is clean: the member is the
    // STRONGLY active one (`Sigma = 250`), whose final read stands (T10b).
    const QpProblem strong = weakly_active_indefinite_qp_at(250.0, -1.0, gate8_mu_stop());
    Injector::active = true;
    Injector::on_final_read = false;
    Injector::evidence = unusable(InertiaEvidence::State::kQueryFailed);

    IpqpEngine tier(tight_opts());
    const IpqpResult r = tier.solve(strong, nullptr, IpqpOptions{}, QpSolveOverrides{});

    ASSERT_GT(Injector::injections, 0);
    ASSERT_TRUE(r.certificate_downgraded);
    ASSERT_TRUE(r.inertia_evidence_failed);
    ASSERT_EQ(r.counters.ipqp_final_inertia_read, 0) << "the final read itself was never injected";
    EXPECT_GT(r.counters.ipqp_read_kept_tight_sides, 0) << "counters stay populated, undowngraded";
    EXPECT_GT(r.counters.ipqp_read_barrier_noise_sides, 0) << "both counters, per dispatch";
    EXPECT_FALSE(r.read_kept_tight) << "but the flag reports the certificate as it actually stands";
}

// ---------------------------------------------------------------------------
// R1 fix round 2 -- the ipqp.iter trace event's inertia/perturbed absence
// ---------------------------------------------------------------------------

TEST_F(IpqpSeamTest, AnUnavailableMidSolveReadingReachesTheTraceAsAbsentAndNeighboursStayObserved) {
    // The emit site must derive absence from the SAME read the classifier
    // saw (evidence_for_read), not a second, unseamed access -- and this
    // seam is the only place kUnavailable/kQueryFailed is reachable at all.
    Injector::active = true;
    Injector::on_final_read = false;
    Injector::skip_first = 2;     // real iterations first, for a real neighbour before
    Injector::max_injections = 2; // the read plus its evidence-failure floor retry
    Injector::evidence = unusable(InertiaEvidence::State::kUnavailable);

    IpqpEngine tier(tight_opts());
    RecordingIterSink sink;
    tier.attach_trace(&sink);
    const IpqpResult r = tier.solve(convex_qp(), nullptr, IpqpOptions{}, QpSolveOverrides{});

    ASSERT_EQ(Injector::injections, 2) << "both reads of the affected iteration were corrupted";
    ASSERT_TRUE(r.inertia_evidence_failed);
    ASSERT_FALSE(sink.iters.empty());

    Index absent_count = 0, observed_count = 0;
    std::optional<std::size_t> absent_index;
    for (std::size_t i = 0; i < sink.iters.size(); ++i) {
        const IpqpIterTraceEvent &ev = sink.iters[i];
        if (!ev.inertia.has_value()) {
            ++absent_count;
            absent_index = i;
            // BOTH-absent is unconditional on every backend: an unavailable
            // read reports no pivot count either -- never zero-filled.
            EXPECT_FALSE(ev.perturbed.has_value());
            EXPECT_FALSE(ev.zero_derived);
        } else {
            ++observed_count;
            // perturbed is MKL-only (Accelerate: nullopt by design); see
            // .superpowers/w1-t8-report.md FIX ROUND 3.
#ifndef USE_ACCELERATE_SPARSE
            EXPECT_TRUE(ev.perturbed.has_value()) << "MKL always reports a pivot count";
#else
            if (!ev.perturbed.has_value()) {
                RecordProperty("perturbed_unobserved_on_accelerate", "UNOBSERVED");
            }
#endif
        }
    }
    EXPECT_EQ(absent_count, 1) << "exactly one iteration's read was corrupted";
    EXPECT_GT(observed_count, 0) << "the rest of the solve used real reads -- non-vacuous";

    // Neighbour existence asserted unconditionally, not skipped at an edge;
    // see .superpowers/w1-t8-report.md FIX ROUND 3.
    ASSERT_TRUE(absent_index.has_value());
    ASSERT_GT(*absent_index, 0u) << "need a real iteration before the injected one";
    ASSERT_LT(*absent_index + 1, sink.iters.size())
        << "need a real iteration after the injected one";
    EXPECT_TRUE(sink.iters[*absent_index - 1].inertia.has_value())
        << "the iteration before the injected one used a real read";
    EXPECT_TRUE(sink.iters[*absent_index + 1].inertia.has_value())
        << "the iteration after the injected one used a real read";
}

// ---------------------------------------------------------------------------
// T9 item 8 -- the first-iterate observer: T7's staged-split proof, bitwise.
// ---------------------------------------------------------------------------

namespace {

/// A seed built from a real converged solve of the same QP, so every component
/// is a point the tier itself produced.
IpqpSeed seed_from(const IpqpResult &r) {
    IpqpSeed seed;
    seed.x = r.x;
    seed.s = r.s;
    seed.lambda_e = r.lambda_e;
    seed.lambda_i = r.lambda_i;
    seed.zl = r.zl;
    seed.zu = r.zu;
    seed.mu = r.mu;
    seed.zeta = r.x;
    seed.lambda_est_e = r.lambda_e;
    seed.lambda_est_i = r.lambda_i;
    seed.grade = IpqpRestartGrade::kFullWarm;
    return seed;
}

struct CapturedIterate {
    Vec x, s, ye, yi, zl, zu;
    double mu = 0.0;
};

CapturedIterate stage_once(const QpProblem &qp, const IpqpSeed &seed) {
    FirstIterate::reset();
    FirstIterate::active = true;
    IpqpEngine tier(tight_opts());
    (void)tier.solve(qp, &seed, IpqpOptions{}, QpSolveOverrides{});
    CapturedIterate c;
    c.x = FirstIterate::x;
    c.s = FirstIterate::s;
    c.ye = FirstIterate::ye;
    c.yi = FirstIterate::yi;
    c.zl = FirstIterate::zl;
    c.zu = FirstIterate::zu;
    c.mu = FirstIterate::mu;
    FirstIterate::reset();
    return c;
}

void expect_bitwise_equal(const Vec &a, const Vec &b, const char *what) {
    ASSERT_EQ(a.size(), b.size()) << what;
    for (Index i = 0; i < a.size(); ++i) {
        EXPECT_EQ(a(i), b(i)) << what << " component " << i;
    }
}

} // namespace

TEST_F(IpqpSeamTest, StagingOneSeedTwiceFromColdGivesABitwiseIdenticalFirstIterate) {
    // M5 R5 / spec A8, now asserted on the ITERATE rather than through T7's
    // zero-repair invariant: the observer is the only thing that can see it.
    const QpProblem qp = convex_qp();
    IpqpEngine cold(tight_opts());
    const IpqpResult base = cold.solve(qp, nullptr, IpqpOptions{}, QpSolveOverrides{});
    ASSERT_EQ(base.status, QpStatus::kOptimal);

    const IpqpSeed seed = seed_from(base);
    const CapturedIterate a = stage_once(qp, seed);
    const CapturedIterate b = stage_once(qp, seed);

    ASSERT_GT(a.x.size(), 0) << "non-vacuity: the observer really fired";
    expect_bitwise_equal(a.x, b.x, "x");
    expect_bitwise_equal(a.s, b.s, "s");
    expect_bitwise_equal(a.ye, b.ye, "lambda_e");
    expect_bitwise_equal(a.yi, b.yi, "lambda_i");
    expect_bitwise_equal(a.zl, b.zl, "zl");
    expect_bitwise_equal(a.zu, b.zu, "zu");
    EXPECT_EQ(a.mu, b.mu);
}

TEST_F(IpqpSeamTest, AnUnrepairedSeedReachesTheFirstIterateWithItsBoundDualsUNTOUCHED) {
    // The claim T7 could only make through repair counters: the first
    // iterate's zl/zu ARE the seed's, bit for bit, no signed-z flattening. A
    // MID-PATH seed, because at convergence the repair legitimately fires.
    const QpProblem qp = convex_qp();
    IpqpOptions short_run;
    short_run.hard_max_iterations = 3;
    IpqpEngine cold(tight_opts());
    const IpqpResult base = cold.solve(qp, nullptr, short_run, QpSolveOverrides{});
    ASSERT_GT(base.counters.ipqp_iters, 0);

    const IpqpSeed seed = seed_from(base);
    FirstIterate::reset();
    FirstIterate::active = true;
    IpqpOptions no_repair;
    no_repair.warm_repair = false;
    IpqpEngine warm(tight_opts());
    const IpqpResult r = warm.solve(qp, &seed, no_repair, QpSolveOverrides{});
    ASSERT_EQ(FirstIterate::captures, 1);
    // Repair OFF still VALIDATES (T7 ruling R1), so a full-warm grade here is
    // the proof the seed was consumed rather than degraded to cold.
    ASSERT_EQ(r.restart_grade, IpqpRestartGrade::kFullWarm);
    ASSERT_EQ(r.counters.ipqp_restart_repairs, 0);
    expect_bitwise_equal(FirstIterate::zl, seed.zl, "zl");
    expect_bitwise_equal(FirstIterate::zu, seed.zu, "zu");
}

// ---------------------------------------------------------------------------
// T9 item 9 -- gate 9's PER-STEP form (T4b C8/I6).
// ---------------------------------------------------------------------------

namespace {

/// Gate 9's floor, on the EXECUTED (alpha-scaled) update: an iterate update
/// below this at a non-converged iterate is a fixed point of the executed map
/// the stopping gate cannot see -- the shape mechanism 4's freeze had.
constexpr double kGate9StepFloor = 1e-12;

} // namespace

TEST_F(IpqpSeamTest, NoAcceptedStepIsAFixedPointTheStoppingGateCannotSee) {
    struct Row {
        const char *name;
        QpProblem qp;
    };
    std::vector<Row> rows;
    rows.push_back({"convex", convex_qp()});
    rows.push_back({"weakly_active_indefinite", weakly_active_indefinite_qp(1e-5, 1.0)});
    rows.push_back({"armed_saddle", armed_saddle_qp()});
    rows.push_back({"indefinite_equality", test_support::indefinite_equality_qp()});
    rows.push_back({"indefinite_equality_and_row", test_support::indefinite_equality_and_row_qp()});
    rows.push_back({"two_negative_eigenvalue_row", test_support::two_negative_eigenvalue_row_qp()});

    for (Row &row : rows) {
        SCOPED_TRACE(row.name);
        StepObserver::reset();
        StepObserver::active = true;
        IpqpEngine tier(tight_opts());
        (void)tier.solve(row.qp, nullptr, IpqpOptions{}, QpSolveOverrides{});

        EXPECT_GT(StepObserver::steps, 0) << "non-vacuity: steps were observed";
        RecordProperty(row.name,
                       fmt::format("steps={} min_step={:.6e} res={:.6e}", StepObserver::steps,
                                   StepObserver::min_step_inf, StepObserver::res_at_min_step));
        // The invariant, in the form the observer can state it: either every
        // executed update is above the floor, or the one that was not was
        // taken at an iterate the gate already called converged.
        EXPECT_TRUE(StepObserver::min_step_inf >= kGate9StepFloor ||
                    StepObserver::met_target_at_min_step)
            << "min ||alpha d||inf = " << StepObserver::min_step_inf << " at regularized residual "
            << StepObserver::res_at_min_step;
        StepObserver::reset();
    }
}

// A2 (MEDIUM-2, ruling C130 PAGE-LITERAL): the complementarity estimate is accepted only on a
// usable reading. An unreadable one falls back to the kFixed start, and the evidence-failure
// flag the estimate's ladder armed STAYS armed for the whole solve (never-disarm contract).
TEST_F(IpqpSeamTest, AnUnreadableMu0EstimateFallsBackAndTheEvidenceFlagStaysArmed) {
    // min x^2 + g x over [-1, 1] at g = 1e-3: the rule's derived mu_0 (0.1875 g) lies in the
    // band, so a clean run DERIVES -- the control that makes the fallback below the injection's.
    QpProblem qp;
    qp.H = dense_upper({{2.0}});
    qp.g = vec({1e-3});
    qp.Ae = dense_rows({}, 1);
    qp.be = Vec(0);
    qp.Ai = dense_rows({}, 1);
    qp.bi = Vec(0);
    qp.lower = vec({-1.0});
    qp.upper = vec({1.0});
    IpqpOptions io;
    io.barrier_initial_rule = IpqpBarrierInitialRule::kComplementarity;

    IpqpEngine clean(tight_opts());
    const IpqpResult c = clean.solve(qp, nullptr, io, QpSolveOverrides{});
    ASSERT_EQ(c.counters.ipqp_mu0_derived, 1);
    ASSERT_FALSE(c.inertia_evidence_failed);

    // Two replaced reads: the estimate's first read and the floor retry. Later reads are real.
    Injector::active = true;
    Injector::on_final_read = false;
    Injector::max_injections = 2;
    Injector::evidence = unusable(InertiaEvidence::State::kQueryFailed);
    IpqpEngine tier(tight_opts());
    const IpqpResult r = tier.solve(qp, nullptr, io, QpSolveOverrides{});

    ASSERT_EQ(Injector::injections, 2) << "the injection must have applied to the estimate";
    EXPECT_EQ(r.counters.ipqp_mu0_fallbacks, 1);
    EXPECT_EQ(r.counters.ipqp_mu0_derived, 0);
    EXPECT_TRUE(r.inertia_evidence_failed) << "the flag armed by the estimate's ladder stays armed";
    EXPECT_TRUE(r.certificate_downgraded);
    EXPECT_GT(r.counters.ipqp_iters, 0) << "the solve continued from the kFixed start";
}

// ---------------------------------------------------------------------------
// The dense arm's singular reports (DenseSingularPolicy::kReport, the tier's policy under a dense
// DensePolicy)
// ---------------------------------------------------------------------------

namespace {

/// A reading the dense detector FLAGGED: observed, correct counts, no perturbed-pivot count, the
/// numerically_singular bit set.
InertiaEvidence flagged(Index n_pos, Index n_neg) {
    InertiaEvidence e;
    e.state = InertiaEvidence::State::kObserved;
    e.positive = n_pos;
    e.negative = n_neg;
    e.zero = 0;
    e.zero_is_derived = false;
    e.numerically_singular = true;
    return e;
}

} // namespace

TEST_F(IpqpSeamTest, AFlaggedTerminalReadIsPerturbedAndEscapesNumerical) {
    // classify_inertia reads a flagged factor's inertia as kPerturbed -- not evidence -- whatever
    // its counts say: the same `2` and kNumerical as a perturbed one. The counts are CORRECT.
    Injector::active = true;
    Injector::on_iteration_reads = false;
    Injector::evidence = flagged(/*n_pos=*/3, /*n_neg=*/2);

    IpqpEngine tier(tight_opts());
    const IpqpResult r = tier.solve(convex_qp(), nullptr, IpqpOptions{}, QpSolveOverrides{});

    EXPECT_EQ(Injector::injections, 1);
    EXPECT_EQ(r.counters.ipqp_final_inertia_read, 2);
    EXPECT_TRUE(r.certificate_downgraded);
    EXPECT_EQ(r.escape_reason, IpqpEscape::kNumerical);
}

TEST_F(IpqpSeamTest, AnExactlySingularDenseFactorIsANumericReadNotASymbolicFailure) {
    // Every dense attempt read as exactly singular (DenseFactorizeFaultInjector: kDenseSingular,
    // no numerics -- a real exactly singular attempt's outcome under kReport). Each is a numeric
    // read (Eigen::NumericalIssue), answered as kPerturbed by the tier's ladder, and the ONE
    // symbolic analysis stands: a symbolic-failure reading would re-analyze per factorization.
    using hven::linear::detail::testing::DenseFactorizeFaultInjector;
    IpqpEngine tier(tight_opts(), 0, hven::linear::DensePolicy::kAlways);
    DenseFactorizeFaultInjector::pass = 0;
    DenseFactorizeFaultInjector::active = true;
    const IpqpResult r = tier.solve(convex_qp(), nullptr, IpqpOptions{}, QpSolveOverrides{});
    DenseFactorizeFaultInjector::active = false;

    EXPECT_NE(r.status, QpStatus::kOptimal);
    EXPECT_GE(r.counters.ipqp_factorizations, 2);
    EXPECT_EQ(r.counters.ipqp_symbolic_analyses, 1);
    EXPECT_EQ(r.dense_flagged_factorizations, r.counters.ipqp_factorizations);
    EXPECT_EQ(r.dense_singular_refactors, 0);
    EXPECT_EQ(r.dense_platform_retakes, 0);
    EXPECT_EQ(r.counters.ipqp_solves, 0);
}

// ---------------------------------------------------------------------------
// THE DENSE SOLVE CHECK'S RESPONSE (M8 DN-3a): a wrong dense step solve, by site.
// The wound is the linear layer's adapter seam (DenseSolveFaultInjector,
// fault_injection.h; C341 replaced the tier's private one): a wounded set of
// numerics answers every solve times `scale`, refinement solves included.
// ---------------------------------------------------------------------------

namespace {

using DenseSolve = hven::linear::detail::testing::DenseSolveFaultInjector;

IpqpResult dense_convex_solve(const IpqpOptions &io = IpqpOptions{}) {
    IpqpEngine tier(tight_opts(), 0, hven::linear::DensePolicy::kAlways);
    return tier.solve(convex_qp(), nullptr, io, QpSolveOverrides{});
}

// The rule under which the solve-entry mu-estimate solve runs (the default skips it), with a
// barrier ceiling this fixture's estimate falls under, so the estimate is adopted when its solve
// stands.
IpqpOptions with_mu_estimate() {
    IpqpOptions io;
    io.barrier_initial_rule = IpqpBarrierInitialRule::kComplementarity;
    io.barrier_initial = 1e3;
    return io;
}

// Armed: a 3x wound (refinement maps the error e to -2 e, so it never heals).
void arm_wound(int skip, int max_numerics) {
    DenseSolve::reset();
    DenseSolve::skip = skip;
    DenseSolve::max_numerics = max_numerics;
    DenseSolve::scale = 3.0;
    DenseSolve::active = true;
}

class IpqpDenseSolveSeamTest : public ::testing::Test {
  protected:
    void SetUp() override {
        DenseSolve::reset();
        base_ = dense_convex_solve();
    }
    void TearDown() override { DenseSolve::reset(); }
    IpqpResult base_;
};

} // namespace

TEST_F(IpqpDenseSolveSeamTest, TheControlSolveRefusesNothing) {
    EXPECT_EQ(base_.status, QpStatus::kOptimal);
    EXPECT_EQ(base_.dense_solve_residual_refusals, 0);
    EXPECT_EQ(base_.counters.ipqp_mu0_derived, 0); // no estimate solve under the default rule
    const IpqpResult e = dense_convex_solve(with_mu_estimate());
    EXPECT_EQ(e.status, QpStatus::kOptimal);
    EXPECT_EQ(e.dense_solve_residual_refusals, 0);
    EXPECT_EQ(e.counters.ipqp_mu0_derived, 1); // the estimate site runs under kComplementarity
    EXPECT_EQ(e.counters.ipqp_mu0_fallbacks, 0);
}

// The mu-estimate's solve refused: the estimate's own non-finite fallback, nothing else moves
// into the ladder.
TEST_F(IpqpDenseSolveSeamTest, ARefusedMuEstimateSolveTakesTheEstimatesFallback) {
    arm_wound(0, 1);
    const IpqpResult r = dense_convex_solve(with_mu_estimate());
    EXPECT_EQ(DenseSolve::numerics_wounded, 1);
    EXPECT_EQ(r.dense_solve_residual_refusals, 1);
    EXPECT_EQ(r.counters.ipqp_mu0_derived, 0);
    EXPECT_EQ(r.counters.ipqp_mu0_fallbacks, 1);
    EXPECT_EQ(r.status, QpStatus::kOptimal);
}

// The first iteration's affine solve refused: one perturbed-pivot rung on its factorization, the
// step re-taken on the new one, and the solve finishes.
TEST_F(IpqpDenseSolveSeamTest, ARefusedAffineSolveTakesOneLadderRungAndTheSolveFinishes) {
    arm_wound(0, 1);
    const IpqpResult r = dense_convex_solve();
    EXPECT_EQ(DenseSolve::numerics_wounded, 1);
    EXPECT_GE(DenseSolve::solves_wounded, 2); // the answer and the refinement it spent
    EXPECT_EQ(r.dense_solve_residual_refusals, 1);
    EXPECT_EQ(r.counters.ipqp_inertia_retries, base_.counters.ipqp_inertia_retries + 1);
    EXPECT_EQ(r.counters.ipqp_reg_increases, base_.counters.ipqp_reg_increases + 1);
    EXPECT_EQ(r.status, QpStatus::kOptimal);
    EXPECT_EQ(r.escape_reason, IpqpEscape::kNone);
}

// The first iteration's corrector solve refused (its affine passed on the same factorization):
// the same one rung, and both solves re-taken.
TEST_F(IpqpDenseSolveSeamTest, ARefusedCorrectorSolveTakesOneLadderRungAndTheSolveFinishes) {
    arm_wound(1, 1);
    const IpqpResult r = dense_convex_solve();
    EXPECT_EQ(DenseSolve::numerics_wounded, 1);
    EXPECT_EQ(r.dense_solve_residual_refusals, 1);
    EXPECT_EQ(r.counters.ipqp_inertia_retries, base_.counters.ipqp_inertia_retries + 1);
    EXPECT_EQ(r.counters.ipqp_reg_increases, base_.counters.ipqp_reg_increases + 1);
    EXPECT_EQ(r.status, QpStatus::kOptimal);
    EXPECT_EQ(r.escape_reason, IpqpEscape::kNone);
}

// Every step solve from the first affine on refused: each refusal is one rung, and the tier
// escapes kNumerical only when the ladder is at its ceiling -- the last refusal is the terminal
// rejection (a retry without an increase), and no step was ever taken.
TEST_F(IpqpDenseSolveSeamTest, RefusalsUntilTheLadderIsExhaustedEndTheTierNumerical) {
    arm_wound(0, -1);
    const IpqpResult r = dense_convex_solve();
    EXPECT_EQ(r.status, QpStatus::kNumericalError);
    EXPECT_EQ(r.escape_reason, IpqpEscape::kNumerical);
    EXPECT_EQ(r.counters.ipqp_iters, 0);
    EXPECT_GE(r.dense_solve_residual_refusals, 2);
    EXPECT_EQ(DenseSolve::numerics_wounded, r.dense_solve_residual_refusals);
    EXPECT_EQ(r.counters.ipqp_inertia_retries, r.dense_solve_residual_refusals);
    EXPECT_EQ(r.counters.ipqp_reg_increases, r.dense_solve_residual_refusals - 1);
}

// ---------------------------------------------------------------------------
// S0 (the second-order report, spec r6 P16 / P17 / T7)
// ---------------------------------------------------------------------------

// Every downgrade class of the final read (option off; the factorization budget; a kWrong read;
// an unreadable or perturbed read; a whole-solve evidence failure) leaves the report on the
// structural basis alone -- here none, so kUnverified with no indication -- and the engine's
// ledger record carries a report exactly when the raw status is kOptimal. The QP is convex_qp()
// with a nonzero off-diagonal (still PD, same dimensions, so the injected counts stay the
// expected ones) so that the clean control reads kIndicated rather than kConvex.
TEST_F(IpqpSeamTest, EveryDowngradedFinalReadReportsNoIndicationAndTheLedgerFollowsTheStatus) {
    QpProblem qp = convex_qp();
    qp.H = dense_upper({{2.0, 0.5}, {0.5, 2.0}});
    const auto run = [&](const IpqpOptions &io, Ledger &led) {
        IpqpEngine tier(tight_opts());
        tier.attach_ledger(&led, "s0");
        return tier.solve(qp, nullptr, io, QpSolveOverrides{});
    };
    // `want`: the raw status, MEASURED (MKL, Release): kIterationLimit for the budget, else
    // kNumericalError -- so no downgraded class here writes a ledger report.
    const auto expect_report = [](const IpqpResult &r, const Ledger &led, const char *tag,
                                  QpStatus want) {
        SCOPED_TRACE(tag);
        EXPECT_EQ(r.status, want);
        EXPECT_TRUE(r.certificate_downgraded);
        EXPECT_EQ(r.second_order.value, QpSecondOrder::kUnverified);
        EXPECT_FALSE(r.second_order.diagnostics.indication.has_value());
        EXPECT_FALSE(r.second_order.diagnostics.convexity_basis.has_value());
        EXPECT_TRUE(second_order_report_well_formed(r.second_order));
        ASSERT_EQ(led.records().size(), 1U);
        const SolveRecord &rec = led.records()[0];
        EXPECT_EQ(rec.second_order.has_value(), r.status == QpStatus::kOptimal);
        EXPECT_EQ(rec.second_order_diagnostics.has_value(), r.status == QpStatus::kOptimal);
        if (rec.second_order.has_value()) {
            EXPECT_EQ(*rec.second_order, r.second_order.value);
            EXPECT_EQ(*rec.second_order_diagnostics, r.second_order.diagnostics);
        }
    };
    // The control: a clean final read, kIndicated, its ledger record carries the report.
    Index clean_factorizations = 0;
    {
        Ledger led;
        const IpqpResult r = run(IpqpOptions{}, led);
        ASSERT_EQ(r.status, QpStatus::kOptimal);
        ASSERT_FALSE(r.certificate_downgraded);
        EXPECT_EQ(r.second_order.value, QpSecondOrder::kIndicated);
        ASSERT_EQ(led.records().size(), 1U);
        EXPECT_EQ(led.records()[0].second_order,
                  std::optional<QpSecondOrder>(r.second_order.value));
        clean_factorizations = r.counters.ipqp_factorizations;
    }
    {
        IpqpOptions io;
        io.require_final_inertia = false;
        Ledger led;
        const IpqpResult r = run(io, led);
        EXPECT_EQ(r.counters.ipqp_final_inertia_read, 3);
        expect_report(r, led, "option off", QpStatus::kNumericalError);
    }
    {
        IpqpOptions io;
        io.max_factorizations = clean_factorizations - 1; // every factorization but the read
        Ledger led;
        const IpqpResult r = run(io, led);
        EXPECT_EQ(r.counters.ipqp_final_inertia_read, 3);
        EXPECT_EQ(r.counters.ipqp_escape_budget, 1);
        expect_report(r, led, "budget", QpStatus::kIterationLimit);
    }
    {
        InertiaEvidence wrong;
        wrong.state = InertiaEvidence::State::kObserved;
        wrong.positive = 2;
        wrong.negative = 3;
        wrong.zero = 0;
        wrong.zero_is_derived = true;
        wrong.perturbed_pivots = 0;
        Injector::reset();
        Injector::active = true;
        Injector::on_iteration_reads = false;
        Injector::evidence = wrong;
        Ledger led;
        const IpqpResult r = run(IpqpOptions{}, led);
        EXPECT_EQ(r.counters.ipqp_final_inertia_read, 1);
        expect_report(r, led, "wrong", QpStatus::kNumericalError);
    }
    for (const bool pert : {false, true}) {
        Injector::reset();
        Injector::active = true;
        Injector::on_iteration_reads = false;
        Injector::evidence =
            pert ? perturbed(3, 2) : unusable(InertiaEvidence::State::kQueryFailed);
        Ledger led;
        const IpqpResult r = run(IpqpOptions{}, led);
        EXPECT_EQ(r.counters.ipqp_final_inertia_read, 2);
        expect_report(r, led, pert ? "perturbed" : "unreadable", QpStatus::kNumericalError);
    }
    {
        Injector::reset();
        Injector::active = true;
        Injector::on_final_read = false;
        Injector::evidence = unusable(InertiaEvidence::State::kQueryFailed);
        Ledger led;
        const IpqpResult r = run(IpqpOptions{}, led);
        EXPECT_TRUE(r.inertia_evidence_failed);
        EXPECT_EQ(r.counters.ipqp_final_inertia_read, 0) << "the final read itself was clean";
        expect_report(r, led, "evidence failure", QpStatus::kNumericalError);
    }
    Injector::reset();
}

} // namespace hven
